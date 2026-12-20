// W20: the peds the game dresses itself (pedsDressed, the ped_dressed event). A ped waits for its look on one of an
// asset's four waiting lists, f(asset, ped), whichever way the dressing comes: the appearance request (a script's, or
// a plugin's outfitApply) and the engine's own paths that make peds and stream them in (seen in game 2026-12-19:
// w20dbg-eb7fa5d, all four used by peds streamed in at a street; w20-ab3b1b0, a spawned ped that never went through
// the request). The four list adds are hooked the first time pedsDressed is called; ViceHook's own outfitApply is left
// out. A ped's look saved with outfitSave and put back with outfitApply comes back piece for piece (w20dbg-24dae8d:
// the same 26 pieces before and after).
//
// The request function is read out of the apply-outfit native's handler (_0x33E80177B03DA5B6), not a fixed address:
// handler -> body (vmovaps [rcx], xmm0; call), body -> the shared apply (xor r9d, r9d; vzeroupper; call), the shared
// apply -> the request (mov rdx, rax; vzeroupper; call), the request -> its list add (mov rcx, rsi; mov rdx, rdi; mov
// r8d, r15d; call), which picks one of the four lists by the flags (three jne and a jmp, each to a function that starts
// push r15; push r14; push rsi; push rdi; push rbx; sub rsp, 0x20; test rdx, rdx). Build 1.0.2.1: handler +0x3E82A30,
// body +0x3EB8F90, apply +0x19E4E60, request +0x2778520, list add +0x2778A40, the lists +0xF9ECF0, +0xF9EE00,
// +0xF9EEF0, +0xF9F000. A build where they changed says "unavailable".
#define VICEHOOK_BUILDING
#include "../sdk/inc/main.h"
#include "core.h"

#include <MinHook.h>
#include <windows.h>
#include <cstring>
#include <map>
#include <mutex>
#include <set>
#include <vector>

namespace {
constexpr uint64_t kApplyItemToPed = 0x33E80177B03DA5B6ull;
using ListFn = uint64_t(__fastcall*)(uint64_t, uint64_t, uint64_t, uint64_t);
ListFn g_list[4];
int g_state;  // 0 not tried, 1 hooked, -1 unavailable
std::mutex g_lock;
std::set<uint64_t> g_pending;          // ped objects the game asked to dress since the last tick
std::vector<Entity> g_dressed;         // those of the last tick, as handles
std::map<uint64_t, ULONGLONG> g_own;  // ped objects ViceHook's outfitApply dressed, until when they're left out
// The list add of an outfitApply can come after the apply returns (w20-78ee0cf: the ped showed up again), so a ped
// ViceHook dressed is left out for a short while after, not only during the call.
constexpr ULONGLONG kOwnMs = 3000;

uint8_t* rel32(uint8_t* insn, int len) { return insn + len + *reinterpret_cast<int32_t*>(insn + len - 4); }
uint8_t* find(uint8_t* from, size_t n, const char* lit, size_t len) {
    for (size_t i = 0; from && i + len <= n; i++)
        if (!memcmp(from + i, lit, len)) return from + i;
    return nullptr;
}
#define FIND(from, n, lit) find(from, n, lit, sizeof(lit) - 1)

// a list add: (asset, ped)
template <int I>
uint64_t __fastcall hkList(uint64_t asset, uint64_t ped, uint64_t c, uint64_t d) {
    if (ped) {
        std::lock_guard<std::mutex> l(g_lock);
        auto own = g_own.find(ped);
        const bool mine = own != g_own.end() && GetTickCount64() < own->second;
        if (!mine && g_pending.size() < 4096) g_pending.insert(ped);
    }
    return g_list[I](asset, ped, c, d);
}
void* const kHooks[4] = {(void*)&hkList<0>, (void*)&hkList<1>, (void*)&hkList<2>, (void*)&hkList<3>};

bool decode(uint8_t* lists[4], const char** why) {
    uint8_t* h = static_cast<uint8_t*>(nativeHandler(kApplyItemToPed));
    if (!h) return *why = "the apply-outfit native is not there", false;
    uint8_t* p = FIND(h, 0x80, "\xC5\xF8\x29\x01\xE8");  // vmovaps [rcx], xmm0; call body
    if (!p) return *why = "the apply-outfit native's handler has changed", false;
    uint8_t* body = rel32(p + 4, 5);
    p = FIND(body, 0x100, "\x45\x31\xC9\xC5\xF8\x77\xE8");  // xor r9d, r9d; vzeroupper; call the shared apply
    if (!p) return *why = "the apply-outfit body has changed", false;
    uint8_t* apply = rel32(p + 6, 5);
    p = FIND(apply, 0x80, "\x48\x89\xC2\xC5\xF8\x77\xE8");  // mov rdx, rax; vzeroupper; call the request
    if (!p) return *why = "the shared apply has changed", false;
    uint8_t* request = rel32(p + 6, 5);
    p = FIND(request, 0x200, "\x48\x89\xF1\x48\x89\xFA\x45\x89\xF8\xE8");  // mov rcx, rsi; mov rdx, rdi; mov r8d, r15d; call
    if (!p) return *why = "the appearance request has changed", false;
    uint8_t* add = rel32(p + 9, 5);
    // three jne (0F 85 rel32) and a jmp (E9 rel32), in that order, within the list add's first 0x30 bytes
    int n = 0;
    for (uint8_t* q = add; q < add + 0x30 && n < 4; q++) {
        if (q[0] == 0x0F && q[1] == 0x85 && n < 3) lists[n++] = rel32(q, 6), q += 5;
        else if (q[0] == 0xE9 && n == 3) lists[n++] = rel32(q, 5);
    }
    static const uint8_t kStart[] = {0x41, 0x57, 0x41, 0x56, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x85, 0xD2};
    for (int i = 0; i < 4; i++)
        if (i >= n || memcmp(lists[i], kStart, sizeof(kStart))) return *why = "the waiting-list adds have changed", false;
    return true;
}

bool ready() {
    if (g_state) return g_state > 0;
    const char* why = "";
    uint8_t* lists[4] = {};
    bool ok = patternNeed({P_ENTITY_HANDLE}).empty() ? decode(lists, &why) : (why = "the entity handle function is not found", false);
    int hooked = 0;
    for (int i = 0; ok && i < 4; i++, hooked++) {
        MH_STATUS s = MH_CreateHook(lists[i], kHooks[i], reinterpret_cast<void**>(&g_list[i]));
        if (s == MH_OK) s = MH_EnableHook(lists[i]);
        if (s != MH_OK) MH_RemoveHook(lists[i]), why = MH_StatusToString(s), ok = false;
    }
    if (!ok)  // all four or none
        for (int i = 0; i < hooked; i++) MH_DisableHook(lists[i]), MH_RemoveHook(lists[i]);
    g_state = ok ? 1 : -1;
    vhLog(g_state > 0 ? "pedsDressed: watching the game's appearance requests" : "pedsDressed: unavailable: %s", why);
    return g_state > 0;
}

bool handleOf(uint64_t obj, Entity* out) {
    alignas(16) uint64_t h[2] = {};
    __try {
        reinterpret_cast<void (*)(uint64_t, uint64_t*, int)>(pattern(P_ENTITY_HANDLE).at)(obj, h, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    for (uint64_t c : h)
        if (c == 0 || c == ~0ull || static_cast<uint32_t>(c) == 0xFFFFFFFFu || (c >> 32) == 0xFFFFFFFFu) return false;
    out->a = h[0], out->b = h[1];
    return true;
}
}  // namespace

// Around ViceHook's own outfitApply of PED: its dressing is left out from now until a short while after.
void pedDressOwn(uint64_t pedA, uint64_t pedB) {
    const Entity ped{pedA, pedB};
    if (!pattern(P_ENTITY_REF).at) return;
    const uint64_t obj = reinterpret_cast<uint64_t (*)(const Entity*)>(pattern(P_ENTITY_REF).at)(&ped);
    if (!obj) return;
    std::lock_guard<std::mutex> l(g_lock);
    const ULONGLONG now = GetTickCount64();
    for (auto it = g_own.begin(); it != g_own.end();) it = it->second < now ? g_own.erase(it) : std::next(it);
    g_own[obj] = now + kOwnMs;
}

// Each frame on the game's thread: the peds asked for last frame become handles, and ped_dressed says how many.
void pedDressTick() {
    if (g_state <= 0) return;
    std::set<uint64_t> pending;
    {
        std::lock_guard<std::mutex> l(g_lock);
        pending.swap(g_pending);
    }
    std::vector<Entity> peds;
    for (uint64_t p : pending) {
        Entity e{};
        if (handleOf(p, &e)) peds.push_back(e);
    }
    {
        std::lock_guard<std::mutex> l(g_lock);
        g_dressed.swap(peds);
    }
    if (!g_dressed.empty()) {
        char json[48];
        snprintf(json, sizeof(json), "{\"count\":%zu}", g_dressed.size());
        eventEmit("ped_dressed", json);
    }
}

// The peds the game dressed itself during the last frame, into OUT (at most CAP): their count, or -1 when this build
// can't tell. The first call starts watching, so it gives 0 until the next frame.
VH_API int pedsDressed(Ped* out, int cap) {
    if (cap < 0 || (cap && !out) || !ready()) return -1;
    std::lock_guard<std::mutex> l(g_lock);
    const int n = static_cast<int>(g_dressed.size());
    for (int i = 0; i < n && i < cap; i++) out[i] = g_dressed[i];
    return n;
}
