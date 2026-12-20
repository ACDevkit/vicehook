// W21: one vehicle's handling values, not its model's (docs/PLUGINS.md). A vehicle's handling component points at its
// model's handling data, which every vehicle of the model shares (vehiclehandling.zmt's block _0x6FDD2F18, 0xF8
// bytes; seen in game 2026-12-19, w21dbg-12bfb10 and w21dbg-a28bbb6). A value set on one vehicle gives that vehicle a
// copy of the data to point at, so the others keep the model's. A reload points every vehicle back at the model's.
//
// Nothing is a fixed address: GET_VEHICLE_ESTIMATED_MAX_SPEED's handler (_0x6EAD60F401AD0CBB) reads the vehicle's
// handling the same way, so its code gives the functions and offsets (build 1.0.2.1: body +0x4AABD90; entity ->
// object +0xD35050; object+0x9C the component id; has it +0x42E6B0; the component +0x5056860; component+0x18 the
// handling data; component+0x8C a multiplier on the data's +0x9C, the top speed). A build where they changed says
// "unavailable".
//
// The mass (VH_HANDLING_MASS) isn't in that data: it sits in the car's own physics, component+0x8 -> +0x38 -> +0x22C,
// with its inverse 0x10 further (seen in game 2026-12-19: w21dbg-a28bbb6 found 1565 there for a banshee; w21dbg-cf2be39
// and w21dbg-f1765dc showed that a mass written there changes how the car is pushed and pulls away, and that the game
// puts its own back about 3.5 s into a drive). Those offsets aren't read out of code, so a write needs mass and inverse
// to match first (their product 1), else the mass is "unavailable" for that car. A set mass is written again each frame.
// The speed cap (VH_HANDLING_SPEED_CAP) is in the same physics, +0x244: 150 m/s on every car read so far; held at 8 on
// one banshee it drove at 8.00 m/s at most against the other's 14.8 (w21dbg-67fe8e4). It's read only where the mass
// reads right, and it's held each frame the same way. So is the turn cap (VH_HANDLING_TURN_CAP), +0x248: 2 pi rad/s
// on a banshee; at 0.5 the player at 12 m/s with the stick full left turned it 26 and 30 degrees in 1 s, the other
// 82 and 75 (w21dbg-e90a0c3).
#define VICEHOOK_BUILDING
#include "../sdk/inc/main.h"
#include "core.h"

#include <windows.h>
#include <cmath>
#include <cstring>
#include <map>
#include <mutex>

namespace {
constexpr uint64_t kMaxSpeed = 0x6EAD60F401AD0CBBull;
constexpr size_t kSize = 0xF8;  // one model's handling data

// The fields of the data, as vehiclehandling.zmt names them (by hash, the file's only names) and where each sits:
// the file's own order, 4 bytes each, the floats from +0x14 to +0xA8 (build 1.0.2.1).
struct Field {
    uint32_t hash;
    uint8_t at;
};
constexpr Field kFields[] = {
    {0x6F4437AB, 0x14}, {0x50FEE6C4, 0x18}, {0x91EB9D8B, 0x1C}, {0x837AB9C8, 0x20}, {0xCDB4D0B9, 0x24}, {0x0D90486E, 0x28},
    {0x90B105F5, 0x2C}, {0xDA10417C, 0x30}, {0x3E403B3C, 0x34}, {0x33C2204F, 0x38}, {0x116E4545, 0x3C}, {0x94F73490, 0x40},
    {0xA09AA589, 0x44}, {0xF4825837, 0x48}, {0xE3474432, 0x4C}, {0x630D3AB6, 0x50}, {0xCD3A36A5, 0x54}, {0x45B3E19E, 0x58},
    {0x138D6563, 0x5C}, {0x50A21068, 0x60}, {0xF3882348, 0x64}, {0xE04CCCD3, 0x68}, {0x8714A694, 0x6C}, {0x81F82D80, 0x70},
    {0x97489747, 0x74}, {0x7DA8B4B1, 0x78}, {0x5C8717D7, 0x7C}, {0xDFFF1519, 0x80}, {0x70AC2122, 0x84}, {0x2247B8D5, 0x88},
    {0x9562EE7A, 0x8C}, {0xEFAB750C, 0x90}, {0x6641AB8B, 0x94}, {0x3AEF1384, 0x98}, {0xB52D7A76, 0x9C}, {0x5C9AB192, 0xA0},
    {0x156E7A10, 0xA4}, {0x589D4EDB, 0xA8},
};

uint8_t* rel32(uint8_t* insn, int len) { return insn + len + *reinterpret_cast<int32_t*>(insn + len - 4); }
uint8_t* find(uint8_t* from, size_t n, const char* bytes, size_t len) {
    for (size_t i = 0; from && i + len <= n; i++)
        if (!memcmp(from + i, bytes, len)) return from + i;
    return nullptr;
}
#define FIND(from, n, lit) find(from, n, lit, sizeof(lit) - 1)

using LookupFn = uint8_t* (*)(const Entity*);
using HasFn = bool (*)(uint32_t);
using CompFn = uint8_t* (*)(uint32_t);
struct Code {
    uint8_t *lookup, *has, *comp;
    uint32_t objId, data;
};
Code g_c;
int g_state;  // 0 not decoded, 1 ready, -1 unavailable
std::mutex g_lock;
struct Copy {
    uint8_t* model;  // the model's data the component pointed at
    uint8_t* mine;   // the vehicle's own copy
};
std::map<uint8_t*, Copy> g_copies;  // by component
struct Held {
    Vehicle car;         // found again each frame: a car that's gone isn't read through its old component
    float value, stock;  // the value set, and the car's own
};
std::map<std::pair<uint8_t*, uint32_t>, Held> g_held;  // by component and field: physics values written again each frame

}  // namespace

// Reads the functions and offsets out of the max-speed native's handler at H. False, with WHY, when it isn't the shape.
bool handlingDecode(uint8_t* h, uint32_t* objId, uint32_t* data, uint8_t** lookup, uint8_t** has, uint8_t** comp, const char** why) {
    *why = "the max-speed native is not there";
    if (!h) return false;
    *why = "the max-speed native's handler has changed";
    uint8_t* p = FIND(h, 0x50, "\xC5\xF8\x29\x01\xE8");  // vmovaps [rcx], xmm0; call body
    if (!p) return false;
    uint8_t* body = rel32(p + 4, 5);
    *why = "the max-speed function has changed";
    p = FIND(body, 0x30, "\x48\x8D\x4C\x24\x20\xE8");  // lea rcx, [rsp+0x20]; call lookup
    if (!p) return false;
    *lookup = rel32(p + 5, 5);
    p = FIND(body, 0x50, "\x8B\xB8");  // mov edi, [rax + id]
    if (!p) return false;
    *objId = *reinterpret_cast<uint32_t*>(p + 2);
    p = FIND(body, 0x60, "\x89\xF9\xE8");  // mov ecx, edi; call has
    if (!p) return false;
    *has = rel32(p + 2, 5);
    p = FIND(p + 7, 0x20, "\x89\xF9\xE8");  // mov ecx, edi; call component
    if (!p) return false;
    *comp = rel32(p + 2, 5);
    p = FIND(p + 7, 0x10, "\x48\x8B\x48");  // mov rcx, [rax + data]
    if (!p) return false;
    *data = p[3];
    if (!FIND(body, 0x80, "\xC5\xFA\x59\x81\x9C\x00\x00\x00")) return *why = "the handling data's layout has changed", false;  // vmulss [rcx+0x9C]
    return true;
}

namespace {
bool ready() {
    if (!g_state) {
        const char* why = "";
        g_state = handlingDecode(static_cast<uint8_t*>(nativeHandler(kMaxSpeed)), &g_c.objId, &g_c.data, &g_c.lookup, &g_c.has, &g_c.comp, &why)
                      ? 1 : -1;
        if (g_state < 0) vhLog("vehicle handling: unavailable: %s", why);
    }
    return g_state > 0;
}
bool (*g_aliveForTest)(uint64_t, uint64_t);  // selftest: stands in for DOES_ENTITY_EXIST
bool carExists(Vehicle v) {
    if (g_aliveForTest) return g_aliveForTest(v.a, v.b);
    nativeInit(0xD1F0E9882BD42914ull);  // DOES_ENTITY_EXIST
    nativePush64(v.a), nativePush64(v.b);
    return (nativeCall()[0] & 0xFF) != 0;
}
uint8_t* componentOf(Vehicle v) {
    uint8_t* obj = reinterpret_cast<LookupFn>(g_c.lookup)(&v);
    if (!obj) return nullptr;
    const uint32_t id = *reinterpret_cast<uint32_t*>(obj + g_c.objId);
    return reinterpret_cast<HasFn>(g_c.has)(id) ? reinterpret_cast<CompFn>(g_c.comp)(id) : nullptr;
}
int offsetOf(uint32_t field) {
    for (const Field& f : kFields)
        if (f.hash == field) return f.at;
    return -1;
}
uint8_t** dataOf(uint8_t* comp) { return reinterpret_cast<uint8_t**>(comp + g_c.data); }
bool isPhysics(uint32_t field) { return field == VH_HANDLING_MASS || field == VH_HANDLING_SPEED_CAP || field == VH_HANDLING_TURN_CAP; }
// A value in the car's physics (the mass, the speed cap, the turn cap), or null when the pointers, the mass and its inverse, or the
// value don't look right. PAIR: the mass and its inverse must match. Asked once, before the first write; a held value
// is written again without it, as the game can put back its own mass without its inverse in between (seen in game
// 2026-12-20, w21-ab9cc82: the hold was dropped and the car went back to 1564.6 kg).
float* physicsOf(uint8_t* comp, uint32_t field, bool pair = true) {
    uint8_t* a = comp ? *reinterpret_cast<uint8_t**>(comp + 0x8) : nullptr;
    uint8_t* b = a ? *reinterpret_cast<uint8_t**>(a + 0x38) : nullptr;
    float* m = b ? reinterpret_cast<float*>(b + 0x22C) : nullptr;
    if (!m || !(m[0] > 1.f && m[0] < 1e6f) || !(m[4] > 0.f && m[4] < 1.f) || (pair && fabsf(m[0] * m[4] - 1.f) >= 0.01f)) return nullptr;
    if (field == VH_HANDLING_MASS) return m;
    float* cap = reinterpret_cast<float*>(b + (field == VH_HANDLING_TURN_CAP ? 0x248 : 0x244));
    return *cap > 0.f && *cap < 1e4f ? cap : nullptr;
}
bool physicsOk(uint32_t field, float v) { return field == VH_HANDLING_MASS ? v > 1.f && v < 1e6f : v > 0.f && v < 1e4f; }
void writePhysics(float* p, uint32_t field, float v) {
    p[0] = v;
    if (field == VH_HANDLING_MASS) p[4] = 1.f / v;
}
}  // namespace

VH_API BOOL vehicleHandlingGet(Vehicle vehicle, uint32_t field, float* out) {
    if (isPhysics(field)) {
        if (!out || !onScriptThread() || !ready()) return FALSE;
        const float* p = physicsOf(componentOf(vehicle), field);
        return p ? (*out = p[0], TRUE) : FALSE;
    }
    const int at = offsetOf(field);
    if (!out || at < 0 || !onScriptThread() || !ready()) return FALSE;
    uint8_t* comp = componentOf(vehicle);
    uint8_t* data = comp ? *dataOf(comp) : nullptr;
    if (!data) return FALSE;
    memcpy(out, data + at, 4);
    return TRUE;
}

VH_API BOOL vehicleHandlingSet(Vehicle vehicle, uint32_t field, float value) {
    if (isPhysics(field)) {
        const char* what = field == VH_HANDLING_MASS ? "a mass" : field == VH_HANDLING_SPEED_CAP ? "a speed cap" : "a turn cap";
        if (!physicsOk(field, value)) return vhLog("vehicleHandlingSet: %s of %g is refused", what, value), FALSE;
        if (!onScriptThread() || !ready()) return FALSE;
        uint8_t* comp = componentOf(vehicle);
        float* p = physicsOf(comp, field);
        if (!p) return vhLog("vehicleHandlingSet: no vehicle with %s ViceHook can read", what), FALSE;
        std::lock_guard<std::mutex> g(g_lock);
        auto it = g_held.find({comp, field});
        g_held[{comp, field}] = {vehicle, value, it == g_held.end() ? p[0] : it->second.stock};
        writePhysics(p, field, value);
        return TRUE;
    }
    const int at = offsetOf(field);
    if (at < 0) return vhLog("vehicleHandlingSet: 0x%08X is not a handling field ViceHook knows", field), FALSE;
    if (!onScriptThread() || !ready()) return FALSE;
    uint8_t* comp = componentOf(vehicle);
    uint8_t* data = comp ? *dataOf(comp) : nullptr;
    if (!data) return vhLog("vehicleHandlingSet: no vehicle with handling"), FALSE;
    std::lock_guard<std::mutex> g(g_lock);
    auto it = g_copies.find(comp);
    if (it == g_copies.end() || it->second.mine != data) {  // a vehicle of its own: a copy of its model's data
        auto* mine = static_cast<uint8_t*>(_aligned_malloc(kSize, 16));
        if (!mine) return FALSE;
        memcpy(mine, data, kSize);
        g_copies[comp] = {data, mine};
        *dataOf(comp) = mine;
        data = mine;
    }
    memcpy(data + at, &value, 4);
    return TRUE;
}

// The vehicle back on its model's values (a null vehicle: every vehicle). A copy stays allocated: the game may still
// read it this frame.
VH_API void vehicleHandlingReset(Vehicle vehicle) {
    if (!onScriptThread() || !ready()) return;
    uint8_t* only = vehicle.valid() ? componentOf(vehicle) : nullptr;
    if (vehicle.valid() && !only) return;
    std::lock_guard<std::mutex> g(g_lock);
    for (auto it = g_held.begin(); it != g_held.end();) {
        if (only && it->first.first != only) { ++it; continue; }
        if (componentOf(it->second.car) == it->first.first)  // the car still there
            if (float* p = physicsOf(it->first.first, it->first.second, false)) writePhysics(p, it->first.second, it->second.stock);
        it = g_held.erase(it);
    }
    for (auto it = g_copies.begin(); it != g_copies.end();) {
        if (only && it->first != only) { ++it; continue; }
        // only when the component still points at our copy: a vehicle gone and its component reused is left alone
        if (*dataOf(it->first) == it->second.mine) *dataOf(it->first) = it->second.model;
        it = g_copies.erase(it);
    }
}

void handlingDrop() { vehicleHandlingReset(Vehicle{}); }

void handlingFakeForTest(uint8_t* lookup, uint8_t* has, uint8_t* comp, uint32_t objId, uint32_t data, bool (*alive)(uint64_t, uint64_t)) {
    g_c.lookup = lookup, g_c.has = has, g_c.comp = comp, g_c.objId = objId, g_c.data = data;
    g_state = lookup ? 1 : 0, g_aliveForTest = alive;
    std::lock_guard<std::mutex> g(g_lock);
    g_held.clear();
}  // a reload: every vehicle back on its model's

// Each frame on the game's thread: a set mass or speed cap written again where the game put its own back. A car that's
// gone (its handle no longer leads to the same component, or the value no longer reads) is dropped.
void handlingTick() {
    std::lock_guard<std::mutex> g(g_lock);
    if (g_held.empty()) return;
    for (auto it = g_held.begin(); it != g_held.end();) {
        // the car must still exist and its handle lead to the same component before anything is read through it; the
        // physics pointer is read again from the component each frame, never kept
        const bool same = carExists(it->second.car) && componentOf(it->second.car) == it->first.first;
        float* p = same ? physicsOf(it->first.first, it->first.second, false) : nullptr;
        if (!p) {
            vhLog("vehicle handling: a held value (field 0x%08X) let go: %s", it->first.second,
                  same ? "the car's physics no longer reads right" : "the car is gone or has another component");
            it = g_held.erase(it);
            continue;
        }
        if (p[0] != it->second.value) writePhysics(p, it->first.second, it->second.value);
        ++it;
    }
}
