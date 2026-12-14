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
#include <cctype>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <cstdio>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include <xinput.h>

#include "MinHook.h"
#include "core.h"
#include "version.h"
#include "../sdk/inc/main.h"

namespace {

// The version, from src/version.h (0x00MMmmpp). 0.3.5: version info on ViceHook.dll and the loader. 0.3.4: the overlay without an owner, raised only when covered, out of scalers' capture, repainted only where it changed
constexpr uint32_t kHookVersion = (VICEHOOK_VERSION_MAJOR << 16) | (VICEHOOK_VERSION_MINOR << 8) | VICEHOOK_VERSION_PATCH;
constexpr uint32_t kKnownBuild = 1794606036; // Xbox Series 1.0.2.1

HMODULE g_self;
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
        g_infoByName[n.name] = &n;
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

void vhLog(const char* fmt, ...) {
    std::lock_guard<std::mutex> lock(g_logLock);
    if (!g_log) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    fprintf(g_log, "[%02d:%02d:%02d.%03d] ", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds);
    va_list ap;
    va_start(ap, fmt);
    vfprintf(g_log, fmt, ap);
    va_end(ap);
    fputc('\n', g_log);
    fflush(g_log);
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
// them, so the game is also known by content: its CodeView record names game_scarlett_master.pdb.
const wchar_t* const kImagePrefixes[] = {L"victory-image-", L"darner-image-", L"larp-image-"};
wchar_t g_imageName[MAX_PATH] = L"";  // the module the game image was found as, for the log

bool namesGamePdb(uint8_t* base) {
    constexpr char kPdb[] = "game_scarlett_master.pdb";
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
            if (len >= sizeof(kPdb) - 1 && _stricmp(path + len - (sizeof(kPdb) - 1), kPdb) == 0) return true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return false;
}

uint8_t* findGameImage() {
    HMODULE mods[1024];
    DWORD need = 0;
    if (!EnumProcessModules(GetCurrentProcess(), mods, sizeof(mods), &need)) return nullptr;
    uint8_t* best = nullptr;
    DWORD bestSize = 0;
    for (DWORD i = 0; i < std::min<DWORD>(need / sizeof(HMODULE), 1024); i++) {
        auto base = reinterpret_cast<uint8_t*>(mods[i]);
        wchar_t name[MAX_PATH];
        if (!GetModuleBaseNameW(GetCurrentProcess(), mods[i], name, MAX_PATH)) continue;
        bool known = namesGamePdb(base);
        for (const wchar_t* p : kImagePrefixes) known = known || _wcsnicmp(name, p, wcslen(p)) == 0;
        if (!known) continue;
        DWORD size = ntOf(base)->OptionalHeader.SizeOfImage;
        if (size > bestSize) best = base, bestSize = size, wcscpy_s(g_imageName, name);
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
size_t scanNatives() {
    auto nt = ntOf(g_base);
    auto& pd = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXCEPTION];
    auto funcs = reinterpret_cast<RUNTIME_FUNCTION*>(g_base + pd.VirtualAddress);
    size_t count = pd.Size / sizeof(RUNTIME_FUNCTION);
    auto text = textOf(g_base);
    uint32_t t0 = text->VirtualAddress, t1 = t0 + text->Misc.VirtualSize;
    std::unordered_map<uint64_t, int> seen;
    for (size_t i = 0; i < count; i++) {
        uint32_t begin = funcs[i].BeginAddress, end = funcs[i].EndAddress;
        if (begin < t0 || end > t1 || end - begin < 0x10) continue;
        uint8_t* f = g_base + begin;
        uint32_t len = std::min<uint32_t>(end - begin, 0x50);
        for (uint32_t o = 0; o + 4 <= len; o++) {
            if (f[o] != 0x83 || f[o + 1] != 0x79 || f[o + 2] != 0x10 || f[o + 3] != 0x00) continue;
            uint8_t* tgt = nullptr;
            for (uint32_t k = o + 4; k < o + 16 && k + 6 <= end - begin; k++) {
                if (f[k] == 0x78) { tgt = f + k + 2 + static_cast<int8_t>(f[k + 1]); break; }
                if (f[k] == 0x0F && f[k + 1] == 0x88) { tgt = f + k + 6 + *reinterpret_cast<int32_t*>(f + k + 2); break; }
            }
            if (!tgt || tgt < g_base + t0 || tgt + 24 > g_base + t1) break;
            for (int k = 0; k < 14; k++) {
                if ((tgt[k] == 0x48 || tgt[k] == 0x49) && tgt[k + 1] >= 0xB8 && tgt[k + 1] <= 0xBF) {
                    uint64_t id = *reinterpret_cast<uint64_t*>(tgt + k + 2);
                    if (++seen[id] == 1) g_natives[id] = f;
                    else g_natives.erase(id);  // ambiguous: never bind
                    break;
                }
            }
            break;
        }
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
void* g_tickFiber;
DWORD g_tickThread;

void WINAPI scriptEntry(void* p) {
    auto s = static_cast<Script*>(p);
    __try {
        s->main();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        vhLog("script of module %p faulted (0x%08X) and was stopped", s->module, GetExceptionCode());
    }
    s->dead = true;
    for (;;) SwitchToFiber(g_tickFiber);
}

std::mutex g_kbLock;
std::vector<KeyboardHandler> g_keyboard;
BYTE g_keyWas[256];

// ViceHook's own keys (0.3.3): ` opens the console and Insert reloads the plugins, unless ViceHook.ini (beside
// ViceHook.dll) says otherwise, or a plugin changes them with setHookKey (Kerosene's Settings > Hotkeys > Reload
// Plugins): OptiScaler's overlay is on Insert too, so one press opened it and reloaded every plugin. 0: no key.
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
// "Insert", "F12", "none" (or off, or 0), "0x2D"; -1 if it isn't a key.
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
bool hookKeyUsable(int vk) {  // 0 (none), or a keyboard key: not a mouse button or a pad button
    return vk == 0 || (vk >= 0x08 && vk < 255 && !(vk >= VK_GAMEPAD_A && vk <= VK_GAMEPAD_RIGHT_THUMBSTICK_LEFT) &&
                       vk != VK_LBUTTON && vk != VK_RBUTTON && vk != VK_MBUTTON);
}
std::wstring hookIniPath() { return g_dir + L"\\ViceHook.ini"; }
void loadHookKeys() {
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

// ViceHook.ini [debug] perf_log=1 (0.3.4): timings in ViceHook.log every 10 s, from the first frame.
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
    WORD pad = padOk ? padButtonsRaw() : 0;
    uint8_t triggers = padOk ? padTriggersRaw() : 0;
    for (int vk = 1; vk < 255; vk++) {
        bool down;
        if (vk >= VK_GAMEPAD_A && vk <= VK_GAMEPAD_RIGHT_THUMBSTICK_LEFT) {
            down = false;
            for (auto& k : kPadKeys) if (k.vk == vk) down = (pad & k.bit) != 0;
            if (vk == VK_GAMEPAD_LEFT_TRIGGER) down = (triggers & 1) != 0;
            if (vk == VK_GAMEPAD_RIGHT_TRIGGER) down = (triggers & 2) != 0;
        } else {
            down = focus && keyDownRaw(vk);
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
        for (auto h : hs) h(vk, 1, scan, FALSE, alt, down ? FALSE : TRUE, down ? FALSE : TRUE);
    }
}

// Only while no script fiber runs: a dead script's fiber is deleted where it
// waits (its stack objects are not destroyed, as in Script Hook V).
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

void runScripts() {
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
        SwitchToFiber(s->fiber);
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

// The game thread's share, timed with perf_log: keys and pads (6b of Kerosene's performance plan), the plugins' scripts,
// and ViceHook's end of the frame (notifications, publishing the draw list). Logged every 10 s.
struct TickPerf {
    PerfStat keys, pads, scripts, end;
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

void onTick() {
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
    const double t1 = perf ? perfMs() : 0;
    runScripts();
    if (g_reload.exchange(false)) reloadPlugins();
    const double t2 = perf ? perfMs() : 0;
    traceTick();
    overlayToasts();
    inputEndFrame();
    overlayEndFrame();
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
};
std::vector<Plugin> g_plugins;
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

size_t loadPlugins() {
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((g_dir + L"\\*.asi").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) {
        vhLog("no .asi plugins in the ViceHook folder");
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
        if (!copies.empty()) {
            std::wstring copy = copies + L"\\" + fd.cFileName;
            if (CopyFileW(path.c_str(), copy.c_str(), FALSE)) path = copy;
        }
        // The mods folder (AddDllDirectory) stays on the search path for DLLs a plugin depends on.
        HMODULE m = LoadLibraryExW(path.c_str(), nullptr,
                                   LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        char name[MAX_PATH];
        WideCharToMultiByte(CP_UTF8, 0, fd.cFileName, -1, name, MAX_PATH, nullptr, nullptr);
        if (!m) {
            vhLog("plugin %s did not load (Windows error %lu)", name, GetLastError());
            continue;
        }
        MODULEINFO mi{};
        GetModuleInformation(GetCurrentProcess(), m, &mi, sizeof(mi));
        auto lo = reinterpret_cast<uintptr_t>(mi.lpBaseOfDll);
        g_plugins.push_back({m, lo, lo + mi.SizeOfImage});
        vhLog("plugin %s loaded", name);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return g_plugins.size();
}

// On the tick thread after the scripts ran, so no plugin code is running.
// A plugin's own threads, if it started any, are its business: they must end
// in its DllMain (DLL_PROCESS_DETACH).
void reloadPlugins() {
    size_t before = g_plugins.size();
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
    purgeDead();
    for (auto& p : g_plugins) FreeLibrary(p.module);
    g_plugins.clear();
    vhLog("plugins unloaded (%zu), loading them again", before);
    size_t after = loadPlugins();
    char msg[96];
    snprintf(msg, sizeof(msg), "Plugins reloaded: %zu unloaded, %zu loaded", before, after);
    showNotification(msg);
}

DWORD WINAPI start(void*) {
    loadHookKeys();
    loadDebug();
    for (int i = 0; !(g_base = findGameImage()); i++) {
        if (i == 6000) {
            vhLog("no game image (a module naming game_scarlett_master.pdb, or victory-image-* / darner-image-* / larp-image-*) "
                  "after 10 minutes: ViceHook stays off");
            return 0;
        }
        Sleep(100);
    }
    g_build = ntOf(g_base)->FileHeader.TimeDateStamp;
    vhLog("game image at %p (%ls), build %u%s", g_base, g_imageName, g_build,
          g_build == kKnownBuild ? " (Xbox Series 1.0.2.1)" : " (UNKNOWN build: natives bind by id, may still work)");
    vhLog("natives bound: %zu", scanNatives());
    indexTable();

    auto ped = g_natives.find(kPlayerPedId), frames = g_natives.find(kGetFrameCount),
         thread = g_natives.find(kThisThread);
    if (ped == g_natives.end() || frames == g_natives.end() || thread == g_natives.end()) {
        vhLog("PLAYER_PED_ID, GET_FRAME_COUNT or GET_ID_OF_THIS_THREAD missing: ViceHook stays off");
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
    vhLog("ready: %s opens the console, %s reloads the plugins (ViceHook.ini [keys] console_key, reload_key)",
          keyText(g_hookKeys[VH_KEY_CONSOLE]).c_str(), keyText(g_hookKeys[VH_KEY_RELOAD]).c_str());
    return 0;
}

}  // namespace

// ---------------------------------------------------------------------------
// Exports
// ---------------------------------------------------------------------------
void requestReload() { g_reload = true; }
bool nativeHooked(uint64_t id) { return id == kPlayerPedId; }

VH_API void scriptRegister(HMODULE module, void (*main)()) {
    std::lock_guard<std::mutex> lock(g_scriptsLock);
    g_pending.push_back(new Script{module, main});
    vhLog("script registered by module %p", module);
}

VH_API void scriptUnregister(HMODULE module) {
    std::lock_guard<std::mutex> lock(g_scriptsLock);
    for (auto s : g_scripts) if (s->module == module) s->dead = true;
    g_pending.erase(std::remove_if(g_pending.begin(), g_pending.end(), [&](Script* s) {
        if (s->module != module) return false;
        delete s;
        return true;
    }), g_pending.end());
}

VH_API void scriptWait(DWORD ms) {
    Script* s = g_current;
    if (!s || GetCurrentFiber() != s->fiber) return;  // not inside a script fiber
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

void warnOnce(uint64_t id, const char* what) {
    if (g_warned[id]) return;
    g_warned[id] = true;
    vhLog("native 0x%016llX: %s", static_cast<unsigned long long>(id), what);
}

int callHandler(void* handler, NativeContext* ctx) {
    __try {
        reinterpret_cast<Handler>(handler)(ctx);
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return static_cast<int>(GetExceptionCode());
    }
}
}  // namespace

VH_API void nativeInit(uint64_t id) {
    g_id = id;
    g_argc = 0;
}

VH_API void nativePush64(uint64_t cell) {
    if (g_argc < 32) g_args[g_argc++] = cell;
}

VH_API uint64_t* nativeCall() {
    memset(g_ret, 0, sizeof(g_ret));
    g_lastFault = 0;
    if (GetCurrentThreadId() != g_tickThread || !g_current) {
        warnOnce(g_id, "called outside a script fiber: refused");
        return g_ret;
    }
    auto it = g_natives.find(g_id);
    if (it == g_natives.end()) {
        warnOnce(g_id, "not in this game build");
        return g_ret;
    }
    NativeContext ctx{g_args, g_ret, g_argc, 4};
    if (int code = callHandler(it->second, &ctx)) {
        char msg[64];
        snprintf(msg, sizeof(msg), "faulted (0x%08X)", static_cast<unsigned>(code));
        warnOnce(g_id, msg);
        memset(g_ret, 0, sizeof(g_ret));
        g_lastFault = code;
    }
    return g_ret;
}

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
    if (which < 0 || which >= VH_KEY_COUNT || !hookKeyUsable(vk)) return FALSE;
    if (vk && g_hookKeys[1 - which] == vk) return FALSE;  // the console and the reload can't share a key
    const int was = g_hookKeys[which].exchange(vk);
    if (vk) g_keyWas[vk] = 1;  // the press that picked it (if it's still down) isn't one for the new job
    const std::wstring key(kHookKeyIni[which], kHookKeyIni[which] + strlen(kHookKeyIni[which]));
    const std::string text = keyText(vk);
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

VH_API uint32_t getGameVersion() { return g_build; }
VH_API uint32_t getHookVersion() { return kHookVersion; }
VH_API void logLine(const char* utf8) { vhLog("%s", utf8); }
VH_API void setPerfLog(BOOL on) {
    if (g_perfLog.exchange(on != FALSE) == (on != FALSE)) return;
    vhLog(on ? "perf: on (a plugin asked): the game thread's share and the overlay's repaints, every 10 s"
             : "perf: off (a plugin asked)");
}
VH_API void* getGameBase() { return g_base; }

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, void*) {
    if (reason != DLL_PROCESS_ATTACH) return TRUE;
    g_self = inst;
    DisableThreadLibraryCalls(inst);
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(inst, path, MAX_PATH);
    g_dir = path;
    g_dir.resize(g_dir.find_last_of(L"\\/"));
    g_log = _wfsopen((g_dir + L"\\ViceHook.log").c_str(), L"w", _SH_DENYNO);  // readable while the game runs
    vhLog("ViceHook %d.%d.%d", kHookVersion >> 16, (kHookVersion >> 8) & 0xFF, kHookVersion & 0xFF);
    if (HANDLE t = CreateThread(nullptr, 0, start, nullptr, 0, nullptr)) CloseHandle(t);
    return TRUE;
}
