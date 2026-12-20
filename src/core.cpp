// ViceHook core: finds the GTA VI image VIctory, darner or larp mapped, binds natives by their
// own ids, runs plugin scripts on the game's script update thread, and loads
// the .asi plugins beside this DLL.
#define VICEHOOK_BUILDING
#include <windows.h>
#include <psapi.h>
#include <share.h>
#include <tlhelp32.h>

#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <deque>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include <xinput.h>

#include "MinHook.h"
#include "core.h"
#include "logwriter.h"
#include "crash.h"
#include "../sdk/inc/main.h"

// The build's identity, from CMakeLists.txt: the commit CMake configured at, and VH_RELEASE when tools/release.ps1
// built it. The tests that #include this file get these.
#ifndef VH_COMMIT
#define VH_COMMIT "unknown"
#endif
#ifndef VH_RELEASE
#define VH_RELEASE 0
#endif

void keyTime(KeyboardHandler h, double ms);  // below: per-plugin time
std::string crashExtra();
struct LastNative { uint64_t id; HMODULE module; };
LastNative g_lastNatives[16];  // the crash report: the last natives plugins called
std::atomic<unsigned> g_lastNativeAt{0};
void pluginTimesTick();

namespace {

constexpr uint32_t kHookVersion = 0x001B00;  // 0.27.0
// The game builds ViceHook knows, by PE timestamp. story: the script programs' layout that flow, cash and tasktypes
// read is known for that build. A new build (an Xbox update or a PC release) gets a row here: docs/NEW-BUILD.md.
const BuildInfo kBuilds[] = {
    {1794606036, "Xbox Series 1.0.2.1", true},
};
// Anti-cheat modules: with one in the process ViceHook stays off (or stands down if one loads later). ViceHook is
// for offline story mode only and never works around an anti-cheat.
const wchar_t* const kAntiCheat[] = {L"BEClient_x64.dll", L"BEClient.dll", L"EasyAntiCheat_EOS.dll",
                                     L"EasyAntiCheat_x64.dll", L"EasyAntiCheat.dll"};

HMODULE g_self;
bool g_off;          // another module is the ViceHook plugins use: this copy starts nothing (DllMain)
bool g_renamed;      // this copy's file name isn't ViceHook.dll, so it is off whatever else loads (DllMain)
std::wstring g_dir;  // folder of ViceHook.dll: plugins, log
FILE* g_log;
std::mutex g_logLock;

uint8_t* g_base;
uint32_t g_build;
std::unordered_map<uint64_t, void*> g_natives;

// The NativeDB's names, parameter types and confidence, for the console and the tracer.
const NativeInfo kTable[] = {
#include "native_table.inc"
};
std::unordered_map<uint64_t, const NativeInfo*> g_infoById;
std::unordered_map<std::string, const NativeInfo*> g_infoByName;

void indexTable() {
    for (auto& n : kTable) {
        g_infoById[n.id] = &n;
        std::string key = n.name;  // callers look up upper case: unnamed natives are "_0x...", typed "_0X..."
        for (auto& c : key) c = static_cast<char>(toupper(static_cast<unsigned char>(c)));
        g_infoByName[key] = &n;
    }
}

}  // namespace

thread_local bool t_ours;

std::atomic<bool> g_perfLog{false};

double perfMs() {
    static const double perMs = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return static_cast<double>(f.QuadPart) / 1000.0;
    }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) / perMs;
}

const NativeInfo* nativeInfo(uint64_t id) {
    auto it = g_infoById.find(id);
    return it == g_infoById.end() ? nullptr : it->second;
}
const NativeInfo* nativeByName(const std::string& upper) {
    auto it = g_infoByName.find(upper);
    return it == g_infoByName.end() ? nullptr : it->second;
}
const NativeInfo* nativeTable(size_t* count) {
    *count = sizeof(kTable) / sizeof(kTable[0]);
    return kTable;
}
size_t applyNativeRemap(const NativeRemap* remap, size_t count) {
    size_t bound = 0;
    for (size_t i = 0; i < count; i++) {
        auto to = g_natives.find(remap[i].to);
        if (to != g_natives.end() && !g_natives.count(remap[i].from)) g_natives[remap[i].from] = to->second, bound++;
    }
    return bound;
}
void* nativeHandler(uint64_t id) {
    auto it = g_natives.find(id);
    return it == g_natives.end() ? nullptr : it->second;
}
uint8_t* gameBase() { return g_base; }
const std::wstring& vhDir() { return g_dir; }
int cellsOf(const char* type) {
    if (!type || !*type) return 0;
    if (*type == 'c') return atoi(type + 1);
    return *type == 'e' || *type == 'v' ? 2 : 1;
}

std::deque<std::pair<uint64_t, std::string>> g_logHistory;  // under g_logLock
uint64_t g_logSeq;

LogWriter g_logWriter;  // writes ViceHook.log on its own thread (src/logwriter.h)

void vhLog(const char* fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    std::string line(15, '\0');  // "[hh:mm:ss.mmm] " then the text
    SYSTEMTIME t;
    GetLocalTime(&t);
    snprintf(&line[0], 16, "[%02d:%02d:%02d.%03d] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list copy;
    va_copy(copy, ap);
    const int n = vsnprintf(nullptr, 0, fmt, copy);
    va_end(copy);
    if (n > 0) {
        line.resize(15 + n + 1);
        vsnprintf(&line[15], n + 1, fmt, ap);
        line.resize(15 + n);
    }
    va_end(ap);
    {
        std::lock_guard<std::mutex> lock(g_logLock);
        g_logHistory.emplace_back(++g_logSeq, line.substr(15, 2047));
        if (g_logHistory.size() > 512) g_logHistory.pop_front();
    }
    if (!g_log) return;
    if (g_logWriter.on()) return g_logWriter.add(std::move(line));
    std::lock_guard<std::mutex> lock(g_logLock);  // no writer yet: written here, as before B21
    fwrite(line.data(), 1, line.size(), g_log), fputc('\n', g_log), fflush(g_log);
}

uint64_t logHistory(uint64_t after, std::vector<std::pair<uint64_t, std::string>>* out) {
    std::lock_guard<std::mutex> lock(g_logLock);
    for (auto& l : g_logHistory)
        if (l.first > after) out->push_back(l);
    return g_logSeq;
}

// A path for the log, in UTF-8: %ls converts by the C locale, which stops the line at the first non-ASCII character.
static std::string utf8(const std::wstring& w) {
    std::string s(w.size() * 3, '\0');  // a UTF-16 unit takes at most 3 bytes
    s.resize(WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), static_cast<int>(s.size()),
                                 nullptr, nullptr));
    return s;
}

// ---------------------------------------------------------------------------
// The game image
// ---------------------------------------------------------------------------
namespace {

IMAGE_NT_HEADERS64* ntOf(uint8_t* base) {
    auto dos = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    return reinterpret_cast<IMAGE_NT_HEADERS64*>(base + dos->e_lfanew);
}

// The layer maps the title and the DLLs it ships (Bink, XCurl, ...) through the Windows loader, each as
// <layer>-image-<hash>[-p<hash>].dll, relocated; the game is by far the largest. VIctory and its forks
// (foxhound, ...) name them victory-image-*, darner darner-image-*, larp (CNF) larp-image-*. Layers rename
// them, so the game is also known by content: its CodeView record names game_<platform>_master.pdb
// (game_scarlett_master.pdb on Xbox Series; a PC build is expected to follow the same naming).
const wchar_t* const kImagePrefixes[] = {L"victory-image-", L"darner-image-", L"larp-image-"};
wchar_t g_imageName[MAX_PATH] = L"";  // the module the game image was found as, for the log
const char* g_imageRule = "";         // how it was recognised, for the log
constexpr char kMainRule[] = "the main module";
bool g_mainNotGame;                   // the main module was taken and had no native handlers: a layer's own exe

// "game_" + platform + "_master.pdb", the file name of a PDB path, any case.
bool isGamePdbName(const char* path, size_t len) {
    constexpr char kHead[] = "game_", kTail[] = "_master.pdb";
    size_t at = len;
    while (at && path[at - 1] != '\\' && path[at - 1] != '/') at--;
    const char* name = path + at;
    size_t n = len - at, h = sizeof(kHead) - 1, t = sizeof(kTail) - 1;
    return n > h + t && _strnicmp(name, kHead, h) == 0 && _stricmp(name + n - t, kTail) == 0;
}

bool namesGamePdb(uint8_t* base) {
    __try {
        auto nt = ntOf(base);
        DWORD imageSize = nt->OptionalHeader.SizeOfImage;
        auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_DEBUG];
        if (!dir.VirtualAddress || uint64_t(dir.VirtualAddress) + dir.Size > imageSize) return false;
        auto entry = reinterpret_cast<IMAGE_DEBUG_DIRECTORY*>(base + dir.VirtualAddress);
        for (DWORD i = 0; i < dir.Size / sizeof(IMAGE_DEBUG_DIRECTORY); i++, entry++) {
            // RSDS record: "RSDS", GUID, age, then the PDB path (NUL-terminated)
            DWORD rva = entry->AddressOfRawData, n = entry->SizeOfData;
            if (entry->Type != IMAGE_DEBUG_TYPE_CODEVIEW || !rva || n <= 24 || uint64_t(rva) + n > imageSize ||
                memcmp(base + rva, "RSDS", 4) != 0)
                continue;
            auto path = reinterpret_cast<const char*>(base + rva + 24);
            size_t len = strnlen(path, n - 24);
            if (isGamePdbName(path, len)) return true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return false;
}

// A launcher that maps the game itself (Kelvaroq: kelvaroq/adapter.cpp) says where through gameImageSet
std::atomic<uint8_t*> g_givenBase;
constexpr char kGivenRule[] = "a launcher's gameImageSet";
bool looksLikeImage(uint8_t* base, uint64_t size) {
    __try {
        auto nt = ntOf(base);
        return reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_magic == IMAGE_DOS_SIGNATURE && nt->Signature == IMAGE_NT_SIGNATURE &&
               nt->OptionalHeader.SizeOfImage == size;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
VH_API BOOL gameImageSet(void* base, uint64_t size) {
    auto b = static_cast<uint8_t*>(base);
    if (!b || size < (64u << 20) || !looksLikeImage(b, size))
        return vhLog("gameImageSet: %p (%llu bytes) is not a mapped image of 64 MB or more", base, size), FALSE;
    if (g_base) return vhLog("gameImageSet: the game image is already found"), FALSE;
    g_givenBase = b;
    vhLog("gameImageSet: the game image given at %p (%llu bytes)", base, size);
    return TRUE;
}

uint8_t* findGameImage() {
    if (uint8_t* given = g_givenBase.load()) {
        g_imageRule = kGivenRule;
        wcscpy_s(g_imageName, L"(mapped by the launcher)");
        return given;
    }
    HMODULE mods[1024];
    DWORD need = 0;
    if (!EnumProcessModules(GetCurrentProcess(), mods, sizeof(mods), &need)) return nullptr;
    uint8_t* best = nullptr;
    DWORD bestSize = 0;
    auto exe = reinterpret_cast<uint8_t*>(GetModuleHandleW(nullptr));
    for (DWORD i = 0; i < std::min<DWORD>(need / sizeof(HMODULE), 1024); i++) {
        auto base = reinterpret_cast<uint8_t*>(mods[i]);
        wchar_t name[MAX_PATH];
        if (!GetModuleBaseNameW(GetCurrentProcess(), mods[i], name, MAX_PATH)) continue;
        const char* rule = namesGamePdb(base) ? "its PDB name" : nullptr;
        for (const wchar_t* p : kImagePrefixes)
            if (!rule && _wcsnicmp(name, p, wcslen(p)) == 0) rule = "a layer's image name";
        // A PC build is the process's own exe. A layer's own exe can map to 64 MB or more too (VODKA's does): start()
        // then finds no native handlers in it, sets g_mainNotGame and waits for the layer to map the title.
        if (!rule && base == exe && !g_mainNotGame) rule = kMainRule;
        if (!rule) continue;
        DWORD size = ntOf(base)->OptionalHeader.SizeOfImage;
        if (size > bestSize) best = base, bestSize = size, wcscpy_s(g_imageName, name), g_imageRule = rule;
    }
    return bestSize >= (64u << 20) ? best : nullptr;  // under 64 MB: only the title's DLLs so far
}

IMAGE_SECTION_HEADER* textOf(uint8_t* base) {
    auto nt = ntOf(base);
    auto sec = IMAGE_FIRST_SECTION(nt);
    for (int i = 0; i < nt->FileHeader.NumberOfSections; i++)
        if (memcmp(sec[i].Name, ".text", 6) == 0) return &sec[i];
    return nullptr;
}

// Every native handler opens with `cmp dword [rcx+10h], 0` (argc) and a `js`
// to a cold block that, for a negative argc, writes the handler's 64-bit id
// with `mov r64, imm64`. Reading that id back binds natives without any
// address from a table. Checked offline against all 6,829 handlers of 1.0.2.1:
// 6,820 found, every id unique and at the expected address.
// A native handler's id, from its bytes at F (BASE the image they are in, text from T0 to T1): the handler compares the
// call's argument count (cmp dword [rcx+0x10], 0), jumps on a negative one to a block that loads its id (mov r64, imm64)
uint64_t handlerId(const uint8_t* base, const uint8_t* f, uint32_t size, uint32_t t0, uint32_t t1) {
    const uint32_t len = std::min<uint32_t>(size, 0x50);
    for (uint32_t o = 0; o + 4 <= len; o++) {
        if (f[o] != 0x83 || f[o + 1] != 0x79 || f[o + 2] != 0x10 || f[o + 3] != 0x00) continue;
        const uint8_t* tgt = nullptr;
        for (uint32_t k = o + 4; k < o + 16 && k + 6 <= size; k++) {
            if (f[k] == 0x78) { tgt = f + k + 2 + static_cast<int8_t>(f[k + 1]); break; }
            if (f[k] == 0x0F && f[k + 1] == 0x88) { tgt = f + k + 6 + *reinterpret_cast<const int32_t*>(f + k + 2); break; }
        }
        if (!tgt || tgt < base + t0 || tgt + 24 > base + t1) return 0;
        for (int k = 0; k < 14; k++)
            if ((tgt[k] == 0x48 || tgt[k] == 0x49) && tgt[k + 1] >= 0xB8 && tgt[k + 1] <= 0xBF) return *reinterpret_cast<const uint64_t*>(tgt + k + 2);
        return 0;
    }
    return 0;
}

// The game image as its file has it, mapped as an image (the same RVAs, nothing patched): another program may have
// written a jump over a handler's first bytes (#75: a mod detours four timer handlers, GET_FRAME_COUNT among them),
// and then the handler is matched on these bytes and bound at its live address. Null when the image has no file.
// Mapped again whenever g_base changes: under a layer the first scan can be of the layer's own exe (#87, larp on Wine),
// and the game's offsets read in that exe's file crashed. Used only when its file is this image's: the same time stamp
// and size, and the whole size mapped.
std::wstring g_imageFile;  // the game image's file; found from the module when empty (selftest sets it)
bool g_fileBytes = true;   // ViceHook.ini [natives] file_bytes=0 turns the clean image off
const uint8_t* cleanImage() {
    static const uint8_t* clean = nullptr;
    static const uint8_t* forBase = nullptr;
    if (forBase == g_base) return clean;
    if (clean) UnmapViewOfFile(clean), clean = nullptr;
    forBase = g_base;
    if (!g_fileBytes || !g_base) return nullptr;
    std::wstring path = g_imageFile;
    if (path.empty()) {
        wchar_t p[MAX_PATH];
        if (!GetModuleFileNameW(reinterpret_cast<HMODULE>(g_base), p, MAX_PATH)) return nullptr;
        path = p;
    }
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return nullptr;
    HANDLE m = CreateFileMappingW(f, nullptr, PAGE_READONLY | SEC_IMAGE_NO_EXECUTE, 0, 0, nullptr);
    CloseHandle(f);
    if (!m) return nullptr;
    const uint8_t* v = static_cast<const uint8_t*>(MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0));
    CloseHandle(m);
    if (!v) return nullptr;
    const auto* nv = ntOf(const_cast<uint8_t*>(v));
    const auto* ng = ntOf(const_cast<uint8_t*>(g_base));
    MEMORY_BASIC_INFORMATION mb{};
    const uint32_t size = ng->OptionalHeader.SizeOfImage;
    if (nv->FileHeader.TimeDateStamp != ng->FileHeader.TimeDateStamp || nv->OptionalHeader.SizeOfImage != size ||
        !VirtualQuery(v + size - 1, &mb, sizeof(mb)) || mb.AllocationBase != v || mb.State != MEM_COMMIT) {
        vhLog("the game file %ls is not the mapped image (time stamp or size differ, or it is not mapped whole): "
              "natives are matched on the mapped image only", path.c_str());
        UnmapViewOfFile(v);
        return nullptr;
    }
    return clean = v;
}
size_t g_nativesThroughDetour;  // bound from the clean image's bytes in the last scan

// The #75 drill: ViceHook.ini [debug] detour_drill=1 writes a far jump (FF 25 00000000 and an 8-byte address: 14 bytes,
// as a detour from a DLL far from the game's code is written) over four handlers before the natives are bound for good,
// to a pass-through stub, as a mod that compensates script pauses does to its timers: GET_GAME_TIMER, GET_FRAME_COUNT,
// GET_FRAME_TIME and GET_ID_OF_THIS_THREAD (two of the three ViceHook can't run without). The jump covers each one's
// argument-count compare, which the scan looks for. They stay for the whole run. Test only: never in a player's ini.
constexpr uint64_t kDrillIds[4] = {0x582C0998B0981713ull, 0x030EFF3E882056A7ull, 0xEB31C3C7A18DFDD6ull, 0x9410969FAAADA3CBull};
Handler g_drillOrig[4];
template <int I> void drillDetour(NativeContext* c) { g_drillOrig[I](c); }
const Handler kDrillDetours[4] = {drillDetour<0>, drillDetour<1>, drillDetour<2>, drillDetour<3>};
void farJump(uint8_t* at, const void* to) {
    at[0] = 0xFF, at[1] = 0x25, memset(at + 2, 0, 4);
    memcpy(at + 6, &to, 8);
}
// The instructions these handlers start with, and their lengths: pushes, sub rsp, the compare, mov r64, r64, and a jcc
// (rewritten in the copy as an inverse jcc over a far jump). 0 for anything else: that handler is left alone.
int drillLength(const uint8_t* p, bool* jcc8, bool* jcc32) {
    *jcc8 = *jcc32 = false;
    if (p[0] >= 0x50 && p[0] <= 0x57) return 1;
    if (p[0] == 0x41 && p[1] >= 0x50 && p[1] <= 0x57) return 2;
    if (p[0] == 0x48 && p[1] == 0x83 && p[2] == 0xEC) return 4;
    if (p[0] == 0x48 && p[1] == 0x81 && p[2] == 0xEC) return 7;
    if (p[0] == 0x83 && p[1] == 0x79 && p[2] == 0x10 && p[3] == 0x00) return 4;
    if ((p[0] == 0x48 || p[0] == 0x49 || p[0] == 0x4C || p[0] == 0x4D) && p[1] == 0x89 && (p[2] & 0xC0) == 0xC0) return 3;
    if (p[0] >= 0x70 && p[0] <= 0x7F) return *jcc8 = true, 2;
    if (p[0] == 0x0F && p[1] >= 0x80 && p[1] <= 0x8F) return *jcc32 = true, 6;
    return 0;
}
bool drillOne(uint8_t* target, int i) {
    uint8_t* tramp = static_cast<uint8_t*>(VirtualAlloc(nullptr, 128, MEM_COMMIT | MEM_RESERVE, PAGE_EXECUTE_READWRITE));
    if (!tramp) return false;
    int n = 0, t = 0;
    while (n < 14) {
        bool j8, j32;
        const int len = drillLength(target + n, &j8, &j32);
        if (!len) return VirtualFree(tramp, 0, MEM_RELEASE), false;
        if (j8 || j32) {  // jcc rel: the inverse jcc over a far jump to where it went
            const uint8_t cc = (j8 ? target[n] : target[n + 1]) & 0x0F;
            const uint8_t* dest = target + n + len + (j8 ? static_cast<int8_t>(target[n + 1]) : *reinterpret_cast<const int32_t*>(target + n + 2));
            tramp[t++] = static_cast<uint8_t>(0x70 | (cc ^ 1)), tramp[t++] = 14;
            farJump(tramp + t, dest), t += 14;
        } else {
            memcpy(tramp + t, target + n, len), t += len;
        }
        n += len;
    }
    farJump(tramp + t, target + n);  // back to the rest of the handler
    g_drillOrig[i] = reinterpret_cast<Handler>(tramp);
    DWORD old;
    if (!VirtualProtect(target, n, PAGE_EXECUTE_READWRITE, &old)) return false;
    farJump(target, reinterpret_cast<const void*>(kDrillDetours[i]));
    memset(target + 14, 0xCC, n - 14);  // the rest of the last instruction it covers
    VirtualProtect(target, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), target, n);
    return true;
}
int detourDrill() {
    int placed = 0;
    for (int i = 0; i < 4; i++) {
        auto it = g_natives.find(kDrillIds[i]);
        if (it != g_natives.end() && drillOne(static_cast<uint8_t*>(it->second), i)) placed++;
    }
    return placed;
}

size_t scanNatives() {
    auto nt = ntOf(g_base);
    auto& pd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    auto funcs = reinterpret_cast<RUNTIME_FUNCTION*>(g_base + pd.VirtualAddress);
    size_t count = pd.Size / sizeof(RUNTIME_FUNCTION);
    auto text = textOf(g_base);
    uint32_t t0 = text->VirtualAddress, t1 = t0 + text->Misc.VirtualSize;
    std::unordered_map<uint64_t, int> seen;
    g_nativesThroughDetour = 0;
    for (size_t i = 0; i < count; i++) {
        uint32_t begin = funcs[i].BeginAddress, end = funcs[i].EndAddress;
        if (begin < t0 || end > t1 || end - begin < 0x10) continue;
        uint8_t* f = g_base + begin;
        uint64_t id = handlerId(g_base, f, end - begin, t0, t1);
        if (!id) {  // patched over? the same function in the clean image, when its first bytes differ
            const uint8_t* c = cleanImage();
            if (!c || !memcmp(c + begin, f, 16) || !(id = handlerId(c, c + begin, end - begin, t0, t1))) continue;
            g_nativesThroughDetour++;
        }
        if (++seen[id] == 1) g_natives[id] = f;
        else g_natives.erase(id);  // ambiguous: never bind
    }
    return g_natives.size();
}

// ---------------------------------------------------------------------------
// Scripts (fibers on the game's script update thread)
// ---------------------------------------------------------------------------
struct Script {
    HMODULE module;
    void (*main)();
    void* fiber = nullptr;
    ULONGLONG wakeAt = 0;
    bool dead = false;
};

std::mutex g_scriptsLock;
std::vector<Script*> g_scripts;
std::vector<Script*> g_pending;  // registered, picked up at the next tick
Script* g_current;
void asScript(void (*fn)());  // below: ViceHook's own native calls outside any script
void* g_tickFiber;
DWORD g_tickThread;

// Where a script faulted: the instruction, and for an access violation the address read or written (-1: not one)
struct ScriptFault {
    DWORD code;
    uintptr_t at, data;
    int write;
};
int scriptFaultFilter(EXCEPTION_POINTERS* e, ScriptFault* f) {
    const EXCEPTION_RECORD* r = e->ExceptionRecord;
    f->code = r->ExceptionCode;
    f->at = reinterpret_cast<uintptr_t>(r->ExceptionAddress);
    const bool av = r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2;
    f->write = av ? static_cast<int>(r->ExceptionInformation[0]) : -1;
    f->data = av ? static_cast<uintptr_t>(r->ExceptionInformation[1]) : 0;
    return EXCEPTION_EXECUTE_HANDLER;
}
// "MyPlugin.asi+0x1A2B": the module an address is in and how far into it, else the address as it is.
void moduleOffset(uintptr_t a, char* out, size_t cap) {
    HMODULE m = nullptr;
    wchar_t path[MAX_PATH];
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(a), &m) && GetModuleFileNameW(m, path, MAX_PATH)) {
        const wchar_t* name = wcsrchr(path, L'\\');
        snprintf(out, cap, "%ls+0x%llX", name ? name + 1 : path,
                 static_cast<unsigned long long>(a - reinterpret_cast<uintptr_t>(m)));
    } else {
        snprintf(out, cap, "%p", reinterpret_cast<void*>(a));
    }
}
bool runScriptMainGuarded(Script* s, ScriptFault* f) {  // no C++ objects here (__try)
    __try {
        s->main();
        return true;
    } __except (scriptFaultFilter(GetExceptionInformation(), f)) {
        return false;
    }
}
bool runScriptMain(Script* s) {
    ScriptFault f{};
    if (runScriptMainGuarded(s, &f)) return true;
    char at[MAX_PATH + 32], mod[MAX_PATH + 32], data[48] = "";
    moduleOffset(f.at, at, sizeof(at));
    moduleOffset(reinterpret_cast<uintptr_t>(s->module), mod, sizeof(mod));
    if (f.write >= 0)
        snprintf(data, sizeof(data), ", %s 0x%llX", f.write == 1 ? "writing" : f.write == 8 ? "running" : "reading",
                 static_cast<unsigned long long>(f.data));
    vhLog("script of module %p (%s) faulted (0x%08lX) at %s%s and was stopped", s->module, mod, f.code, at, data);
    return false;
}

void WINAPI scriptEntry(void* p) {
    auto s = static_cast<Script*>(p);
    if (!runScriptMain(s)) pluginFault(s->module, "its script");
    s->dead = true;
    for (;;) SwitchToFiber(g_tickFiber);
}

std::mutex g_kbLock;
std::vector<KeyboardHandler> g_keyboard;
BYTE g_keyWas[256];

// ViceHook's own keys: ` opens the console and Insert reloads the plugins, unless ViceHook.ini (beside ViceHook.dll)
// says otherwise, or a plugin changes them with setHookKey (Kerosene's Settings > Hotkeys > Reload Plugins):
// OptiScaler's overlay is on Insert too, so one press opened it and reloaded every plugin. 0: no key.
std::atomic<int> g_hookKeys[VH_KEY_COUNT] = {{VK_OEM_3}, {VK_INSERT}};
const char* const kHookKeyIni[VH_KEY_COUNT] = {"console_key", "reload_key"};
const int kHookKeyDefault[VH_KEY_COUNT] = {VK_OEM_3, VK_INSERT};

struct KeyName { int vk; const char* name; };
const KeyName kKeyNames[] = {
    {VK_INSERT, "Insert"}, {VK_OEM_3, "`"}, {VK_HOME, "Home"}, {VK_END, "End"}, {VK_PRIOR, "Page Up"},
    {VK_NEXT, "Page Down"}, {VK_DELETE, "Delete"}, {VK_PAUSE, "Pause"}, {VK_SCROLL, "Scroll Lock"},
    {VK_MULTIPLY, "Num *"}, {VK_DIVIDE, "Num /"}, {VK_SUBTRACT, "Num -"}, {VK_ADD, "Num +"}, {VK_DECIMAL, "Num ."},
    {VK_OEM_1, ";"}, {VK_OEM_7, "'"}, {VK_OEM_COMMA, ","}, {VK_OEM_PERIOD, "."}, {VK_OEM_2, "/"}, {VK_OEM_4, "["},
    {VK_OEM_6, "]"}, {VK_OEM_PLUS, "="}, {VK_OEM_MINUS, "-"}, {VK_OEM_5, "\\"}, {VK_SPACE, "Space"}, {VK_TAB, "Tab"},
};
std::string keyText(int vk) {
    if (vk <= 0) return "none";
    if (vk >= VK_F1 && vk <= VK_F24) return "F" + std::to_string(vk - VK_F1 + 1);
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) return std::string(1, char(vk));
    if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) return "Num " + std::to_string(vk - VK_NUMPAD0);
    for (const KeyName& k : kKeyNames) if (k.vk == vk) return k.name;
    char b[8];
    snprintf(b, sizeof(b), "0x%02X", vk);
    return b;
}
// "Insert", "F12", "none" (or off, or 0), "0x2D"; -1 if it
// isn't a key. The 0 key is written as 0x30 (keyIniText), which both builds read as that key.
int keyFromText(std::string t) {
    while (!t.empty() && (t.back() == ' ' || t.back() == '\t' || t.back() == '\r')) t.pop_back();
    while (!t.empty() && (t.front() == ' ' || t.front() == '\t')) t.erase(0, 1);
    std::string low = t;
    for (char& c : low) c = char(tolower(static_cast<unsigned char>(c)));
    if (low.empty() || low == "none" || low == "off" || low == "0") return 0;
    if (low.size() > 2 && low[0] == '0' && low[1] == 'x') {
        const long v = strtol(low.c_str(), nullptr, 16);
        return v > 0 && v < 255 ? int(v) : -1;
    }
    for (int vk = 1; vk < 255; ++vk) {
        std::string n = keyText(vk);
        for (char& c : n) c = char(tolower(static_cast<unsigned char>(c)));
        if (n == low && n.rfind("0x", 0) != 0) return vk;
    }
    return -1;
}
// A key as setHookKey writes it into ViceHook.ini: keyText, but the 0 key as 0x30, as a plain 0 there is no key.
std::string keyIniText(int vk) { return vk == '0' ? "0x30" : keyText(vk); }
bool hookKeyUsable(int vk) {  // 0 (none), or a keyboard key: not a mouse button or a pad button
    return vk == 0 || (vk >= 0x08 && vk < 255 && !(vk >= VK_GAMEPAD_A && vk <= VK_GAMEPAD_RIGHT_THUMBSTICK_LEFT) &&
                       vk != VK_LBUTTON && vk != VK_RBUTTON && vk != VK_MBUTTON);
}
std::wstring hookIniPath() { return g_dir + L"\\ViceHook.ini"; }
void loadHookKeys() {
    if (FILE* f = _wfsopen(hookIniPath().c_str(), L"rb", _SH_DENYNO)) {  // Windows reads a UTF-8 BOM as text
        unsigned char bom[3] = {};
        if (fread(bom, 1, 3, f) == 3 && bom[0] == 0xEF && bom[1] == 0xBB && bom[2] == 0xBF)
            vhLog("ViceHook.ini starts with a UTF-8 BOM, which hides its first section: save it without one");
        fclose(f);
    }
    for (int i = 0; i < VH_KEY_COUNT; ++i) {
        wchar_t w[64] = {};
        std::wstring key(kHookKeyIni[i], kHookKeyIni[i] + strlen(kHookKeyIni[i]));
        GetPrivateProfileStringW(L"keys", key.c_str(), L"\x01", w, 64, hookIniPath().c_str());
        if (w[0] == 1) continue;  // not in the file: the default
        char a[64] = {};
        WideCharToMultiByte(CP_UTF8, 0, w, -1, a, sizeof(a), nullptr, nullptr);
        const int vk = keyFromText(a);
        if (vk < 0 || !hookKeyUsable(vk)) {
            vhLog("ViceHook.ini: %s = %s is not a key ViceHook knows; keeping %s", kHookKeyIni[i], a,
                  keyText(kHookKeyDefault[i]).c_str());
            continue;
        }
        g_hookKeys[i] = vk;
    }
    if (g_hookKeys[0] && g_hookKeys[0] == g_hookKeys[1]) {
        vhLog("ViceHook.ini: console_key and reload_key are both %s: the console keeps it, reload_key is none",
              keyText(g_hookKeys[0]).c_str());
        g_hookKeys[1] = 0;
    }
}

// ViceHook.ini [debug] perf_log=1: timings in ViceHook.log every 10 s, from the first frame.
void loadDebug() {
    if (GetPrivateProfileIntW(L"debug", L"perf_log", 0, hookIniPath().c_str()) == 0) return;
    g_perfLog = true;
    vhLog("perf: on (ViceHook.ini [debug] perf_log=1): the game thread's share and the overlay's repaints, every 10 s");
}

// Xbox pad buttons reach keyboard handlers as the VK_GAMEPAD_* keys.
const struct { WORD bit; BYTE vk; } kPadKeys[] = {
    {XINPUT_GAMEPAD_A, VK_GAMEPAD_A},
    {XINPUT_GAMEPAD_B, VK_GAMEPAD_B},
    {XINPUT_GAMEPAD_X, VK_GAMEPAD_X},
    {XINPUT_GAMEPAD_Y, VK_GAMEPAD_Y},
    {XINPUT_GAMEPAD_RIGHT_SHOULDER, VK_GAMEPAD_RIGHT_SHOULDER},
    {XINPUT_GAMEPAD_LEFT_SHOULDER, VK_GAMEPAD_LEFT_SHOULDER},
    {XINPUT_GAMEPAD_DPAD_UP, VK_GAMEPAD_DPAD_UP},
    {XINPUT_GAMEPAD_DPAD_DOWN, VK_GAMEPAD_DPAD_DOWN},
    {XINPUT_GAMEPAD_DPAD_LEFT, VK_GAMEPAD_DPAD_LEFT},
    {XINPUT_GAMEPAD_DPAD_RIGHT, VK_GAMEPAD_DPAD_RIGHT},
    {XINPUT_GAMEPAD_START, VK_GAMEPAD_MENU},
    {XINPUT_GAMEPAD_BACK, VK_GAMEPAD_VIEW},
    {XINPUT_GAMEPAD_LEFT_THUMB, VK_GAMEPAD_LEFT_THUMBSTICK_BUTTON},
    {XINPUT_GAMEPAD_RIGHT_THUMB, VK_GAMEPAD_RIGHT_THUMBSTICK_BUTTON},
};

bool gameHasFocus() {
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return fg && pid == GetCurrentProcessId();
}

bool callKeyHandler(KeyboardHandler h, int vk, BYTE scan, bool alt, bool down) {  // no C++ objects here (__try)
    __try {
        h(vk, 1, scan, FALSE, alt, down ? FALSE : TRUE, down ? FALSE : TRUE);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void pollKeyboard() {
    std::vector<KeyboardHandler> hs;
    {
        std::lock_guard<std::mutex> lock(g_kbLock);
        hs = g_keyboard;
    }
    bool focus = gameHasFocus();
    bool alt = keyDownRaw(VK_MENU);
    // Pads also while another program is in front but the game is in plain view (Discord on another monitor): a pad
    // isn't typed into that program. Keyboard keys only with the game in front.
    const bool padOk = focus || overlayGameInView();
    WORD pad = (padOk ? padButtonsRaw() : 0) | padPressedNow();  // a test script's press counts without focus too
    padPressSay();
    uint8_t triggers = (padOk ? padTriggersRaw() : 0) | (padPressedNow() >> 10 & 3);  // kPadLT, kPadRT
    for (int vk = 1; vk < 255; vk++) {
        bool down;
        if (vk >= VK_GAMEPAD_A && vk <= VK_GAMEPAD_RIGHT_THUMBSTICK_LEFT) {
            down = false;
            for (auto& k : kPadKeys) if (k.vk == vk) down = (pad & k.bit) != 0;
            if (vk == VK_GAMEPAD_LEFT_TRIGGER) down = (triggers & 1) != 0;
            if (vk == VK_GAMEPAD_RIGHT_TRIGGER) down = (triggers & 2) != 0;
        } else {
            down = (focus && keyDownRaw(vk)) || keyPressedPoll(vk);
        }
        if (down == (g_keyWas[vk] != 0)) continue;
        g_keyWas[vk] = down;
        // ViceHook's own keys: ` (left of 1) opens the console, Insert reloads the plugins (ViceHook.ini or
        // setHookKey can move either, or take it away). Their presses and releases don't reach plugins.
        if (vk == g_hookKeys[VH_KEY_CONSOLE]) { if (down) consoleToggle(); continue; }
        if (vk == g_hookKeys[VH_KEY_RELOAD]) { if (down) requestReload(); continue; }
        if (consoleOpen()) {
            if (down) consoleKey(vk);
            continue;
        }
        BYTE scan = static_cast<BYTE>(MapVirtualKeyW(vk, MAPVK_VK_TO_VSC));
        for (auto h : hs)
            if (down && inputOwnerWithheld(moduleOf(reinterpret_cast<const void*>(h)))) {
                continue;  // B30: its owner is under another one; a release still reaches it
            } else if (const double t0 = perfMs(); !callKeyHandler(h, vk, scan, alt, down) || (keyTime(h, perfMs() - t0), false)) {  // dropped, and counted against its plugin
                {
                    std::lock_guard<std::mutex> lock(g_kbLock);
                    g_keyboard.erase(std::remove(g_keyboard.begin(), g_keyboard.end(), h), g_keyboard.end());
                }
                HMODULE m = nullptr;
                GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                   reinterpret_cast<LPCWSTR>(h), &m);
                vhLog("keyboard handler %p (module %p) faulted: unregistered", reinterpret_cast<void*>(h), m);
                pluginFault(m, "its keyboard handler");
            }
    }
}

// Only while no script fiber runs: a dead script's fiber is deleted where it
// waits (its stack objects are not destroyed, as in Script Hook V).
}  // namespace

std::string keyName(int vk) { return keyText(vk); }

bool scriptKill(void (*main)()) {
    std::lock_guard<std::mutex> lock(g_scriptsLock);
    bool found = false;
    for (auto s : g_scripts)
        if (s->main == main) s->dead = true, found = true;
    g_pending.erase(std::remove_if(g_pending.begin(), g_pending.end(), [&](Script* s) {
        if (s->main != main) return false;
        delete s;
        return found = true;
    }), g_pending.end());
    return found;
}
namespace {
void purgeDead() {
    std::lock_guard<std::mutex> lock(g_scriptsLock);
    for (auto it = g_scripts.begin(); it != g_scripts.end();) {
        if ((*it)->dead) {
            if ((*it)->fiber) DeleteFiber((*it)->fiber);
            delete *it;
            it = g_scripts.erase(it);
        } else {
            ++it;
        }
    }
}

// A script that runs on without waiting holds up the whole frame, and after about 25 s the game's own hang watchdog
// ends the game on purpose (seen 2026-12-18: a 20,000-record loop with no wait). A thread of ViceHook's own watches
// the script running now and says so in the log before that, with the log flushed in case the game goes.
std::atomic<ULONGLONG> g_scriptRunSince{0};  // when the running script was switched to; 0 between scripts
std::atomic<HMODULE> g_scriptRunModule{nullptr};

// The log line for a script of MODULE that has run MS without waiting: at 2 s, then at 15 s, each once a run (STAGE
// keeps where it is); "" otherwise.
std::string stallWarning(HMODULE module, ULONGLONG ms, int* stage) {
    if (*stage >= 2 || ms < (*stage ? 15000u : 2000u)) return "";
    wchar_t path[MAX_PATH] = L"";
    const wchar_t* name = module && GetModuleFileNameW(module, path, MAX_PATH) ? wcsrchr(path, L'\\') : nullptr;
    char who[MAX_PATH * 3] = "a plugin";
    if (name) WideCharToMultiByte(CP_UTF8, 0, name + 1, -1, who, sizeof(who), nullptr, nullptr);
    char line[400];
    if ((*stage)++ == 0)
        snprintf(line, sizeof(line), "a script of %s has run %.1f s without waiting: long work must call WAIT (vh.wait in "
                 "Lua) every few hundred items, or the game ends itself after about 25 s", who, ms / 1000.0);
    else
        snprintf(line, sizeof(line), "a script of %s still hasn't waited after %.1f s: the game's hang watchdog may end "
                 "the game soon", who, ms / 1000.0);
    return line;
}

DWORD WINAPI stallWatch(void*) {
    ULONGLONG run = 0;
    int stage = 0;
    for (;;) {
        Sleep(250);
        const ULONGLONG since = g_scriptRunSince.load();
        if (!since) continue;
        if (since != run) run = since, stage = 0;
        const std::string line = stallWarning(g_scriptRunModule.load(), GetTickCount64() - since, &stage);
        if (!line.empty()) vhLog("%s", line.c_str()), g_logWriter.flushNow();
    }
}

void runScripts() {
    static std::once_flag watch;
    std::call_once(watch, [] { if (HANDLE t = CreateThread(nullptr, 0, stallWatch, nullptr, 0, nullptr)) CloseHandle(t); });
    {
        std::lock_guard<std::mutex> lock(g_scriptsLock);
        for (auto s : g_pending) g_scripts.push_back(s);
        g_pending.clear();
    }
    g_tickFiber = IsThreadAFiber() ? GetCurrentFiber() : ConvertThreadToFiber(nullptr);
    if (!g_tickFiber) return;
    ULONGLONG now = GetTickCount64();
    for (auto s : g_scripts) {
        if (s->dead || now < s->wakeAt) continue;
        if (!s->fiber) s->fiber = CreateFiber(1 << 20, scriptEntry, s);
        if (!s->fiber) { s->dead = true; continue; }
        g_current = s;
        const double t0 = perfMs();
        g_scriptRunModule = s->module;
        g_scriptRunSince = GetTickCount64();
        SwitchToFiber(s->fiber);
        overlayLayerStop();  // a layer left recording over a wait would take the next script's drawing
        g_scriptRunSince = 0;
        pluginTime(s->module, perfMs() - t0);
        g_current = nullptr;
    }
    purgeDead();
}

// ---------------------------------------------------------------------------
// The tick
// ---------------------------------------------------------------------------
// The game's scripts run on worker threads of its job system, and nearly all
// of them call PLAYER_PED_ID every frame (about 100,000 call sites in 722
// programs). ViceHook detours that native's handler and runs the plugin
// scripts there once per game frame (GET_FRAME_COUNT changes): on the game's
// update path, with a game script thread current. Fibers may resume on
// another OS thread than they last ran on. Never two ticks at once.
//
// Always inside the same game script thread: many ped and entity flags
// (visible, invincible, frozen, ignored by police, ...) are keyed by the
// current script thread's id, so a flag set under one script can only be
// cleared under that script. The thread elected is the one that calls
// PLAYER_PED_ID on the most frames; if it stops (its script ended) a new one
// is elected. Plugin scripts wait while an election runs (~2 s).
constexpr uint64_t kPlayerPedId = 0x6471F11FF69D8A77ull, kGetFrameCount = 0x030EFF3E882056A7ull,
                   kThisThread = 0x9410969FAAADA3CBull;  // GET_ID_OF_THIS_THREAD
constexpr int64_t kElectFrames = 60, kLostFrames = 90;
Handler g_origPlayerPedId, g_frameCount, g_thisThread;
std::atomic<bool> g_ticking{false};
int64_t g_lastFrame = -1;
int64_t g_electStart = -1;
int64_t g_chosen = -1, g_chosenSeen;
struct Seen { int64_t id, frames, last; };
std::vector<Seen> g_seen;
int g_ticks, g_reports;
ULONGLONG g_reportStart;

void report(ULONGLONG now) {
    if (g_reports >= 6) return;
    if (!g_reportStart) g_reportStart = now;
    g_ticks++;
    if (now - g_reportStart < 10000) return;
    vhLog("script ticks: %.1f per second over 10 s, in game script thread %lld", g_ticks / 10.0,
          static_cast<long long>(g_chosen));
    g_ticks = 0;
    g_reportStart = now;
    g_reports++;
}

int64_t callInt(Handler h) {
    uint64_t ret[4] = {};
    NativeContext ctx{nullptr, ret, 0, 1};
    h(&ctx);
    return static_cast<int64_t>(static_cast<int32_t>(ret[0]));
}

// true when this call should tick
bool elected(int64_t frame, int64_t thread) {
    if (g_chosen >= 0) {
        if (thread == g_chosen) { g_chosenSeen = frame; return true; }
        if (frame - g_chosenSeen < kLostFrames) return false;
        vhLog("game script thread %lld stopped: electing another", static_cast<long long>(g_chosen));
        g_chosen = -1;
        g_electStart = -1;
    }
    if (g_electStart < 0) { g_electStart = frame; g_seen.clear(); }
    auto it = std::find_if(g_seen.begin(), g_seen.end(), [&](const Seen& s) { return s.id == thread; });
    if (it == g_seen.end()) g_seen.push_back({thread, 1, frame});
    else if (it->last != frame) { it->frames++; it->last = frame; }
    if (frame - g_electStart < kElectFrames || g_seen.empty()) return false;
    auto best = std::max_element(g_seen.begin(), g_seen.end(), [](const Seen& x, const Seen& y) {
        return x.frames != y.frames ? x.frames < y.frames : x.id > y.id;
    });
    g_chosen = best->id;
    g_chosenSeen = frame;
    vhLog("plugin scripts run in game script thread %lld (calls on %lld of %lld frames, %zu threads seen)",
          static_cast<long long>(g_chosen), static_cast<long long>(best->frames),
          static_cast<long long>(frame - g_electStart), g_seen.size());
    return g_chosen == thread;
}

std::atomic<bool> g_reload{false};
void reloadPlugins();

// The game thread's share, timed with perf_log: keys and pads, the plugins' scripts, and ViceHook's end of the frame
// (notifications, publishing the draw list). Logged every 10 s.
struct TickPerf {
    PerfStat keys, scripts, end;  // the pads' share comes from input.cpp (inputPerfTake)
    double since = 0;
};
TickPerf g_tickPerf;

void tickPerf(double t0, double t1, double t2, double t3) {
    TickPerf& p = g_tickPerf;
    if (p.since == 0) p.since = t0;
    p.keys.add(t1 - t0);
    p.scripts.add(t2 - t1);
    p.end.add(t3 - t2);
    if (t3 - p.since < 10000) return;
    const PerfStat pads = inputPerfTake();
    vhLog("perf: game thread, %.0f s, %ld frames: keys and pads avg %.3f ms, max %.3f (of it the pads avg %.3f, "
          "max %.3f); plugins avg %.2f ms, max %.2f; end of frame avg %.3f ms, max %.3f",
          (t3 - p.since) / 1000.0, p.keys.n, p.keys.avg(), p.keys.max, pads.avg(), pads.max, p.scripts.avg(),
          p.scripts.max, p.end.avg(), p.end.max);
    p = TickPerf();
    p.since = t3;
}

// The anti-cheat module in this process, or nullptr.
const wchar_t* antiCheatLoaded() {
    for (const wchar_t* m : kAntiCheat)
        if (GetModuleHandleW(m)) return m;
    return nullptr;
}
bool g_stoodDown;
ULONGLONG g_acCheckedAt;

// The other copy may be any build: a fault in its logLine or getHookVersion is caught.
void callLogLine(FARPROC logLine, const char* line) {
    __try {
        reinterpret_cast<void (*)(const char*)>(logLine)(line);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}
uint32_t callGetHookVersion(FARPROC getHookVersion) {
    __try {
        return reinterpret_cast<uint32_t (*)()>(getHookVersion)();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// Other ViceHooks in the process, under any name: modules exporting scriptRegister and getHookVersion (Kerosene looks
// for them the same way). A copy of this build that loads second stays off (DllMain), but an older build or another
// project's runs in full, and plugins may then run twice. Each one is warned about once, in the log and on screen;
// returns how many were new. Called from the start thread and the tick, hence the lock.
std::mutex g_otherHooksLock;
std::vector<HMODULE> g_otherHooks;
int warnOtherHooks() {
    std::lock_guard<std::mutex> lock(g_otherHooksLock);
    std::vector<HMODULE> mods(1024);  // not on the stack: this runs on the game's thread
    DWORD need = 0;
    if (!EnumProcessModules(GetCurrentProcess(), mods.data(), 1024 * sizeof(HMODULE), &need)) return 0;
    int found = 0;
    for (DWORD i = 0; i < std::min<DWORD>(need / sizeof(HMODULE), 1024); i++) {
        HMODULE m = mods[i];
        if (m == g_self || !GetProcAddress(m, "scriptRegister") || !GetProcAddress(m, "getHookVersion") ||
            std::find(g_otherHooks.begin(), g_otherHooks.end(), m) != g_otherHooks.end())
            continue;
        g_otherHooks.push_back(m);
        wchar_t path[MAX_PATH] = L"";
        GetModuleFileNameW(m, path, MAX_PATH);
        char u8[MAX_PATH * 3];
        WideCharToMultiByte(CP_UTF8, 0, path, -1, u8, sizeof(u8), nullptr, nullptr);
        // A newer copy stays off and says, in this log too, to remove this one: agree with it
        const uint32_t v = callGetHookVersion(GetProcAddress(m, "getHookVersion"));
        if (v > kHookVersion && GetProcAddress(m, "getHookBuild"))
            vhLog("A newer ViceHook (%s, %u.%u.%u) is loaded and stays off while this one runs: put it in place of this "
                  "one, named ViceHook.dll", u8, v >> 16, (v >> 8) & 0xFF, v & 0xFF);
        else
            vhLog("A second ViceHook (%s) is loaded: remove it", u8);
        showNotification("A second ViceHook is loaded: see ViceHook.log");  // a toast is too narrow for the path
        found++;
    }
    return found;
}

void onTick() {
    if (g_stoodDown) return;
    if (ULONGLONG now = GetTickCount64(); now - g_acCheckedAt > 5000) {
        g_acCheckedAt = now;
        if (const wchar_t* ac = antiCheatLoaded()) {
            // shortcut: hooks off and no more ticks; a plugin's own threads, if any, keep running.
            g_stoodDown = true;
            MH_DisableHook(MH_ALL_HOOKS);
            vhLog("anti-cheat %ls loaded: ViceHook stands down (offline story mode only)", ac);
            return;
        }
        warnOtherHooks();
        if (static bool told; crashReportReclaim() && !std::exchange(told, true)) vhLog("crash report: another exception filter (the game's) took its place; back in front, that one runs after it");
    }
    int64_t frame = callInt(g_frameCount);
    if (frame == g_lastFrame) return;
    int64_t thread = callInt(g_thisThread);
    if (thread <= 0 || !elected(frame, thread)) return;
    g_lastFrame = frame;
    g_tickThread = GetCurrentThreadId();
    report(GetTickCount64());
    const bool perf = g_perfLog.load(std::memory_order_relaxed);
    const double t0 = perf ? perfMs() : 0;
    overlayBeginFrame();
    pollKeyboard();
    pluginFaultsDrain();
    eventsTick(true);
    entityOwnersTick();
    const double t1 = perf ? perfMs() : 0;
    runScripts();
    if (g_reload.exchange(false)) reloadPlugins();
    const double t2 = perf ? perfMs() : 0;
    traceTick();
    flowTick();
    asScript(mapMarkersTick);
    asScript(audioTick);
    timecycleTick();
    asScript(bonePosesTick);
    asScript(handlingTick);
    asScript(pedDressTick);
    asScript(radioTick);
    updatesTick();
    overlayToasts();
    inputEndFrame();
    overlayEndFrame();
    pluginTimesTick();
    if (perf) {
        tickPerf(t0, t1, t2, perfMs());
    } else if (g_tickPerf.since != 0) {  // switched off: start afresh next time
        g_tickPerf = TickPerf();
        inputPerfTake();
    }
    g_tickThread = 0;
}

void tickGuarded() {
    __try {
        onTick();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        vhLog("tick faulted (0x%08X)", GetExceptionCode());
        g_tickThread = 0;
    }
}

void hkPlayerPedId(NativeContext* ctx) {
    bool idle = false;
    if (ctx->argc >= 0 && g_ticking.compare_exchange_strong(idle, true)) {
        t_ours = true;
        tickGuarded();
        t_ours = false;
        g_ticking = false;
    }
    g_origPlayerPedId(ctx);
}

// ---------------------------------------------------------------------------
// Start
// ---------------------------------------------------------------------------
// Plugins load from copies in %TEMP%\ViceHook\<pid>-<n>\, so the .asi files in
// the mods folder stay free to overwrite: rebuild, then Insert reloads them.
// GetModuleFileName answers with the mods folder path for those copies, so a
// plugin still finds its own files next to its .asi.
struct Plugin {
    HMODULE module;
    uintptr_t lo, hi;
    size_t entry = 0;  // its line in g_pluginList
    int faults = 0;    // pluginFault: three and it is switched off
    bool off = false;
    double frameMs = 0, avgMs = 0, maxMs = 0;  // its time this tick; per tick, an average over about a second, the most
    ULONGLONG maxAt = 0;
    bool slowSaid = false;
};
std::vector<Plugin> g_plugins;
// What getPluginCount / getPluginInfo report, kept apart from g_plugins so a plugin's own thread can read it while
// the tick thread reloads: every .asi of the last load, loaded (error 0) or not (the Windows error).
struct PluginEntry {
    std::wstring file;
    DWORD error;
    float avgMs = -1, maxMs = -1;  // getPluginTime: -1 for one that isn't loaded
    std::string needs;             // VH_PLUGIN_NEEDS: what its manifest asks for that isn't here
};
std::vector<PluginEntry> g_pluginList;
std::mutex g_pluginListLock;
std::wstring g_shadowRoot;
int g_generation;

using ModNameW = DWORD(WINAPI*)(HMODULE, LPWSTR, DWORD);
using ModNameA = DWORD(WINAPI*)(HMODULE, LPSTR, DWORD);
ModNameW g_modNameW = GetModuleFileNameW;
ModNameA g_modNameA = GetModuleFileNameA;

// The mods folder path for a plugin copy's path, else empty.
std::wstring unshadow(const wchar_t* path) {
    if (g_shadowRoot.empty() || _wcsnicmp(path, g_shadowRoot.c_str(), g_shadowRoot.size()) != 0) return {};
    return g_dir + wcsrchr(path, L'\\');
}

template <typename C>
DWORD copyOut(const std::basic_string<C>& s, C* buf, DWORD size) {  // GetModuleFileName's truncation rules
    if (size == 0) { SetLastError(ERROR_INSUFFICIENT_BUFFER); return 0; }
    if (s.size() < size) { memcpy(buf, s.c_str(), (s.size() + 1) * sizeof(C)); return static_cast<DWORD>(s.size()); }
    memcpy(buf, s.c_str(), (size - 1) * sizeof(C));
    buf[size - 1] = 0;
    SetLastError(ERROR_INSUFFICIENT_BUFFER);
    return size;
}

std::wstring shadowedName(HMODULE m) {
    wchar_t tmp[1024];
    DWORD n = m ? g_modNameW(m, tmp, 1024) : 0;
    return n && n < 1024 ? unshadow(tmp) : std::wstring();
}

DWORD WINAPI hkModNameW(HMODULE m, LPWSTR buf, DWORD size) {
    std::wstring real = shadowedName(m);
    return real.empty() ? g_modNameW(m, buf, size) : copyOut(real, buf, size);
}

DWORD WINAPI hkModNameA(HMODULE m, LPSTR buf, DWORD size) {
    std::wstring real = shadowedName(m);
    char a[MAX_PATH * 4];
    if (real.empty() || !WideCharToMultiByte(CP_ACP, 0, real.c_str(), -1, a, sizeof(a), nullptr, nullptr))
        return g_modNameA(m, buf, size);
    return copyOut(std::string(a), buf, size);
}

void hookModuleNames() {
    HMODULE kb = GetModuleHandleW(L"kernelbase.dll");
    void* w = kb ? reinterpret_cast<void*>(GetProcAddress(kb, "GetModuleFileNameW")) : nullptr;
    void* a = kb ? reinterpret_cast<void*>(GetProcAddress(kb, "GetModuleFileNameA")) : nullptr;
    void *tw = nullptr, *ta = nullptr;
    if (w && a && MH_CreateHook(w, reinterpret_cast<void*>(&hkModNameW), &tw) == MH_OK &&
        MH_CreateHook(a, reinterpret_cast<void*>(&hkModNameA), &ta) == MH_OK) {
        g_modNameW = reinterpret_cast<ModNameW>(tw);
        g_modNameA = reinterpret_cast<ModNameA>(ta);
        if (MH_EnableHook(w) != MH_OK || MH_EnableHook(a) != MH_OK)
            vhLog("GetModuleFileName: a hook did not enable; plugins may see their copy's path");
        return;
    }
    // Nothing is hooked, so nothing reads g_shadowRoot on another thread.
    vhLog("GetModuleFileName not hooked: plugins load in place and can't be overwritten while the game runs");
    g_shadowRoot.clear();
}

// Copies left by earlier runs (folders still in use by a running game stay).
void sweepShadows() {
    WIN32_FIND_DATAW d;
    HANDLE h = FindFirstFileW((g_shadowRoot + L"\\*").c_str(), &d);
    if (h == INVALID_HANDLE_VALUE) return;
    do {
        if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || d.cFileName[0] == L'.') continue;
        std::wstring dir = g_shadowRoot + L"\\" + d.cFileName;
        WIN32_FIND_DATAW f;
        HANDLE hf = FindFirstFileW((dir + L"\\*").c_str(), &f);
        if (hf != INVALID_HANDLE_VALUE) {
            do DeleteFileW((dir + L"\\" + f.cFileName).c_str());
            while (FindNextFileW(hf, &f));
            FindClose(hf);
        }
        RemoveDirectoryW(dir.c_str());
    } while (FindNextFileW(h, &d));
    FindClose(h);
}

// Does the image at BASE export NAME? Read from its export table: GetProcAddress can't read an image mapped as a
// resource, as selftest maps the ViceHook.dll it checks plugins against.
bool exportsName(uint8_t* base, const char* name) {
    auto& dir = ntOf(base)->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT];
    if (!dir.VirtualAddress) return false;
    auto exp = reinterpret_cast<IMAGE_EXPORT_DIRECTORY*>(base + dir.VirtualAddress);
    auto names = reinterpret_cast<DWORD*>(base + exp->AddressOfNames);
    for (DWORD i = 0; i < exp->NumberOfNames; i++)
        if (strcmp(reinterpret_cast<char*>(base + names[i]), name) == 0) return true;
    return false;
}

// For a plugin that didn't load with Windows error 127 (an import not found): the functions the .asi at PATH imports
// from ViceHook.dll (the DLL name in any case) that the image at HOST doesn't export, as "a, b, c" in MISSING. Returns
// how many it imports from ViceHook.dll, or -1 when it can't be read. Mapped as an image resource, nothing in it runs.
// Only its import table is read: a delay-loaded import can't fail the load.
int hookImports(const wchar_t* path, uint8_t* host, char* missing, size_t cap) {
    missing[0] = 0;
    HMODULE h = LoadLibraryExW(path, nullptr, LOAD_LIBRARY_AS_IMAGE_RESOURCE | LOAD_LIBRARY_AS_DATAFILE);
    if (!h) return -1;
    // The handle's low bits say how it was mapped (LDR_IS_IMAGEMAPPING): the image starts at handle & ~3.
    auto base = reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(h) & ~uintptr_t(3));
    int n = 0;
    size_t len = 0;
    __try {
        auto& dir = ntOf(base)->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
        auto d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress);
        for (; dir.VirtualAddress && d->Name; d++) {
            if (_stricmp(reinterpret_cast<char*>(base + d->Name), "ViceHook.dll") != 0) continue;
            DWORD names = d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk;
            for (auto t = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + names); t->u1.AddressOfData; t++, n++) {
                if (IMAGE_SNAP_BY_ORDINAL64(t->u1.Ordinal)) continue;  // ViceHook exports by name only
                const char* name = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + t->u1.AddressOfData)->Name;
                if (exportsName(host, name)) continue;
                int k = snprintf(missing + len, cap - len, "%s%s", len ? ", " : "", name);
                if (k > 0) len = std::min(len + k, cap - 1);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        n = -1;
    }
    FreeLibrary(h);
    return n;
}

// A plugin's optional ViceHookOnLoad (main.h), called once LoadLibraryExW returned: outside the loader lock. The first
// load runs on the start thread, which has no fault guard, and on a reload a fault would stop the loading midway, so a
// fault is caught here. Returns 0, or the exception code.
DWORD callOnLoad(FARPROC onLoad) {
    __try {
        reinterpret_cast<void (*)()>(onLoad)();
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return GetExceptionCode();
    }
}

size_t loadPlugins() {
    std::vector<PluginEntry> list;
    struct Publish {  // whichever way this returns, the list is what was tried
        std::vector<PluginEntry>& list;
        ~Publish() {
            std::lock_guard<std::mutex> lock(g_pluginListLock);
            g_pluginList.swap(list);
        }
    } publish{list};
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((g_dir + L"\\*.asi").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) {
        vhLog("no .asi plugins in %s (ViceMenu.asi and other plugins go beside ViceHook.dll)", utf8(g_dir).c_str());
        return 0;
    }
    std::wstring copies;
    if (!g_shadowRoot.empty()) {
        copies = g_shadowRoot + L"\\" + std::to_wstring(GetCurrentProcessId()) + L"-" + std::to_wstring(++g_generation);
        CreateDirectoryW(g_shadowRoot.c_str(), nullptr);
        CreateDirectoryW(copies.c_str(), nullptr);
    }
    do {
        std::wstring path = g_dir + L"\\" + fd.cFileName;
        char name[MAX_PATH];
        WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name, MAX_PATH, nullptr, nullptr);
        // Under an ASI loader (a PC build) the loader may have loaded the .asi files already: none is loaded twice.
        // ViceHook itself is never one of them: a copy named other than ViceHook.dll stays off (DllMain).
        if (GetModuleHandleW(path.c_str())) {
            vhLog("plugin %s is already loaded (by the layer or an ASI loader): not loaded again", name);
            continue;
        }
        if (const std::string needs = pluginNeeds(g_dir, fd.cFileName, kHookVersion, g_self); !needs.empty()) {
            vhLog("plugin %s not loaded: it %s", name, needs.c_str());
            showNotification((std::string(name) + " not loaded: it " + needs).c_str());
            list.push_back({fd.cFileName, VH_PLUGIN_NEEDS, -1, -1, needs});
            continue;
        }
        if (!copies.empty()) {
            std::wstring copy = copies + L"\\" + fd.cFileName;
            if (CopyFileW(path.c_str(), copy.c_str(), FALSE)) path = copy;
        }
        // The mods folder (AddDllDirectory) stays on the search path for DLLs a plugin depends on.
        // No "Entry Point Not Found" box from Windows for a plugin that lacks an import: the log says it below. The box
        // stops the game until it is closed, and a process with no window to show it in waits for good.
        DWORD mode = 0;
        SetThreadErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX, &mode);
        HMODULE m = LoadLibraryExW(path.c_str(), nullptr,
                                   LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        DWORD err = GetLastError();  // at once: a later call may change it
        SetThreadErrorMode(mode, nullptr);
        if (!m) {
            char missing[1024] = "";
            if (err == ERROR_PROC_NOT_FOUND)
                hookImports(path.c_str(), reinterpret_cast<uint8_t*>(g_self), missing, sizeof(missing));
            if (*missing) {
                vhLog("plugin %s did not load (Windows error 127): it needs %s, which this ViceHook doesn't have (it was "
                      "built for another ViceHook build)", name, missing);
                showNotification((std::string(name) + " did not load: see ViceHook.log").c_str());
            } else {  // any other error, or a 127 for another DLL's import
                vhLog("plugin %s did not load (Windows error %lu)", name, err);
            }
            list.push_back({fd.cFileName, err ? err : ERROR_DLL_INIT_FAILED});
            continue;
        }
        MODULEINFO mi{};
        GetModuleInformation(GetCurrentProcess(), m, &mi, sizeof(mi));
        auto lo = reinterpret_cast<uintptr_t>(mi.lpBaseOfDll);
        g_plugins.push_back({m, lo, lo + mi.SizeOfImage, list.size()});
        list.push_back({fd.cFileName, 0});
        FARPROC onLoad = GetProcAddress(m, "ViceHookOnLoad");
        vhLog("plugin %s loaded%s", name, onLoad ? ", calling its ViceHookOnLoad" : "");
        DWORD fault = onLoad ? callOnLoad(onLoad) : 0;
        if (fault) vhLog("plugin %s: its ViceHookOnLoad faulted (0x%08lX)", name, fault);
        // One host per plugin: VISE's (vise_plugin_init) first, else ScriptHook VI's (shvi_plugin_load). A plugin that
        // exports both (Modmee) would otherwise run twice.
        if (!viseLoad(m, name)) shviLoad(m, name);
        else if (GetProcAddress(m, "shvi_plugin_load"))
            vhLog("plugin %s has ScriptHook VI's entry too: started once, on the VISE host", name);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return g_plugins.size();
}

// unloadHandlerRegister: what a plugin wants run before ViceHook unloads it.
struct UnloadHandler {
    HMODULE module;
    void (*fn)();
};
std::vector<UnloadHandler> g_unload;
std::mutex g_unloadLock;

void callUnloadHandler(const UnloadHandler& h) {
    __try {
        h.fn();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        vhLog("unload handler of module %p faulted (0x%08X)", h.module, GetExceptionCode());
    }
}

// Runs and forgets MODULE's unload handlers, on the tick thread with no script running. nativeCall takes them for a
// script (a stand-in without a fiber, so scriptWait returns at once). No lock is held while they run.
// ViceHook's own native calls on the tick thread outside any script (the map markers' follow and drop): callNative
// takes them for a script, as for an unload handler.
void asScript(void (*fn)()) {
    Script standIn{g_self, nullptr};
    g_current = &standIn;
    fn();
    g_current = nullptr;
}

}  // namespace

void asScriptOf(HMODULE module, void (*fn)(void*), void* arg) {
    Script standIn{module ? module : g_self, nullptr};
    Script* was = g_current;
    g_current = &standIn;
    const double t0 = perfMs();
    fn(arg);
    if (module) pluginTime(module, perfMs() - t0);
    g_current = was;
}

namespace {

void runUnloadHandlers(HMODULE module) {
    auto take = [&] {
        std::lock_guard<std::mutex> lock(g_unloadLock);
        auto mine = std::stable_partition(g_unload.begin(), g_unload.end(),
                                          [&](const UnloadHandler& h) { return h.module != module; });
        std::vector<UnloadHandler> out(mine, g_unload.end());
        g_unload.erase(mine, g_unload.end());
        return out;
    };
    Script standIn{module, nullptr};
    g_current = &standIn;
    for (auto& h : take()) callUnloadHandler(h);
    g_current = nullptr;
    take();  // one registered by a handler: the module is about to go, it is never run
}

// On the tick thread after the scripts ran, so no plugin code is running.
// A plugin's own threads, if it started any, are its business: they must end
// in its DllMain (DLL_PROCESS_DETACH).
void reloadPlugins() {
    size_t before = g_plugins.size();
    for (auto& p : g_plugins) runUnloadHandlers(p.module);
    for (auto& p : g_plugins) viseUnload(p.module), shviUnload(p.module);
    for (auto& p : g_plugins) {
        {
            std::lock_guard<std::mutex> lock(g_scriptsLock);
            for (auto s : g_scripts) if (s->module == p.module) s->dead = true;
            g_pending.erase(std::remove_if(g_pending.begin(), g_pending.end(), [&](Script* s) {
                if (s->module != p.module) return false;
                delete s;
                return true;
            }), g_pending.end());
        }
        std::lock_guard<std::mutex> lock(g_kbLock);  // for a plugin that forgets to unregister
        g_keyboard.erase(std::remove_if(g_keyboard.begin(), g_keyboard.end(), [&](KeyboardHandler k) {
            auto a = reinterpret_cast<uintptr_t>(k);
            return a >= p.lo && a < p.hi;
        }), g_keyboard.end());
    }
    for (auto& p : g_plugins) eventsDrop(p.module), menuDrop(p.module), hooksDrop(p.module), frameDrop(p.module), textLabelsDrop(p.module), texturesDrop(p.module), inputClaimsDrop(p.module), inputOwnersDrop(p.module), radioDrop(p.module);
    overlayPreloadStop();  // its queue holds the old plugins' textures (one drawn later is decoded then)
    watchersDrop();
    phoneAppsDrop();
    asScript(mapMarkersDrop);
    audioDropAll();
    timecycleVarsDrop();
    asScript(shopItemsDrop);
    bonePosesDrop();
    asScript(picturesDrop);
    asScript(handlingDrop);
    purgeDead();
    for (auto& p : g_plugins) FreeLibrary(p.module);
    g_plugins.clear();
    if (!g_shadowRoot.empty()) sweepShadows();  // the old copies are free now: reloads don't pile them up in %TEMP%
    vhLog("plugins unloaded (%zu), loading them again", before);
    size_t after = loadPlugins();
    g_reload = false;  // asked for during the load (a DllMain calling pluginsReload): not again, or it would never end
    char msg[96];
    snprintf(msg, sizeof(msg), "Plugins reloaded: %zu unloaded, %zu loaded", before, after);
    showNotification(msg);
}

// An off copy (DllMain) says so in the log of the ViceHook.dll plugins use, if that one is a ViceHook: a module of that
// name without getHookVersion is another program. That one loads only the plugins beside itself, so any beside this
// copy, in another folder, are named in both logs (before 0.9.1 a second copy loaded them). When the first copy is
// older than this one, or another project's build (no getHookBuild), the first is the one to remove.
void tellRunningCopy() {
    HMODULE first = GetModuleHandleW(L"ViceHook.dll");
    if (!first) return;
    wchar_t path[MAX_PATH] = L"";
    GetModuleFileNameW(first, path, MAX_PATH);
    FARPROC logLine = GetProcAddress(first, "logLine"), version = GetProcAddress(first, "getHookVersion");
    if (!logLine || !version) {
        vhLog("%s is another program named ViceHook.dll, not ViceHook: plugins can't load under it. Move that file out "
              "of the way%s", utf8(path).c_str(), g_renamed ? ", and rename this one ViceHook.dll" : ", not this one");
        return;
    }
    const uint32_t v = callGetHookVersion(version);
    const bool removeFirst = v < kHookVersion || !GetProcAddress(first, "getHookBuild");
    const std::string firstPath = utf8(path);
    const wchar_t* slash = wcsrchr(path, L'\\');
    const std::wstring usedDir(path, slash ? slash - path : 0);
    std::string asi;  // "a.asi, b.asi"
    WIN32_FIND_DATAW fd;
    HANDLE h = _wcsicmp(usedDir.c_str(), g_dir.c_str()) ? FindFirstFileW((g_dir + L"\\*.asi").c_str(), &fd)
                                                         : INVALID_HANDLE_VALUE;
    if (h != INVALID_HANDLE_VALUE) {
        do asi += (asi.empty() ? "" : ", ") + utf8(fd.cFileName);
        while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    GetModuleFileNameW(g_self, path, MAX_PATH);
    char self[MAX_PATH * 3], build[64], line[MAX_PATH * 6 + 512];
    WideCharToMultiByte(CP_UTF8, 0, path, -1, self, sizeof(self), nullptr, nullptr);
    getHookBuild(build, sizeof(build));
    if (removeFirst) {
        // Leonida Undead's ZombieMode.asi needs its own ViceHook.dll, which the installer keeps for it too
        const bool zombie = GetFileAttributesW((usedDir + L"\\ZombieMode.asi").c_str()) != INVALID_FILE_ATTRIBUTES;
        snprintf(line, sizeof(line),
                 "%s (ViceHook %u.%u.%u) loaded first, so plugins use it, and %s (%s) stays off: remove or move the "
                 "first%s%s", firstPath.c_str(), v >> 16, (v >> 8) & 0xFF, v & 0xFF, self, build,
                 g_renamed ? ", and rename the second ViceHook.dll" : ", and the second runs",
                 zombie ? ". But ZombieMode.asi beside the first needs that one: to keep Leonida Undead, remove the "
                          "second instead"
                        : "");
        vhLog("%s", line);
    } else {
        snprintf(line, sizeof(line), "A second ViceHook (%s, %s) is loaded and stays off: remove it", self, build);
        vhLog("remove this file");
    }
    callLogLine(logLine, line);
    if (asi.empty()) return;
    const std::string lost = removeFirst ? "The plugins beside the second (" + asi + ") load once it runs"
                                         : "ViceHook does not load the plugins beside it (" + asi + "): move them to " +
                                               utf8(usedDir);
    vhLog("%s", lost.c_str());
    callLogLine(logLine, lost.c_str());
}

DWORD WINAPI start(void*) {
    if (g_off) {  // no hooks, input, overlay, console or plugins
        tellRunningCopy();
        return 0;
    }
    crashReportStart(g_dir + L"\\ViceHook-crash.txt", crashExtra);
    loadHookKeys();
    loadDebug();
    if (!GetPrivateProfileIntW(L"natives", L"file_bytes", 1, hookIniPath().c_str())) {
        g_fileBytes = false;
        vhLog("natives: file_bytes=0: a handler another program patched is not matched on the game file's bytes (ViceHook.ini [natives])");
    }
    if (GetPrivateProfileIntW(L"overlay", L"in_frame", 0, hookIniPath().c_str())) {
        vhLog("overlay: in_frame=1: drawn in the game's own frame once frames are seen, else in its window");
        frameInFrameSetting(true);
    }
    winmacStart();
    if (GetPrivateProfileIntW(L"pipe", L"on", 0, hookIniPath().c_str())) pipeStart(L"\\\\.\\pipe\\ViceHook");
    size_t natives = 0;
    for (int i = 0;; i++) {
        if ((g_base = findGameImage())) {
            natives = scanNatives();
            // the game has about 6,800; a layer's exe at most a few chance matches of the handler shape
            if (natives >= 1000 || g_imageRule != kMainRule) break;
            vhLog("the main module (%ls) has %zu native handlers, so it is not the game: waiting for the layer to map it",
                  g_imageName, natives);
            g_mainNotGame = true;
            g_natives.clear();
            g_base = nullptr;
        }
        if (i == 6000) {
            vhLog("no game image (a module naming game_*_master.pdb, a victory-image-* / darner-image-* / larp-image-* "
                  "module, or a main module of 64 MB or more) after 10 minutes: ViceHook stays off");
            return 0;
        }
        Sleep(100);
    }
    if (const wchar_t* ac = antiCheatLoaded()) {
        vhLog("anti-cheat %ls in the process: ViceHook stays off (offline story mode only)", ac);
        return 0;
    }
    g_build = ntOf(g_base)->FileHeader.TimeDateStamp;
    // The unknown-build drill (docs/NEW-BUILD.md): ViceHook.ini [debug] pretend_build=<stamp> takes the game for that
    // build, so every feature tied to a build's layout must switch itself off and say why
    if (const UINT pretend = GetPrivateProfileIntW(L"debug", L"pretend_build", 0, hookIniPath().c_str())) {
        vhLog("debug: the game is taken for build %u, not %u (ViceHook.ini [debug] pretend_build)", pretend, g_build);
        g_build = pretend;
    }
    const BuildInfo* known = knownBuild();
    vhLog("game image at %p (%ls, found by %s), build %u (%s)", g_base, g_imageName, g_imageRule, g_build,
          known ? known->name : "UNKNOWN build: natives bind by id, may still work");
    if (GetPrivateProfileIntW(L"debug", L"detour_drill", 0, hookIniPath().c_str())) {
        const int placed = detourDrill();
        g_natives.clear();
        natives = scanNatives();
        vhLog("WARNING: TEST DRILL ON (ViceHook.ini [debug] detour_drill=1): %d of 4 game handlers given a far jump by ViceHook itself before the natives are bound. For ViceHook's own tests only: take that line out of ViceHook.ini", placed);
    }
    size_t remapped = known && known->remaps ? applyNativeRemap(known->remap, known->remaps) : 0;
    // larp-more-better sometimes finishes its handlers after the game image is mapped, and then the scan misses a few,
    // the tick's among them (#75): scan again for up to 30 s before giving up
    auto tickNatives = [] { return g_natives.count(kPlayerPedId) && g_natives.count(kGetFrameCount) && g_natives.count(kThisThread); };
    for (int i = 0; !tickNatives() && i < 60; i++) {
        if (!i) vhLog("natives bound: %zu, without PLAYER_PED_ID, GET_FRAME_COUNT or GET_ID_OF_THIS_THREAD: scanning again for up to 30 s", natives);
        Sleep(500);
        g_natives.clear();
        natives = scanNatives();
        if (known && known->remaps) remapped = applyNativeRemap(known->remap, known->remaps);
    }
    vhLog("natives bound: %zu", natives);
    if (g_nativesThroughDetour) vhLog("natives bound through another program's patch on their first bytes: %zu (matched on the game file's bytes)", g_nativesThroughDetour);
    if (known && known->remaps) vhLog("natives bound by their 1.0.2.1 id: %zu of %zu", remapped, known->remaps);
    patternsResolve(g_base);
    indexTable();

    auto ped = g_natives.find(kPlayerPedId), frames = g_natives.find(kGetFrameCount),
         thread = g_natives.find(kThisThread);
    if (ped == g_natives.end() || frames == g_natives.end() || thread == g_natives.end()) {
        vhLog("PLAYER_PED_ID, GET_FRAME_COUNT or GET_ID_OF_THIS_THREAD missing after 30 s: ViceHook stays off");
        return 0;
    }
    g_frameCount = reinterpret_cast<Handler>(frames->second);
    g_thisThread = reinterpret_cast<Handler>(thread->second);
    void* target = ped->second;
    MH_STATUS st = MH_Initialize();
    if (st != MH_OK) { vhLog("MinHook did not start (%s): ViceHook stays off", MH_StatusToString(st)); return 0; }
    st = MH_CreateHook(target, reinterpret_cast<void*>(&hkPlayerPedId), reinterpret_cast<void**>(&g_origPlayerPedId));
    if (st == MH_OK) st = MH_EnableHook(target);
    if (st != MH_OK) { vhLog("hooking the tick failed (%s): ViceHook stays off", MH_StatusToString(st)); return 0; }
    ped->second = reinterpret_cast<void*>(g_origPlayerPedId);  // plugins' own calls skip the detour
    vhLog("tick on PLAYER_PED_ID at game+0x%llX", static_cast<unsigned long long>(static_cast<uint8_t*>(target) - g_base));

    texturesStart();
    inputStart();
    overlayStart();
    consoleStart();
    wchar_t temp[MAX_PATH];
    if (GetTempPathW(MAX_PATH, temp)) {
        g_shadowRoot = std::wstring(temp) + L"ViceHook";
        hookModuleNames();
        if (!g_shadowRoot.empty()) sweepShadows();
    }
    AddDllDirectory(g_dir.c_str());
    loadPlugins();
    warnOtherHooks();
    vhLog("ready: console key %s, plugin reload key %s (ViceHook.ini [keys] console_key, reload_key)",
          keyText(g_hookKeys[VH_KEY_CONSOLE]).c_str(), keyText(g_hookKeys[VH_KEY_RELOAD]).c_str());
    return 0;
}

}  // namespace

bool scriptCanWait() { return GetCurrentThreadId() == g_tickThread && g_current && g_current->fiber; }
bool scriptCanCall() { return GetCurrentThreadId() == g_tickThread && g_current; }
bool onScriptThread() { return GetCurrentThreadId() == g_tickThread; }

// ---------------------------------------------------------------------------
// Exports
// ---------------------------------------------------------------------------
void requestReload() { g_reload = true; }
bool nativeHooked(uint64_t id) { return id == kPlayerPedId; }

VH_API void scriptRegister(HMODULE module, void (*main)()) {
    if (!main) return;  // its fiber would run address 0
    std::lock_guard<std::mutex> lock(g_scriptsLock);
    g_pending.push_back(new Script{module, main});
    vhLog("script registered by module %p", module);
}

// Script Hook V's name for a module's second (third, ...) script: scriptRegister already gives each its own fiber, and
// scriptUnregister ends them all.
VH_API void scriptRegisterAdditionalThread(HMODULE module, void (*main)()) { scriptRegister(module, main); }

VH_API void scriptUnregister(HMODULE module) {
    std::lock_guard<std::mutex> lock(g_scriptsLock);
    for (auto s : g_scripts) if (s->module == module) s->dead = true;
    g_pending.erase(std::remove_if(g_pending.begin(), g_pending.end(), [&](Script* s) {
        if (s->module != module) return false;
        delete s;
        return true;
    }), g_pending.end());
}

VH_API void unloadHandlerRegister(HMODULE module, void (*handler)()) {
    if (!handler) return;
    std::lock_guard<std::mutex> lock(g_unloadLock);
    g_unload.push_back({module, handler});
}

VH_API void scriptWait(DWORD ms) {
    Script* s = g_current;
    if (!s || !s->fiber || GetCurrentFiber() != s->fiber) return;  // not inside a script fiber (an unload handler: no fiber)
    s->wakeAt = GetTickCount64() + ms;
    SwitchToFiber(g_tickFiber);
}

namespace {
uint64_t g_args[32];
uint64_t g_ret[16];
int g_argc;
uint64_t g_id;
int g_lastFault;
std::unordered_map<uint64_t, bool> g_warned;
// Issue #9: a native that faults this many plugin calls in a row is not called again this session.
// Each fault is caught, but the game is left mid-call; hundreds of them made the game assert.
constexpr int kFaultCutoff = 3;
std::unordered_map<uint64_t, int> g_faultRun;

void warnOnce(uint64_t id, const char* what) {
    if (g_warned[id]) return;
    g_warned[id] = true;
    vhLog("native 0x%016llX: %s", static_cast<unsigned long long>(id), what);
}

// Where the last handler fault was: the instruction, and for an access violation the address read (0) or written (1)
uintptr_t g_faultAt, g_faultData;
int g_faultWrite = -1;
int faultFilter(EXCEPTION_POINTERS* e) {
    const EXCEPTION_RECORD* r = e->ExceptionRecord;
    g_faultAt = reinterpret_cast<uintptr_t>(r->ExceptionAddress);
    const bool av = r->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && r->NumberParameters >= 2;
    g_faultWrite = av ? static_cast<int>(r->ExceptionInformation[0]) : -1;
    g_faultData = av ? static_cast<uintptr_t>(r->ExceptionInformation[1]) : 0;
    return EXCEPTION_EXECUTE_HANDLER;
}
int callHandler(void* handler, NativeContext* ctx) {
    __try {
        reinterpret_cast<Handler>(handler)(ctx);
        return 0;
    } __except (faultFilter(GetExceptionInformation())) {
        return static_cast<int>(GetExceptionCode());
    }
}
}  // namespace

// The call state is one set of globals for the script thread: another thread (a nativeWatch watcher runs on the game's
// worker threads) must not touch it, or it would change a script's call in progress.
VH_API void nativeInit(uint64_t id) {
    if (GetCurrentThreadId() != g_tickThread) return;
    g_id = id;
    g_argc = 0;
}

VH_API void nativePush64(uint64_t cell) {
    if (GetCurrentThreadId() == g_tickThread && g_argc < 32) g_args[g_argc++] = cell;
}

uint64_t* callNative(bool counted) {
    if (GetCurrentThreadId() != g_tickThread) {
        thread_local uint64_t none[16];
        memset(none, 0, sizeof(none));
        static std::atomic<bool> said{false};
        if (!said.exchange(true)) vhLog("a native was called off the script thread (a nativeWatch watcher?): refused");
        return none;
    }
    memset(g_ret, 0, sizeof(g_ret));
    g_lastFault = 0;
    if (!g_current) {
        warnOnce(g_id, "called outside a script fiber: refused");
        return g_ret;
    }
    auto it = g_natives.find(g_id);
    if (it == g_natives.end()) {
        warnOnce(g_id, "not in this game build");
        return g_ret;
    }
    if (g_current->module != g_self) {  // for the crash report: the last natives plugins called, and by which
        const unsigned at = g_lastNativeAt.fetch_add(1) % 16;
        g_lastNatives[at] = {g_id, g_current->module};
    }
    int& run = g_faultRun[g_id];
    if (counted && run >= kFaultCutoff) return g_ret;
    NativeContext ctx{g_args, g_ret, g_argc, 4};
    const uint32_t held = nativeLockHeld();
    int code = callHandler(it->second, &ctx);
    if (code) {
        // A handler that faulted after taking the natives' lock left it held: the game's next native would hang
        if (const int n = nativeLockReleaseTo(held))
            vhLog("native 0x%016llX: faulted holding the natives' lock: given back (%d)", static_cast<unsigned long long>(g_id), n);
        char msg[200], at[64];
        const uintptr_t base = reinterpret_cast<uintptr_t>(g_base);
        if (base && g_faultAt >= base && g_faultAt - base < 0x10000000) snprintf(at, sizeof(at), "game+0x%llX", static_cast<unsigned long long>(g_faultAt - base));
        else snprintf(at, sizeof(at), "%p", reinterpret_cast<void*>(g_faultAt));
        // shortcut: an address 0x10000000 or more past the image's start is shown as it is, not as game+
        char data[48] = "";
        if (g_faultWrite >= 0)
            snprintf(data, sizeof(data), ", %s 0x%llX", g_faultWrite == 1 ? "writing" : g_faultWrite == 8 ? "running" : "reading",
                     static_cast<unsigned long long>(g_faultData));
        snprintf(msg, sizeof(msg), "faulted (0x%08X) at %s%s", static_cast<unsigned>(code), at, data);
        warnOnce(g_id, msg);
        memset(g_ret, 0, sizeof(g_ret));
        g_lastFault = code;
    }
    if (counted && (run = code ? run + 1 : 0) == kFaultCutoff)
        vhLog("native 0x%016llX: faulted %d calls in a row: not called again this session",
              static_cast<unsigned long long>(g_id), kFaultCutoff);
    return g_ret;
}

VH_API uint64_t* nativeCall() { return callNative(true); }
uint64_t* nativeCallUncounted() { return callNative(false); }

int nativeLastFault() { return g_lastFault; }

VH_API BOOL nativeExists(uint64_t id) { return g_natives.count(id) ? TRUE : FALSE; }

VH_API void keyboardHandlerRegister(KeyboardHandler handler) {
    std::lock_guard<std::mutex> lock(g_kbLock);
    g_keyboard.push_back(handler);
}

VH_API void keyboardHandlerUnregister(KeyboardHandler handler) {
    std::lock_guard<std::mutex> lock(g_kbLock);
    g_keyboard.erase(std::remove(g_keyboard.begin(), g_keyboard.end(), handler), g_keyboard.end());
}

VH_API int getHookKey(int which) { return which >= 0 && which < VH_KEY_COUNT ? g_hookKeys[which].load() : -1; }

VH_API BOOL setHookKey(int which, int vk) {
    if (!onScriptThread() || which < 0 || which >= VH_KEY_COUNT || !hookKeyUsable(vk)) return FALSE;
    if (vk && g_hookKeys[1 - which] == vk) return FALSE;  // the console and the reload can't share a key
    const int was = g_hookKeys[which].exchange(vk);
    if (vk) g_keyWas[vk] = 1;  // the press that picked it (if it's still down) isn't one for the new job
    const std::wstring key(kHookKeyIni[which], kHookKeyIni[which] + strlen(kHookKeyIni[which]));
    const std::string text = keyIniText(vk);
    const std::wstring wtext(text.begin(), text.end());
    const BOOL saved = WritePrivateProfileStringW(L"keys", key.c_str(), wtext.c_str(), hookIniPath().c_str());
    vhLog("%s: %s -> %s%s", kHookKeyIni[which], keyText(was).c_str(), text.c_str(),
          saved ? " (ViceHook.ini)" : " (ViceHook.ini couldn't be written: for this game run only)");
    return TRUE;
}

VH_API void requestPluginReload() {
    vhLog("plugin reload asked for by a plugin");
    requestReload();
}

// The game in front, or in plain view behind another program (nothing of it over the game's picture): pad buttons reach
// keyboard handlers then, keyboard keys only with the game in front (overlay.cpp works it out).
VH_API BOOL gameInView() { return overlayGameInView() ? TRUE : FALSE; }

std::string hookKeyText(int which) { return keyText(getHookKey(which)); }

VH_API uint32_t getGameVersion() { return g_build; }

const BuildInfo* knownBuild() {
    for (const BuildInfo& b : kBuilds)
        if (b.timestamp == g_build) return &b;
    return nullptr;
}
bool storyLayoutKnown() { return knownBuild() && knownBuild()->story; }

VH_API uint32_t getHookVersion() { return kHookVersion; }
VH_API void logLine(const char* utf8) { vhLog("%s", utf8); }
VH_API void setPerfLog(BOOL on) {
    if (g_perfLog.exchange(on != FALSE) == (on != FALSE)) return;
    vhLog(on ? "perf: on (a plugin asked): the game thread's share and the overlay's repaints, every 10 s"
             : "perf: off (a plugin asked)");
}
VH_API void* getGameBase() { return g_base; }

// A plugin's code faulted (WHAT: where) and was stopped there. On the third fault since it loaded the plugin is
// switched off: its scripts end, and its key handlers, event subscriptions, menu pages and hooks go. The DLL stays
// loaded until the next reload. getPluginInfo then reports VH_PLUGIN_SWITCHED_OFF for it.
std::mutex g_laterLock;
std::vector<HMODULE> g_faultedLater;  // watchers' faults, from the game's worker threads
void pluginFaultLater(HMODULE module) {
    std::lock_guard<std::mutex> lock(g_laterLock);
    if (g_faultedLater.size() < 64) g_faultedLater.push_back(module);
}
void pluginFaultsDrain() {
    std::vector<HMODULE> m;
    {
        std::lock_guard<std::mutex> lock(g_laterLock);
        m.swap(g_faultedLater);
    }
    for (HMODULE h : m) pluginFault(h, "a native watcher");
}

void pluginTime(HMODULE module, double ms) {
    for (auto& p : g_plugins)
        if (p.module == module) return void(p.frameMs += ms);
}
void keyTime(KeyboardHandler h, double ms) {
    auto a = reinterpret_cast<uintptr_t>(h);
    for (auto& p : g_plugins)
        if (a >= p.lo && a < p.hi) return void(p.frameMs += ms);
}

// The end of a tick: each plugin's time in it goes into its average; one over 5 ms a tick is named once.
void pluginTimesTick() {
    const ULONGLONG now = GetTickCount64();
    std::lock_guard<std::mutex> lock(g_pluginListLock);
    for (auto& p : g_plugins) {
        p.avgMs += (p.frameMs - p.avgMs) / 30;
        if (p.frameMs >= p.maxMs || now - p.maxAt > 2000) p.maxMs = p.frameMs, p.maxAt = now;
        p.frameMs = 0;
        if (p.entry >= g_pluginList.size()) continue;
        g_pluginList[p.entry].avgMs = static_cast<float>(p.avgMs), g_pluginList[p.entry].maxMs = static_cast<float>(p.maxMs);
        if (!p.slowSaid && p.avgMs > 5.0) {
            p.slowSaid = true;
            vhLog("plugin %ls takes %.1f ms a frame (over 5 ms): the game may stutter (console: perf)",
                  g_pluginList[p.entry].file.c_str(), p.avgMs);
        }
    }
}

// The crash report's own lines. It runs as the game dies: no waiting on a lock another thread may hold.
std::string crashExtra() {
    g_logWriter.flushNow();  // the log's last lines, before the game is gone
    std::string s = "ViceHook: " + std::to_string(kHookVersion >> 16) + "." + std::to_string((kHookVersion >> 8) & 0xFF) +
                    "." + std::to_string(kHookVersion & 0xFF) + "; game build " + std::to_string(g_build) + "\nPlugins loaded:";
    if (g_pluginListLock.try_lock()) {
        for (auto& e : g_pluginList)
            if (e.error == 0 || e.error == VH_PLUGIN_SWITCHED_OFF)
                s += " " + utf8(e.file) + (e.error ? " (switched off)" : "");
        g_pluginListLock.unlock();
    } else {
        s += " (the list was busy)";
    }
    s += "\nThe last natives plugins called, newest last:\n";
    const unsigned end = g_lastNativeAt.load();
    for (unsigned i = end > 16 ? end - 16 : 0; i < end; i++) {
        const LastNative& n = g_lastNatives[i % 16];
        const NativeInfo* info = nativeInfo(n.id);
        wchar_t mod[MAX_PATH] = L"?";
        GetModuleFileNameW(n.module, mod, MAX_PATH);
        const wchar_t* base = wcsrchr(mod, L'\\') ? wcsrchr(mod, L'\\') + 1 : mod;
        char line[256];
        snprintf(line, sizeof(line), "  %016llX %s, from %s\n", static_cast<unsigned long long>(n.id),
                 info && info->name ? info->name : "", utf8(base).c_str());
        s += line;
    }
    return s;
}

std::string pluginTimesText() {  // the console's perf
    std::lock_guard<std::mutex> lock(g_pluginListLock);
    std::string s;
    for (auto& e : g_pluginList) {
        if (e.avgMs < 0) continue;
        char b[160];
        snprintf(b, sizeof(b), "%s%s %.2f ms a frame (most %.2f)", s.empty() ? "" : "\n", utf8(e.file).c_str(), e.avgMs, e.maxMs);
        s += b;
    }
    return s.empty() ? "no plugins loaded" : s;
}

void pluginFault(HMODULE module, const char* what) {
    for (auto& p : g_plugins) {
        if (p.module != module || p.off) continue;
        if (++p.faults < 3) {
            vhLog("plugin %p: %s faulted (%d of 3 before it is switched off)", module, what, p.faults);
            return;
        }
        p.off = true;
        {
            std::lock_guard<std::mutex> lock(g_scriptsLock);
            for (auto s : g_scripts) if (s->module == module) s->dead = true;
        }
        {
            std::lock_guard<std::mutex> lock(g_kbLock);
            g_keyboard.erase(std::remove_if(g_keyboard.begin(), g_keyboard.end(), [&](KeyboardHandler k) {
                auto a = reinterpret_cast<uintptr_t>(k);
                return a >= p.lo && a < p.hi;
            }), g_keyboard.end());
        }
        eventsDrop(module), menuDrop(module), hooksDrop(module), frameDrop(module), textLabelsDrop(module), texturesDrop(module), radioDrop(module);
        std::wstring file;
        {
            std::lock_guard<std::mutex> lock(g_pluginListLock);
            if (p.entry < g_pluginList.size()) g_pluginList[p.entry].error = VH_PLUGIN_SWITCHED_OFF, file = g_pluginList[p.entry].file;
        }
        vhLog("plugin %ls switched off: it faulted 3 times (the last in %s); reload plugins to try it again", file.c_str(), what);
        char msg[160];
        snprintf(msg, sizeof(msg), "Plugin %s switched off: it kept crashing (see ViceHook.log)", utf8(file).c_str());
        showNotification(msg);
        return;
    }
}
bool stoodDown() { return g_stoodDown; }

VH_API void* getGameImage(size_t* size) {
    if (size) *size = g_base ? ntOf(g_base)->OptionalHeader.SizeOfImage : 0;
    return g_base;
}

// ---- Guarded memory (memRead, memWrite) ------------------------------------------------------------------------

namespace {
constexpr DWORD kReadable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ |
                            PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY;
constexpr DWORD kWritable = PAGE_READWRITE | PAGE_WRITECOPY;  // data pages only: code is never written here

// Every page of [p, p+n) is committed, not a guard page, and has one of WANT's protections.
bool pagesAre(const void* p, size_t n, DWORD want) {
    auto a = reinterpret_cast<uintptr_t>(p);
    if (!a || n == 0 || n > (64u << 20) || a + n < a) return false;
    for (uintptr_t end = a + n; a < end;) {
        MEMORY_BASIC_INFORMATION mi{};
        if (!VirtualQuery(reinterpret_cast<void*>(a), &mi, sizeof(mi)) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & want))
            return false;
        a = reinterpret_cast<uintptr_t>(mi.BaseAddress) + mi.RegionSize;
    }
    return true;
}
bool copyGuarded(void* to, const void* from, size_t n) {  // no C++ objects here (__try)
    __try {
        memcpy(to, from, n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
}  // namespace

VH_API BOOL memRead(const void* address, void* out, size_t size) {
    if (!out || !pagesAre(address, size, kReadable)) return FALSE;
    return copyGuarded(out, address, size) ? TRUE : FALSE;
}

VH_API BOOL memWrite(void* address, const void* in, size_t size) {
    if (g_stoodDown || !in || !pagesAre(address, size, kWritable)) return FALSE;
    return copyGuarded(address, in, size) ? TRUE : FALSE;
}

VH_API int getNativeCount() { return static_cast<int>(g_natives.size()); }

static int copyOutUtf8(const std::wstring& w, char* out, int cap) {
    char b[1024];
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, b, sizeof(b), nullptr, nullptr);
    if (n <= 0) b[0] = 0;
    if (out && cap > 0) snprintf(out, static_cast<size_t>(cap), "%s", b);
    return static_cast<int>(strlen(b));
}

// The layer, from the host exe and the module the game image was found as.
VH_API int getLayerName(char* out, int cap) {
    wchar_t exe[MAX_PATH] = L"";
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const wchar_t* base = wcsrchr(exe, L'\\');
    base = base ? base + 1 : exe;
    const wchar_t* layer = L"unknown layer";
    if (_wcsnicmp(base, L"vodka", 5) == 0) layer = L"VODKA";
    else if (_wcsnicmp(base, L"kelvaroq", 8) == 0) layer = L"Kelvaroq";
    else if (_wcsnicmp(base, L"larp", 4) == 0 || _wcsnicmp(g_imageName, L"larp-image-", 11) == 0) layer = L"larp";
    else if (_wcsnicmp(g_imageName, L"darner-image-", 13) == 0) layer = L"darner";
    else if (_wcsnicmp(g_imageName, L"victory-image-", 14) == 0) layer = L"VIctory (or a fork)";
    return copyOutUtf8(std::wstring(layer) + L" (" + base + L"; game image " + (g_imageName[0] ? g_imageName : L"not found") + L")",
                       out, cap);
}

VH_API void pluginsReload() { requestReload(); }

VH_API int getPluginCount() {
    std::lock_guard<std::mutex> lock(g_pluginListLock);
    return static_cast<int>(g_pluginList.size());
}

VH_API int getPluginInfo(int index, char* name, int cap, uint32_t* error) {
    std::wstring file;
    DWORD err = 0;
    {
        std::lock_guard<std::mutex> lock(g_pluginListLock);
        if (index < 0 || index >= static_cast<int>(g_pluginList.size())) {
            if (name && cap > 0) name[0] = 0;
            if (error) *error = ERROR_NOT_FOUND;
            return -1;
        }
        file = g_pluginList[index].file;
        err = g_pluginList[index].error;
    }
    if (error) *error = err;
    return copyOutUtf8(file, name, cap);
}

VH_API int getPluginNeeds(int index, char* out, int cap) {
    std::string needs;
    {
        std::lock_guard<std::mutex> lock(g_pluginListLock);
        if (index >= 0 && index < static_cast<int>(g_pluginList.size())) needs = g_pluginList[index].needs;
    }
    if (out && cap > 0) {
        const size_t n = std::min(needs.size(), static_cast<size_t>(cap - 1));
        memcpy(out, needs.data(), n), out[n] = 0;
    }
    return static_cast<int>(needs.size());
}

// ---- B33: a plugin's manifest, <name>.manifest.ini beside its .asi:
//   [plugin]
//   min_vicehook = 0.21.0
//   exports = textStyleCreate, layerDraw
//   tools = vicerpf.exe
// A tool is found as ViceHook finds it (vicerpf.exe as the vicerpf mods do), else in the mods folder, beside
// ViceHook.dll or on PATH.
std::string pluginNeeds(const std::wstring& dir, const std::wstring& file, uint32_t hook, HMODULE self) {
    const size_t dot = file.rfind(L'.');
    const std::wstring ini = dir + L"\\" + file.substr(0, dot) + L".manifest.ini";
    if (GetFileAttributesW(ini.c_str()) == INVALID_FILE_ATTRIBUTES) return "";
    auto get = [&](const wchar_t* key) {
        wchar_t w[2048] = L"";
        GetPrivateProfileStringW(L"plugin", key, L"", w, 2048, ini.c_str());
        char u[4096] = "";
        WideCharToMultiByte(CP_UTF8, 0, w, -1, u, sizeof(u), nullptr, nullptr);
        return std::string(u);
    };
    auto list = [](const std::string& s) {
        std::vector<std::string> out;
        for (size_t at = 0; at <= s.size();) {
            size_t end = s.find(',', at);
            if (end == std::string::npos) end = s.size();
            std::string w = s.substr(at, end - at);
            w.erase(0, w.find_first_not_of(" \t"));
            w.erase(w.find_last_not_of(" \t") + 1);
            if (!w.empty()) out.push_back(w);
            at = end + 1;
        }
        return out;
    };
    std::vector<std::string> why;
    if (const std::string min = get(L"min_vicehook"); !min.empty()) {
        unsigned a = 0, b = 0, c = 0;
        if (sscanf_s(min.c_str(), "%u.%u.%u", &a, &b, &c) < 2) why.push_back("has a min_vicehook that isn't a version (" + min + ")");
        else if ((a << 16 | b << 8 | c) > hook) {
            char v[96];
            snprintf(v, sizeof(v), "needs ViceHook %u.%u.%u or newer (this is %u.%u.%u)", a, b, c, hook >> 16, (hook >> 8) & 255, hook & 255);
            why.push_back(v);
        }
    }
    std::vector<std::string> missing;
    for (const std::string& e : list(get(L"exports")))
        if (!GetProcAddress(self, e.c_str())) missing.push_back(e);
    if (!missing.empty()) {
        std::string t = "needs " + std::string(missing.size() > 1 ? "exports" : "the export") + " ";
        for (size_t i = 0; i < missing.size(); i++) t += (i ? ", " : "") + missing[i];
        why.push_back(t + ", which this ViceHook doesn't have");
    }
    for (const std::string& tool : list(get(L"tools"))) {
        std::wstring w(tool.begin(), tool.end());
        bool found = _stricmp(tool.c_str(), "vicerpf.exe") == 0 && !vicerpfExe().empty();
        for (const std::wstring& at : {dir, vhDir()})
            found = found || GetFileAttributesW((at + L"\\" + w).c_str()) != INVALID_FILE_ATTRIBUTES;
        wchar_t buf[MAX_PATH];
        found = found || SearchPathW(nullptr, w.c_str(), nullptr, MAX_PATH, buf, nullptr) != 0;
        if (!found) why.push_back("needs " + tool + ", which isn't here (the mods folder, beside ViceHook.dll or on PATH)");
    }
    std::string out;
    for (size_t i = 0; i < why.size(); i++) out += (i ? "; it " : "") + why[i];
    return out;
}

VH_API float getPluginTime(int index, float* most) {
    std::lock_guard<std::mutex> lock(g_pluginListLock);
    if (index < 0 || index >= static_cast<int>(g_pluginList.size())) return -1;
    if (most) *most = g_pluginList[index].maxMs;
    return g_pluginList[index].avgMs;
}

VH_API int getLogPath(char* out, int cap) { return copyOutUtf8(g_dir + L"\\ViceHook.log", out, cap); }
VH_API int getGameBuildName(char* out, int cap) {
    const BuildInfo* b = knownBuild();
    return copyOutUtf8(b ? std::wstring(b->name, b->name + strlen(b->name)) : std::wstring(), out, cap);
}
VH_API bool gameStoryKnown() { return storyLayoutKnown(); }
VH_API int getHookFeature(const char* name) {
    if (!name || !*name || !GetProcAddress(g_self, name)) return -1;
    if (g_off || g_stoodDown) return 0;
    auto found = [](std::initializer_list<EnginePattern> ps) { return patternNeed(ps).empty(); };
    // The exports that need more than the export: an engine function found by pattern, or the story programs' layout.
    static const char* const kSpawn[] = {"spawnObject", "spawnVehicle", "spawnPed", "giveWeapon"};
    static const char* const kStory[] = {"addStoryCash", "flowRun", "getFlowState", "setFlowRunning", "getFlowActiveNodes"};
    for (const char* s : kSpawn)  // and the task layout of a known build
        if (!strcmp(name, s)) return knownBuild() && found({P_PIN, P_UNPIN});
    if (!strcmp(name, "phoneAppAdd")) return storyLayoutKnown() && found({P_NEWOBJ, P_YOUNG_SPACE});
    if (!strncmp(name, "audio", 5)) return audioReady();  // Windows' sound, not the game's
    if (!strcmp(name, "giveItem")) return knownBuild() && found({P_PIN, P_UNPIN});
    if (!strcmp(name, "outfitApply")) return found({P_OUTFIT_REQUEST});
    if (!strncmp(name, "textLabel", 9)) return found({P_TEXT_LOOKUP, P_TEXT_OF_LABEL});
    if (!strcmp(name, "spawnPedOutfit")) return knownBuild() && found({P_PIN, P_UNPIN, P_OUTFIT_REQUEST});
    if (!strcmp(name, "moneyGet")) return knownBuild() != nullptr;
    if (!strcmp(name, "timecycleVarGet")) return found({P_TC_VARS, P_TC_MANAGER});
    if (!strcmp(name, "timecycleVarSet")) return found({P_TC_VARS, P_TC_MANAGER, P_TC_PUSH});
    if (!strcmp(name, "itemCount")) return knownBuild() != nullptr;
    if (!strncmp(name, "shopItem", 8)) return found({P_SHOP_CATALOG});
    if (!strncmp(name, "pedBoneRotation", 15)) return found({P_ENTITY_REF, P_SKELETON, P_POSE_PASS, P_POSE_LOCAL});
    if (!strncmp(name, "mapSprite", 9) || !strcmp(name, "pictureDictionaryLoad")) return found({P_TXD_IMAGE, P_UI_STORE_IMAGE, P_SPRITE_RECORD});
    if (!strncmp(name, "uiPicture", 9)) return found({P_TXD_IMAGE, P_UI_STORE_IMAGE, P_SPRITE_RECORD});
    if (!strncmp(name, "vehiclePlate", 12)) return found({P_PLATE_SETUP, P_VEHICLE_POOL, P_ENTITY_HANDLE});
    if (!strncmp(name, "radioStation", 12)) return found({P_RADIO_MANAGER, P_RADIO_BUILD, P_RADIO_EMITTER});
    if (!strcmp(name, "itemAwardGrant")) return knownBuild() && found({P_NEWOBJ, P_NEW_ARRAY, P_YOUNG_SPACE, P_NO_TRANSACTION});
    if (!strncmp(name, "hudObjective", 12)) return found({P_OBJECTIVE_SET, P_OBJECTIVE_CLEAR});
    if (!strncmp(name, "hudSubtitle", 11)) return found({P_SUBTITLE_ADD, P_SUBTITLE_REMOVE, P_SUBTITLE_DATA});
    if (!strcmp(name, "hudNotice")) return found({P_OBJECTIVE_SET, P_OBJECTIVE_CLEAR, P_HINT_BUILDER, P_TIP_CTOR, P_TOAST_CTOR});
    if (!strcmp(name, "hudPrompt")) return found({P_OBJECTIVE_SET, P_OBJECTIVE_CLEAR, P_PROMPT_LOOKUP, P_PROMPT_SET_TEXT});
    if (!strcmp(name, "mapMarkerInfo")) return found({P_BLIP_POOL});
    if (!strcmp(name, "hudHint")) return found({P_OBJECTIVE_SET, P_OBJECTIVE_CLEAR, P_HINT_BUILDER});
    if (!strcmp(name, "worldGetAll")) return found({P_PED_POOL, P_VEHICLE_POOL, P_OBJECT_POOL, P_ENTITY_HANDLE, P_PICKUP_RESOLVE});
    if (!strcmp(name, "moneyAdd")) return knownBuild() && found({P_PAY_CREDIT, P_PAY_OUT, P_NO_TRANSACTION, P_LOCAL_INVENTORY});
    for (const char* s : kStory)
        if (!strcmp(name, s)) return storyLayoutKnown() && found({P_SCRIPT_CALL, P_YOUNG_SPACE, P_OLD_SPACE});
    return 1;
}
VH_API int getHookBuild(char* out, int cap) {
    char b[128];
    snprintf(b, sizeof(b), "%d.%d.%d %s %s", kHookVersion >> 16, (kHookVersion >> 8) & 0xFF, kHookVersion & 0xFF,
             VH_RELEASE ? "release" : "dev", VH_COMMIT);
    return copyOutUtf8(std::wstring(b, b + strlen(b)), out, cap);
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, void*) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    g_self = inst;
    DisableThreadLibraryCalls(inst);
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(inst, path, MAX_PATH);
    g_dir = path;
    g_dir.resize(g_dir.find_last_of(L"\\/"));
    // Two ViceHooks in one process: plugins bind by file name, to the first module loaded as ViceHook.dll (the one
    // GetModuleHandleW finds). Any other copy, renamed or a second ViceHook.dll, is never the one they use: it stays
    // off and starts nothing. Decided before a log is opened, as "w" would empty the running copy's ViceHook.log.
    // Every documented layout loads ViceHook as ViceHook.dll (a layer's mods folder; on a PC build the exe's folder,
    // through ViceMenu.asi's import: docs/NEW-BUILD.md), so the name rule can't turn off the only copy there. A copy
    // loaded as an .asi would serve no plugin either: they import ViceHook.dll.
    std::wstring name = path + g_dir.size() + 1, log = g_dir + L"\\ViceHook.log";
    HMODULE first = GetModuleHandleW(L"ViceHook.dll");
    g_renamed = _wcsicmp(name.c_str(), L"ViceHook.dll") != 0;
    g_off = g_renamed || (first && first != inst);
    if (g_off) {  // its own log, <name>.log, but never a ViceHook.log: that may be the running copy's
        std::wstring stem = name.substr(0, name.rfind(L'.'));
        log = g_dir + L"\\" + (_wcsicmp(stem.c_str(), L"ViceHook") ? stem : name) + L".log";
    }
    g_log = _wfsopen(log.c_str(), L"w", _SH_DENYNO);  // readable while the game runs
    if (g_log) g_logWriter.start(g_log);
    vhLog("ViceHook %d.%d.%d (%s %s) in %s", kHookVersion >> 16, (kHookVersion >> 8) & 0xFF, kHookVersion & 0xFF,
          VH_RELEASE ? "release" : "dev", VH_COMMIT, utf8(g_dir).c_str());
    if (g_off) {
        wchar_t used[MAX_PATH] = L"none loaded yet";
        if (first) GetModuleFileNameW(first, used, MAX_PATH);
        vhLog("this copy (%s) stays off: plugins use only the first ViceHook loaded as ViceHook.dll (%s)",
              utf8(name).c_str(), utf8(used).c_str());
        if (!first) vhLog("remove this file, or rename it ViceHook.dll if it is your only ViceHook");  // else: start()
    }
    if (HANDLE t = CreateThread(nullptr, 0, start, nullptr, 0, nullptr)) CloseHandle(t);
    return TRUE;
}
