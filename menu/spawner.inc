// Keep the full 64-bit model key. The generated SDK Hash alias drops its upper half.
uint64_t savedCar = 0;
void rememberCar() {
    if (!me().valid())
        return notify("Load a save first");
    Vehicle car = myVehicle();
    if (!car.valid())
        return notify("Get into a vehicle first");
    const auto key = vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, car);
    if (!key)
        return notify("Could not read the vehicle model");
    savedCar = key;
    notify("Vehicle model remembered for this session");
}
// Model names and key calculations from ACDevkit/Kerosene (MIT, Kerosene-LICENSE.txt).
#include "vehicle_catalog.inc"
bool autoPerformance = false;
Vehicle boosted{};
void resetPerformance() {
    if (boosted.valid() && ENTITY::DOES_ENTITY_EXIST(boosted)) {
        VEHICLE::MODIFY_VEHICLE_TOP_SPEED(boosted, 0.f);
        VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(boosted, 1.f);
    }
    boosted = {};
}
void updatePerformance(Ped p) {
    if (!autoPerformance)
        return;
    Vehicle v{};
    if (p.valid() && PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE)) {
        v = myVehicle();
        if (!v.valid() || VEHICLE::GET_PED_IN_VEHICLE_SEAT(v, -1) != p)
            v = {};
    }
    if (boosted != v) {
        resetPerformance();
        if (!v.valid())
            return;
        const auto key = vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, v);
        if (!roadModel(key))
            return;
        boosted = v;
        VEHICLE::MODIFY_VEHICLE_TOP_SPEED(v, 40.f);
    }
    if (boosted.valid())
        VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(boosted, 5.f);
}
void setPerformance(bool on) {
    if (!on) {
        resetPerformance();
        return notify("Auto boost off");
    }
    S.power = 0;
    updatePerformance(me());
    notify("Road cars: 5x power, +40% top speed while driving");
}

bool onFoot(Ped player) { return player.valid() && !PED::IS_PED_IN_ANY_VEHICLE(player, FALSE, FALSE, FALSE); }
// GTA VI managed vehicle list layout and no-key natives from ACDevkit/Kerosene
// (game.cpp, nokey.cpp, MIT, Kerosene-LICENSE.txt). Only touch our own spawns.
struct SpawnRecord {
    Vehicle car;
    float radius;
    ULONGLONG born;
    int retries = 0;
    bool started = false;
    unsigned trackerPass = 0;
};
std::vector<SpawnRecord> spawned;
// Factory presets can attach parts several frames after creation. Item IDs and
// remove-part native from Kerosene src/trackers.cpp (MIT). Preserve the preset.
void removeSpawnTracker(Vehicle car) {
    constexpr uint64_t removePart = 0xBAF45734DD937C4Eull;
    if (!nativeExists(removePart))
        return;
    for (uint32_t item : {0x8BC8BE8Du, 0x3A402C7Eu, 0xBCD8A25Fu, 0x6CFDDD3Eu, 0x2147F71Cu, 0x8C570222u})
        vh::invoke<void>(removePart, car, uint64_t(item));
}
void prepareKeys(Vehicle car) {
    VEHICLE::SET_VEHICLE_DOORS_LOCKED(car, 1);
    for (uint64_t id : {0xE0EF4FFB6A7C23C7ull, 0xEF7185CF3B34C7C6ull})
        if (nativeExists(id))
            vh::invoke<void>(id, car, FALSE);
}
void tickSpawned(Ped player) {
    if (spawned.empty() || !player.valid())
        return;
    const auto now = GetTickCount64();
    const Vehicle current = PED::IS_PED_IN_ANY_VEHICLE(player, FALSE, FALSE, FALSE) ? myVehicle() : Vehicle{};
    for (auto &s : spawned) {
        const auto age = now - s.born;
        bool retry = s.retries < 2 && age >= (s.retries ? 4000 : 1000);
        bool entering = !s.started && current == s.car;
        constexpr ULONGLONG passes[] = {250, 1500, 5000};
        unsigned next = s.trackerPass;
        while (next < 3 && age >= passes[next])
            ++next;
        const bool lateParts = next != s.trackerPass;
        if (!retry && !entering && !lateParts)
            continue;
        if (!ENTITY::DOES_ENTITY_EXIST(s.car)) {
            s.trackerPass = 3;
            s.retries = 2;
            continue;
        }
        if (lateParts) {
            removeSpawnTracker(s.car);
            s.trackerPass = next;
        }
        if (retry) {
            prepareKeys(s.car);
            s.retries = age >= 4000 ? 2 : 1;
        }
        if (entering && VEHICLE::GET_PED_IN_VEHICLE_SEAT(s.car, -1) == player) {
            if (!lateParts)
                removeSpawnTracker(s.car);
            if (!retry)
                prepareKeys(s.car);
            VEHICLE::SET_VEHICLE_ENGINE_ON(s.car, TRUE, TRUE, FALSE);
            s.started = true;
        }
    }
}
float clearanceRadius(uint64_t key, float fallback) {
    constexpr uint64_t dims = 0x2FAB58182347222Aull;
    if (key && nativeExists(dims)) {
        alignas(16) float lo[8]{}, hi[8]{};
        vh::invoke<void>(dims, key, reinterpret_cast<Any>(lo), reinterpret_cast<Any>(hi));
        if (hi[0] - lo[0] > .3f && hi[1] - lo[1] > .5f) {
            float r = std::hypot(fmaxf(fabsf(lo[0]), fabsf(hi[0])), fmaxf(fabsf(lo[1]), fabsf(hi[1])));
            if (r > 0 && r < 100)
                return r;
        }
    }
    for (const auto &m : catalog)
        if (m.key == key && m.distance > 10)
            return 11.f;
    return fallback;
}
bool nearbySnapshot(Ped player, std::vector<Vehicle> &result) {
    if (!nativeExists(0x05DEF27D30079634ull))
        return false;
    alignas(16) Any buf[8]{};
    PED::GET_PED_NEARBY_VEHICLES(player, reinterpret_cast<Any>(buf));
    Any header[5]{};
    if (!buf[0] ||
        !ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void *>(buf[0]), header, sizeof(header), nullptr) ||
        header[2] > 512)
        return false;
    result.resize(size_t(header[2]));
    if (result.empty())
        return true;
    return ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<void *>(buf[0] + sizeof(header)), result.data(),
                             result.size() * sizeof(Vehicle), nullptr) != 0;
}
bool spawnSpot(Ped player, Vector3 &pos, float heading, float distance, float radius) {
    struct Obstacle {
        Vector3 p;
        float r;
    };
    std::vector<Obstacle> obstacles;
    std::vector<Vehicle> traffic;
    bool snapshot = nearbySnapshot(player, traffic);
    if (!snapshot && !nativeExists(0xC9BAE7E4AD0BA2FCull))
        return false;
    for (auto i = spawned.begin(); i != spawned.end();) {
        if (!ENTITY::DOES_ENTITY_EXIST(i->car)) {
            i = spawned.erase(i);
            continue;
        }
        obstacles.push_back({ENTITY::GET_ENTITY_COORDS(i->car, FALSE), i->radius});
        ++i;
    }
    if (snapshot)
        for (auto v : traffic) {
            if (!v.valid() || !ENTITY::DOES_ENTITY_EXIST(v) || !ENTITY::IS_ENTITY_A_VEHICLE(v))
                continue;
            auto p = ENTITY::GET_ENTITY_COORDS(v, FALSE);
            auto key = vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, v);
            obstacles.push_back({p, clearanceRadius(key, 4.f)});
        }
    // VI reports headings in radians. A circumscribed disk covers rotated vehicles too.
    float sn = sinf(heading), cs = cosf(heading);
    float step = 2 * radius + 1.5f;
    float first = fmaxf(distance, radius + 2.f);
    for (int row : {1, 0, 2, -1})
        for (int col : {0, 1, -1, 2, -2}) {
            if (!row && !col)
                continue;
            float ahead = row == 2 ? first + step : row * first, side = col * step;
            if (std::hypot(ahead, side) > 45.f)
                continue;
            Vector3 p = pos;
            p.x += side * cs - ahead * sn;
            p.y += side * sn + ahead * cs;
            bool clear = true;
            for (auto &o : obstacles)
                if (fabsf(o.p.z - p.z) < 6.f && std::hypot(o.p.x - p.x, o.p.y - p.y) < radius + o.r + 1.f) {
                    clear = false;
                    break;
                }
            if (!clear)
                continue;
            if (!snapshot && VEHICLE::GET_CLOSEST_VEHICLE(p, radius + 6.f, 0, 70).valid())
                continue;
            pos = p;
            return true;
        }
    return false;
}

void spawnModel(uint64_t key, const std::string &name, float distance) {
    if (getGameVersion() != 1794606036 || !key)
        return notify("Unknown game build or model");
    Ped player = me();
    if (!onFoot(player))
        return notify("Stand on foot facing a clear space first");
    static ULONGLONG next = 0;
    if (GetTickCount64() < next)
        return notify("Wait a moment before spawning again");
    next = GetTickCount64() + 2000;
    notify("Loading " + name);
    const ULONGLONG deadline = GetTickCount64() + 5000;
    bool ready = false;
    do {
        vh::invoke<void>(0x9DB903CF05D701C5ull, key, FALSE);
        if (vh::invoke<uint64_t>(0x622A2E49ED7C4747ull, key) & 255) {
            ready = true;
            break;
        }
        blockGameInput(VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV);
        WAIT(0);
    } while (GetTickCount64() < deadline);
    auto release = [key] { vh::invoke<void>(0xD742B065B5269106ull, key); };
    if (!ready || me() != player || !onFoot(player)) {
        release();
        return notify(ready ? "Spawn cancelled" : "Model load timed out: " + name);
    }
    float heading = ENTITY::GET_ENTITY_HEADING(player);
    Vector3 pos = ENTITY::GET_ENTITY_COORDS(player, FALSE);
    if (!std::isfinite(heading) || !std::isfinite(pos.x) || !std::isfinite(pos.y) || !std::isfinite(pos.z)) {
        release();
        return notify("Position unavailable");
    }
    const float radius = clearanceRadius(key, distance > 10 ? 11.f : 3.5f);
    if (!spawnSpot(player, pos, heading, distance, radius)) {
        release();
        return notify("No clear vehicle spot. Move to an open area.");
    }
    Vehicle copy{};
    blockGameInput(VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV);
    const bool ok = spawnVehicle(key, pos, heading, &copy) && copy.valid();
    if (ok) {
        ENTITY::SET_ENTITY_VISIBLE(copy, TRUE);
        spawned.push_back({copy, radius, GetTickCount64()});
        removeSpawnTracker(copy);
        prepareKeys(copy);
    }
    release();
    next = GetTickCount64() + 2500;
    notify(ok ? "Spawned " + name : "Spawn failed: " + name);
}
void spawnCar() {
    if (!savedCar)
        return notify("Remember a vehicle first");
    spawnModel(savedCar, "saved vehicle", 9.f);
}
