// Bone poses (pedBoneRotationSet, docs/PLUGINS.md): a ped's bone turned on top of its animation, every frame, until it
// is cleared or the plugins reload.
//
// Once per skeleton per frame the game builds the pose from the animation's output (P_POSE_PASS, build 1.0.2.1
// game+0x4DA5740: skeleton, animation output, the bones' places in it). For each bone it fetches the local pose
// (P_POSE_LOCAL, game+0x4DA5A80, a leaf: out, output, places, the bone's record in the skeleton data) and then turns
// it into the object pose from the parent's, parents first. Both are hooked: the pass says which skeleton is being
// built (on that thread), and the fetch turns the local rotation of a bone that has a rotation set, so the bones under
// it follow. A pose entry is 48 bytes: rotation quaternion (x, y, z, w), position, scale.
//
// The skeleton of a ped: its entity (P_ENTITY_REF, a 16-byte reference to the entity) and the entity's skeleton
// (P_SKELETON, game+0x4E258A0). The skeleton holds its parts' bone data at +0x18 (one pointer per part, the count at
// +0x14); a part's bone count is the u16 at +0x6C and its bone records (0x50 bytes each) start at +0x28. A bone's
// index, as GET_PED_BONE_INDEX gives it, counts the bones of the parts before its own.
#define VICEHOOK_BUILDING
#include "../sdk/inc/main.h"
#include "core.h"

#include <MinHook.h>
#include <intrin.h>
#include <windows.h>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>

namespace {

constexpr int kMaxBones = 64;
constexpr uint64_t kGetPedBoneIndex = 0x41A551CEC0BD72F7ull;

struct Turn {
    std::atomic<bool> on{false};
    std::atomic<const void*> skeleton{nullptr};  // resolved on the game's thread each frame
    std::atomic<const void*> record{nullptr};
    float q[4] = {0, 0, 0, 1};                   // written only while `on` is false
    Entity ped{};
    int tag = 0;
};
Turn g_turns[kMaxBones];
std::atomic<int> g_used{0};  // slots that are on: the hooks do nothing while it is 0
std::mutex g_lock;           // the script side
bool g_hooked = false;
ULONGLONG g_hookTried = 0;

using PassFn = void(__fastcall*)(void* skeleton, void* output, void* places);
using LocalFn = void(__fastcall*)(float* out, const void* output, const uint16_t* places, const float* record);
PassFn g_pass = nullptr;
LocalFn g_local = nullptr;
thread_local const void* t_skeleton = nullptr;

void __fastcall hkPass(void* skeleton, void* output, void* places) {
    if (!g_used.load(std::memory_order_relaxed)) return g_pass(skeleton, output, places);
    t_skeleton = skeleton;
    g_pass(skeleton, output, places);
    t_skeleton = nullptr;
}

// A times B (rotate by B in A's frame), quaternions as x, y, z, w.
void mul(const float* a, const float* b, float* o) {
    o[0] = a[3] * b[0] + a[0] * b[3] + a[1] * b[2] - a[2] * b[1];
    o[1] = a[3] * b[1] - a[0] * b[2] + a[1] * b[3] + a[2] * b[0];
    o[2] = a[3] * b[2] + a[0] * b[1] - a[1] * b[0] + a[2] * b[3];
    o[3] = a[3] * b[3] - a[0] * b[0] - a[1] * b[1] - a[2] * b[2];
}

void __fastcall hkLocal(float* out, const void* output, const uint16_t* places, const float* record) {
    g_local(out, output, places, record);
    const void* skel = t_skeleton;
    if (!skel) return;
    for (Turn& t : g_turns) {
        if (!t.on.load(std::memory_order_acquire) || t.record.load(std::memory_order_relaxed) != record ||
            t.skeleton.load(std::memory_order_relaxed) != skel)
            continue;
        float q[4];
        mul(out, t.q, q);
        memcpy(out, q, sizeof(q));
    }
}

// The pass calls the fetch once (build 1.0.2.1 at pass+0x251: E8 rel32). MinHook can't hook the fetch itself (its
// second instruction is AVX, which MinHook's decoder doesn't know), so that call is pointed at a stub of ours instead:
// a 12-byte absolute jump to hkLocal, in memory within 2 GB of the call. Unpatched on nothing: the stub stays for good.
constexpr size_t kFetchCall = 0x251;

uint8_t* stubNear(uint8_t* at) {
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    const uintptr_t step = si.dwAllocationGranularity;
    for (uintptr_t a = (reinterpret_cast<uintptr_t>(at) & ~(step - 1)) - step, n = 0; n < 0x7000; a -= step, n++)
        if (void* p = VirtualAlloc(reinterpret_cast<void*>(a), si.dwPageSize, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE))
            return static_cast<uint8_t*>(p);
    return nullptr;
}

bool pointCall(uint8_t* call, void* target, void* to) {
    if (call[0] != 0xE8 || call + 5 + *reinterpret_cast<int32_t*>(call + 1) != target) return false;
    uint8_t* stub = stubNear(call);
    if (!stub) return false;
    const int64_t rel = stub - (call + 5);
    if (rel != static_cast<int32_t>(rel)) return VirtualFree(stub, 0, MEM_RELEASE), false;
    stub[0] = 0x48, stub[1] = 0xB8;  // mov rax, imm64; jmp rax
    memcpy(stub + 2, &to, 8);
    stub[10] = 0xFF, stub[11] = 0xE0;
    FlushInstructionCache(GetCurrentProcess(), stub, 12);
    DWORD old;
    if (!VirtualProtect(call, 5, PAGE_EXECUTE_READWRITE, &old)) return false;
    // the four bytes in one aligned 8-byte store, so a thread running the pass sees the old call or the new one
    auto* q = reinterpret_cast<volatile int64_t*>(reinterpret_cast<uintptr_t>(call + 1) & ~uintptr_t(7));
    const size_t off = (call + 1) - reinterpret_cast<uint8_t*>(const_cast<int64_t*>(q));
    if (off > 4) return VirtualProtect(call, 5, old, &old), false;
    int64_t was = *q, now = was;
    const int32_t r32 = static_cast<int32_t>(rel);
    memcpy(reinterpret_cast<uint8_t*>(&now) + off, &r32, 4);
    _InterlockedCompareExchange64(q, now, was);
    VirtualProtect(call, 5, old, &old);
    FlushInstructionCache(GetCurrentProcess(), call, 5);
    return true;
}

bool ensureHooks() {
    if (g_hooked) return true;
    if (!patternNeed({P_POSE_PASS, P_POSE_LOCAL}).empty() || stoodDown()) return false;
    const ULONGLONG now = GetTickCount64();
    if (g_hookTried && now - g_hookTried < 5000) return false;  // MinHook may not run yet: tried again later
    g_hookTried = now;
    auto* pass = pattern(P_POSE_PASS).at;
    void* local = pattern(P_POSE_LOCAL).at;
    g_local = reinterpret_cast<LocalFn>(local);
    MH_STATUS s = MH_CreateHook(pass, reinterpret_cast<void*>(&hkPass), reinterpret_cast<void**>(&g_pass));
    if (s == MH_OK) s = MH_EnableHook(pass);
    if (s != MH_OK) {
        MH_RemoveHook(pass);
        vhLog("bone poses: hooking the pose pass failed (%s)", MH_StatusToString(s));
        return false;
    }
    // MinHook moved the pass's first bytes; the call sits further in, untouched
    if (!pointCall(pass + kFetchCall, local, reinterpret_cast<void*>(&hkLocal))) {
        MH_DisableHook(pass);
        MH_RemoveHook(pass);
        vhLog("bone poses: the pass's call of the pose fetch isn't where it was in build 1.0.2.1 (+0x%zX)", kFetchCall);
        return false;
    }
    g_hooked = true;
    vhLog("bone poses: ready");
    return true;
}

bool readable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mi{};
    if (!p || !VirtualQuery(p, &mi, sizeof(mi)) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return false;
    return static_cast<const char*>(p) + n <= static_cast<const char*>(mi.BaseAddress) + mi.RegionSize;
}

// The ped's skeleton and the record of its bone TAG, or false (no such ped, no skeleton, no such bone). Script thread.
bool resolve(const Entity& ped, int tag, const void** skeleton, const void** record) {
    using RefFn = void*(__fastcall*)(const Entity*);
    using SkelFn = void*(__fastcall*)(void*);
    void* entity = reinterpret_cast<RefFn>(pattern(P_ENTITY_REF).at)(&ped);
    if (!entity) return false;
    auto* skel = static_cast<const uint8_t*>(reinterpret_cast<SkelFn>(pattern(P_SKELETON).at)(entity));
    if (!skel || !readable(skel, 0x1E0)) return false;
    nativeInit(kGetPedBoneIndex);
    nativePush64(ped.a), nativePush64(ped.b), nativePush64(static_cast<uint64_t>(static_cast<int64_t>(tag)));
    int index = static_cast<int>(*nativeCall());
    if (index < 0) return false;
    const int parts = *reinterpret_cast<const int*>(skel + 0x14);
    for (int p = 0; p < parts && p < 8; p++) {
        auto* part = *reinterpret_cast<const uint8_t* const*>(skel + 0x18 + p * 8);
        if (!readable(part, 0x70)) return false;
        const int count = *reinterpret_cast<const uint16_t*>(part + 0x6C);
        if (index < count) {
            *skeleton = skel;
            *record = *reinterpret_cast<const uint8_t* const*>(part + 0x28) + static_cast<size_t>(index) * 0x50;
            return true;
        }
        index -= count;
    }
    return false;
}

void quatFromDegrees(float x, float y, float z, float* q) {  // X, then Y, then Z, about the bone's own axes
    const float k = 3.14159265f / 360.f;
    const float cx = std::cos(x * k), sx = std::sin(x * k), cy = std::cos(y * k), sy = std::sin(y * k);
    const float cz = std::cos(z * k), sz = std::sin(z * k);
    const float qx[4] = {sx, 0, 0, cx}, qy[4] = {0, sy, 0, cy}, qz[4] = {0, 0, sz, cz};
    float t[4];
    mul(qx, qy, t);
    mul(t, qz, q);
}

void recount() {
    int n = 0;
    for (Turn& t : g_turns) n += t.on.load();
    g_used = n;
}

}  // namespace

// Each frame on the game's thread: a ped's skeleton can change (a new model, a ped gone), so it is found again.
void bonePosesTick() {
    if (!g_used.load(std::memory_order_relaxed)) return;
    std::lock_guard<std::mutex> lock(g_lock);
    for (Turn& t : g_turns) {
        if (!t.on.load()) continue;
        const void *skel = nullptr, *record = nullptr;
        if (!resolve(t.ped, t.tag, &skel, &record)) skel = record = nullptr;  // the ped is gone: nothing matches
        t.skeleton = skel;
        t.record = record;
    }
}

void bonePosesDrop() {
    std::lock_guard<std::mutex> lock(g_lock);
    for (Turn& t : g_turns) t.on = false;
    g_used = 0;
}

VH_API BOOL pedBoneRotationSet(Ped ped, int boneTag, float x, float y, float z) {
    if (!onScriptThread()) return FALSE;
    if (std::string off = patternNeed({P_ENTITY_REF, P_SKELETON, P_POSE_PASS, P_POSE_LOCAL}); !off.empty())
        return vhLog("pedBoneRotationSet: %s", off.c_str()), FALSE;
    if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) return FALSE;
    const void *skel = nullptr, *record = nullptr;
    if (!resolve(ped, boneTag, &skel, &record)) return vhLog("pedBoneRotationSet: no ped, skeleton or bone 0x%X", boneTag), FALSE;
    if (!ensureHooks()) return FALSE;
    std::lock_guard<std::mutex> lock(g_lock);
    Turn* slot = nullptr;
    for (Turn& t : g_turns)
        if (t.on && t.ped == ped && t.tag == boneTag) slot = &t;
    for (Turn& t : g_turns)
        if (!slot && !t.on) slot = &t;
    if (!slot) return vhLog("pedBoneRotationSet: %d bones are turned already, the most", kMaxBones), FALSE;
    slot->on.store(false, std::memory_order_release);  // the hooks skip it while its rotation changes
    quatFromDegrees(x, y, z, slot->q);
    slot->ped = ped, slot->tag = boneTag;
    slot->skeleton = skel, slot->record = record;
    slot->on.store(true, std::memory_order_release);
    recount();
    return TRUE;
}

VH_API void pedBoneRotationClear(Ped ped, int boneTag) {
    std::lock_guard<std::mutex> lock(g_lock);
    for (Turn& t : g_turns)
        if (t.on && t.ped == ped && (boneTag == 0 || t.tag == boneTag)) t.on = false;
    recount();
}
