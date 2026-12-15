// Input: ViceHook's own view of the keyboard and pads, and keeping them from
// the game while a plugin asks (blockGameInput).
//
// VIctory and darner feed the game's pad from GetAsyncKeyState (keyboard
// bindings) and XInputGetState (Xbox pads, and whatever DS4Windows or Steam
// shows as one). larp reads controllers through SDL 3 instead
// (SDL_GetGamepadButton / SDL_GetGamepadAxis), PlayStation pads included,
// which XInput never sees. ViceHook reads both and merges them, so a pad the
// game sees reaches plugins whatever the layer. While blocked, those answer
// "nothing pressed" (all keys; the pad's d-pad, A / cross and B / circle) to
// every caller but ViceHook, which calls the originals.
#define VICEHOOK_BUILDING
#include <windows.h>
#include <xinput.h>

#include <atomic>
#include <cstdlib>
#include <cstring>

#include "MinHook.h"
#include "core.h"
#include "../sdk/inc/main.h"

static_assert(sizeof(VhPad) == sizeof(XINPUT_GAMEPAD), "VhPad has XINPUT_GAMEPAD's layout");

namespace {

using KeyFn = SHORT(WINAPI*)(int);
using PadFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
KeyFn g_key = GetAsyncKeyState;  // the original once hooked
PadFn g_pad;                     // the original XInputGetState, or null without XInput

std::atomic<uint32_t> g_block;
std::atomic<ULONGLONG> g_blockAt;
uint32_t g_blockNext;  // asked during the current tick
std::atomic<uint64_t> g_keyBlock[4];  // blockGameKey: one bit per virtual key, for this tick
uint64_t g_keyBlockNext[4];

constexpr WORD kPadNav = XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_DPAD_LEFT |
                         XINPUT_GAMEPAD_DPAD_RIGHT | XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B;

bool blocked(uint32_t what) {
    // A block lapses when ticks stop (pause menu, loading): never strand the player.
    return (g_block.load(std::memory_order_relaxed) & what) && GetTickCount64() - g_blockAt.load() < 500;
}

bool keyBlocked(int vk) {
    return vk > 0 && vk < 256 && (g_keyBlock[vk >> 6].load(std::memory_order_relaxed) >> (vk & 63) & 1) &&
           GetTickCount64() - g_blockAt.load() < 500;
}

SHORT WINAPI hkKey(int vk) { return blocked(VH_BLOCK_KEYBOARD) || keyBlocked(vk) ? 0 : g_key(vk); }

DWORD WINAPI hkPad(DWORD slot, XINPUT_STATE* state) {
    DWORD r = g_pad(slot, state);
    if (r == ERROR_SUCCESS && state && blocked(VH_BLOCK_PAD_NAV)) state->Gamepad.wButtons &= ~kPadNav;
    return r;
}

// The original is stored before the hook goes live: the layer's own threads may call the target (larp polls
// SDL_GetGamepadButton all the time) the moment it is enabled, and the detour calls through *original.
template <typename F>
bool hook(void* target, void* detour, F* original) {
    if (!target) return false;
    void* tramp = nullptr;
    if (MH_CreateHook(target, detour, &tramp) != MH_OK) return false;
    F before = *original;
    *original = reinterpret_cast<F>(tramp);
    if (MH_EnableHook(target) != MH_OK) {
        *original = before;
        MH_RemoveHook(target);
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// SDL 3, when the layer has it loaded (larp and its forks, Nerr: bin\SDL3.dll).
// ViceHook makes no SDL calls of its own. Every SDL gamepad call takes SDL's
// joystick lock, and the layer's input thread can hold that lock for a long
// time: under Nerr, while a Bluetooth DualSense dropped ("read failed"), a read
// from the script thread waited on it, the game's frame waited on the script
// thread, and the title's watchdog ended the game 20 s later. So ViceHook hooks
// the two functions the layer reads its pads with, SDL_GetGamepadButton and
// SDL_GetGamepadAxis, keeps what the layer read, and plugins get each pad as the
// layer last saw it. A pad the layer stops reading (unplugged, SDL shut down) is
// left out after kSdlStaleMs. Without SDL3.dll (VIctory, darner) none of this runs.
// ---------------------------------------------------------------------------
enum : int { kSdlSouth, kSdlEast, kSdlWest, kSdlNorth, kSdlBack, kSdlGuide, kSdlStart, kSdlLeftStick,
             kSdlRightStick, kSdlLeftShoulder, kSdlRightShoulder, kSdlUp, kSdlDown, kSdlLeft, kSdlRight };
enum : int { kSdlLeftX, kSdlLeftY, kSdlRightX, kSdlRightY, kSdlLeftTrigger, kSdlRightTrigger, kSdlAxes };
const struct { int sdl; WORD bit; } kSdlButtons[] = {
    {kSdlSouth, XINPUT_GAMEPAD_A},       {kSdlEast, XINPUT_GAMEPAD_B},
    {kSdlWest, XINPUT_GAMEPAD_X},        {kSdlNorth, XINPUT_GAMEPAD_Y},
    {kSdlBack, XINPUT_GAMEPAD_BACK},     {kSdlStart, XINPUT_GAMEPAD_START},
    {kSdlLeftStick, XINPUT_GAMEPAD_LEFT_THUMB}, {kSdlRightStick, XINPUT_GAMEPAD_RIGHT_THUMB},
    {kSdlLeftShoulder, XINPUT_GAMEPAD_LEFT_SHOULDER}, {kSdlRightShoulder, XINPUT_GAMEPAD_RIGHT_SHOULDER},
    {kSdlUp, XINPUT_GAMEPAD_DPAD_UP},    {kSdlDown, XINPUT_GAMEPAD_DPAD_DOWN},
    {kSdlLeft, XINPUT_GAMEPAD_DPAD_LEFT}, {kSdlRight, XINPUT_GAMEPAD_DPAD_RIGHT},
};

using SdlButtonFn = bool(__cdecl*)(void*, int);
using SdlAxisFn = int16_t(__cdecl*)(void*, int);
SdlButtonFn g_sdlButton;  // the originals' trampolines, called only from the detours (the layer's threads)
SdlAxisFn g_sdlAxis;
HMODULE g_sdlMod;      // the SDL3.dll hooked; another handle (the layer reloaded SDL) is hooked again
void* g_sdlTarget[2];  // the hooked SDL_GetGamepadButton, SDL_GetGamepadAxis
ULONGLONG g_sdlLook;   // next look for SDL3.dll

// What the layer last read from each of its pads. Written by the layer's threads (in the detours), read by the
// script thread: atomics only, no lock, so neither side can ever wait on the other.
constexpr int kSdlMax = 8;
constexpr ULONGLONG kSdlStaleMs = 1000;    // not read for this long: left out
constexpr ULONGLONG kSdlReuseMs = 5000;    // not read for this long: the slot can take another pad
struct SdlSeen {
    std::atomic<void*> pad;
    std::atomic<uint32_t> buttons;  // bit b: SDL button b down
    std::atomic<int16_t> axes[kSdlAxes];
    std::atomic<ULONGLONG> at;  // GetTickCount64 of the layer's last read
};
SdlSeen g_sdlSeen[kSdlMax];  // static storage: all zero at start
bool g_sdlLive[kSdlMax];     // script thread only: for the log

SdlSeen* sdlSlot(void* pad, ULONGLONG now) {
    if (!pad) return nullptr;
    for (auto& s : g_sdlSeen)
        if (s.pad.load(std::memory_order_relaxed) == pad) return &s;
    for (auto& s : g_sdlSeen) {  // a new pad: an empty slot, or one no pad was read through for a while
        void* old = s.pad.load(std::memory_order_relaxed);
        ULONGLONG at = s.at.load(std::memory_order_relaxed);
        if (old && (at >= now || now - at < kSdlReuseMs)) continue;
        if (!s.pad.compare_exchange_strong(old, pad)) continue;
        s.buttons.store(0, std::memory_order_relaxed);
        for (auto& a : s.axes) a.store(0, std::memory_order_relaxed);
        return &s;
    }
    return nullptr;  // more than kSdlMax pads: the rest still reach the game, just not plugins
}

bool sdlNav(int b) { return b == kSdlSouth || b == kSdlEast || (b >= kSdlUp && b <= kSdlRight); }

bool __cdecl hkSdlButton(void* pad, int b) {
    bool down = g_sdlButton(pad, b);
    if (b >= 0 && b < 32) {
        ULONGLONG now = GetTickCount64();
        if (SdlSeen* s = sdlSlot(pad, now)) {
            if (down) s->buttons.fetch_or(1u << b, std::memory_order_relaxed);
            else s->buttons.fetch_and(~(1u << b), std::memory_order_relaxed);
            s->at.store(now, std::memory_order_relaxed);
        }
    }
    return down && sdlNav(b) && blocked(VH_BLOCK_PAD_NAV) ? false : down;
}

int16_t __cdecl hkSdlAxis(void* pad, int a) {
    int16_t v = g_sdlAxis(pad, a);
    if (a >= 0 && a < kSdlAxes) {
        ULONGLONG now = GetTickCount64();
        if (SdlSeen* s = sdlSlot(pad, now)) {
            s->axes[a].store(v, std::memory_order_relaxed);
            s->at.store(now, std::memory_order_relaxed);
        }
    }
    return v;
}

// Looks for SDL3.dll and hooks it; no SDL function is called. Looked for again every 2 s, so an SDL3.dll the layer
// loads again later (another handle) is hooked again.
void sdlFind(ULONGLONG now) {
    if (now < g_sdlLook) return;
    g_sdlLook = now + 2000;
    HMODULE m = GetModuleHandleW(L"SDL3.dll");
    if (!m || m == g_sdlMod) return;
    g_sdlMod = m;
    void* button = reinterpret_cast<void*>(GetProcAddress(m, "SDL_GetGamepadButton"));
    void* axis = reinterpret_cast<void*>(GetProcAddress(m, "SDL_GetGamepadAxis"));
    // MinHook still holds the old hooks. One at the same address is dropped first (it writes back the original
    // bytes, which a fresh copy already has); one elsewhere is left alone, as its memory is no longer SDL's.
    for (int i = 0; i < 2; i++)
        if (g_sdlTarget[i] && g_sdlTarget[i] == (i ? axis : button)) MH_RemoveHook(g_sdlTarget[i]);
    g_sdlTarget[0] = g_sdlTarget[1] = nullptr;
    if (!button) {
        vhLog("input: SDL3.dll is loaded but lacks SDL_GetGamepadButton: its pads are not read");
        return;
    }
    if (!hook(button, reinterpret_cast<void*>(&hkSdlButton), &g_sdlButton)) {
        vhLog("input: SDL_GetGamepadButton not hooked: the layer's SDL pads are not read and cannot be blocked");
        return;
    }
    g_sdlTarget[0] = button;
    bool sticks = axis && hook(axis, reinterpret_cast<void*>(&hkSdlAxis), &g_sdlAxis);
    if (sticks) g_sdlTarget[1] = axis;
    vhLog("input: SDL 3 loaded by the layer: the pads it reads are read too, from its own reads%s",
          sticks ? "" : " (SDL_GetGamepadAxis not hooked: no sticks or triggers from them)");
}

SHORT flipY(int16_t v) { return static_cast<SHORT>(v == -32768 ? 32767 : -v); }  // SDL: down positive; XInput: up
BYTE trigger(int16_t v) { return static_cast<BYTE>(v <= 0 ? 0 : v >> 7); }        // 0..32767 to 0..255

// ---------------------------------------------------------------------------
// Every pad, merged: buttons ORed, triggers and each stick from the pad that
// pushes it furthest. Polling an empty XInput slot is slow (about a
// millisecond), so empty slots are only looked at again every two seconds,
// and not all in the same frame.
// ---------------------------------------------------------------------------
XINPUT_STATE g_padState[XUSER_MAX_COUNT];
bool g_padOn[XUSER_MAX_COUNT];
ULONGLONG g_padRetry[XUSER_MAX_COUNT];
ULONGLONG g_padPolled;
XINPUT_GAMEPAD g_merged;
bool g_anyPad;

void stickInto(SHORT& x, SHORT& y, SHORT nx, SHORT ny) {
    if (std::abs(int(nx)) + std::abs(int(ny)) > std::abs(int(x)) + std::abs(int(y))) x = nx, y = ny;
}

void merge(const XINPUT_GAMEPAD& g) {
    g_anyPad = true;
    g_merged.wButtons |= g.wButtons;
    if (g.bLeftTrigger > g_merged.bLeftTrigger) g_merged.bLeftTrigger = g.bLeftTrigger;
    if (g.bRightTrigger > g_merged.bRightTrigger) g_merged.bRightTrigger = g.bRightTrigger;
    stickInto(g_merged.sThumbLX, g_merged.sThumbLY, g.sThumbLX, g.sThumbLY);
    stickInto(g_merged.sThumbRX, g_merged.sThumbRY, g.sThumbRX, g.sThumbRY);
}

PerfStat g_padPerf;  // script thread (perf_log)
void pollPadsNow(ULONGLONG now);

void pollPads() {
    ULONGLONG now = GetTickCount64();
    if (now == g_padPolled) return;
    g_padPolled = now;
    if (!g_perfLog.load(std::memory_order_relaxed)) return pollPadsNow(now);
    const double t = perfMs();
    pollPadsNow(now);
    g_padPerf.add(perfMs() - t);
}

void pollPadsNow(ULONGLONG now) {
    g_merged = {};
    g_anyPad = false;
    // An empty slot is asked again 2 s later. Slots that came up empty in the same frame are spread half a second
    // apart: they all go empty together, and asked together they cost one frame about 4 ms every 2 s, a hitch on a
    // steady beat for anyone with no Xbox pad (Kerosene issue #119). After that each keeps its own 2 s beat, so no
    // frame pays for more than one.
    ULONGLONG spread = 0;
    if (g_pad)
        for (DWORD i = 0; i < XUSER_MAX_COUNT; i++) {
            if (!g_padOn[i] && now < g_padRetry[i]) continue;
            g_padOn[i] = g_pad(i, &g_padState[i]) == ERROR_SUCCESS;
            if (!g_padOn[i]) {
                g_padRetry[i] = now + 2000 + spread;
                spread += 500;
            } else {
                merge(g_padState[i].Gamepad);
            }
        }
    sdlFind(now);
    for (int i = 0; i < kSdlMax; i++) {
        SdlSeen& s = g_sdlSeen[i];
        ULONGLONG at = s.at.load(std::memory_order_relaxed);
        bool live = s.pad.load(std::memory_order_relaxed) && (at >= now || now - at < kSdlStaleMs);
        if (live != g_sdlLive[i]) {
            g_sdlLive[i] = live;
            vhLog(live ? "input: SDL pad %d: the layer reads it" : "input: SDL pad %d: the layer stopped reading it", i + 1);
        }
        if (!live) continue;
        uint32_t bits = s.buttons.load(std::memory_order_relaxed);
        XINPUT_GAMEPAD g{};
        for (auto& b : kSdlButtons)
            if (bits & (1u << b.sdl)) g.wButtons |= b.bit;
        g.sThumbLX = s.axes[kSdlLeftX].load(std::memory_order_relaxed);
        g.sThumbLY = flipY(s.axes[kSdlLeftY].load(std::memory_order_relaxed));
        g.sThumbRX = s.axes[kSdlRightX].load(std::memory_order_relaxed);
        g.sThumbRY = flipY(s.axes[kSdlRightY].load(std::memory_order_relaxed));
        g.bLeftTrigger = trigger(s.axes[kSdlLeftTrigger].load(std::memory_order_relaxed));
        g.bRightTrigger = trigger(s.axes[kSdlRightTrigger].load(std::memory_order_relaxed));
        merge(g);
    }
}

}  // namespace

void inputStart() {
    if (!hook(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetAsyncKeyState")),
              reinterpret_cast<void*>(&hkKey), &g_key))
        vhLog("input: GetAsyncKeyState not hooked, blockGameInput cannot block the keyboard");
    HMODULE x = GetModuleHandleW(L"xinput1_4.dll");
    if (!x) x = LoadLibraryW(L"xinput1_4.dll");
    void* get = x ? reinterpret_cast<void*>(GetProcAddress(x, "XInputGetState")) : nullptr;
    if (!hook(get, reinterpret_cast<void*>(&hkPad), &g_pad)) {
        g_pad = reinterpret_cast<PadFn>(get);
        vhLog("input: XInputGetState %s", get ? "not hooked, pads cannot be blocked" : "missing, no XInput pads");
    }
    sdlFind(GetTickCount64());
}

bool keyDownRaw(int vk) { return g_key(vk) < 0; }

// selftest.exe: the key reader the hook calls through, so blocking is checked with a key held and no key pressed.
void inputKeySourceForTest(SHORT(WINAPI* fn)(int)) { g_key = fn; }

WORD padButtonsRaw() {
    pollPads();
    return g_merged.wButtons;
}

uint8_t padTriggersRaw() {
    pollPads();
    uint8_t t = 0;
    if (g_merged.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) t |= 1;
    if (g_merged.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) t |= 2;
    return t;
}

PerfStat inputPerfTake() {
    PerfStat p = g_padPerf;
    g_padPerf = PerfStat();
    return p;
}

void inputEndFrame() {
    g_block = g_blockNext;
    for (int i = 0; i < 4; i++) g_keyBlock[i] = g_keyBlockNext[i], g_keyBlockNext[i] = 0;
    g_blockAt = GetTickCount64();
    g_blockNext = 0;
}

VH_API void blockGameInput(uint32_t what) { g_blockNext |= what; }

VH_API void blockGameKey(int vk) {
    if (vk > 0 && vk < 256) g_keyBlockNext[vk >> 6] |= 1ull << (vk & 63);
}

VH_API BOOL getPadState(VhPad* out) {
    if (!out) return FALSE;
    pollPads();
    memcpy(out, &g_merged, sizeof(*out));
    return g_anyPad ? TRUE : FALSE;
}
