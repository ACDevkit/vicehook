// License plates (vehiclePlateGet, vehiclePlateSet, docs/PLUGINS.md; how it was found: docs/research/plates.md).
//
// The game keeps one render object per entity in a pool (stride 0x530; P_PLATE_POOL is the pool's global). A
// vehicle's plate text is the 8 bytes at +0x508 of its object, and the engine entity that owns the object is the
// pointer at +8. The object comes from the pool when the vehicle is made, with the text zero; about a second later
// the plate setup (P_PLATE_SETUP, build 1.0.2.1 game+0x1293F30: this, a, context; the context's +0x848 is the entity)
// makes a random text ONLY when those 8 bytes are still zero, and draws what is there. So a text put in first is the
// plate. A text put in after the setup ran changes the bytes and not the plate: the texture is built once.
//
// The object of an entity is found with the game's own lookup by the id at entity+0x9C (the call at setup+0x8D), the
// same one the setup uses.
#define VICEHOOK_BUILDING
#include "../sdk/inc/main.h"
#include "core.h"

#include <MinHook.h>

#include <cstring>

namespace {

constexpr size_t kText = 0x508, kOwner = 8, kLen = 8, kEntityId = 0x9C, kCtxEntity = 0x848, kLookupCall = 0x8D;

using SetupFn = uint8_t(__fastcall*)(void* self, void* a, void* ctx);
using RecordFn = uint8_t*(__fastcall*)(uint32_t id);

// Texts waiting for a car whose object isn't made yet or whose setup hasn't run
struct Want {
    uint64_t entity;
    char text[kLen];
};
Want g_want[16];
volatile LONG g_wants;
SRWLOCK g_lock = SRWLOCK_INIT;
SetupFn g_setup;
bool g_hooked;
ULONGLONG g_hookTried;

uint8_t* entityOf(const Entity& e) { return reinterpret_cast<uint8_t*>(vehiclePointer(e.a, e.b)); }

// An entity's render object, or null when it has none (the id isn't known, or the object isn't this entity's)
uint8_t* recordOf(uint8_t* entity) {
    if (!entity || !pattern(P_PLATE_SETUP).at) return nullptr;
    __try {
        uint8_t* call = pattern(P_PLATE_SETUP).at + kLookupCall;
        int32_t d;
        memcpy(&d, call + 1, 4);
        uint8_t* rec = reinterpret_cast<RecordFn>(call + 5 + d)(*reinterpret_cast<uint32_t*>(entity + kEntityId));
        if (!rec || (*reinterpret_cast<uint64_t*>(rec + kOwner) & ~0xFull) != (reinterpret_cast<uint64_t>(entity) & ~0xFull)) return nullptr;
        return rec;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

bool textOf(const uint8_t* rec, char* out) {
    __try {
        memcpy(out, rec + kText, kLen);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Writes TEXT when the object's 8 bytes are still zero: false when they aren't (the plate was set up) or can't be written
bool putIfEmpty(uint8_t* rec, const char* text) {
    __try {
        uint64_t now;
        memcpy(&now, rec + kText, 8);
        if (now) return false;
        memcpy(rec + kText, text, kLen);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

uint64_t ctxEntity(void* ctx) {
    __try {
        return *reinterpret_cast<uint64_t*>(static_cast<uint8_t*>(ctx) + kCtxEntity);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool takeWant(uint64_t entity, char* text) {
    bool got = false;
    AcquireSRWLockExclusive(&g_lock);
    for (LONG i = 0; i < g_wants; i++) {
        if (g_want[i].entity != entity) continue;
        memcpy(text, g_want[i].text, kLen);
        g_want[i] = g_want[--g_wants];
        got = true;
        break;
    }
    ReleaseSRWLockExclusive(&g_lock);
    return got;
}

void addWant(uint64_t entity, const char* text) {
    AcquireSRWLockExclusive(&g_lock);
    LONG at = g_wants;
    for (LONG i = 0; i < g_wants; i++)
        if (g_want[i].entity == entity) at = i;
    if (at == g_wants && g_wants == 16) at = 0;  // full: the oldest goes
    else if (at == g_wants) g_wants++;
    g_want[at].entity = entity;
    memcpy(g_want[at].text, text, kLen);
    ReleaseSRWLockExclusive(&g_lock);
}

uint8_t __fastcall hkSetup(void* self, void* a, void* ctx) {
    if (g_wants) {
        const uint64_t entity = ctxEntity(ctx);
        char text[kLen];
        if (entity && takeWant(entity, text)) {
            uint8_t* rec = recordOf(reinterpret_cast<uint8_t*>(entity));
            if (rec) putIfEmpty(rec, text);
        }
    }
    return g_setup(self, a, ctx);
}

bool ready() {
    if (g_hooked) return true;
    if (!patternNeed({P_PLATE_SETUP, P_VEHICLE_POOL, P_ENTITY_HANDLE}).empty() || stoodDown()) return false;
    const ULONGLONG now = GetTickCount64();
    if (g_hookTried && now - g_hookTried < 5000) return false;  // MinHook may not run yet: tried again later
    g_hookTried = now;
    uint8_t* f = pattern(P_PLATE_SETUP).at;
    if (f[kLookupCall] != 0xE8) return vhLog("plates: the plate setup's lookup call isn't where it was in build 1.0.2.1 (+0x%zX)", kLookupCall), false;
    MH_STATUS s = MH_CreateHook(f, reinterpret_cast<void*>(&hkSetup), reinterpret_cast<void**>(&g_setup));
    if (s == MH_OK) s = MH_EnableHook(f);
    if (s != MH_OK) {
        MH_RemoveHook(f);
        vhLog("plates: hooking the plate setup failed (%s)", MH_StatusToString(s));
        return false;
    }
    g_hooked = true;
    vhLog("plates: ready");
    return true;
}

// TEXT as the 8 plate characters: upper case, A to Z, 0 to 9 and space, padded with spaces on the right; false for 0 or more than 8 characters
bool normalise(const char* text, char* out) {
    if (!text) return false;
    const size_t n = strlen(text);
    if (n == 0 || n > kLen) return false;
    memset(out, ' ', kLen);
    for (size_t i = 0; i < n; i++) {
        char c = text[i];
        if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
        if (!((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ')) return false;
        out[i] = c;
    }
    return true;
}

}  // namespace

// The 8 characters of a vehicle's plate (the 4th and 5th sit under the plate's logo, and are blank on the game's own plates),
// then a NUL: OUT needs room for 9. FALSE when the vehicle has no plate object yet (made less than a moment ago) or the
// build isn't known. Script thread. Newer than 0.20.0.
VH_API BOOL vehiclePlateGet(Vehicle v, char* out, int cap) {
    if (!out || cap < static_cast<int>(kLen) + 1) return FALSE;
    out[0] = 0;
    if (!ready()) return FALSE;
    uint8_t* rec = recordOf(entityOf(v));
    if (!rec || !textOf(rec, out)) return FALSE;
    out[kLen] = 0;
    for (size_t i = 0; i < kLen; i++)
        if (out[i] == 0) out[i] = ' ';
    return TRUE;
}

// Gives a vehicle's plate this text (1 to 8 of A to Z, 0 to 9 and space; lower case is made upper; shorter text is padded
// with spaces on the right). It takes only until the plate is drawn, which the game does about a second after the vehicle
// is made: call it right after spawnVehicle returns. FALSE for text that isn't valid, a vehicle that doesn't exist, a
// plate that has been drawn already (the plate stays as it was) or a build the plates aren't known for. Script thread.
// Newer than 0.20.0.
VH_API BOOL vehiclePlateSet(Vehicle v, const char* text) {
    char t[kLen];
    if (!normalise(text, t) || !ready()) return FALSE;
    uint8_t* e = entityOf(v);
    if (!e) return FALSE;
    uint8_t* rec = recordOf(e);
    if (rec) return putIfEmpty(rec, t) ? TRUE : FALSE;
    addWant(reinterpret_cast<uint64_t>(e), t);  // the object isn't made yet: the setup finds the entry
    return TRUE;
}

