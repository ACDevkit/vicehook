// Original story workout calls, 1.0.2.1 only. Narrow, optional Kerosene extension.
// Calling convention and idle timing researched by modpapi/ScriptHook-VI
// (docs/TRAINER.md). Workout signatures from LeonidaPedia's Game Modes listing.
// No plugin-provided program, method, callback, return buffer or raw arguments.
#define VICEHOOK_BUILDING
#include "core.h"
#include "../sdk/inc/main.h"
#include "MinHook.h"
#include <cstring>

namespace workout {
namespace {
constexpr uint32_t kBuild = 1794606036, kStory = 0x5B5EEFFE, kGameModes = 0x17CA1D94;
constexpr uint32_t kStoryCall = 0x3DE1F10;
constexpr uint64_t kTierTable = 0x55413AD8FBD994C2ull;
struct Route {
    uint32_t actor, tag, type, classHash, stateType;
    uint32_t workouts[2], promotion[2], removeTimer, scheduleTimer, update;
};
constexpr Route routes[] = {
    {0x072B3FF4, 0x25350E5C, 4469, 0x7A9B51BD, 3921, {0x266424, 0x266C90}, {0x223169, 0x223B24}, 0x126A01, 0x126BA7, 0x263EC7},
    {0xD058819F, 0xB3634B85, 2973, 0x5C7B3A7A,  782, {0x2581F3, 0x258A5F}, {0x1F7F86, 0x1F8941}, 0x0BC8E7, 0x0BCA8D, 0x255C96},
};
struct Request {
    const Route* route;
    uintptr_t owner, state, program, tls, heap;
    uint32_t track, tier;
    uint64_t profile[3];
    bool lower = false;
};
struct Method { uint32_t offset, reserved; uintptr_t module; };
using StoryCall = int64_t (*)(uintptr_t, const void*, uint32_t, const void*, void*, uint32_t);
StoryCall original = nullptr;
thread_local uintptr_t outer = 0;
thread_local Request queued{};
thread_local bool completing = false;
std::atomic<bool> available{false};

template<class T> T field(uintptr_t p, size_t offset) {
    T t;
    std::memcpy(&t, reinterpret_cast<const void*>(p + offset), sizeof t);
    return t;
}
uintptr_t ptr(uintptr_t p, size_t offset) { return field<uintptr_t>(p, offset); }
uint32_t word(uintptr_t p, size_t offset) { return field<uint32_t>(p, offset); }

// The VM uses different concrete implementations for Jason and Lucia. Verify
// the real story import, the two classes and the character-specific method pair.
bool matches(uintptr_t vm, const Request& job) {
    const auto& route = *job.route;
    const auto root = ptr(vm, 0x20);
    if (!root || word(root, 0x10) != kStory || word(root, 0x144) < 4) return false;
    const auto entry = ptr(root, 0x148) + 3 * 24;
    const auto mod = job.program;
    if (!mod || ptr(entry, 0) != mod || word(entry, 8) != kGameModes ||
        word(mod, 0x10) != kGameModes || word(mod, 0xF8) != 3071533 || word(mod, 0x2C) != 6234) return false;
    const auto types = ptr(mod, 0x30);
    const auto type = ptr(job.owner, 0);
    if (type != types + 136 * route.type || ptr(type, 0x50) != mod || word(type, 0x18) != route.classHash ||
        ptr(job.state, 0) != types + 136 * route.stateType || word(job.owner, 12) != route.actor ||
        word(job.owner, 20) != route.tag || ptr(job.owner, 0x50) != job.state || word(job.owner, 0x58) ||
        word(job.state, 8) != route.actor || word(job.state, job.track ? 40 : 28) != job.tier) return false;
    const auto methods = ptr(type, 0x58);
    if (ptr(methods, 26 * 8) != route.workouts[0] || ptr(methods, 27 * 8) != route.workouts[1]) return false;
    const auto code = ptr(mod, 0xE8);
    if (job.lower) {
        // Slot 18 is the character's periodic maintenance callback. The game
        // pauses decay while a mission holds the character or the timers.
        constexpr uint8_t schedule[] = {0x37,0xab,0x01,0x03,0x8b,0xed,0xc6,0x06};
        constexpr uint8_t update[] = {0xd6,0x96,0xe0,0x13,0xa7,0xb6,0x89,0x82};
        if (word(job.owner, 0x5C) || ptr(methods, 18 * 8) != route.update ||
            std::memcmp(reinterpret_cast<void*>(code + route.scheduleTimer), schedule, 8) ||
            std::memcmp(reinterpret_cast<void*>(code + route.update), update, 8)) return false;
    }
    constexpr uint8_t enter[2][8] = {{0xd6,0x96,0x11,0x7d,0xa7,0xb6,0xe8,0x21},
                                      {0xd6,0x96,0x11,0x63,0xa7,0xb6,0xe8,0x21}};
    constexpr uint8_t remove[] = {0x37,0xab,0x80,0x03,0x8b,0xed,0xc6,0x06};
    return std::memcmp(reinterpret_cast<void*>(code + route.promotion[job.track]), enter[job.track], 8) == 0 &&
           std::memcmp(reinterpret_cast<void*>(code + route.removeTimer), remove, 8) == 0;
}

bool idle(uintptr_t vm) {
    return field<uint8_t>(vm, 0x10) == 2 && word(vm, 0x60) == 0 && ptr(vm, 0x48) + 56 == ptr(vm, 0x40) &&
           ptr(vm, 0x90) == ptr(vm, 0x80) && ptr(vm, 0x88) >= ptr(vm, 0x90) + 512 &&
           ptr(vm, 0x78) >= ptr(vm, 0x70) + 4096 && ptr(vm, 0x58) >= ptr(vm, 0x40) + 12 * 56;
}

// The game owns the training schedule. Save the selected track's timer so
// a refused expiry does not leave a future penalty queued.
struct Timer { uint32_t kind = 0, date = 0; bool found = false; };

bool trainingTimer(const Request& job, Timer& saved) {
    const auto list = ptr(job.state, 0x70);
    if (!list) return false;
    const auto array = ptr(list, 8);
    if (!array) return false;
    const auto count = word(list, 16), capacity = word(array, 8);
    if (!capacity || capacity > 64 || count > capacity) return false;
    for (uint32_t i = 0; i < count; ++i) {
        const auto entry = array + 0x28 + i * 8;
        const auto kind = word(entry, 4);
        if (kind != 1 - job.track && kind != 3 + job.track) continue;
        if (saved.found) return false;
        saved = {kind, word(entry, 0), true};
    }
    return saved.found || count < capacity;
}

bool timer(uintptr_t vm, const Request& job, uint32_t kind, uint32_t date, bool remove) {
    Method method{remove ? job.route->removeTimer : job.route->scheduleTimer, 0, job.program};
    const uint64_t args[] = {job.owner, kind, date};
    uint64_t added = 0; // schedule returns 0 when replacing an existing timer
    *reinterpret_cast<uint8_t*>(vm + 0x10) = 1;
    original(vm, &method, remove ? 2 : 3, args, &added, remove ? 0 : 1);
    return idle(vm) && ptr(job.owner, 0x50) == job.state;
}

// Each normal expiry spends one workout credit. With none left, the same
// callback drops one tier, grants its loss effects and schedules maintenance.
// Never advance the world clock or set a tier, progress counter or attribute.
bool lowerOne(uintptr_t vm, const Request& job) {
    const uint32_t decay = 1 - job.track;
    const size_t level = job.track ? 40 : 28;
    Method update{job.route->update, 0, job.program};
    const uint64_t receiver = job.owner;
    for (int pass = 0; pass < 4; ++pass) {
        const uint32_t credits = word(job.state, level + 8);
        Timer saved;
        if (credits > 3 || !matches(vm, job) || !trainingTimer(job, saved)) return false;
        if (saved.found && saved.kind != decay && !timer(vm, job, saved.kind, 0, true)) return false;
        if (!timer(vm, job, decay, 0, false)) return false;
        *reinterpret_cast<uint8_t*>(vm + 0x10) = 1;
        original(vm, &update, 1, &receiver, nullptr, 0);
        if (!idle(vm) || ptr(job.owner, 0x50) != job.state) return false;
        const auto actual = word(job.state, level);
        if (actual != job.tier) return actual + 1 == job.tier;
        if (credits && word(job.state, level + 8) == credits - 1) continue;
        // No progress. Only undo the requested timer if it is still ours.
        Timer pending;
        if (trainingTimer(job, pending) && pending.found && pending.kind == decay && !pending.date) {
            if (!timer(vm, job, decay, 0, true)) return false;
            if (saved.found) timer(vm, job, saved.kind, saved.date, false);
        }
        return false;
    }
    return false;
}

// Both promotions take the live physique receiver and its CURRENT 24-byte
// tuning record by value. The game decides the new level, status and rewards.
bool settle(uintptr_t vm, const Request& job) {
    if (ptr(job.tls, 5232) != job.heap || !idle(vm) || !matches(vm, job)) return false;
    if (job.lower) return lowerOne(vm, job);
    Method promote{job.route->promotion[job.track], 0, job.program};
    const uint64_t args[] = {job.owner, job.profile[0], job.profile[1], job.profile[2]};
    auto& status = *reinterpret_cast<uint8_t*>(vm + 0x10);
    status = 1;
    original(vm, &promote, 4, args, nullptr, 0);
    if (!idle(vm) || ptr(job.owner, 0x50) != job.state ||
        word(job.state, job.track ? 40 : 28) != job.tier + 1) return false;

    // Normal exercise clears the old maintenance reminder before promotion.
    // Do it only after an accepted change so a refused promotion loses nothing.
    return timer(vm, job, 1 - job.track, 0, true);
}

void finish(uintptr_t vm, const Request& job) {
    bool accepted = false;
    __try {
        accepted = settle(vm, job);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        available.store(false);
        vhLog("workout: VM exception, disabled for this session");
    }
    vhLog("workout: %s %s %s from %u, original script accepted=%d", job.route == &routes[0] ? "Jason" : "Lucia",
          job.track ? "cardio" : "strength", job.lower ? "loss" : "gain", job.tier + 1, int(accepted));
}

// A ViceHook menu tick runs during a native call, when the interpreter is
// already executing. Consume a request only after that same outer call returns.
// The request never outlives this job and never keeps a pointer to plugin code.
int64_t storyTick(uintptr_t vm, const void* fn, uint32_t n, const void* args, void* out, uint32_t results) {
    if (outer || !available.load(std::memory_order_relaxed)) return original(vm, fn, n, args, out, results);
    outer = vm;
    const auto result = original(vm, fn, n, args, out, results);
    if (queued.route) {
        const Request job = queued;
        queued = {};
        completing = true;
        finish(vm, job);
        completing = false;
    }
    outer = 0;
    return result;
}
}  // namespace

bool inProgress() { return completing; }

void install() {
    if (getGameVersion() != kBuild || !nativeHandler(kTierTable)) return;
    auto* target = gameBase() + kStoryCall;
    const uint8_t signature[] = {0x41,0x57,0x41,0x56,0x41,0x54,0x56,0x57,0x55,0x53,0x48,0x83,0xec,0x30,0x48,0x8b};
    if (std::memcmp(target, signature, sizeof signature) ||
        MH_CreateHook(target, reinterpret_cast<void*>(storyTick), reinterpret_cast<void**>(&original)) != MH_OK ||
        MH_EnableHook(target) != MH_OK) {
        vhLog("workout: original story callbacks unavailable");
        return;
    }
    available.store(true);
    vhLog("workout: original story callbacks ready");
}

// Only accepts the two story characters and a single step from a normal tier.
// The menu cannot supply an arbitrary destination or edit the resulting stats.
static int requestStep(uintptr_t owner, uint32_t actor, uint32_t track, uint32_t tier, bool lower) {
    if (!available.load() || !outer || completing || queued.route || !t_ours || track > 1 ||
        tier > 3 || (lower ? tier == 0 : tier == 3) ||
        owner < 0x100000000ull || owner >= 0x200000000ull || (owner & 7)) return 0;
    const Route* route = actor == routes[0].actor ? &routes[0] : actor == routes[1].actor ? &routes[1] : nullptr;
    if (!route) return 0;
    __try {
        // Stay on the same story VM and its original allocation heap. A
        // different worker or a nested callback cannot service a request.
        const auto tls = reinterpret_cast<uintptr_t>(vhGameBlock());
        if (!tls || ptr(tls, 0x1478) != outer || !ptr(tls, 5232) || word(tls, 5208) > 2) return 0;
        Request job{route, owner, ptr(owner, 0x50), ptr(ptr(owner, 0), 0x50), tls, ptr(tls, 5232), track, tier, {}, lower};
        if (!matches(outer, job)) return 0;
        uint64_t ok = 0;
        nativeInit(kTierTable);
        nativePush64(actor);
        nativePush64(track ? 0 : 1);
        nativePush64(tier);
        nativePush64(reinterpret_cast<uintptr_t>(&ok));
        const auto tuning = nativeCall()[0];
        if (!(ok & 255) || !tuning) return 0;
        std::memcpy(job.profile, reinterpret_cast<const void*>(tuning), sizeof job.profile);
        if (lower) {
            if (!word(tuning, 4) || word(tuning, 20) > 2) return 0;
        } else if (word(tuning, 8) != 30 * (tier + 1) || word(tuning, 20) > 1) return 0;
        queued = job;
        return 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return 0; }
}

VH_API int requestStoryWorkout(uintptr_t owner, uint32_t actor, uint32_t track, uint32_t tier) {
    return requestStep(owner, actor, track, tier, false);
}

VH_API int requestStoryWorkoutLoss(uintptr_t owner, uint32_t actor, uint32_t track, uint32_t tier) {
    return requestStep(owner, actor, track, tier, true);
}
}  // namespace workout
