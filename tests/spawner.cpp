// Offline simulation of game natives for the bundled spawner.
#include <set>
#include <string>
#include <vector>
#include <functional>
#include <cassert>
#include <cstring>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include "../sdk/inc/types.h"
typedef uint64_t ULONGLONG;
constexpr int VH_BLOCK_KEYBOARD = 1, VH_BLOCK_PAD_NAV = 2;
uint64_t timeMs = 0, currentKey = 0, loadedKey = 0, released = 0, created = 0;
bool loaded = true, driver = true;
Vehicle active{};
Ped me() { return {1, 1}; }
Vehicle myVehicle() { return active; }
struct {
    int power;
} S{};
void notify(std::string) {}
uint64_t GetTickCount64() { return timeMs; }
int getGameVersion() { return 1794606036; }
void blockGameInput(int) {}
void WAIT(int) { timeMs += 50; }
float speeds[8]{}, powers[8]{};
Any nearbyList[20]{};
Vector3 loc[20]{};
int keys[20]{}, locks[20]{}, starts[20]{}, serial = 2;
bool blocked = false, available = true;
float angle = 0;
bool partSupport = true;
std::set<Any> removed[20];
int partCalls[20]{};
bool nativeExists(Any id) { return partSupport || id != 0xBAF45734DD937C4Eull; }
int GetCurrentProcess() { return 1; }
bool ReadProcessMemory(int, void *src, void *dst, size_t n, void *) {
    memcpy(dst, src, n);
    return true;
}
namespace PED {
void GET_PED_NEARBY_VEHICLES(Ped, Any buf) { *(Any *)buf = available ? (Any)nearbyList : 0; }
bool IS_PED_IN_ANY_VEHICLE(Ped, int, int, int) { return active.valid(); }
} // namespace PED
namespace ENTITY {
bool IS_ENTITY_A_VEHICLE(Entity) { return true; }
bool DOES_ENTITY_EXIST(Entity v) { return v.valid(); }
float GET_ENTITY_HEADING(Ped) { return angle; }
Vector3 GET_ENTITY_COORDS(Ped v, int) { return loc[v.a]; }
void SET_ENTITY_VISIBLE(Entity, int) {}
} // namespace ENTITY
namespace VEHICLE {
void SET_VEHICLE_DOORS_LOCKED(Entity v, int state) {
    assert(state == 1);
    locks[v.a]++;
}
void SET_VEHICLE_ENGINE_ON(Entity v, int a, int b, int c) {
    assert(a && b && !c);
    starts[v.a]++;
}
Vehicle GET_CLOSEST_VEHICLE(Vector3, float, int, int) { return blocked ? Vehicle{2, 1} : Vehicle{}; }

void MODIFY_VEHICLE_TOP_SPEED(Entity v, float f) { speeds[v.a] = f; }
void SET_VEHICLE_CHEAT_POWER_INCREASE(Entity v, float f) { powers[v.a] = f; }
Ped GET_PED_IN_VEHICLE_SEAT(Vehicle, int) { return driver ? me() : Entity{}; }
} // namespace VEHICLE
namespace vh {
template <class T> T invoke(Any id, Vehicle v, Any item) {
    assert(id == 0xBAF45734DD937C4Eull);
    removed[v.a].insert(item);
    ++partCalls[v.a];
}
template <class T> T invoke(Any id, Vehicle v, int f) {
    assert(!f && (id == 0xE0EF4FFB6A7C23C7ull || id == 0xEF7185CF3B34C7C6ull));
    keys[v.a]++;
}
template <class T> T invoke(Any, Any, Any lo, Any hi) {
    ((float *)lo)[0] = -1;
    ((float *)hi)[0] = 1;
    ((float *)lo)[1] = -2;
    ((float *)hi)[1] = 2;
}

template <class T> T invoke(uint64_t, Vehicle) { return currentKey; }
template <class T> T invoke(uint64_t, uint64_t key, int) { loadedKey = key; }
template <class T> T invoke(uint64_t, uint64_t key) {
    if constexpr (std::is_void_v<T>) {
        released = key;
    } else {
        return loaded;
    }
}
} // namespace vh
bool spawnVehicle(uint64_t key, Vector3 pos, float, Vehicle *out) {
    assert(key == loadedKey);
    ++serial;
    loc[serial] = pos;
    *out = {Any(serial), 1};
    created = key;
    return true;
}
#include "../menu/spawner.inc"
int main() {
    std::set<std::string> groups;
    for (auto &model : catalog) {
        groups.insert(model.group);
        timeMs += 6000;
        created = 0;
        spawned.clear();
        serial = 2;
        spawnModel(model.key, model.name, model.distance);
        assert(loc[3].y >= 9 && created == model.key && released == created);
    }
    assert(groups.size() == 15);
    loaded = false;
    timeMs += 6000;
    created = 0;
    spawnModel(catalog[0].key, "test", 9);
    assert(!created && released == catalog[0].key);
    active = {2, 1};
    currentKey = modelKey("tempesta");
    autoPerformance = true;
    setPerformance(true);
    assert(speeds[2] == 40 && powers[2] == 5);
    active = {3, 1};
    updatePerformance(me());
    assert(speeds[2] == 0 && powers[2] == 1 && speeds[3] == 40);
    active = {};
    updatePerformance(me());
    assert(speeds[3] == 0 && powers[3] == 1);
    driver = false;
    active = {4, 1};
    updatePerformance(me());
    assert(speeds[4] == 0);
    driver = true;
    currentKey = modelKey("cargobob");
    updatePerformance(me());
    assert(speeds[4] == 0);
    currentKey = modelKey("banshee");
    updatePerformance(me());
    assert(speeds[4] == 40);
    autoPerformance = false;
    setPerformance(false);
    assert(speeds[4] == 0 && powers[4] == 1);
    spawned.clear();
    serial = 2;
    loaded = true;
    active = {};
    keys[3] = locks[3] = partCalls[3] = 0;
    removed[3].clear();
    nearbyList[2] = 1;
    nearbyList[5] = 2;
    nearbyList[6] = 1;
    loc[2] = {0, 9};
    auto run = []() {
        timeMs += 6000;
        created = 0;
        spawnModel(modelKey("dominator"), "Dominator", 9);
    };
    run();
    assert(created && fabs(loc[3].x) > 5 && locks[3] == 1 && keys[3] == 2);
    const std::set<Any> expected{0x8BC8BE8D, 0x3A402C7E, 0xBCD8A25F, 0x6CFDDD3E, 0x2147F71C, 0x8C570222};
    assert(removed[3] == expected && partCalls[3] == 6);
    timeMs += 250;
    tickSpawned(me());
    assert(partCalls[3] == 12);
    timeMs += 750;
    tickSpawned(me());
    assert(keys[3] == 4);
    timeMs += 500;
    tickSpawned(me());
    assert(partCalls[3] == 18);
    timeMs += 2500;
    tickSpawned(me());
    assert(keys[3] == 6);
    run();
    assert(created && fabs(loc[4].x - loc[3].x) > 5 && fabs(loc[4].x) > 5);
    active = {2, 1};
    tickSpawned(me());
    assert(!starts[2] && !keys[2] && !locks[2]);
    active = {3, 1};
    driver = false;
    tickSpawned(me());
    assert(!starts[3] && partCalls[3] == 24);
    driver = true;
    tickSpawned(me());
    tickSpawned(me());
    assert(starts[3] == 1 && !starts[4]);
    assert(partCalls[3] == 30 && partCalls[2] == 0);
    partSupport = false;
    removeSpawnTracker(active);
    assert(partCalls[3] == 30);
    partSupport = true;
    puts("PASS: tracker items, delayed passes, first driver, unrelated traffic, missing native");
    active = {};
    loc[2] = {100, 100};
    loc[3] = {100, 100};
    run();
    assert(loc[5].x == 0 && loc[5].y == 9);
    available = false;
    blocked = true;
    released = 0;
    run();
    assert(!created && released == modelKey("dominator"));
    blocked = false;
    angle = 1.57079633f;
    run();
    assert(created && fabs(loc[6].x + 9) < .01);
    puts("PASS: traffic, repeat, moved, blocked, radians, key retries, driver-only start, unrelated car");
    puts("PASS: 327 models, 15 groups, timeout, driver changes, exit, passenger, aircraft, toggle off");
}
