// A vehicle's parts. Every look in this game is a part: the paint, rims, tints, neon, liveries, body parts, and the
// performance parts too (docs/research/vehicle-parts.md). A vehicle keeps the parts it has in a list in its part
// component; that list is what a save file stores for the player's cars, and the add-a-part native puts a part on
// through it.
//
// Nothing here is a fixed address: every function and offset is read out of the add-a-part native's own handler
// (_0xF8D9720AB9633C40), so a game build that changed them is found out and the two functions say "unavailable".
// Build 1.0.2.1 (tests/selftest.cpp checks the decoding against that exe):
//   handler +0x4A7E390: takes the native lock (+0xAAD44E0, game+0x4B40), calls the add (+0x4ABE000), unlocks (+0x4D9DAB0)
//   add +0x4ABE000:     entity -> object (+0xD35050); object+0x9C -> part component (+0x4E68150); jmp +0x3D1E490
//   +0x3D1E490:         finds the part's record in the part catalogue (global +0xAB83EB8, records from +0xAB83EC0's
//                       base; id at +0x20, "may be added alone" byte at +0x19), then applies it (+0x3D1E560)
//   +0x3D1E560:         the component's list: count at +0x304, record pointers at +0x308; parts waiting to go on at
//                       +0x288 and to come off at +0x290 (each {.., u32 count at +0xC, record pointers from +0x10})
//   remove native _0xBAF45734DD937C4E: the same entity -> component steps, then jmp +0x3D1E200 (component, id, 0)
// The game adds and removes only records marked "alone" (+0x19 = 1): presets (a paint, a neon kit) and plain parts.
// The parts a preset stands for, a trim's body parts among them, are not, so the game's remove refuses them, and so
// does an add that would replace one in its slot (seen in game 2026-12-11: a banshee copy kept its own trim). For
// those, the records concerned are marked alone for that one call, under the natives' lock, and put back after.
#define VICEHOOK_BUILDING
#include <windows.h>

#include <cmath>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <vector>

#include "core.h"
#include "../sdk/inc/main.h"
#include "../sdk/inc/nativecaller.h"

namespace {

constexpr uint64_t kAddPart = 0xF8D9720AB9633C40ull, kRemovePart = 0xBAF45734DD937C4Eull;

using LockFn = void (*)(void*);
using LookupFn = uint8_t* (*)(const Entity*);
using CompFn = uint8_t* (*)(uint32_t);
using ApplyFn = void (*)(uint8_t* comp, uint8_t* record, uint32_t, uint8_t expand);
using RemoveFn = void (*)(uint8_t* comp, uint32_t id, uint32_t);


uint8_t* rel32(uint8_t* insn, int len) { return insn + len + *reinterpret_cast<int32_t*>(insn + len - 4); }

// The first place in [from, from + n) where BYTES (length len) are, or null.
uint8_t* find(uint8_t* from, size_t n, const char* bytes, size_t len) {
    for (size_t i = 0; i + len <= n; i++)
        if (memcmp(from + i, bytes, len) == 0) return from + i;
    return nullptr;
}
#define FIND(from, n, lit) find(from, n, lit, sizeof(lit) - 1)

}  // namespace

// Reads the addresses out of the add-a-part handler at H. False, with WHY, when the code is not the shape expected.
bool vehPartsDecode(uint8_t* h, uint8_t* rh, VehPartsCode* d, const char** why) {
    __try {
        *why = "the add-a-part native is not there";
        if (!h) return false;
        *why = "the add-a-part native is hooked (a trace on it?)";
        if (h[0] == 0xE9 || h[0] == 0xFF) return false;
        *why = "the add-a-part native's handler has changed";
        uint8_t* p = FIND(h, 0x30, "\x48\x8D\x3D");  // lea rdi, [lock]
        if (!p || p[7] != 0x48 || p[10] != 0xE8) return false;
        d->lock = rel32(p, 7), d->lockFn = rel32(p + 10, 5);
        p = FIND(h, 0x50, "\xC5\xF8\x29\x01\xE8");  // vmovaps [rcx], xmm0; call add
        uint8_t* tail = FIND(h, 0x60, "\x5F\x5E\xE9");
        if (!p || !tail) return false;
        uint8_t* add = rel32(p + 4, 5);
        d->unlockFn = rel32(tail + 2, 5);

        *why = "the add-a-part function has changed";
        p = FIND(add, 0x30, "\x89\xD6\xE8");  // mov esi, edx; call lookup
        if (!p) return false;
        d->lookup = rel32(p + 2, 5);
        p = FIND(add, 0x40, "\x8B\x88");      // mov ecx, [rax + id]
        if (!p || p[6] != 0xE8) return false;
        d->objId = *reinterpret_cast<uint32_t*>(p + 2);
        d->comp = rel32(p + 6, 5);
        p = FIND(add, 0x50, "\x89\xF2\x48\x83\xC4");  // mov edx, esi; add rsp, N; pop rsi; jmp part add
        if (!p || p[6] != 0x5E || p[7] != 0xE9) return false;
        uint8_t* partAdd = rel32(p + 7, 5);

        *why = "the catalogue lookup has changed";
        if (memcmp(partAdd + 2, "\x48\x8B\x05", 3) != 0) return false;  // mov rax, [catalogue]
        d->catalogue = rel32(partAdd + 2, 7);
        p = FIND(partAdd, 0x50, "\x4C\x8B\x15");  // mov r10, [record base]
        if (!p) return false;
        d->recordBase = rel32(p, 7);
        if (!FIND(partAdd, 0x40, "\x44\x8B\x40\x14") || !FIND(partAdd, 0x40, "\x4C\x8B\x48\x18") ||
            !FIND(partAdd, 0x60, "\x39\x56\x20") || !FIND(partAdd, 0xD0, "\x80\x78\x19\x01"))
            return false;  // count +0x14, offsets +0x18, id +0x20, "alone" byte +0x19
        p = FIND(partAdd, 0xD0, "\x41\xB1\x01\x5F\x5E\xE9");  // mov r9b, 1; pop; pop; jmp apply
        if (!p) return false;
        d->apply = rel32(p + 5, 5);

        *why = "the part component's layout has changed";
        p = FIND(d->apply, 0x40, "\x8B\x89");  // mov ecx, [rcx + count]
        uint8_t* q = FIND(d->apply, 0x40, "\x48\x8B\x96");  // mov rdx, [rsi + list]
        uint8_t* r = FIND(d->apply, 0x50, "\x48\x8B\x86");  // mov rax, [rsi + waiting to come off]
        uint8_t* s = r ? FIND(r + 7, 0x50, "\x48\x8B\x86") : nullptr;  // mov rax, [rsi + waiting to go on]
        if (!p || !q || !r || !s) return false;
        d->count = *reinterpret_cast<uint32_t*>(p + 2);
        d->list = *reinterpret_cast<uint32_t*>(q + 3);
        d->pendingRemove = *reinterpret_cast<uint32_t*>(r + 3);
        d->pendingAdd = *reinterpret_cast<uint32_t*>(s + 3);
        if (d->list != d->count + 4 || d->pendingRemove != d->pendingAdd + 8) return false;

        *why = "the remove-a-part native has changed";
        if (!rh || rh[0] == 0xE9 || rh[0] == 0xFF) return false;
        p = FIND(rh, 0x50, "\xC5\xF8\x29\x01\xE8");
        if (!p) return false;
        uint8_t* rm = rel32(p + 4, 5);
        p = FIND(rm, 0x50, "\x89\xF2\x45\x31\xC0\x48\x83\xC4");  // mov edx, esi; xor r8d, r8d; add rsp, N
        if (!p || p[9] != 0x5E || p[10] != 0xE9) return false;
        d->remove = rel32(p + 10, 5);
        if (memcmp(d->remove, "\x41\x57\x41\x56", 4) != 0) return false;  // push r15; push r14
        *why = "";
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *why = "reading the add-a-part native faulted";
        return false;
    }
}

namespace {

VehPartsCode g_d;
int g_state;  // 0 not tried, 1 ready, -1 unavailable

bool ready() {
    if (!g_state) {
        const char* why = "";
        g_state = vehPartsDecode(static_cast<uint8_t*>(nativeHandler(kAddPart)), static_cast<uint8_t*>(nativeHandler(kRemovePart)),
                                 &g_d, &why) ? 1 : -1;
        if (g_state < 0) vhLog("vehicle parts: off: %s", why);
        else vhLog("vehicle parts: list at +0x%X of the part component", g_d.list);
    }
    return g_state > 0;
}

// The vehicle's part component, or null. Under the natives' lock.
uint8_t* componentOf(const Entity& v) {
    uint8_t* obj = reinterpret_cast<LookupFn>(g_d.lookup)(&v);
    return obj ? reinterpret_cast<CompFn>(g_d.comp)(*reinterpret_cast<uint32_t*>(obj + g_d.objId)) : nullptr;
}

constexpr uint32_t kMaxList = 4096;  // more than any vehicle has: a larger count is not a list

uint32_t idOf(const uint8_t* record) { return *reinterpret_cast<const uint32_t*>(record + 0x20); }

// The records of a "waiting" list object, or 0 of them.
uint32_t waiting(uint8_t* comp, uint32_t at, uint8_t*** records) {
    uint8_t* o = *reinterpret_cast<uint8_t**>(comp + at);
    if (!o) return 0;
    uint32_t n = *reinterpret_cast<uint32_t*>(o + 0xC);
    *records = reinterpret_cast<uint8_t**>(o + 0x10);
    return n <= kMaxList ? n : 0;
}

int readParts(const Entity& v, uint32_t* out, int cap) {
    uint8_t* comp = componentOf(v);
    if (!comp) return -1;
    uint32_t n = *reinterpret_cast<uint32_t*>(comp + g_d.count);
    if (n > kMaxList) return -1;
    uint8_t** list = *reinterpret_cast<uint8_t***>(comp + g_d.list);
    int got = 0;
    auto put = [&](uint32_t id) {
        for (int i = 0; i < got && i < cap; i++)
            if (out[i] == id) return;
        if (got < cap) out[got] = id;
        got++;
    };
    uint8_t** rm = nullptr;
    uint32_t nrm = waiting(comp, g_d.pendingRemove, &rm);
    auto leaving = [&](uint32_t id) {
        for (uint32_t i = 0; i < nrm; i++)
            if (rm[i] && idOf(rm[i]) == id) return true;
        return false;
    };
    for (uint32_t i = 0; i < n; i++)
        if (list[i] && !leaving(idOf(list[i]))) put(idOf(list[i]));
    uint8_t** add = nullptr;
    uint32_t nadd = waiting(comp, g_d.pendingAdd, &add);
    for (uint32_t i = 0; i < nadd; i++)
        if (add[i]) put(idOf(add[i]));
    return got;
}

// The catalogue record of part ID, or null.
uint8_t* recordOf(uint32_t id) {
    uint8_t* cat = *reinterpret_cast<uint8_t**>(g_d.catalogue);
    uint8_t* base = *reinterpret_cast<uint8_t**>(g_d.recordBase);
    if (!cat || !base || !id) return nullptr;
    uint32_t n = *reinterpret_cast<uint32_t*>(cat + 0x14);
    const uint32_t* offs = *reinterpret_cast<uint32_t**>(cat + 0x18);
    for (uint32_t i = 0; i < n; i++) {
        uint8_t* rec = offs[i] ? base + offs[i] : nullptr;
        if (rec && idOf(rec) == id) return rec;
    }
    return nullptr;
}

// Records whose "alone" mark is set for one call, and put back by unmark().
struct Marked {
    uint8_t* rec[kMaxList];
    uint8_t was[kMaxList];
    uint32_t n = 0;
};
void mark(Marked& m, uint8_t* rec) {
    if (!rec || rec[0x19] == 1 || m.n >= kMaxList) return;
    MEMORY_BASIC_INFORMATION mi;
    if (!VirtualQuery(rec + 0x19, &mi, sizeof(mi)) || !(mi.Protect & (PAGE_READWRITE | PAGE_EXECUTE_READWRITE))) return;
    m.rec[m.n] = rec, m.was[m.n] = rec[0x19], m.n++;
    rec[0x19] = 1;
}
void unmark(Marked& m) {
    while (m.n) m.n--, m.rec[m.n][0x19] = m.was[m.n];
}
Marked g_marked;  // only under the natives' lock

bool addPart(const Entity& v, uint32_t id) {
    uint8_t* comp = componentOf(v);
    uint8_t* rec = recordOf(id);
    if (!comp || !rec) return false;
    // The native adds only a record marked alone, and expands it into the parts it stands for. The others (the parts
    // a preset expands into) go on as that expansion puts them on: unexpanded. The part in the slot comes off through
    // the game's remove, which needs it marked alone too: every part the vehicle has is, for this call.
    bool expand = rec[0x19] == 1;
    uint32_t n = *reinterpret_cast<uint32_t*>(comp + g_d.count);
    uint8_t** list = *reinterpret_cast<uint8_t***>(comp + g_d.list);
    for (uint32_t i = 0; i < n && n <= kMaxList; i++) mark(g_marked, list[i]);
    __try {
        reinterpret_cast<ApplyFn>(g_d.apply)(comp, rec, 0, expand);
    } __finally {
        unmark(g_marked);
    }
    return true;
}

bool removePart(const Entity& v, uint32_t id) {
    uint8_t* comp = componentOf(v);
    uint8_t* rec = recordOf(id);
    if (!comp || !rec) return false;
    mark(g_marked, rec);
    __try {
        reinterpret_cast<RemoveFn>(g_d.remove)(comp, id, 0);
    } __finally {
        unmark(g_marked);
    }
    return true;
}

}  // namespace

bool nativeLockOffsets(const uint8_t* f, uint32_t* ownerOff, uint32_t* countOff) {
    *ownerOff = *countOff = 0;
    for (int i = 0; i + 6 <= 0x40 && !*ownerOff; i++)
        if (f[i] == 0x8B && f[i + 1] == 0xB8) *ownerOff = *reinterpret_cast<const uint32_t*>(f + i + 2);  // mov edi, [rax+d32]
    for (int i = 0; i + 3 <= 0x50 && !*countOff; i++)
        if (f[i] == 0xFF && f[i + 1] == 0x46) *countOff = f[i + 2];  // inc dword [rsi+d8]
    return *ownerOff && *ownerOff < 0x10000 && *countOff;
}

int nativeLockReleaseWith(uint8_t* lock, uint32_t countOff, uint32_t me, uint32_t held, void (*unlock)(uint8_t*)) {
    int n = 0;
    while (n < 64 && static_cast<uint32_t>(*reinterpret_cast<volatile uint64_t*>(lock) >> 32) == me &&
           *reinterpret_cast<volatile uint32_t*>(lock + countOff) > held)
        unlock(lock), n++;
    return n;
}

namespace {
struct NativeLock {
    uint8_t* lock = nullptr;
    void (*unlock)(uint8_t*) = nullptr;
    uint32_t ownerOff = 0, countOff = 0;
};
const NativeLock& nativeLock() {
    static const NativeLock l = [] {
        NativeLock r;
        VehPartsCode d{};
        const char* why = "";
        vehPartsDecode(static_cast<uint8_t*>(nativeHandler(kAddPart)), static_cast<uint8_t*>(nativeHandler(kRemovePart)), &d, &why);
        __try {
            if (d.lock && d.lockFn && d.unlockFn && nativeLockOffsets(d.lockFn, &r.ownerOff, &r.countOff))
                r.lock = d.lock, r.unlock = reinterpret_cast<void (*)(uint8_t*)>(d.unlockFn);
        } __except (EXCEPTION_EXECUTE_HANDLER) {
        }
        vhLog(r.lock ? "natives' lock: found; a native that faults holding it gives it back"
                     : "natives' lock: not found (a native that faults holding it can still hang the game)");
        return r;
    }();
    return l;
}
uint32_t myGameId(const NativeLock& l) {
    uint8_t* block = vhGameBlock();
    return block ? *reinterpret_cast<uint32_t*>(block + l.ownerOff) : 0xFFFFFFFFu;
}
}  // namespace

uint32_t nativeLockHeld() {
    const NativeLock& l = nativeLock();
    if (!l.lock) return 0;
    const uint32_t me = myGameId(l);
    return me != 0xFFFFFFFFu && static_cast<uint32_t>(*reinterpret_cast<volatile uint64_t*>(l.lock) >> 32) == me
               ? *reinterpret_cast<volatile uint32_t*>(l.lock + l.countOff) : 0;
}

int nativeLockReleaseTo(uint32_t held) {
    const NativeLock& l = nativeLock();
    const uint32_t me = l.lock ? myGameId(l) : 0xFFFFFFFFu;
    return me == 0xFFFFFFFFu ? 0 : nativeLockReleaseWith(l.lock, l.countOff, me, held, l.unlock);
}

namespace {
// Runs FN under the natives' lock; a fault inside gives FAILED. Script thread only.
template <class F>
int locked(F fn, int failed) {
    reinterpret_cast<LockFn>(g_d.lockFn)(g_d.lock);
    int r = failed;
    __try {
        r = fn();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        vhLog("vehicle parts: faulted (0x%08X)", GetExceptionCode());
        r = failed;
    }
    reinterpret_cast<LockFn>(g_d.unlockFn)(g_d.lock);
    return r;
}

}  // namespace

// From vicerpf's catalogues (src/catalog.cpp), not the game's memory: the model's own metadata names the parts it takes.
VH_API int vehicleModFits(Vehicle vehicle, uint32_t part) {
    if (!vehicle.valid() || !vh::invoke<BOOL>(0xA03313B33C26950Bull, vehicle)) return -1;  // IS_ENTITY_A_VEHICLE
    return catalogPartFits(vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, vehicle), part);   // GET_ENTITY_MODEL: 64-bit here
}

VH_API BOOL vehiclePartValue(uint32_t part, uint32_t field, float* out) { return catalogPartValue(part, field, out); }

VH_API int getVehicleParts(Vehicle vehicle, uint32_t* out, int cap) {
    if (!onScriptThread() || !ready() || !vehicle.valid() || cap < 0 || (cap && !out)) return -1;
    return locked([&] { return readParts(vehicle, out, cap); }, -1);
}

VH_API BOOL addVehiclePart(Vehicle vehicle, uint32_t part) {
    if (!onScriptThread() || !ready() || !vehicle.valid()) return FALSE;
    return locked([&] { return addPart(vehicle, part) ? 1 : 0; }, 0) ? TRUE : FALSE;
}

VH_API BOOL removeVehiclePart(Vehicle vehicle, uint32_t part) {
    if (!onScriptThread() || !ready() || !vehicle.valid()) return FALSE;
    return locked([&] { return removePart(vehicle, part) ? 1 : 0; }, 0) ? TRUE : FALSE;
}

// W28, paint by RGB to the nearest colour the game has. There is no custom RGB in this game: a car's colour is a paint part
// that stands for one palette colour (paintcolours.inc has all 830 of build 1.0.2.1, five slots), so a wanted RGB goes to the
// part whose colour is nearest, by CIE76 delta E, and the part goes on as addVehiclePart puts any part on.
namespace {
struct PaintColour { uint32_t part, rgb; };
#include "paintcolours.inc"
struct Lab { float L, a, b; };
Lab toLab(uint32_t rgb) {
    const auto lin = [](float c) { return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f); };
    const float r = lin(((rgb >> 16) & 255) / 255.f), g = lin(((rgb >> 8) & 255) / 255.f), b = lin((rgb & 255) / 255.f);
    const float x = (0.4124564f * r + 0.3575761f * g + 0.1804375f * b) / 0.95047f, y = 0.2126729f * r + 0.7151522f * g + 0.0721750f * b,
                z = (0.0193339f * r + 0.1191920f * g + 0.9503041f * b) / 1.08883f;
    const auto f = [](float t) { return t > 0.008856f ? cbrtf(t) : 7.787f * t + 16.f / 116.f; };
    return {116.f * f(y) - 16.f, 500.f * (f(x) - f(y)), 200.f * (f(y) - f(z))};
}
struct PaintSlot { const PaintColour* parts; size_t n; std::vector<Lab> lab; };
PaintSlot g_paint[5] = {{kPaint1, std::size(kPaint1), {}}, {kPaint2, std::size(kPaint2), {}}, {kPaint3, std::size(kPaint3), {}},
                        {kPaint4, std::size(kPaint4), {}}, {kPaint5, std::size(kPaint5), {}}};
std::once_flag g_paintLab;
bool nearestPaint(int slot, uint32_t rgb, uint32_t* part, uint32_t* colour, float* distance) {
    if (slot < 1 || slot > 5) return false;
    std::call_once(g_paintLab, [] {
        for (PaintSlot& s : g_paint)
            for (size_t i = 0; i < s.n; i++) s.lab.push_back(toLab(s.parts[i].rgb));
    });
    const PaintSlot& s = g_paint[slot - 1];
    const Lab want = toLab(rgb & 0xFFFFFF);
    size_t best = 0;
    float bestD = 1e30f;
    for (size_t i = 0; i < s.n; i++) {
        const float dl = s.lab[i].L - want.L, da = s.lab[i].a - want.a, db = s.lab[i].b - want.b, d = dl * dl + da * da + db * db;
        if (d < bestD) bestD = d, best = i;
    }
    if (part) *part = s.parts[best].part;
    if (colour) *colour = s.parts[best].rgb;
    if (distance) *distance = sqrtf(bestD);
    return true;
}
}  // namespace

VH_API BOOL paintNearest(int slot, uint32_t rgb, uint32_t* part, uint32_t* colour, float* distance) {
    return nearestPaint(slot, rgb, part, colour, distance) ? TRUE : FALSE;
}

VH_API BOOL vehiclePaintNearest(Vehicle vehicle, int slot, uint32_t rgb, uint32_t* part, uint32_t* colour, float* distance) {
    uint32_t p = 0;
    if (!nearestPaint(slot, rgb, &p, colour, distance)) return FALSE;
    if (part) *part = p;
    return addVehiclePart(vehicle, p);
}
