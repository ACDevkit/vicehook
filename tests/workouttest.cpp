// Offline contract tests. Synthetic actors and VM only, no game code runs.
#include "../src/workout.cpp"
#include <cassert>
#include <cstdio>
#include <vector>

thread_local bool t_ours = true;
static uint8_t tls[5400];
uint8_t* vhGameBlock() { return tls; }
void vhLog(const char*, ...) {}
void* nativeHandler(uint64_t) { return nullptr; }
uint8_t* gameBase() { return nullptr; }
VH_API uint32_t getGameVersion() { return 1794606036; }

using namespace workout;
static int n;
static uint64_t cells[4], result;
static uint32_t tuning[6];
static uint32_t track, source;
static const Route* lead;
static uintptr_t owner, state, module;
static bool refused, changeActor, noData;
static bool dropping, locked;
static int dispatches, cleanup;

VH_API void nativeInit(uint64_t hash) { assert(hash == kTierTable); n = 0; }
VH_API void nativePush64(uint64_t c) { assert(n < 4); cells[n++] = c; }
VH_API uint64_t* nativeCall() {
    assert(n == 4 && cells[0] == lead->actor && cells[1] == 1 - track && cells[2] == source);
    *reinterpret_cast<uint64_t*>(cells[3]) = !noData;
    tuning[2] = 30 * (source + 1);
    tuning[1] = source ? 0x1234u : 0u;
    tuning[5] = source == 3 ? 2u : source ? 0u : 1u;
    result = uintptr_t(tuning);
    return &result;
}

template<typename T> static void put(uintptr_t p, size_t off, T t) { std::memcpy(reinterpret_cast<void*>(p+off), &t, sizeof t); }

static int64_t host(uintptr_t vm, const void* fn, uint32_t count, const void* p, void* out, uint32_t retc) {
    if (!fn) {
        put(vm, 0x10, uint8_t(1));
        assert(!requestStoryWorkout(owner, 13, track, source));
        assert(!requestStoryWorkout(owner, lead->actor, 2, source));
        assert(!requestStoryWorkout(owner, lead->actor, track, 3));
        assert(!requestStoryWorkoutLoss(owner, lead->actor, track, 0));
        auto request = dropping ? requestStoryWorkoutLoss : requestStoryWorkout;
        assert(request(owner, lead->actor, track, source) == int(!noData && !locked));
        assert(!request(owner, lead->actor, track, source));
        assert(!dispatches && !cleanup);
        if (changeActor) put(owner, 0x58, uint32_t(1));
    } else {
        const auto* args = static_cast<const uint64_t*>(p);
        assert(inProgress() && ptr(uintptr_t(fn), 8) == module && args[0] == owner);
        if (dropping) {
            const auto list = state + 0x100;
            const auto event = state + 0x200 + 0x30;
            if (count == 1) {
                assert(word(uintptr_t(fn),0) == lead->update && !retc);
                assert(word(event,4) == 1 - track && word(event,0) == 0 && word(list,16) == 2);
                ++dispatches;
                if (!refused) {
                    const int offset = track ? 40 : 28;
                    const auto credits = word(state,offset + 8);
                    put(state,offset + 8,credits ? credits - 1 : 2);
                    if (!credits) put(state,offset,source - 1);
                    put(event,0,6000u);
                }
            } else if (count == 2) {
                assert(word(uintptr_t(fn),0) == lead->removeTimer && word(event,4) == args[1]);
                put(list,16,1u);
            } else {
                assert(count == 3 && word(uintptr_t(fn),0) == lead->scheduleTimer && out && retc == 1);
                *static_cast<uint64_t*>(out) = word(list,16) == 1;
                put(list,16,2u);
                put(event,0,uint32_t(args[2]));
                put(event,4,uint32_t(args[1]));
            }
        } else if (count == 4) {
            assert(!dispatches++ && !cleanup && word(uintptr_t(fn),0) == lead->promotion[track]);
            assert(!std::memcmp(args+1, tuning, 24));
            if (!refused) put(state, track ? 40 : 28, source + 1);
        } else {
            assert(count == 2 && !cleanup++ && dispatches == 1 && !refused);
            assert(word(uintptr_t(fn),0) == lead->removeTimer && args[1] == 1-track);
        }
    }
    put(vm, 0x10, uint8_t(2));
    return 21;
}

int main() {
    std::vector<uint64_t> heap(700000);
    const auto vm = uintptr_t(heap.data()), root = vm+0x400, imports = root+0x400;
    module = imports+0x100;
    const auto types = module+0x400, code = types+0x100000, methods = code+0x300000;
    owner = uintptr_t(VirtualAlloc(reinterpret_cast<void*>(0x120000000ull),0x4000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    assert(owner);
    state = owner+0x200;
    put(vm,0x20,root);
    put(vm,0x40,vm+0x1000);
    put(vm,0x48,vm+0x1000-56);
    put(vm,0x58,vm+0x2000);
    put(vm,0x70,vm+0x2000); put(vm,0x78,vm+0x4000);
    put(vm,0x80,vm+0x5000); put(vm,0x88,vm+0x5400); put(vm,0x90,vm+0x5000);
    put(root,16,kStory);
    put(root,0x144,4u); put(root,0x148,imports);
    put(imports,72,module); put(imports,80,kGameModes);
    put(module,16,kGameModes); put(module,0xF8,3071533u); put(module,44,6234u);
    put(module,48,types); put(module,232,code);
    put(uintptr_t(tls),0x1478,vm); put(uintptr_t(tls),5232,vm+0x4400); put(uintptr_t(tls),5208,2u);
    original = host;
    available = true;
    int cases = 0;
    for (const auto& route : routes) {
        lead = &route;
        auto type = types + 136 * lead->type;
        put(owner,0,type); put(owner,12,lead->actor); put(owner,20,lead->tag); put(owner,80,state);
        put(state,0,types + 136 * lead->stateType); put(state,8,lead->actor);
        put(type,24,lead->classHash); put(type,80,module); put(type,88,methods);
        put(methods,18*8,uint64_t(lead->update));
        put(code,lead->update,0x8289B6A713E096D6ull);
        put(code,lead->scheduleTimer,0x06C6ED8B0301AB37ull);
        put(methods,26*8,uint64_t(lead->workouts[0])); put(methods,27*8,uint64_t(lead->workouts[1]));
        put(code,lead->removeTimer,0x06C6ED8B0380AB37ull);
        for (track=0;track<2;++track) {
            dropping=locked=false;
            put(code,lead->promotion[track],track?0x21E8B6A7631196D6ull:0x21E8B6A77D1196D6ull);
            for (source=0;source<3;++source) for (int scenario=0;scenario<4;++scenario) {
                refused = scenario == 1; changeActor = scenario == 2; noData = scenario == 3;
                put(owner,88,0u); put(state,track ? 40 : 28, source);
                dispatches=cleanup=0;
                assert(storyTick(vm,nullptr,0,nullptr,nullptr,0) == 21);
                assert(dispatches == int(!changeActor && !noData) && cleanup == int(!scenario));
                assert(!outer && !queued.route && !inProgress());
                ++cases;
            }
            dropping=true;
            put(state,0x70,state+0x100);
            put(state+0x100,8,state+0x200);
            put(state+0x200,8,11u);
            const auto other = state + 0x228, event = other + 8;
            for (source=1;source<=3;++source) for (unsigned credits=0;credits<=3;++credits)
            for (int scenario=0;scenario<6;++scenario) {
                refused=scenario==1; changeActor=scenario==2; noData=scenario==3; locked=scenario==4;
                const uint32_t type = scenario==5 ? 1-track : 3+track;
                put(owner,88,0u); put(owner,92,uint32_t(locked));
                put(state+0x100,16,2u);
                put(other,0,5000u); put(other,4,track);
                put(event,0,4000u); put(event,4,type);
                const int slot = track ? 40 : 28;
                put(state,slot,source); put(state,slot+8,credits);
                put(state,track ? 28 : 40,1u);
                dispatches=cleanup=0;
                assert(storyTick(vm,nullptr,0,nullptr,nullptr,0)==21);
                const bool success = !scenario || scenario==5;
                assert(dispatches==(success ? int(credits+1) : int(refused)));
                assert(word(state,slot)==source-success && word(state,slot+8)==(success ? 2u : credits));
                assert(word(state,track ? 28 : 40)==1 && word(other,0)==5000 && word(other,4)==track);
                assert(word(state+0x100,16)==2 && word(event,4)==(success ? 1-track : type));
                assert(word(event,0)==(success ? 6000u : 4000u));
                ++cases;
            }
            put(owner,92,0u);
        }
    }
    assert(VirtualFree(reinterpret_cast<void*>(owner),0,MEM_RELEASE));
    std::printf("Story workout adapter: %d offline cases passed\n",cases);
}
