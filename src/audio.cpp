// Sound for plugins and Lua mods (sdk/inc/main.h, "Sound"): XAudio2 plays, Media Foundation decodes (WAV, MP3, and
// what else Windows reads: AAC, FLAC, WMA). Both are loaded when the first sound plays, so ViceHook still loads on a
// Windows without them (the N editions lack Media Foundation). Each file is decoded on a thread of its own, then
// played; audioTick sets audioPlayAt's volumes from the game camera once a frame.
#define VICEHOOK_BUILDING
#include <windows.h>
#include <mfapi.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <xaudio2.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "../sdk/inc/main.h"
#include "core.h"

#pragma comment(lib, "mfuuid.lib")  // GUIDs only: a static library, no DLL

namespace {

constexpr size_t kMaxPcm = 128u << 20;  // decoded: about 12 minutes of 44.1 kHz 16-bit stereo
constexpr uint64_t kCamCoord = 0xF467A691A6ACDFDFull;  // CAM::GET_GAMEPLAY_CAM_COORD

struct Sound {
    std::vector<BYTE> pcm;
    std::vector<BYTE> format;           // a WAVEFORMATEX and what follows it
    IXAudio2SourceVoice* voice = nullptr;
    float vol = 1;                      // its own; for one at a place, the volume at the spot itself
    float heard = 0;                    // what plays: vol, or for one at a place vol by the distance (audioTick)
    bool at = false;
    Vector3 pos;
    float range = 0;
    bool loop = false;
    std::atomic<bool> cancelled{false};
    bool decoding = true;
    std::wstring path;
};

std::mutex g_mu;
std::map<int, std::shared_ptr<Sound>> g_sounds;
int g_next = 1;
IXAudio2* g_xa = nullptr;
IXAudio2MasteringVoice* g_master = nullptr;
bool g_tried = false;
std::string g_why;
thread_local std::string t_error;  // audioError: why this thread's last audioPlay gave 0

using MFStartupFn = HRESULT(WINAPI*)(ULONG, DWORD);
using MFCreateSourceReaderFromURLFn = HRESULT(WINAPI*)(LPCWSTR, IMFAttributes*, IMFSourceReader**);
using MFCreateMediaTypeFn = HRESULT(WINAPI*)(IMFMediaType**);
using MFCreateWaveFormatExFn = HRESULT(WINAPI*)(IMFMediaType*, WAVEFORMATEX**, UINT32*, UINT32);
MFCreateSourceReaderFromURLFn g_reader;
MFCreateMediaTypeFn g_mediaType;
MFCreateWaveFormatExFn g_waveFormat;

// Under g_mu: the engine and the decoder, the first time. False with g_why when Windows hasn't them.
bool ready() {
    if (g_tried) return g_xa != nullptr;
    g_tried = true;
    HMODULE xa = LoadLibraryW(L"xaudio2_9.dll");
    auto create = xa ? reinterpret_cast<HRESULT(WINAPI*)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR)>(GetProcAddress(xa, "XAudio2Create")) : nullptr;
    HMODULE plat = LoadLibraryW(L"mfplat.dll"), rw = LoadLibraryW(L"mfreadwrite.dll");
    auto startup = plat ? reinterpret_cast<MFStartupFn>(GetProcAddress(plat, "MFStartup")) : nullptr;
    g_mediaType = plat ? reinterpret_cast<MFCreateMediaTypeFn>(GetProcAddress(plat, "MFCreateMediaType")) : nullptr;
    g_waveFormat = plat ? reinterpret_cast<MFCreateWaveFormatExFn>(GetProcAddress(plat, "MFCreateWaveFormatExFromMFMediaType")) : nullptr;
    g_reader = rw ? reinterpret_cast<MFCreateSourceReaderFromURLFn>(GetProcAddress(rw, "MFCreateSourceReaderFromURL")) : nullptr;
    if (!create) g_why = "no XAudio2 2.9 in this Windows";
    else if (!startup || !g_mediaType || !g_waveFormat || !g_reader)
        g_why = "no Media Foundation in this Windows (an N edition needs the Media Feature Pack)";
    else if (FAILED(startup(MF_VERSION, MFSTARTUP_LITE))) g_why = "Media Foundation would not start";
    else if (FAILED(create(&g_xa, 0, XAUDIO2_DEFAULT_PROCESSOR))) g_xa = nullptr, g_why = "XAudio2 would not start";
    else if (FAILED(g_xa->CreateMasteringVoice(&g_master))) g_xa->Release(), g_xa = nullptr, g_why = "no sound device";
    if (!g_xa) vhLog("sound: off, %s", g_why.c_str());
    return g_xa != nullptr;
}

// The whole file as 16-bit PCM, in FORMAT. False with WHY.
bool decode(const std::wstring& path, std::vector<BYTE>* pcm, std::vector<BYTE>* format, const std::atomic<bool>& cancelled,
            std::string* why) {
    IMFSourceReader* r = nullptr;
    if (FAILED(g_reader(path.c_str(), nullptr, &r))) return *why = "not a sound file Windows can read", false;
    bool ok = false;
    IMFMediaType* want = nullptr;
    IMFMediaType* got = nullptr;
    const DWORD stream = static_cast<DWORD>(MF_SOURCE_READER_FIRST_AUDIO_STREAM);
    if (SUCCEEDED(g_mediaType(&want)) && SUCCEEDED(want->SetGUID(MF_MT_MAJOR_TYPE, MFMediaType_Audio)) &&
        SUCCEEDED(want->SetGUID(MF_MT_SUBTYPE, MFAudioFormat_PCM)) && SUCCEEDED(want->SetUINT32(MF_MT_AUDIO_BITS_PER_SAMPLE, 16)) &&
        SUCCEEDED(r->SetCurrentMediaType(stream, nullptr, want)) && SUCCEEDED(r->GetCurrentMediaType(stream, &got))) {
        WAVEFORMATEX* wf = nullptr;
        UINT32 size = 0;
        if (SUCCEEDED(g_waveFormat(got, &wf, &size, 0))) {
            format->assign(reinterpret_cast<BYTE*>(wf), reinterpret_cast<BYTE*>(wf) + size);
            CoTaskMemFree(wf);
            ok = true;
        }
    }
    if (!ok) *why = "no audio in it";
    while (ok && !cancelled) {
        DWORD flags = 0;
        IMFSample* s = nullptr;
        if (FAILED(r->ReadSample(stream, 0, nullptr, &flags, nullptr, &s))) { ok = false, *why = "it could not be decoded"; break; }
        if (s) {
            IMFMediaBuffer* b = nullptr;
            if (SUCCEEDED(s->ConvertToContiguousBuffer(&b))) {
                BYTE* p = nullptr;
                DWORD n = 0;
                if (SUCCEEDED(b->Lock(&p, nullptr, &n))) {
                    if (pcm->size() + n > kMaxPcm) ok = false, *why = "longer than about 12 minutes";
                    else pcm->insert(pcm->end(), p, p + n);
                    b->Unlock();
                }
                b->Release();
            }
            s->Release();
        }
        if (flags & MF_SOURCE_READERF_ENDOFSTREAM) break;
    }
    if (ok && pcm->empty()) ok = false, *why = "no audio in it";
    if (got) got->Release();
    if (want) want->Release();
    r->Release();
    return ok;
}

// Under g_mu: the decoded sound, playing
void startVoice(Sound& s) {
    XAUDIO2_BUFFER b = {};
    b.Flags = XAUDIO2_END_OF_STREAM;
    b.AudioBytes = static_cast<UINT32>(s.pcm.size());
    b.pAudioData = s.pcm.data();
    b.LoopCount = s.loop ? XAUDIO2_LOOP_INFINITE : 0;
    if (FAILED(g_xa->CreateSourceVoice(&s.voice, reinterpret_cast<const WAVEFORMATEX*>(s.format.data())))) {
        s.voice = nullptr;
        vhLog("sound: %ls not played: XAudio2 would not play its format", s.path.c_str());
        return;
    }
    s.voice->SetVolume(s.heard);
    if (FAILED(s.voice->SubmitSourceBuffer(&b)) || FAILED(s.voice->Start(0))) vhLog("sound: %ls not played: XAudio2 refused it", s.path.c_str());
}

void decodeThread(std::shared_ptr<Sound> s) {
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    std::vector<BYTE> pcm, format;
    std::string why;
    const bool ok = decode(s->path, &pcm, &format, s->cancelled, &why);
    if (SUCCEEDED(com)) CoUninitialize();
    std::lock_guard<std::mutex> lock(g_mu);
    s->decoding = false;
    if (s->cancelled) return;
    if (!ok) return vhLog("sound: %ls not played: %s", s->path.c_str(), why.c_str());
    s->pcm.swap(pcm), s->format.swap(format);
    startVoice(*s);
}

int start(const wchar_t* path, float volume, BOOL loop, const Vector3* at, float range) {
    t_error.clear();
    if (!path || !*path) return t_error = "no file named", 0;
    if (GetFileAttributesW(path) == INVALID_FILE_ATTRIBUTES) return t_error = "no such file", 0;
    if (at && !(range > 0)) return t_error = "the range must be above 0", 0;
    auto s = std::make_shared<Sound>();
    s->path = path, s->vol = std::clamp(volume, 0.0f, 1.0f), s->loop = loop != FALSE;
    s->at = at != nullptr, s->pos = at ? *at : Vector3{}, s->range = range;
    s->heard = s->at ? 0.0f : s->vol;  // one at a place stays silent until audioTick has placed it
    std::lock_guard<std::mutex> lock(g_mu);
    if (!ready()) return t_error = g_why, 0;
    const int id = g_next++;
    g_sounds[id] = s;
    try {
        std::thread(decodeThread, s).detach();
    } catch (...) {
        g_sounds.erase(id);
        return t_error = "no thread to decode it", 0;
    }
    return id;
}

std::shared_ptr<Sound> find(int id) {
    auto it = g_sounds.find(id);
    return it == g_sounds.end() ? nullptr : it->second;
}

}  // namespace

float audioGain(float d, float range) { return d >= range ? 0.0f : 1.0f - d / range; }  // straight down to silence

void audioTick() {
    {
        std::lock_guard<std::mutex> lock(g_mu);
        bool any = false;
        for (auto& [id, s] : g_sounds) any |= s->at;
        if (!any) return;
    }
    nativeInit(kCamCoord);
    Vector3 c;
    memcpy(&c, nativeCall(), 12);
    std::lock_guard<std::mutex> lock(g_mu);
    for (auto& [id, s] : g_sounds) {
        if (!s->at) continue;
        const float dx = c.x - s->pos.x, dy = c.y - s->pos.y, dz = c.z - s->pos.z;
        s->heard = s->vol * audioGain(std::sqrt(dx * dx + dy * dy + dz * dz), s->range);
        if (s->voice) s->voice->SetVolume(s->heard);
    }
}

void audioDropAll() {
    std::vector<std::shared_ptr<Sound>> all;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        for (auto& [id, s] : g_sounds) s->cancelled = true, all.push_back(s);
        g_sounds.clear();
    }
    for (auto& s : all)
        if (s->voice) s->voice->DestroyVoice();
}

bool audioReady() {
    std::lock_guard<std::mutex> lock(g_mu);
    return ready();
}

VH_API int audioPlay(const wchar_t* path, float volume, BOOL loop) { return start(path, volume, loop, nullptr, 0); }
VH_API int audioPlayAt(const wchar_t* path, Vector3 pos, float range, float volume, BOOL loop) {
    return start(path, volume, loop, &pos, range);
}
VH_API int audioError(char* out, int cap) {
    if (out && cap > 0) snprintf(out, static_cast<size_t>(cap), "%s", t_error.c_str());
    return static_cast<int>(t_error.size());
}
VH_API BOOL audioStop(int id) {
    std::shared_ptr<Sound> s;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        if (!(s = find(id))) return FALSE;
        g_sounds.erase(id);
        s->cancelled = true;
    }
    if (s->voice) s->voice->DestroyVoice();  // waits for the engine to let go of it; then its memory can go
    return TRUE;
}
VH_API BOOL audioVolume(int id, float volume) {
    std::lock_guard<std::mutex> lock(g_mu);
    auto s = find(id);
    if (!s) return FALSE;
    s->vol = std::clamp(volume, 0.0f, 1.0f);
    if (!s->at) {  // one at a place: audioTick sets what plays, in this frame
        s->heard = s->vol;
        if (s->voice) s->voice->SetVolume(s->heard);
    }
    return TRUE;
}
VH_API BOOL audioMove(int id, Vector3 pos) {
    std::lock_guard<std::mutex> lock(g_mu);
    auto s = find(id);
    if (!s || !s->at) return FALSE;
    s->pos = pos;  // audioTick hears it from there
    return TRUE;
}
VH_API int audioPlaying(int id) {
    std::lock_guard<std::mutex> lock(g_mu);
    auto s = find(id);
    if (!s) return -1;
    if (s->decoding) return 1;
    if (!s->voice) return 0;
    XAUDIO2_VOICE_STATE st;
    s->voice->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
    return st.BuffersQueued > 0 ? 1 : 0;
}
VH_API BOOL audioState(int id, uint64_t* samplesPlayed, float* volume) {
    std::lock_guard<std::mutex> lock(g_mu);
    auto s = find(id);
    if (!s) return FALSE;
    XAUDIO2_VOICE_STATE st = {};
    if (s->voice) s->voice->GetState(&st, 0);
    if (samplesPlayed) *samplesPlayed = st.SamplesPlayed;
    if (volume) *volume = s->heard;
    return TRUE;
}
