// thumbGet: a small picture of a catalogue entry, made on the player's PC from the player's own game files (W19).
// vicerpf (`catalog glb`, newer than 0.7.0) writes the entry's model as a .glb; src/glbthumb.h draws it on the CPU; the
// picture is kept in %LOCALAPPDATA%\ViceHook\cache\thumbs\<build>, so each one is made once. The .glb is deleted after.
#define VICEHOOK_BUILDING
#include "../sdk/inc/main.h"
#include "core.h"
#include "gamepictures.h"
#include "glbthumb.h"

#include <wincodec.h>
#include <windows.h>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#pragma comment(lib, "windowscodecs.lib")

namespace {
struct Thumb {
    int state = 0;  // 1 making, 2 pixels ready, 3 texture made, -1 failed
    int texture = -1, w = 0, h = 0;
    std::vector<uint32_t> bgra;  // premultiplied, as createTextureFromPixels takes them
};
std::mutex g_lock;
std::map<std::string, Thumb> g_thumbs;
std::string g_error;

bool knownKind(const char* k) { return k && (!strcmp(k, "vehicle") || !strcmp(k, "weapon")); }

// a key as catalogGet gives it: 8 or 16 lower-case hex digits
bool goodKey(const char* k) {
    const size_t n = k ? strlen(k) : 0;
    if (n != 8 && n != 16) return false;
    for (size_t i = 0; i < n; i++)
        if (!((k[i] >= '0' && k[i] <= '9') || (k[i] >= 'a' && k[i] <= 'f'))) return false;
    return true;
}

std::wstring wide(const std::string& s) { return std::wstring(s.begin(), s.end()); }  // ASCII only: kinds and keys

// PNG or JPEG bytes from the .glb into straight-alpha BGRA, through WIC
bool decodeImage(const uint8_t* bytes, size_t n, glbthumb::Image* out) {
    IWICImagingFactory* wic = nullptr;
    if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wic)))) return false;
    bool ok = false;
    IWICStream* stream = nullptr;
    IWICBitmapDecoder* dec = nullptr;
    IWICBitmapFrameDecode* frame = nullptr;
    IWICFormatConverter* conv = nullptr;
    UINT w = 0, h = 0;
    if (SUCCEEDED(wic->CreateStream(&stream)) && SUCCEEDED(stream->InitializeFromMemory(const_cast<BYTE*>(bytes), static_cast<DWORD>(n))) &&
        SUCCEEDED(wic->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &dec)) && SUCCEEDED(dec->GetFrame(0, &frame)) &&
        SUCCEEDED(wic->CreateFormatConverter(&conv)) &&
        SUCCEEDED(conv->Initialize(frame, GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom)) &&
        SUCCEEDED(conv->GetSize(&w, &h)) && w && h && w <= 8192 && h <= 8192) {
        out->w = static_cast<int>(w), out->h = static_cast<int>(h);
        out->bgra.resize(static_cast<size_t>(w) * h);
        ok = SUCCEEDED(conv->CopyPixels(nullptr, w * 4, w * h * 4, reinterpret_cast<BYTE*>(out->bgra.data())));
    }
    for (IUnknown* u : {(IUnknown*)conv, (IUnknown*)frame, (IUnknown*)dec, (IUnknown*)stream, (IUnknown*)wic})
        if (u) u->Release();
    return ok;
}

bool readFile(const std::wstring& path, std::vector<uint8_t>* out) {
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") || !f) return false;
    out->clear();
    uint8_t buf[65536];
    for (size_t n; (n = fread(buf, 1, sizeof(buf), f)) > 0;) out->insert(out->end(), buf, buf + n);
    fclose(f);
    return !out->empty();
}

// the cached picture: "VHT1", width, height, then the premultiplied pixels
bool readCached(const std::wstring& path, Thumb* t) {
    std::vector<uint8_t> b;
    if (!readFile(path, &b) || b.size() < 12 || memcmp(b.data(), "VHT1", 4)) return false;
    int w, h;
    memcpy(&w, b.data() + 4, 4), memcpy(&h, b.data() + 8, 4);
    if (w <= 0 || h <= 0 || w > 1024 || h > 1024 || b.size() != 12 + static_cast<size_t>(w) * h * 4) return false;
    t->w = w, t->h = h, t->bgra.assign(reinterpret_cast<const uint32_t*>(b.data() + 12), reinterpret_cast<const uint32_t*>(b.data() + b.size()));
    return true;
}

void writeCached(const std::wstring& path, const Thumb& t) {
    const std::wstring tmp = path + L".tmp";
    FILE* f = nullptr;
    if (_wfopen_s(&f, tmp.c_str(), L"wb") || !f) return;
    const bool ok = fwrite("VHT1", 1, 4, f) == 4 && fwrite(&t.w, 4, 1, f) == 1 && fwrite(&t.h, 4, 1, f) == 1 &&
                    fwrite(t.bgra.data(), 4, t.bgra.size(), f) == t.bgra.size();
    fclose(f);
    if (!ok || !MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) DeleteFileW(tmp.c_str());
}

void make(std::string id, std::string kind, std::string key, int size) {
    Thumb t;
    std::string why;
    std::wstring dir = gamepic::env(L"LOCALAPPDATA");
    dir = (dir.empty() ? vhDir() : dir + L"\\ViceHook") + L"\\cache\\thumbs\\" + std::to_wstring(getGameVersion());
    for (size_t at = dir.find(L'\\', 3); at != std::wstring::npos; at = dir.find(L'\\', at + 1)) CreateDirectoryW(dir.substr(0, at).c_str(), nullptr);
    CreateDirectoryW(dir.c_str(), nullptr);
    const std::wstring base = dir + L"\\" + wide(kind) + L"-" + wide(key), cached = base + L"-" + std::to_wstring(size) + L".thumb";
    if (!readCached(cached, &t)) {
        const std::wstring glb = base + L".glb";
        std::string out;
        std::wstring game;
        vicerpfRunNow({}, &out, &game);  // only finds the game
        if (game.empty()) why = "the game's folder wasn't found (ViceHook.ini [vicerpf] game=)";
        else if (const int code = vicerpfRunNow({L"catalog", L"glb", game, wide(kind), wide(key), L"-o", glb}, &out, &game); code != 0) {
            while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
            const size_t at = out.rfind('\n');
            const std::string last = at == std::string::npos ? out : out.substr(at + 1);  // vicerpf's own "error: ..." line
            const bool old = out.find("unrecognized subcommand") != std::string::npos || out.find("invalid value 'glb'") != std::string::npos;
            why = "vicerpf couldn't write the model" + std::string(old ? " (it needs a vicerpf newer than 0.7.0)" : "") + (last.empty() ? "" : ": " + last);
        } else {
            std::vector<uint8_t> bytes;
            glbthumb::Model model;
            const HRESULT co = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            if (!readFile(glb, &bytes)) why = "vicerpf's .glb didn't read";
            else if (!glbthumb::load(bytes.data(), bytes.size(), decodeImage, &model, &why)) why = "the .glb didn't load: " + why;
            else {
                glbthumb::Image img = glbthumb::render(model, size);
                t.w = img.w, t.h = img.h, t.bgra.resize(img.bgra.size());
                for (size_t i = 0; i < img.bgra.size(); i++) {  // straight alpha to premultiplied
                    const uint32_t p = img.bgra[i], a = p >> 24;
                    const auto mul = [a](uint32_t c) { return (c * a + 127) / 255; };
                    t.bgra[i] = (a << 24) | (mul((p >> 16) & 255) << 16) | (mul((p >> 8) & 255) << 8) | mul(p & 255);
                }
                if (t.w > 0 && t.h > 0) writeCached(cached, t);
                else why = "the model drew nothing";
            }
            if (SUCCEEDED(co)) CoUninitialize();
            DeleteFileW(glb.c_str());
        }
    }
    if (!why.empty()) vhLog("thumbGet %s %s: %s", kind.c_str(), key.c_str(), why.c_str());
    std::lock_guard<std::mutex> g(g_lock);
    Thumb& slot = g_thumbs[id];
    if (why.empty()) slot.w = t.w, slot.h = t.h, slot.bgra = std::move(t.bgra), slot.state = 2;
    else slot.state = -1, g_error = kind + " " + key + ": " + why;
}
}  // namespace

// A texture for drawImage once the picture is made (0 or more: 0 is a texture too); -2 while it's made (the first call
// starts it), as createTexture's game pictures say -2 while they open; -1 for a kind or key
// it doesn't take, or when making it failed (thumbGetError says why).
VH_API int thumbGet(const char* kind, const char* key, int size) {
    const char* refused = !knownKind(kind) ? "no pictures of that kind (vehicle and weapon so far)"
                          : !goodKey(key)  ? "a key is 8 or 16 lower-case hex digits, as catalogGet gives it"
                          : size < 16 || size > 1024 ? "a size is 16 to 1024 pixels" : nullptr;
    if (refused) {
        std::lock_guard<std::mutex> g(g_lock);
        g_error = std::string(kind ? kind : "(none)") + " " + (key ? key : "(none)") + ": " + refused;
        return -1;
    }
    const std::string id = std::string(kind) + "/" + key + "/" + std::to_string(size);
    std::vector<uint32_t> px;
    int w = 0, h = 0;
    {
        std::lock_guard<std::mutex> g(g_lock);
        Thumb& t = g_thumbs[id];
        if (t.state == 0) {
            t.state = 1;
            std::thread(make, id, std::string(kind), std::string(key), size).detach();
        }
        if (t.state == 3) return t.texture;
        if (t.state != 2) return t.state == -1 ? -1 : -2;
        px.swap(t.bgra), w = t.w, h = t.h;
        t.state = 1;  // made outside the lock; another caller waits a frame
    }
    const int tex = createTextureFromPixels(px.data(), w, h);
    std::lock_guard<std::mutex> g(g_lock);
    Thumb& t = g_thumbs[id];
    if (tex < 0) {
        t.state = -1, g_error = std::string(kind) + " " + key + ": the texture wasn't made";
        return -1;
    }
    t.texture = tex, t.state = 3;
    return tex;
}

VH_API int thumbGetError(char* out, int cap) {
    std::lock_guard<std::mutex> g(g_lock);
    if (out && cap > 0) snprintf(out, cap, "%s", g_error.c_str());
    return static_cast<int>(g_error.size());
}
