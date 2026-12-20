// Spawning objects, vehicles and peds (docs/SPAWNING.md). GTA VI creates entities through async natives that return a
// task. Each call needs the token that the *calling* script program uses for the game's own create task type,
// and the task must be held strongly until it finishes, or the script runtime reclaims it.
// The engine's pin / unpin helpers are found by pattern (patterns.cpp); without them spawning is off.
#define VICEHOOK_BUILDING
#include <windows.h>
#include <intrin.h>
#include <psapi.h>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <mutex>
#include <vector>

#include "core.h"
#include "../sdk/inc/main.h"

namespace {

// Task types, as the record hash at +0x10 (the same in every program; the token differs per program).
constexpr uint64_t kObjectTask = 0x5A67CA801EB43EC7ull, kVehicleTask = 0xB160382E3F59FF92ull,
                   kPedTask = 0x50C400F33D4A0D55ull, kGiveTask = 0x8DD851918FCDCCA4ull;
constexpr uint64_t kCreateObject = 0xB5D931480F975EE7ull, kCreateVehicle = 0xE964952958DEF7B3ull,
                   kCreatePed = 0x84FAC91ED5FE7B56ull, kSetEntityVisible = 0x37B27ED0E86B4B03ull, kGiveItem = 0xF6B90B9A3B4F8493ull;  // VI_GIVE_ITEM_TO_PED_ASYNC
constexpr int kMaxFrames = 300;

bool readable(uint64_t p, size_t n) {
    MEMORY_BASIC_INFORMATION mi;
    if (p < 0x10000 || p + n < p) return false;
    for (uint64_t q = p & ~0xFFFull; q < p + n; q += 0x1000)
        if (!VirtualQuery(reinterpret_cast<void*>(q), &mi, sizeof(mi)) || mi.State != MEM_COMMIT ||
            (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) || !(mi.Protect & 0xEE))
            return false;
    return true;
}

bool rd(uint64_t p, void* out, size_t n) {
    if (!readable(p, n)) return false;
    __try {
        memcpy(out, reinterpret_cast<void*>(p), n);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

}  // namespace

// The game's TLS block for this thread. The layer redirects the game's gs:[0x58] loads to its own TLS slot,
// which is whatever index Windows gave the mapped image: VIctory often gets 16 (+0x80), but 33 was seen too,
// and darner gets its own. So the slot is found: the one whose block has a script context at +0x1478 whose
// vtable and fn[4] lie in the game image and whose fn[4] returns a program with type ranges. Cached; checked
// again whenever the cached slot stops answering.
namespace {
int g_slot = -1;

bool inGame(uint64_t p) {
    uint8_t* base = gameBase();
    if (!base || p < reinterpret_cast<uint64_t>(base)) return false;
    auto nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    return p < reinterpret_cast<uint64_t>(base) + nt->OptionalHeader.SizeOfImage;
}

uint8_t* blockAt(int slot) {
    uint64_t b = 0;
    return rd(__readgsqword(0x58) + uint64_t(slot) * 8, &b, 8) ? reinterpret_cast<uint8_t*>(b) : nullptr;
}

// The script program the task builder would use, through slot `slot`; 0 if that slot isn't the game's.
uint64_t programVia(int slot) {
    uint8_t* blk = blockAt(slot);
    uint64_t ctx = 0, vt = 0, f4 = 0;
    if (!blk || !rd(reinterpret_cast<uint64_t>(blk) + 0x1478, &ctx, 8) || !ctx || !rd(ctx, &vt, 8) || !inGame(vt) ||
        !rd(vt + 0x20, &f4, 8) || !inGame(f4))
        return 0;
    uint64_t prog = 0;
    __try {
        prog = reinterpret_cast<uint64_t (*)(uint64_t)>(f4)(ctx);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
    uint32_t count = 0;
    uint64_t tab = 0;
    if (!prog || !rd(prog + 0x144, &count, 4) || count == 0 || !rd(prog + 0x148, &tab, 8) || !readable(tab, 24))
        return 0;
    return prog;
}
}  // namespace

uint64_t vhScriptProgram() {
    if (g_slot >= 0)
        if (uint64_t p = programVia(g_slot)) return p;
    for (int k = 0; k < 128; ++k)
        if (uint64_t p = programVia(k)) {
            if (k != g_slot) vhLog("the game's TLS slot is %d", k);
            g_slot = k;
            return p;
        }
    return 0;
}

uint8_t* vhGameBlock() {
    if (g_slot < 0) vhScriptProgram();
    return g_slot >= 0 ? blockAt(g_slot) : nullptr;
}

namespace {
uint64_t currentProgram() { return vhScriptProgram(); }

// This program's token for a task type: its type ranges are 24-byte entries {module, ?, first token, end}, at
// program +0x148 (count at +0x144); a module's 136-byte type records are at [module + 0x30].
uint32_t tokenFor(uint64_t typeHash) {
    static uint64_t cachedProgram, cachedHash;
    static uint32_t cachedToken;
    uint64_t prog = currentProgram(), tab = 0;
    if (prog && prog == cachedProgram && typeHash == cachedHash) return cachedToken;
    uint32_t count = 0;
    if (!prog || !rd(prog + 0x148, &tab, 8) || !rd(prog + 0x144, &count, 4)) return 0;
    static uint8_t buf[136 * 4096];
    for (uint32_t i = 0; i < count && i < 64; i++) {
        struct { uint64_t mod, x; uint32_t base, end; } e;
        uint64_t recs = 0;
        if (!rd(tab + i * 24ull, &e, 24) || !rd(e.mod + 0x30, &recs, 8)) continue;
        for (uint32_t first = e.base; first < e.end; first += 4096) {
            uint32_t n = e.end - first < 4096 ? e.end - first : 4096;
            if (!rd(recs + (first - e.base) * 136ull, buf, n * 136ull)) break;
            for (uint32_t k = 0; k < n; k++)
                if (*reinterpret_cast<uint64_t*>(buf + k * 136 + 0x10) == typeHash) {
                    cachedProgram = prog, cachedHash = typeHash, cachedToken = first + k;
                    return cachedToken;
                }
        }
    }
    return 0;
}

// Calls the strong-handle helper P (pin: holder, object; unpin: holder). Only after ready() found both.
DWORD engineCall(EnginePattern p, void* a, void* b) {
    __try {
        reinterpret_cast<void (*)(void*, void*)>(pattern(p).at)(a, b);
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return GetExceptionCode();
    }
}

// Where a strong handle points now (the GC moves objects): [block + 0x1470] -> [+0x1610] + slot * [+0x161C],
// each slot `object | 1 << 56`.
uint64_t resolveStrong(uint32_t handle) {
    __try {
        uint8_t* blk = vhGameBlock();
        if (!blk) return 0;
        auto ctx = *reinterpret_cast<uint8_t**>(blk + 0x1470);
        uint64_t slots = *reinterpret_cast<uint64_t*>(ctx + 0x1610);
        uint32_t stride = *reinterpret_cast<uint32_t*>(ctx + 0x161C);
        uint64_t v = 0;
        if (!rd(slots + ((handle >> 4) & 0xFFFFFF) * static_cast<uint64_t>(stride), &v, 8)) return 0;
        return v & 0x00FFFFFFFFFFFFFFull;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

// Pins the task a create (or give) native returned, waits for it, and takes the entity out of it (out may be null:
// a give has none). Task layout: +0x00 type record, status byte +0x12 (3 running, 5 done), +0x20 error (0 when
// none), +0x28 the 16-byte entity reference.
BOOL finish(uint64_t task, Entity* out, const char* what) {
    if (out) *out = Entity{};
    uint64_t holder[4] = {};
    if (!readable(task, 0x40) || engineCall(P_PIN, holder, reinterpret_cast<void*>(task)) ||
        !static_cast<uint32_t>(holder[0])) {
        vhLog("%s: the create native gave no task it could hold", what);
        return FALSE;
    }
    uint64_t q[8] = {};
    for (int frame = 0; frame < kMaxFrames; frame++) {
        uint64_t at = resolveStrong(static_cast<uint32_t>(holder[0]));
        if (at && rd(at, q, sizeof(q)) && ((q[2] >> 16) & 0xFF) == 5) {
            engineCall(P_UNPIN, holder, nullptr);  // released only once done: an early release corrupted the heap
            if (q[4]) {
                vhLog("%s: the game refused it (error object at +0x20)", what);
                return FALSE;
            }
            if (!out) return TRUE;
            memcpy(out, &q[5], sizeof(Entity));
            return out->valid();
        }
        scriptWait(0);
    }
    // shortcut: a task still running after kMaxFrames stays pinned for good (a small leak), as releasing a running
    // task corrupts the heap; a real fix would hand it to a per-frame sweeper.
    vhLog("%s: not done after %d frames", what, kMaxFrames);
    return FALSE;
}

// B27, what a script owns. The game stops a script's spawns at what the script owns as mission entities (98 vehicles and 120 peds
// on build 1.0.2.1; objects were made 200 of 200 with no stop seen), not at the pool's size. GET_ENTITY_SCRIPT gives the owning
// script's thread id (a small number: 7 for a plugin's own cars and peds, measured on larp 2026-12-19, not a name hash as first
// assumed), so the tally is over the pool's entities that are mission entities, by that id; the name hash comes from the id.
constexpr uint64_t kGetEntityScript = 0x5B4D4934A2E49B9Eull, kIsMissionEntity = 0xB24B442EEC7E6F09ull, kThisThreadId = 0x9410969FAAADA3CBull,
                   kHashOfThread = 0xCA4D7C2F8DB34762ull;
constexpr int kScriptLimit[3] = {120, 98, 0};  // peds, vehicles, objects (none seen)

std::vector<VhScriptSpawns> scriptTally(int onlyKind = -1) {
    std::vector<VhScriptSpawns> out;
    nativeInit(0x6471F11FF69D8A77ull);  // PLAYER_PED_ID
    const uint64_t* pr = nativeCall();
    const Entity player{pr[0], pr[1]};
    for (int kind = VH_WORLD_PEDS; kind <= VH_WORLD_OBJECTS; kind++) {
        if (onlyKind >= 0 && kind != onlyKind) continue;
        const int n = worldGetAll(kind, nullptr, 0);
        if (n <= 0) continue;
        std::vector<Entity> ents(static_cast<size_t>(n) + 32);
        const int got = std::min<int>(worldGetAll(kind, ents.data(), static_cast<int>(ents.size())), static_cast<int>(ents.size()));
        for (int i = 0; i < got; i++) {
            // the player's own ped is left out: it reads as owned by the plugins' thread after a run's spawns, and is no spawn of a script
            if (kind == VH_WORLD_PEDS && ents[i].a == player.a && ents[i].b == player.b) continue;
            nativeInit(kIsMissionEntity), nativePush64(ents[i].a), nativePush64(ents[i].b);
            if (!(nativeCall()[0] & 0xFF)) continue;
            nativeInit(kGetEntityScript), nativePush64(ents[i].a), nativePush64(ents[i].b);
            const uint32_t thread = static_cast<uint32_t>(nativeCall()[0]);
            if (!thread) continue;
            VhScriptSpawns* s = nullptr;
            for (auto& o : out)
                if (o.thread == thread) s = &o;
            if (!s) {
                nativeInit(kHashOfThread), nativePush64(thread);
                out.push_back(VhScriptSpawns{thread, static_cast<uint32_t>(nativeCall()[0]), 0, 0, 0}), s = &out.back();
            }
            (kind == VH_WORLD_VEHICLES ? s->vehicles : kind == VH_WORLD_PEDS ? s->peds : s->objects)++;
        }
    }
    return out;
}

// How many of KIND the calling script thread owns now, and the limit it stops at (0: none seen)
int scriptOwned(int kind) {
    nativeInit(kThisThreadId);
    const uint32_t me = static_cast<uint32_t>(nativeCall()[0]);
    for (const auto& s : scriptTally(kind))
        if (s.thread == me) return kind == VH_WORLD_VEHICLES ? s.vehicles : kind == VH_WORLD_PEDS ? s.peds : s.objects;
    return 0;
}

// A spawn at the script's limit is refused here, at once, with the count: the game would take the call and let it time out
// ("not done after 300 frames")
bool atScriptLimit(int kind, const char* what) {
    if (kind < 0 || kind > 2 || !kScriptLimit[kind]) return false;
    const int owned = scriptOwned(kind);
    if (owned < kScriptLimit[kind]) return false;
    vhLog("%s: refused: this script already owns %d %s, the most the game lets one script own (letting some go, or deleting them, makes room)", what, owned,
          kind == VH_WORLD_VEHICLES ? "vehicles" : "peds");
    return true;
}

bool ready(const char* what) {
    // An unload handler's stand-in script has no fiber: scriptWait returns at once, so the task would be left behind
    if (!scriptCanWait()) return vhLog("%s: refused: it waits for the game, so only a script can call it", what), false;
    // The task and handle layouts below were read from build 1.0.2.1: another build gets a kBuilds row once checked
    if (!knownBuild()) return vhLog("%s: off: game build %u is not one ViceHook knows (docs/NEW-BUILD.md)", what, getGameVersion()), false;
    std::string off = patternNeed({P_PIN, P_UNPIN});
    if (!off.empty()) vhLog("%s: spawning is %s", what, off.c_str());
    return off.empty();
}

// The entity pools (B5, B27). A pool's global points at a header: +0x00 the entities, +0x08 u32 stride, +0x0C u32
// capacity, +0x10 u32 used, +0x28 one u32 of flags per slot, +0x30 u32 mask. Entity +0x30 is its type (2 vehicle,
// 3 ped, 4 object). Layout seen in VISE (MIT).
struct PoolHeader {
    uint64_t storage;
    uint32_t stride, capacity, used, reserved;
    uint64_t pages, freeHead, slots;
    uint32_t mask, pad;
};
const char* const kPoolName[] = {"peds", "vehicles", "objects"};
// KIND's header (VH_WORLD_PEDS, _VEHICLES or _OBJECTS), checked; false when the pattern is missing or it doesn't
// read as a pool
bool poolHeader(int kind, PoolHeader* h) {
    static const EnginePattern kPool[] = {P_PED_POOL, P_VEHICLE_POOL, P_OBJECT_POOL};
    if (kind < VH_WORLD_PEDS || kind > VH_WORLD_OBJECTS || !pattern(kPool[kind]).at) return false;
    uint64_t at = 0;
    return memRead(pattern(kPool[kind]).at, &at, 8) && at && memRead(reinterpret_cast<void*>(at), h, sizeof(*h)) &&
           h->storage >= 0x10000 && h->slots >= 0x10000 && h->stride >= 0x40 && h->stride <= 0x4000 && h->capacity &&
           h->capacity <= 65536 && h->mask && h->used <= h->capacity;
}
}  // namespace

VH_API BOOL spawnObject(uint64_t modelKey, Vector3 pos, Object* out) {
    const char* what = "spawnObject";
    if (!out || !ready(what)) return FALSE;
    uint32_t token = tokenFor(kObjectTask);
    if (!token) return vhLog("%s: no object task type in this script program", what), FALSE;
    // the game's own calls: model, position, false, true, (unread), false, false, 0, cancel token, type token
    uint64_t cells[11] = {modelKey, 0, 0, 0, 1, 0, 0, 0, 0, 0, token};
    memcpy(&cells[1], &pos, 16);
    nativeInit(kCreateObject);
    for (uint64_t c : cells) nativePush64(c);
    return finish(nativeCall()[0], out, what);
}

VH_API BOOL spawnPed(uint64_t modelKey, Vector3 pos, float heading, Ped* out) {
    const char* what = "spawnPed";
    if (!out || !ready(what) || atScriptLimit(VH_WORLD_PEDS, what)) return FALSE;
    uint32_t token = tokenFor(kPedTask);
    if (!token) return vhLog("%s: no ped task type in this script program", what), FALSE;
    // The game's own calls: model, position, heading, true, false, true, (unread), a per-call u64 (0 works),
    // -15793149, true, two cells {0, a managed object} (0, 0 work), type token.
    uint64_t cells[14] = {modelKey, 0, 0, 0, 1, 0, 1, 0, 0, static_cast<uint32_t>(-15793149), 1, 0, 0, token};
    memcpy(&cells[1], &pos, 16);
    memcpy(&cells[3], &heading, 4);
    nativeInit(kCreatePed);
    for (uint64_t c : cells) nativePush64(c);
    if (!finish(nativeCall()[0], out, what)) return FALSE;
    // A ped made with these cells (a mission scene's) is hidden: IS_ENTITY_VISIBLE false, nothing drawn (seen in game
    // 2026-12-13 under larp; vehicles and objects show by themselves). Which cell, if any, says so is not known.
    nativeInit(kSetEntityVisible);
    for (uint64_t c : {out->a, out->b, uint64_t{1}}) nativePush64(c);
    nativeCall();
    return TRUE;
}

VH_API BOOL spawnVehicle(uint64_t modelKey, Vector3 pos, float heading, Vehicle* out) {
    const char* what = "spawnVehicle";
    if (!out || !ready(what) || atScriptLimit(VH_WORLD_VEHICLES, what)) return FALSE;
    uint32_t token = tokenFor(kVehicleTask);
    if (!token) return vhLog("%s: no vehicle task type in this script program", what), FALSE;
    // The 96-byte block as the game's own calls fill it: model at +0x00, -1 at +0x1C, position at +0x20,
    // heading at +0x30, flags 0x10100 at +0x38, -1.0f at +0x54; then the cancel token (0) and the type token.
    uint64_t cells[14] = {modelKey, 0, 0, 0xFFFFFFFF00000000ull};
    memcpy(&cells[4], &pos, 12);
    memcpy(&cells[6], &heading, 4);
    cells[7] = 0x10100, cells[10] = 0xBF80000000000000ull, cells[13] = token;
    nativeInit(kCreateVehicle);
    for (uint64_t c : cells) nativePush64(c);
    return finish(nativeCall()[0], out, what);
}

// Gives one weapon as the game's own cheats do (the RPG cheat, program 0xC3607FD5 f_17caf): VI_GIVE_ITEM_TO_PED_ASYNC
// with the ped (2 cells), a 48-byte request (6 cells), a cancel token (0) and the give task type's token. Request:
// +0x10 the weapon key (joaat of the WEAPONSPEC_* name), +0x18 mode 2 (the ped's usual quantity), +0x1C -1,
// +0x24 the reason joaat("Default"). Found offline (research 2026-12-10: handler 0x4A87F20, check 0x192DA80).
namespace {
// With ITEM, the task's reference to the item the game made (+0x28) goes there, and the give counts only when it is
// set: a give the game turned down (an item it won't give, one the ped has already) ends with no error and it 0.
BOOL give(const char* what, Ped ped, uint32_t key, uint32_t mode, uint32_t amount, Entity* item = nullptr) {
    if (!key || !ready(what)) return FALSE;
    uint32_t token = tokenFor(kGiveTask);
    if (!token) return vhLog("%s: no give task type in this script program", what), FALSE;
    uint32_t req[12] = {};
    req[4] = key, req[6] = mode, req[7] = amount, req[9] = 0xE4DF46D5;
    uint64_t cells[10] = {};
    memcpy(&cells[0], &ped, sizeof(Entity));
    memcpy(&cells[2], req, sizeof(req));
    cells[9] = token;
    nativeInit(kGiveItem);
    for (uint64_t c : cells) nativePush64(c);
    if (!finish(nativeCall()[0], item, what)) {
        if (item) vhLog("%s: the game gave nothing for 0x%08X (it turned the give down, or the ped has it already)", what, key);
        return FALSE;
    }
    vhLog("%s: gave 0x%08X (mode %u, amount %d)", what, key, mode, static_cast<int>(amount));
    return TRUE;
}
}  // namespace

VH_API BOOL giveWeapon(Ped ped, uint32_t weaponKey) { return give("giveWeapon", ped, weaponKey, 2, 0xFFFFFFFF); }

// The same request with mode 1 (exactly this amount) at +0x18 and the count at +0x1C. Since 0.14.0.
VH_API BOOL giveItem(Ped ped, uint32_t itemKey, int count) {
    if (count < 1 || count > 65535) return vhLog("giveItem: a count is 1 to 65535, not %d", count), FALSE;
    // The ped's own state decides: the game can make the item and still not leave it with the ped (seen 2026-12-18:
    // weapons made but never held, cash that never reached the wallet). It got the item if it now has a weapon by
    // that key it hadn't had, or the item's count went up.
    constexpr uint64_t kHasWeapon = 0x770BD74372134FD0ull;
    auto hasWeapon = [&] {
        nativeInit(kHasWeapon), nativePush64(ped.a), nativePush64(ped.b), nativePush64(itemKey), nativePush64(0), nativePush64(0);
        return (nativeCall()[0] & 0xFF) != 0;
    };
    const bool had = hasWeapon();
    const int before = itemCount(ped, itemKey);
    Entity item{};
    if (!give("giveItem", ped, itemKey, 1, static_cast<uint32_t>(count), &item)) return FALSE;
    const bool has = hasWeapon();
    const int after = itemCount(ped, itemKey);
    vhLog("giveItem: 0x%08X: has the weapon %d -> %d, count %d -> %d", itemKey, had, has, before, after);
    if ((has && !had) || after > before) return TRUE;
    vhLog("giveItem: the game made 0x%08X but the ped hasn't got it", itemKey);
    return FALSE;
}

// ---- B18: outfits, time-cycle, money, a ped in an outfit (sdk/inc/main.h). The outfit route was seen in VISE
// (github.com/letilav0/VISE, MIT; docs/luau-cookbook.md and core/src/outfit_collections.cpp): a collection the
// game fills from a ped, loaded by the engine function behind the game's own script loads (P_OUTFIT_REQUEST), then
// its appearance request applied to the ped once loaded.
namespace {
constexpr uint64_t kRequestCollection = 0xF3C87E2F9F2FF6B1ull, kCopyPedToCollection = 0xB50C7619AE6B8700ull,
                   kCollectionAppearance = 0xAFA09F8BEEEE7FB7ull, kRequestLoaded = 0xFCB8DFE9665755DBull,
                   kApplyItemToPed = 0x33E80177B03DA5B6ull, kReleaseCollection = 0x8D7FC24751107432ull,
                   kTransitionTimecycle = 0x0B7E27F3006D85F6ull, kTimecycleStrength = 0x3AB3C0C80248B363ull,
                   kClearTimecycle = 0x29CB6E04F1C0B50Dull, kTimecycleIndex = 0x6C1D4C2C58FAC6BDull,
                   kInventoryOfPed = 0x5C09919CEC2DCB5Dull, kItemCountById = 0x0368842118780FA2ull,
                   kStatGetInt = 0x37FD10C1898043D5ull, kPlayerPedId = 0x6471F11FF69D8A77ull;
uint64_t f32(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
bool validCollection(uint32_t c) { return c && (c & 0xFFFF) != 0xFFFF; }
}  // namespace

VH_API uint32_t outfitSave(Ped ped) {
    nativeInit(kRequestCollection);
    const uint32_t c = static_cast<uint32_t>(nativeCall()[0]);
    if (!validCollection(c)) return vhLog("outfitSave: the game gave no outfit collection"), 0;
    nativeInit(kCopyPedToCollection);
    for (uint64_t v : {ped.a, ped.b, uint64_t{c}}) nativePush64(v);
    if (!(nativeCall()[0] & 0xFF)) {
        nativeInit(kReleaseCollection), nativePush64(c), nativeCall();
        return vhLog("outfitSave: the game did not copy the ped's outfit"), 0;
    }
    return c;
}

VH_API void outfitRelease(uint32_t outfit) {
    if (!validCollection(outfit)) return;
    nativeInit(kReleaseCollection), nativePush64(outfit), nativeCall();
}

VH_API BOOL outfitApply(Ped ped, uint32_t outfit) {
    const char* what = "outfitApply";
    if (!scriptCanWait()) return vhLog("%s: refused: it waits for the game, so only a script can call it", what), FALSE;
    if (!validCollection(outfit)) return vhLog("%s: 0x%08X is not an outfit", what, outfit), FALSE;
    std::string off = patternNeed({P_OUTFIT_REQUEST});
    if (!off.empty()) return vhLog("%s: outfits are %s", what, off.c_str()), FALSE;
    // bool request(u32 collection, u8 owner, const void* onLoaded, const void* onFailed): owner 6 as the game's
    // script-side loads pass it; each callback a 32-byte delegate the game copies, all zero for none
    alignas(32) static const uint8_t none[32] = {};
    auto request = reinterpret_cast<bool (*)(uint32_t, uint8_t, const void*, const void*)>(pattern(P_OUTFIT_REQUEST).at);
    // false also for one loaded before (its second use, seen in game 2026-12-17): its look is there all the same
    const bool asked = request(outfit, 6, none, none);
    nativeInit(kCollectionAppearance), nativePush64(outfit);
    const uint64_t* r = nativeCall();
    const uint64_t req[2] = {r[0], r[1] & 0xFFFFFFFFull};  // 12 bytes; the game leaves the rest as it was
    for (int frame = 0;; frame++) {  // loaded in 1 to 4 frames in VISE's tests; 5 s at most (1 s for one not asked)
        nativeInit(kRequestLoaded), nativePush64(req[0]), nativePush64(req[1]);
        if (nativeCall()[0] & 0xFF) break;
        if (frame > (asked ? 300 : 60))
            return vhLog("%s: outfit 0x%08X %s", what, outfit, asked ? "did not load in 5 s" : "would not load"), FALSE;
        scriptWait(0);
    }
    nativeInit(kApplyItemToPed);
    for (uint64_t v : {ped.a, ped.b, req[0], req[1], uint64_t{0}}) nativePush64(v);
    pedDressOwn(ped.a, ped.b);  // not one the game made itself (pedsDressed)
    const bool on = nativeCall()[0] & 0xFF;
    pedDressOwn(ped.a, ped.b);  // its list add can come a little later
    return on ? TRUE : (vhLog("%s: the game did not put outfit 0x%08X on the ped", what, outfit), FALSE);
}

VH_API BOOL spawnPedOutfit(uint64_t modelKey, Vector3 pos, float heading, uint32_t outfit, Ped* out) {
    if (!spawnPed(modelKey, pos, heading, out)) return FALSE;
    return outfitApply(*out, outfit);  // the ped stays when the outfit doesn't take: *out is set either way
}

VH_API BOOL timecycleSet(uint32_t modifier, float strength) {
    nativeInit(kTransitionTimecycle), nativePush64(modifier), nativePush64(f32(0.0f)), nativeCall();
    nativeInit(kTimecycleStrength), nativePush64(f32(strength)), nativeCall();
    if (!scriptCanWait()) return TRUE;  // can't see yet: the game takes it on in a frame or two
    for (int frame = 0; frame < 10; frame++) {
        scriptWait(0);
        nativeInit(kTimecycleIndex);
        if (static_cast<int32_t>(nativeCall()[0]) >= 0) return TRUE;
    }
    return vhLog("timecycleSet: no time-cycle modifier 0x%08X in this game", modifier), FALSE;
}

VH_API void timecycleClear() {
    nativeInit(kClearTimecycle), nativeCall();
    nativeInit(kTimecycleStrength), nativePush64(f32(1.0f)), nativeCall();
}

// Single time-cycle variables (docs/PLUGINS.md). The manager (P_TC_MANAGER) keeps this frame's value of each variable
// at +0x2480, a float by the variable's place in the table (P_TC_VARS). A set variable goes in a modifier of ViceHook's
// own, listed for the game every frame (P_TC_PUSH) at strength 1 with both values the set one, so the game's own blend
// gives that value (each kind ViceHook has seen: lerp, lerp by the second value, max, take, clamp; max only for values
// of 0 and up). Its fields are those of the game's modifiers: +4 count and +8 rows (12 bytes: place, value, second
// value), +0x48 flags, +0x50 priority, +0x54 -1 (no strength curve), +0x58 1.0.
namespace {
struct TcRow { int32_t place; float v1, v2; };
constexpr int kTcMaxRows = 256;
std::mutex g_tcLock;
std::vector<std::pair<uint32_t, float>> g_tcSet;  // the set variables, by joaat name
alignas(16) TcRow g_tcRows[kTcMaxRows];
alignas(16) uint8_t g_tcMod[0x60];

// The variable's place in the table, or -1. The table is read once, after the game has filled it.
int tcPlace(uint32_t name) {
    static std::vector<uint32_t> names;
    if (names.empty()) {
        const uint8_t* rows = *reinterpret_cast<uint8_t* const*>(pattern(P_TC_VARS).at);
        for (int i = 0; rows && i < 4096 && *reinterpret_cast<const int32_t*>(rows + i * 24) == i; i++)
            names.push_back(*reinterpret_cast<const uint32_t*>(rows + i * 24 + 4));
    }
    auto it = std::find(names.begin(), names.end(), name);
    return it == names.end() ? -1 : static_cast<int>(it - names.begin());
}
}  // namespace

VH_API BOOL timecycleVarGet(uint32_t var, float* value) {
    if (!value) return FALSE;
    if (std::string off = patternNeed({P_TC_VARS, P_TC_MANAGER}); !off.empty()) return vhLog("timecycleVarGet: %s", off.c_str()), FALSE;
    const int place = tcPlace(var);
    if (place < 0) return vhLog("timecycleVarGet: no time-cycle variable 0x%08X in this game", var), FALSE;
    *value = reinterpret_cast<const float*>(pattern(P_TC_MANAGER).at + 0x2480)[place];
    return TRUE;
}

VH_API BOOL timecycleVarSet(uint32_t var, float value) {
    if (std::string off = patternNeed({P_TC_VARS, P_TC_MANAGER, P_TC_PUSH}); !off.empty()) return vhLog("timecycleVarSet: %s", off.c_str()), FALSE;
    if (tcPlace(var) < 0) return vhLog("timecycleVarSet: no time-cycle variable 0x%08X in this game", var), FALSE;
    std::lock_guard<std::mutex> lock(g_tcLock);
    auto it = std::find_if(g_tcSet.begin(), g_tcSet.end(), [&](auto& v) { return v.first == var; });
    if (it != g_tcSet.end()) return it->second = value, TRUE;
    if (g_tcSet.size() >= kTcMaxRows) return vhLog("timecycleVarSet: %d variables are set already, the most", kTcMaxRows), FALSE;
    g_tcSet.emplace_back(var, value);
    return TRUE;
}

VH_API void timecycleVarClear(uint32_t var) {
    std::lock_guard<std::mutex> lock(g_tcLock);
    if (!var) return g_tcSet.clear();
    g_tcSet.erase(std::remove_if(g_tcSet.begin(), g_tcSet.end(), [&](auto& v) { return v.first == var; }), g_tcSet.end());
}

void timecycleVarsDrop() { timecycleVarClear(0); }

// Each frame on the game's thread: the set variables listed for the game. The rows and the modifier stay where they
// are (the game reads them later in the frame); only their values change here.
void timecycleTick() {
    std::lock_guard<std::mutex> lock(g_tcLock);
    if (g_tcSet.empty() || !pattern(P_TC_PUSH).at) return;
    int n = 0;
    for (auto& [var, value] : g_tcSet)
        if (int place = tcPlace(var); place >= 0) g_tcRows[n++] = {place, value, value};
    memset(g_tcMod, 0, sizeof(g_tcMod));
    auto put = [&](int at, auto v) { memcpy(g_tcMod + at, &v, sizeof(v)); };
    put(0, int32_t{1}), put(4, int32_t{n}), put(8, static_cast<TcRow*>(g_tcRows)), put(0x48, uint32_t{4}), put(0x50, int32_t{13100});
    put(0x54, int32_t{-1}), put(0x58, 1.0f);
    reinterpret_cast<void (*)(void*, float, int)>(pattern(P_TC_PUSH).at)(g_tcMod, 1.0f, -1);
}

namespace {
constexpr uint32_t kCurrencyCash = 0x7C407083, kPayReason = 0xBC9403C8;
// The pay-in itself, under a guard: false when it faulted. No C++ objects here (__try).
constexpr uint32_t kUseReason = 0x518E5C1C;  // the pay-out's reason when the game uses up an item
bool payGuarded(void* fn, uint64_t first, uint32_t* tx, int64_t amount, uint32_t reason, const uint8_t* flags) {
    __try {
        reinterpret_cast<void (*)(uint64_t, uint32_t*, uint32_t, int64_t, uint32_t, const uint8_t*)>(fn)(first, tx, kCurrencyCash, amount, reason, flags);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
uint8_t* localInventoryGuarded(void* fn) {
    __try {
        return reinterpret_cast<uint8_t* (*)()>(fn)();
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}
}  // namespace

// A deposit into the stash (the bank's faulted in the commit step, in game 2026-12-17): the pay-in's own steps (its body, where the pay-in's first bytes jump),
// with that bucket's definition where the pay-in passes none, as VISE's menu does for the bank (MIT; credited there to
// ACDevkit/Kerosene). Each step is the call at its place in the body (build 1.0.2.1 game+0x2EC47E0): +0x37 open a
// transaction, +0x80 find the slots, +0x109 make a change, +0x118 add it, +0x120 free it, +0x152 commit, +0x1B1 free
// a grown list; the "no item" id is read at +0xD2. Returns the transaction id, NONE when none was made, or 0 when the
// body is not as expected or a step faulted.
// The cash stacks of one bucket of the player's inventory (the stash, BuckMe checking, Family Savings), read the way
// the game's own quantity-in-a-bucket sum reads them (1.0.2.1 game+0xB1EF00): it asks inventory_ready(inventory+0x0C,
// inventory+0x10), takes the bucket's definition, and gives inventory_for_each a 0x70-byte closure: its payload at +0x00
// (16-byte aligned), the call at +0x50, copy at +0x58 (the game's copies the payload's 16 bytes) and destroy at +0x60
// (the game's does nothing). The game's call (game+0x2ECB9F0) gets (payload, entry, variant), passes item_lookup the
// entry's list (+0x08) and u16 count (+0x10), and adds the item's quantity (+0x18). Here the call keeps the items
// instead, and moneyGet sums them. A bucket at $0 has no stack.
namespace {
struct CashStacks {
    void* lookup;
    uint8_t* items[8];
    uint32_t count;
};
uint32_t collectCash(void* payload, const void* element, uint32_t variant) {
    CashStacks* c = nullptr;
    memcpy(&c, payload, sizeof(c));
    const void* list = nullptr;
    uint16_t n = 0;
    memcpy(&list, static_cast<const uint8_t*>(element) + 8, sizeof(list));
    memcpy(&n, static_cast<const uint8_t*>(element) + 0x10, sizeof(n));
    uint8_t* it = reinterpret_cast<uint8_t* (*)(const void*, uint16_t, uint32_t, uint32_t)>(c->lookup)(list, n, 0x7C407083, variant);
    if (it && c->count < 8 && std::find(c->items, c->items + c->count, it) == c->items + c->count) c->items[c->count++] = it;
    return 1;
}
void copyClosure(void* to, const void* from) {
    if (to) memcpy(to, from, 16);
}
void destroyClosure() {}
struct alignas(16) Closure {
    void* payload;
    uint8_t pad[0x48];
    void* call;
    void* copy;
    void* destroy;
    uint64_t tail;
};
static_assert(sizeof(Closure) == 0x70, "the game's closure is 0x70 bytes");
bool cashStacksGuarded(void* ready, void* forEach, uint8_t* inventory, const void* def, CashStacks* c) {
    Closure k{};
    k.payload = c, k.call = reinterpret_cast<void*>(&collectCash), k.copy = reinterpret_cast<void*>(&copyClosure);
    k.destroy = reinterpret_cast<void*>(&destroyClosure);
    __try {
        uint32_t id;
        uint64_t storage;
        memcpy(&id, inventory + 0x0C, 4), memcpy(&storage, inventory + 0x10, 8);
        if (!reinterpret_cast<int (*)(uint32_t, uint64_t)>(ready)(id, storage)) return false;
        reinterpret_cast<void (*)(void*, const void*, void*)>(forEach)(inventory, def, &k);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// The stacks' sum; -1 when reading one faulted.
int64_t stacksSumGuarded(uint8_t* const* items, uint32_t n) {
    __try {
        int64_t sum = 0;
        for (uint32_t i = 0; i < n; i++) sum += *reinterpret_cast<const int64_t*>(items[i] + 0x18);
        return sum;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}
}  // namespace

static int g_depositStep;  // the step a deposit was at, for the log when it fails
static uint32_t depositGuarded(uint8_t* thunk, const void* def, uint64_t query, int64_t amount, uint32_t none) {
    g_depositStep = 0;
    auto target = [](uint8_t* call) { int32_t d; memcpy(&d, call + 1, 4); return call + 5 + d; };
    __try {
        if (thunk[3] != 0x0F || thunk[4] != 0x8F) return 0;
        int32_t jd;
        memcpy(&jd, thunk + 5, 4);
        uint8_t* body = thunk + 9 + jd;
        for (int off : {0x37, 0x80, 0x109, 0x118, 0x120, 0x152, 0x1B1})
            if (body[off] != 0xE8) return 0;
        if (body[0xCE] != 0xC5 || body[0xCF] != 0xF8 || body[0xD0] != 0x28 || body[0xD1] != 0x05) return 0;
        int32_t nd;
        memcpy(&nd, body + 0xD2, 4);
        const uint8_t* noItem = body + 0xD6 + nd;
        auto openTx = reinterpret_cast<uint8_t* (*)(uint64_t, uint32_t, uint8_t, uint64_t)>(target(body + 0x37));
        auto findSlots = reinterpret_cast<bool (*)(uint64_t, uint32_t, int64_t, void*, const void*, uint64_t)>(target(body + 0x80));
        auto makeChange = reinterpret_cast<void (*)(void*, uint32_t, int64_t, void*, uint32_t, uint8_t, uint32_t, const void*, uint64_t, uint8_t)>(target(body + 0x109));
        auto addChange = reinterpret_cast<void (*)(void*, void*, uint8_t)>(target(body + 0x118));
        auto freeChange = reinterpret_cast<void (*)(void*)>(target(body + 0x120));
        auto commit = reinterpret_cast<void (*)(uint64_t, uint32_t*, uint8_t**)>(target(body + 0x152));
        auto freeList = reinterpret_cast<void (*)(void*)>(target(body + 0x1B1));
        g_depositStep = 1;
        uint8_t* tx = openTx(query, kPayReason, 0, 0);
        if (!tx) return none;
        struct List { uint32_t cap, count; uint8_t* items; alignas(16) uint8_t inline_[4 * 0x38]; } list{};
        list.cap = 4, list.items = list.inline_;
        alignas(16) uint8_t change[0x200];
        g_depositStep = 2;
        if (findSlots(query, kCurrencyCash, amount, &list, def, 0)) {
            g_depositStep = 3;
            for (uint32_t i = 0; i < list.count; i++) {
                uint8_t* e = list.items + i * 0x38;
                const uint32_t slot = *reinterpret_cast<uint32_t*>(e + 0x30);
                const int64_t part = *reinterpret_cast<int64_t*>(e + 0x20);
                if (!slot || !*reinterpret_cast<uint64_t*>(e) || !*reinterpret_cast<uint64_t*>(e + 8) || part <= 0) continue;
                makeChange(change, kCurrencyCash, part, e, slot, 0, kPayReason, noItem, 0, 1);
                addChange(tx, change, 0);
                freeChange(change);
            }
        }
        g_depositStep = 4;
        uint32_t id = none;
        if (*reinterpret_cast<uint32_t*>(tx + 0x16C)) commit(query, &id, &tx);
        else reinterpret_cast<void (*)(uint8_t*, int)>((*reinterpret_cast<void***>(tx))[3])(tx, 1);
        if (list.items != list.inline_ && list.items) freeList(list.items);
        return id;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
static const void* definitionGuarded(void* fn, uint32_t pathset) {
    __try {
        return reinterpret_cast<const void* (*)(uint32_t)>(fn)(pathset);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

// The buckets of the player's inventory that hold the stash and the bank accounts (VH_MONEY_STASH, _CHECKING, _SAVINGS).
static const uint32_t kMoneyPathset[] = {0, 0xA1768710, 0x545AA73A, 0x3CC9BCDC};
// The cash the game holds in one of those buckets, summed over its stacks the way the game's own totals sum them (the
// stash total game+0xB7C990, the bank total game+0xB7C940, both through game+0xB1EF00); 0 for a bucket with no stack,
// -1 when it can't be read (a pattern not found, no inventory yet, or not ready).
static int64_t bucketCash(int which, uint32_t* stacks = nullptr) {
    if (!patternNeed({P_LOCAL_INVENTORY, P_ITEM_DEFINITION, P_INVENTORY_FOR_EACH, P_ITEM_LOOKUP, P_INVENTORY_READY}).empty()) return -1;
    uint8_t* inv = localInventoryGuarded(pattern(P_LOCAL_INVENTORY).at);
    const void* def = inv ? definitionGuarded(pattern(P_ITEM_DEFINITION).at, kMoneyPathset[which]) : nullptr;
    CashStacks c{pattern(P_ITEM_LOOKUP).at};
    if (!def || !cashStacksGuarded(pattern(P_INVENTORY_READY).at, pattern(P_INVENTORY_FOR_EACH).at, inv, def, &c)) return -1;
    if (stacks) *stacks = c.count;
    return stacksSumGuarded(c.items, c.count);
}

// Cash into the wallet as the game pays it in (a transaction of its own, which the HUD and the save see as any other
// pay): the player's inventory's transaction query at +0x198, the pay-in with currency_cash and the reason VISE
// passes; taken when the game gave it a transaction id. Seen in VISE (github.com/letilav0/VISE, MIT; core/src/cash.cpp).
// A negative amount takes cash out through the pay-out, as the game does when it uses up an item.
static uint32_t awardInto(const char* what, uint32_t inventory, uint32_t award, const GrantAttr* attrs, int n);

VH_API BOOL moneyAdd(int which, int64_t amount) {
    const char* what = "moneyAdd";
    if (which < VH_MONEY_WALLET || which > VH_MONEY_SAVINGS) return vhLog("%s: no money kind %d", what, which), FALSE;
    // Changing an account's cash stacks directly left the game's stash and bank stats out of step with them (in game
    // 2026-12-18), and the game's own commit faulted on both bank buckets (2026-12-17): neither is done until that is known
    if (which != VH_MONEY_WALLET && amount < 0) return vhLog("%s: taking out of the stash or a bank account is not done yet", what), FALSE;
    // Savings has only awards of fixed amounts (research 2026-12-18)
    if (which == VH_MONEY_SAVINGS) return vhLog("%s: deposits into Family Savings are not done yet", what), FALSE;
    if (amount == 0 || amount < -999999999 || amount > 999999999)
        return vhLog("%s: an amount is -999,999,999 to 999,999,999 and not 0, not %lld", what, static_cast<long long>(amount)), FALSE;
    if (!knownBuild()) return vhLog("%s: off: game build %u is not one ViceHook knows", what, getGameVersion()), FALSE;
    // Into BuckMe checking: the game's own deposit, the checking award 0x42B5AA6A with the amount, into inventory
    // 0xC0000002, which holds checking whoever plays (vh-reach, from the save files). In game 2026-12-18 on a copy of
    // our save Recalibration: checking $2300 -> $2400. A save where the account isn't open yet has no checking stack:
    // the grant then makes a transaction but nothing lands, so that is refused here.
    if (which == VH_MONEY_CHECKING) {
        if (!onScriptThread()) return vhLog("%s: checking is refused off the script thread", what), FALSE;
        if (amount > 16777216) return vhLog("%s: the game's grant carries the amount as a float: up to $16,777,216 into checking at once", what), FALSE;
        uint32_t stacks = 0;
        if (bucketCash(VH_MONEY_CHECKING, &stacks) < 0) return vhLog("%s: BuckMe checking can't be read now", what), FALSE;
        if (!stacks) return vhLog("%s: BuckMe checking isn't open in this save yet (the game opens it at Buck Me, chapter 1)", what), FALSE;
        const GrantAttr cash{0x5A4BCFC9, static_cast<float>(amount)};
        const uint32_t tx = awardInto(what, 0xC0000002, 0x42B5AA6A, &cash, 1);
        if (!tx) return FALSE;
        vhLog("%s: $%lld into BuckMe checking, transaction %u", what, static_cast<long long>(amount), tx);
        return TRUE;
    }
    std::string off = amount > 0 ? patternNeed({P_PAY_CREDIT, P_NO_TRANSACTION, P_LOCAL_INVENTORY})
                                 : patternNeed({P_PAY_OUT, P_NO_TRANSACTION, P_LOCAL_INVENTORY});
    if (!off.empty()) return vhLog("%s: money is %s", what, off.c_str()), FALSE;
    uint8_t* inv = localInventoryGuarded(pattern(P_LOCAL_INVENTORY).at);
    uint64_t query = 0;
    if (!inv || !memRead(inv + 0x198, &query, 8) || query < 0x10000)
        return vhLog("%s: no inventory for the player yet", what), FALSE;
    uint32_t none = 0;
    memcpy(&none, pattern(P_NO_TRANSACTION).at, 4);
    uint32_t tx = none;
    if (which != VH_MONEY_WALLET) {
        if (!pattern(P_ITEM_DEFINITION).at) return vhLog("%s: the stash and bank are %s", what, patternNeed({P_ITEM_DEFINITION}).c_str()), FALSE;
        const void* def = definitionGuarded(pattern(P_ITEM_DEFINITION).at, kMoneyPathset[which]);
        if (!def) return vhLog("%s: no bucket 0x%08X in this game", what, kMoneyPathset[which]), FALSE;
        tx = depositGuarded(pattern(P_PAY_CREDIT).at, def, query, amount, none);
        if (!tx) {
            static const char* const kStep[] = {"its body is not as expected", "opening the transaction faulted", "finding the slots faulted",
                                                "making a change faulted", "committing faulted"};
            return vhLog("%s: a deposit into bucket 0x%08X: %s", what, kMoneyPathset[which], kStep[g_depositStep]), FALSE;
        }
        if (tx == none) return vhLog("%s: the game made no transaction for $%lld into bucket 0x%08X", what, static_cast<long long>(amount), kMoneyPathset[which]), FALSE;
        vhLog("%s: $%lld into bucket 0x%08X, transaction %u", what, static_cast<long long>(amount), kMoneyPathset[which], tx);
        return TRUE;
    }
    if (amount < 0 && moneyGet(VH_MONEY_WALLET) < -amount)
        return vhLog("%s: the wallet has less than $%lld", what, static_cast<long long>(-amount)), FALSE;
    static const uint8_t flags[8] = {};
    const bool ran = amount > 0 ? payGuarded(pattern(P_PAY_CREDIT).at, query, &tx, amount, kPayReason, flags)
                                : payGuarded(pattern(P_PAY_OUT).at, reinterpret_cast<uint64_t>(inv + 0x190), &tx, -amount, kUseReason, nullptr);
    if (!ran) return vhLog("%s: the game's %s faulted", what, amount > 0 ? "pay-in" : "pay-out"), FALSE;
    if (tx == none) return vhLog("%s: the game made no transaction for $%lld", what, static_cast<long long>(amount)), FALSE;
    vhLog("%s: $%lld %s the wallet, transaction %u", what, static_cast<long long>(amount > 0 ? amount : -amount), amount > 0 ? "into" : "out of", tx);
    return TRUE;
}

// ---- B5: every ped, vehicle and object the game has, from its entity pools (poolHeader above)
namespace {
// The 16-byte handle natives take, under a guard; false when it faulted or the entity has none. Mode 0 only looks it
// up: mode 2 makes one for an entity without, and a walk of the objects that way filled a pool of the game's and
// stopped it (seen in game 2026-12-17).
bool handleGuarded(void* fn, uint64_t entity, Entity* out) {
    alignas(16) uint64_t h[2] = {};
    __try {
        reinterpret_cast<void (*)(uint64_t, uint64_t*, int)>(fn)(entity, h, 0);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
    for (uint64_t c : h)
        if (c == 0 || c == ~0ull || static_cast<uint32_t>(c) == 0xFFFFFFFFu || (c >> 32) == 0xFFFFFFFFu) return false;
    out->a = h[0], out->b = h[1];
    return true;
}
}  // namespace

// The pickups: the registry DOES_PICKUP_EXIST looks a handle up in is a list (node +0x08 the entry, +0x10 the next);
// an entry's vtable +0x08 gives its type (6 a pickup) and +0x28 what its handle is made from (+0x08 of that), by the
// game's own handle maker (the call at +0x40 of the lookup). Up to CAP into OUT; the count, or -1 when it faulted.
static int pickupsGuarded(uint8_t* resolve, Entity* out, int cap) {
    auto target = [](uint8_t* call) { int32_t d; memcpy(&d, call + 1, 4); return call + 5 + d; };
    __try {
        if (resolve[8] != 0xE8 || resolve[0x28] != 0xE8) return -1;
        uint8_t* lookup = target(resolve + 0x28);
        if (lookup[0x40] != 0xE8) return -1;
        auto owner = reinterpret_cast<uint8_t* (*)()>(target(resolve + 8));
        auto makeHandle = reinterpret_cast<void (*)(uint64_t*, const void*)>(target(lookup + 0x40));
        uint8_t* o = owner();
        if (!o) return 0;
        int n = 0;
        uint8_t* node = *reinterpret_cast<uint8_t**>(o + 0x20);
        for (int k = 0; node && k < 65536; k++, node = *reinterpret_cast<uint8_t**>(node + 0x10)) {
            uint8_t* e = *reinterpret_cast<uint8_t**>(node + 8);
            if (!e) continue;
            void** vt = *reinterpret_cast<void***>(e);
            if (reinterpret_cast<uint16_t (*)(void*)>(vt[1])(e) != 6) continue;
            uint8_t* src = reinterpret_cast<uint8_t* (*)(void*)>(vt[5])(e);
            if (!src) continue;
            alignas(16) uint64_t h[4] = {};
            makeHandle(h, src + 8);
            if (n < cap) out[n].a = h[0], out[n].b = h[1];
            n++;
        }
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

VH_API int worldGetAll(int kind, Entity* out, int cap) {
    const char* what = "worldGetAll";
    if (kind == VH_WORLD_PICKUPS) {
        if (cap < 0 || (cap && !out)) return -1;
        std::string off = patternNeed({P_PICKUP_RESOLVE});
        if (!off.empty()) return vhLog("%s: %s", what, off.c_str()), -1;
        const int n = pickupsGuarded(pattern(P_PICKUP_RESOLVE).at, out, cap);
        if (n < 0) vhLog("%s: the pickups' list can't be read", what);
        return n;
    }
    static const EnginePattern kPool[] = {P_PED_POOL, P_VEHICLE_POOL, P_OBJECT_POOL};
    static const uint8_t kType[] = {3, 2, 4};
    const char* const* kName = kPoolName;
    if (kind < VH_WORLD_PEDS || kind > VH_WORLD_OBJECTS || cap < 0 || (cap && !out)) return -1;
    std::string off = patternNeed({kPool[kind], P_ENTITY_HANDLE});
    if (!off.empty()) return vhLog("%s: %s", what, off.c_str()), -1;
    PoolHeader h{};
    if (!poolHeader(kind, &h)) return vhLog("%s: the %s pool can't be read", what, kName[kind]), -1;
    std::vector<uint32_t> flags(h.capacity);
    if (!memRead(reinterpret_cast<void*>(h.slots), flags.data(), flags.size() * 4)) return vhLog("%s: the %s pool's slots can't be read", what, kName[kind]), -1;
    std::vector<uint8_t> items(static_cast<size_t>(h.capacity) * h.stride);  // one read, not one per slot
    // Under VODKA 0.8.1 part of the storage block isn't readable in one piece (vicehook #83): then it's read region by
    // region, each readable region in one go, and slots in a region that can't be read are left out. Not slot by slot:
    // each read asks Windows about its pages, which took about 0.7 ms a read under larp (3.4 s for the objects pool).
    // ViceHook.ini [debug] pool_bulk_fail=1 makes that read fail on purpose, so the slot-by-slot path runs in a test
    static const bool drill = GetPrivateProfileIntW(L"debug", L"pool_bulk_fail", 0, (vhDir() + L"\\ViceHook.ini").c_str()) != 0;
    static bool saidDrill;
    if (drill && !saidDrill)
        saidDrill = true, vhLog("WARNING: TEST DRILL ON (ViceHook.ini [debug] pool_bulk_fail=1): worldGetAll's one read of a pool fails on purpose. For ViceHook's own tests only: take that line out of ViceHook.ini");
    const bool bulk = !drill && memRead(reinterpret_cast<void*>(h.storage), items.data(), items.size()) != FALSE;
    std::vector<std::pair<size_t, size_t>> readable;  // [from, to) offsets into items, when not read in one piece
    if (!bulk) {
        const uintptr_t start = static_cast<uintptr_t>(h.storage), end = start + items.size();
        for (uintptr_t a = start; a < end;) {
            MEMORY_BASIC_INFORMATION mi{};
            if (!VirtualQuery(reinterpret_cast<void*>(a), &mi, sizeof(mi))) break;
            const uintptr_t to = std::min<uintptr_t>(end, reinterpret_cast<uintptr_t>(mi.BaseAddress) + mi.RegionSize);
            if (to <= a) break;
            if (mi.State == MEM_COMMIT && !(mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) &&
                memRead(reinterpret_cast<void*>(a), items.data() + (a - start), to - a))
                readable.push_back({a - start, to - start});
            a = to;
        }
    }
    static bool saidRegions[3];
    if (!bulk && !saidRegions[kind])
        saidRegions[kind] = true, vhLog("%s: the %s pool's storage isn't readable in one piece: read region by region, %zu readable", what, kName[kind], readable.size());
    auto inReadable = [&](size_t off) {
        for (const auto& r : readable)
            if (off >= r.first && off < r.second) return true;
        return false;
    };
    int n = 0, typed = 0, full = 0;
    for (uint32_t i = 0; i < h.capacity; i++) {
        // a full mask is a used slot in all three pools: in the vehicle pool too, where VISE's vehicle code read it as
        // free (the counts agree with the pool's own count of used slots, seen in game 2026-12-17)
        if ((flags[i] & h.mask) != h.mask) continue;
        full++;
        const uint64_t e = h.storage + static_cast<uint64_t>(i) * h.stride;
        // peds and objects carry their type at +0x30; vehicles carry several (cars, bikes, boats...): not checked
        if (kind != VH_WORLD_VEHICLES) {
            const size_t at = static_cast<size_t>(i) * h.stride + 0x30;
            if (!bulk && !inReadable(at)) continue;
            if (items[at] != kType[kind]) continue;
        }
        typed++;
        Entity ent;
        if (!handleGuarded(pattern(P_ENTITY_HANDLE).at, e, &ent)) continue;
        if (n < cap) out[n] = ent;
        n++;
    }
    static bool said[3];
    if (!said[kind]) said[kind] = true, vhLog("%s: %s pool: capacity %u, %u used, mask 0x%X: %d slots used, %d of the kind, %d with a handle",
                                       what, kName[kind], h.capacity, h.used, h.mask, full, typed, n);
    return n;
}

// B27: how full a pool is, from its own header (the counts worldGetAll logs once)
VH_API BOOL poolCapacity(int kind, int* used, int* max) {
    PoolHeader h{};
    if (!poolHeader(kind, &h)) return FALSE;
    if (used) *used = static_cast<int>(h.used);
    if (max) *max = static_cast<int>(h.capacity);
    return TRUE;
}

// B27: how many of KIND the calling script owns (the mission entities it made), and the limit the game stops its spawns at
VH_API BOOL scriptSpawnCount(int kind, int* count, int* limit) {
    if (kind < VH_WORLD_PEDS || kind > VH_WORLD_OBJECTS) return FALSE;
    if (!scriptCanWait()) return FALSE;  // natives from a script only
    if (count) *count = scriptOwned(kind);
    if (limit) *limit = kScriptLimit[kind];
    return TRUE;
}

// B27: every script that owns a mission entity in the world: its name hash and how many of each kind
VH_API int scriptSpawnCounts(VhScriptSpawns* out, int cap) {
    if (!scriptCanWait() || (cap > 0 && !out)) return -1;
    const std::vector<VhScriptSpawns> all = scriptTally();
    for (int i = 0; i < cap && i < static_cast<int>(all.size()); i++) out[i] = all[i];
    return static_cast<int>(all.size());
}

// The engine object of a vehicle by its handle: the vehicle pool walked as worldGetAll does, each used slot's handle
// compared. 0 when it isn't found. (P_ENTITY_REF would not do: it only resolves a ped.)
uint64_t vehiclePointer(uint64_t ha, uint64_t hb) {
    const Entity e{ha, hb};
    PoolHeader h{};
    if (!pattern(P_ENTITY_HANDLE).at || !pattern(P_VEHICLE_POOL).at || !poolHeader(VH_WORLD_VEHICLES, &h)) return 0;
    std::vector<uint32_t> flags(h.capacity);
    if (!memRead(reinterpret_cast<void*>(h.slots), flags.data(), flags.size() * 4)) return 0;
    for (uint32_t i = 0; i < h.capacity; i++) {
        if ((flags[i] & h.mask) != h.mask) continue;
        const uint64_t at = h.storage + static_cast<uint64_t>(i) * h.stride;
        Entity ent;
        if (handleGuarded(pattern(P_ENTITY_HANDLE).at, at, &ent) && ent == e) return at;
    }
    return 0;
}

// ---- B11: the game's own HUD. The objective line: the game's objective manager, its set_text, print and clear and
// the scripts' UI lock, each reached from the two native handlers the patterns find (offsets below, checked by their
// first bytes); the slot is the manager's +0x130 (0x200 bytes), as VISE found it (MIT; docs/objective-text.md).
namespace {
struct ObjectiveFns {
    uint8_t *nativeLock, *lock, *unlock, *manager, *setText, *print, *clear;
};
uint8_t* relAt(uint8_t* p, int at) { int32_t d; memcpy(&d, p + at, 4); return p + at + 4 + d; }
bool startsWith(const uint8_t* p, const char* hex) {
    for (const char* s = hex; *s;) {
        if (*s == ' ') { s++; continue; }
        if (*s == '?') { p++, s++; continue; }
        if (*p++ != static_cast<uint8_t>(strtoul(std::string(s, 2).c_str(), nullptr, 16))) return false;
        s += 2;
    }
    return true;
}
bool objectiveFnsGuarded(ObjectiveFns* f) {
    __try {
        uint8_t* body = relAt(pattern(P_OBJECTIVE_SET).at, 0x11);
        if (body[0] != 0x48 || body[1] != 0x8D || body[2] != 0x0D || body[7] != 0xE8 || body[0x6A] != 0xE8) return false;
        f->nativeLock = relAt(body, 0x03), f->lock = relAt(body, 0x08), f->unlock = relAt(body, 0x77);
        uint8_t* wrapper = relAt(body, 0x6B);
        f->manager = relAt(wrapper, 0x0E), f->setText = relAt(wrapper, 0x1E);
        f->print = relAt(f->setText, 0x58);
        f->clear = relAt(relAt(pattern(P_OBJECTIVE_CLEAR).at, 0x1B), 0x11);
        return startsWith(f->lock, "41 57 41 56 56 57 55 53 48 83 EC 28 8B 69 1C") && startsWith(f->unlock, "48 8B 01 FF 49 10") &&
               startsWith(f->manager, "48 8B 05 ? ? ? ? C3") && startsWith(f->setText, "56 57 48 83 EC 28 48 8D 44 24 20 48 8D B9 30 01 00 00") &&
               startsWith(f->print, "56 57 48 83 EC 28 48 89 CE 8A 89 30 01 00 00") && startsWith(f->clear, "56 48 83 EC 20 80 B9 30 01 00 00 00");
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
char g_objectiveMine[0x200];  // the words hudObjective put there last: another objective of the game's is never touched
// 1 done, 0 the game shows an objective of its own (or no UI yet), -1 faulted. TEXT null: clear.
int objectiveGuarded(const ObjectiveFns& f, const char* text, int ms) {
    reinterpret_cast<void (*)(void*)>(f.lock)(f.nativeLock);
    int r = 0;
    __try {
        uint8_t* mgr = reinterpret_cast<uint8_t* (*)()>(f.manager)();
        if (mgr) {
            const char* slot = reinterpret_cast<const char*>(mgr + 0x130);
            const bool ours = !slot[0] || !strncmp(slot, g_objectiveMine, sizeof(g_objectiveMine));
            if (ours && text) {
                reinterpret_cast<void (*)(void*, const char*)>(f.setText)(mgr, text);
                reinterpret_cast<void (*)(void*, int32_t)>(f.print)(mgr, ms);
                r = 1;
            } else if (ours && slot[0]) {
                reinterpret_cast<void (*)(void*)>(f.clear)(mgr);
                r = 1;
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        r = -1;
    }
    reinterpret_cast<void (*)(void*)>(f.unlock)(f.nativeLock);
    return r;
}
int objectiveReadGuarded(const ObjectiveFns& f, char* out, int cap) {
    __try {
        uint8_t* mgr = reinterpret_cast<uint8_t* (*)()>(f.manager)();
        if (!mgr) return -1;
        const char* slot = reinterpret_cast<const char*>(mgr + 0x130);
        const int n = static_cast<int>(strnlen(slot, 0x1FF));
        if (out && cap > 0) snprintf(out, static_cast<size_t>(cap), "%.*s", n, slot);
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}
bool objectiveReady(ObjectiveFns* f, const char* what) {
    std::string off = patternNeed({P_OBJECTIVE_SET, P_OBJECTIVE_CLEAR});
    if (!off.empty()) return vhLog("%s: the objective line is %s", what, off.c_str()), false;
    if (!objectiveFnsGuarded(f)) return vhLog("%s: the objective's functions are not where this build's were", what), false;
    return true;
}
// The hint box: a HUD message of type 7 (0xF8 bytes) built as the game's constructor builds one, with the texts
// written by the game's set_string (title +0x60, body +0x70), then posted to the message manager under the UI lock.
struct HintFns {
    uint8_t *manager, *allocate, *ctor, *post, *baseInit, *partInit, *setString;
    void *vtable, *vtable2;
};
bool hintFnsGuarded(HintFns* h) {
    __try {
        uint8_t* b = pattern(P_HINT_BUILDER).at;
        h->manager = relAt(b, 0x19), h->allocate = relAt(b, 0x26), h->ctor = relAt(b, 0x37), h->post = relAt(b, 0x58);
        uint8_t* fields = h->ctor + 0x25;
        h->baseInit = relAt(h->ctor, 0x21), h->vtable = relAt(fields, 3), h->vtable2 = relAt(fields, 0x11), h->partInit = relAt(fields, 0x2A);
        h->setString = relAt(h->ctor + 0xEF, 0x10);
        return startsWith(h->manager, "48 8B 05 ? ? ? ? C3") && startsWith(h->allocate, "BA 10 00 00 00 E9") &&
               startsWith(h->ctor, "41 57 41 56 56 57 53 48 83 EC 60 4D 8B 48 20") && startsWith(h->post, "56 57 55 53 48 83 EC 38 4C 89 C6 45 8B 40 34") &&
               startsWith(h->baseInit, "41 56 56 57 55 53 48 83 EC 50") && startsWith(fields, "48 8D 05") && startsWith(fields + 0x0E, "48 8D 05") &&
               startsWith(h->partInit, "48 89 C8 48 8D 15") && startsWith(h->ctor + 0xEF, "4C 8D 76 60 E8") &&
               startsWith(h->setString, "56 57 48 83 EC 28 48 89 CE 48 89 D1 BA FF FF FF FF");
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
// The message's id, 0 when the game took none, -1 when it faulted
int hintGuarded(const ObjectiveFns& o, const HintFns& h, const char* title, const char* body, float seconds) {
    reinterpret_cast<void (*)(void*)>(o.lock)(o.nativeLock);
    int id = 0;
    __try {
        void* mgr = reinterpret_cast<void* (*)()>(h.manager)();
        uint8_t* msg = mgr ? reinterpret_cast<uint8_t* (*)(uint64_t)>(h.allocate)(0xF8) : nullptr;
        if (msg) {
            void* noSource = nullptr;
            reinterpret_cast<void (*)(void*, int, void**, void*)>(h.baseInit)(msg, 7, &noSource, nullptr);
            *reinterpret_cast<void**>(msg) = h.vtable, *reinterpret_cast<void**>(msg + 0x10) = h.vtable2;
            *reinterpret_cast<uint32_t*>(msg + 0x58) = 0, *reinterpret_cast<uint64_t*>(msg + 0x60) = 0;
            *reinterpret_cast<uint32_t*>(msg + 0x68) = 0, *reinterpret_cast<uint64_t*>(msg + 0x70) = 0;
            for (int off = 0x78; off < 0xF8; off += 0x10) reinterpret_cast<void (*)(void*)>(h.partInit)(msg + off);
            auto setString = reinterpret_cast<void (*)(void*, const char*)>(h.setString);
            if (title && *title) setString(msg + 0x60, title);
            setString(msg + 0x70, body);
            *reinterpret_cast<uint32_t*>(msg + 0x34) = 0xF77A5ECE;  // the hint's category, as the game's own hints carry
            *reinterpret_cast<uint32_t*>(msg + 0x38) = 0, *reinterpret_cast<uint32_t*>(msg + 0x3C) = 0, *reinterpret_cast<uint32_t*>(msg + 0x40) = 0;
            *reinterpret_cast<uint32_t*>(msg + 0x48) = 7;
            *reinterpret_cast<float*>(msg + 0x4C) = seconds;
            id = reinterpret_cast<int (*)(void*, int, void*)>(h.post)(mgr, 7, msg);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        id = -1;
    }
    reinterpret_cast<void (*)(void*)>(o.unlock)(o.nativeLock);
    return id;
}
bool textOk(const char* t, size_t max) {
    if (!t || strlen(t) > max) return false;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(t); *p; p++)
        if (*p < 0x20 || *p == 0x7F) return false;
    return true;
}
}  // namespace

VH_API int hudHint(const char* title, const char* body, float seconds) {
    const char* what = "hudHint";
    if (!body || !*body || !textOk(body, 255) || (title && !textOk(title, 255)) || !(seconds > 0) || seconds > 60)
        return vhLog("%s: a body of 1 to 255 bytes (and a title up to 255), no control characters, 0 to 60 s", what), 0;
    ObjectiveFns o;
    HintFns h;
    if (!objectiveReady(&o, what)) return 0;
    std::string off = patternNeed({P_HINT_BUILDER});
    if (!off.empty()) return vhLog("%s: the hint box is %s", what, off.c_str()), 0;
    if (!hintFnsGuarded(&h)) return vhLog("%s: the hint's functions are not where this build's were", what), 0;
    const int id = hintGuarded(o, h, title, body, seconds);
    if (id < 0) vhLog("%s: building the hint faulted", what);
    return id > 0 ? id : 0;
}
// The subtitle line: the game's own subtitle renderer (what its speech subtitles go through), add and remove on its
// data; the data's +0xB8 counts the handles it gave out.
namespace {
uint32_t subtitleGuarded(const char* text, uint32_t ms, uint32_t remove, uint32_t* count) {
    __try {
        uint8_t* data = *reinterpret_cast<uint8_t**>(pattern(P_SUBTITLE_DATA).at);
        if (!data) return 0;
        if (count) *count = *reinterpret_cast<uint32_t*>(data + 0xB8);
        if (remove) {
            reinterpret_cast<void (*)(void*, uint32_t*)>(pattern(P_SUBTITLE_REMOVE).at)(data, &remove);
            return 1;
        }
        return text ? reinterpret_cast<uint32_t (*)(void*, uint32_t, const char*)>(pattern(P_SUBTITLE_ADD).at)(data, ms, text) : 1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}
}  // namespace

VH_API uint32_t hudSubtitle(const char* text, int ms) {
    const char* what = "hudSubtitle";
    if (!text || !*text || !textOk(text, 511) || ms < 1 || ms > 30000)
        return vhLog("%s: a text of 1 to 511 bytes, no control characters, 1 to 30000 ms", what), 0;
    std::string off = patternNeed({P_SUBTITLE_ADD, P_SUBTITLE_REMOVE, P_SUBTITLE_DATA});
    if (!off.empty()) return vhLog("%s: subtitles are %s", what, off.c_str()), 0;
    const uint32_t h = subtitleGuarded(text, static_cast<uint32_t>(ms), 0, nullptr);
    if (!h) vhLog("%s: the game took no subtitle", what);
    return h;
}
VH_API BOOL hudSubtitleClear(uint32_t handle) {
    if (!handle || !patternNeed({P_SUBTITLE_ADD, P_SUBTITLE_REMOVE, P_SUBTITLE_DATA}).empty()) return FALSE;
    return subtitleGuarded(nullptr, 0, handle, nullptr) != 0;
}
VH_API int hudSubtitleCount() {
    uint32_t n = 0;
    if (!patternNeed({P_SUBTITLE_ADD, P_SUBTITLE_REMOVE, P_SUBTITLE_DATA}).empty() || !subtitleGuarded(nullptr, 0, 0, &n)) return -1;
    return static_cast<int>(n);
}

// A one-line HUD message of type 4 (a tip) or 11 (a toast): the record (0x68 bytes) from the game's allocate and that
// type's own constructor, its line at +0x60, posted as the hint is.
namespace {
int noticeGuarded(const ObjectiveFns& o, const HintFns& h, uint8_t* ctor, int type, const char* text, float seconds) {
    reinterpret_cast<void (*)(void*)>(o.lock)(o.nativeLock);
    int id = 0;
    __try {
        void* mgr = reinterpret_cast<void* (*)()>(h.manager)();
        uint8_t* msg = mgr ? reinterpret_cast<uint8_t* (*)(uint64_t)>(h.allocate)(0x68) : nullptr;
        if (msg) {
            reinterpret_cast<void* (*)(void*)>(ctor)(msg);
            if (type == 4) *reinterpret_cast<uint32_t*>(msg + 0x34) = 0xEDE11BCF;  // the tips' category, as the game's own carry
            *reinterpret_cast<uint32_t*>(msg + 0x48) = static_cast<uint32_t>(type);
            *reinterpret_cast<float*>(msg + 0x4C) = seconds;
            reinterpret_cast<void (*)(void*, const char*)>(h.setString)(msg + 0x60, text);
            id = reinterpret_cast<int (*)(void*, int, void*)>(h.post)(mgr, type, msg);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        id = -1;
    }
    reinterpret_cast<void (*)(void*)>(o.unlock)(o.nativeLock);
    return id;
}
}  // namespace

VH_API int hudNotice(int kind, const char* text, float seconds) {
    const char* what = "hudNotice";
    if ((kind != VH_NOTICE_TIP && kind != VH_NOTICE_TOAST) || !text || !*text || !textOk(text, 255) || !(seconds > 0) || seconds > 60)
        return vhLog("%s: VH_NOTICE_TIP or VH_NOTICE_TOAST, a text of 1 to 255 bytes with no control characters, 0 to 60 s", what), 0;
    const EnginePattern ctor = kind == VH_NOTICE_TIP ? P_TIP_CTOR : P_TOAST_CTOR;
    ObjectiveFns o;
    HintFns h;
    if (!objectiveReady(&o, what)) return 0;
    std::string off = patternNeed({P_HINT_BUILDER, ctor});
    if (!off.empty()) return vhLog("%s: notices are %s", what, off.c_str()), 0;
    if (!hintFnsGuarded(&h)) return vhLog("%s: the messages' functions are not where this build's were", what), 0;
    const int id = noticeGuarded(o, h, pattern(ctor).at, kind, text, seconds);
    if (id < 0) vhLog("%s: building the notice faulted", what);
    return id > 0 ? id : 0;
}
VH_API void hudNoticeClear(int kind, int id) { nativeInit(0x028F05B3DB4CB0FAull), nativePush64(static_cast<uint32_t>(kind)), nativePush64(static_cast<uint32_t>(id)), nativeCall(); }

// A prompt of the game's prompt manager (a button and a label near the bottom), made as the game's own Leave prompt is:
// register, types 7 and 17 (no input test, shows anywhere), the A / E context action, standard mode, the label as
// literal text (under the UI lock), end registration. Seen in VISE (MIT; core/src/game_ui.cpp).
namespace {
constexpr uint64_t kPromptBegin = 0xA5AE6BE6FB06821Bull, kPromptType = 0x6406DC4E0B5A3BAFull, kPromptAction = 0x6B5F7DA74ACAD48Bull,
                   kPromptMode = 0x66888BE43399A986ull, kPromptEnd = 0x5DD527460855D969ull, kPromptPressed = 0xE2C0533AD878339Eull,
                   kPromptDelete = 0xB2EC30A6FF121772ull, kPromptValid = 0x22EA7656CB8B9604ull;
uint64_t callNative(uint64_t id, std::initializer_list<uint64_t> cells) {
    nativeInit(id);
    for (uint64_t c : cells) nativePush64(c);
    return nativeCall()[0];
}
bool promptTextGuarded(const ObjectiveFns& o, int32_t handle, const char* text) {
    reinterpret_cast<void (*)(void*)>(o.lock)(o.nativeLock);
    bool ok = false;
    __try {
        void* p = reinterpret_cast<void* (*)(int32_t)>(pattern(P_PROMPT_LOOKUP).at)(handle);
        if (p) reinterpret_cast<void (*)(void*, uint32_t, const char*)>(pattern(P_PROMPT_SET_TEXT).at)(p, 0, text), ok = true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        ok = false;
    }
    reinterpret_cast<void (*)(void*)>(o.unlock)(o.nativeLock);
    return ok;
}
}  // namespace

VH_API int hudPromptFor(const char* text, uint32_t controlAction) {
    const char* what = "hudPromptFor";
    if (!controlAction) return vhLog("%s: a control action's hash, not 0", what), 0;
    if (!text || !*text || !textOk(text, 255)) return vhLog("%s: a text of 1 to 255 bytes, no control characters", what), 0;
    ObjectiveFns o;
    if (!objectiveReady(&o, what)) return 0;
    std::string off = patternNeed({P_PROMPT_LOOKUP, P_PROMPT_SET_TEXT});
    if (!off.empty()) return vhLog("%s: prompts are %s", what, off.c_str()), 0;
    const int32_t h = static_cast<int32_t>(callNative(kPromptBegin, {}));
    if (!h) return vhLog("%s: the game gave no prompt", what), 0;
    callNative(kPromptType, {static_cast<uint32_t>(h), 7}), callNative(kPromptType, {static_cast<uint32_t>(h), 17});
    callNative(kPromptAction, {static_cast<uint32_t>(h), controlAction});
    callNative(kPromptMode, {static_cast<uint32_t>(h), 0});
    if (!promptTextGuarded(o, h, text)) vhLog("%s: the label could not be set", what);
    callNative(kPromptEnd, {static_cast<uint32_t>(h)});
    return h;
}
VH_API int hudPrompt(const char* text) { return hudPromptFor(text, 0x5181713D); }  // INPUT_CONTEXT_A
VH_API BOOL hudPromptPressed(int handle) { return (callNative(kPromptPressed, {static_cast<uint32_t>(handle)}) & 0xFF) ? TRUE : FALSE; }
VH_API BOOL hudPromptShown(int handle) { return (callNative(kPromptValid, {static_cast<uint32_t>(handle)}) & 0xFF) ? TRUE : FALSE; }
VH_API void hudPromptDelete(int handle) { callNative(kPromptDelete, {static_cast<uint32_t>(handle)}); }

VH_API void hudHintClear(int id) { nativeInit(0x028F05B3DB4CB0FAull), nativePush64(7), nativePush64(static_cast<uint32_t>(id)), nativeCall(); }
VH_API int hudMessageStatus(int id) {
    nativeInit(0x333B03B7D4BE2E66ull), nativePush64(7), nativePush64(static_cast<uint32_t>(id));
    return static_cast<int32_t>(nativeCall()[0]);
}

VH_API BOOL hudObjective(const char* text, int ms) {
    const char* what = "hudObjective";
    if (!text || !*text || strlen(text) > 255 || ms < 0 || ms > 60000) return vhLog("%s: a text of 1 to 255 bytes and 0 to 60000 ms", what), FALSE;
    for (const unsigned char* p = reinterpret_cast<const unsigned char*>(text); *p; p++)
        if (*p < 0x20 || *p == 0x7F) return vhLog("%s: no control characters in the text", what), FALSE;
    ObjectiveFns f;
    if (!objectiveReady(&f, what)) return FALSE;
    const int r = objectiveGuarded(f, text, ms);
    if (r == 1) snprintf(g_objectiveMine, sizeof(g_objectiveMine), "%s", text);
    if (r == 0) vhLog("%s: the game shows an objective of its own: not replaced", what);
    if (r < 0) vhLog("%s: the game's objective faulted", what);
    return r == 1;
}
VH_API BOOL hudObjectiveClear() {
    ObjectiveFns f;
    if (!objectiveReady(&f, "hudObjectiveClear")) return FALSE;
    const int r = objectiveGuarded(f, nullptr, 0);
    if (r == 1) g_objectiveMine[0] = 0;
    return r == 1;
}
VH_API int hudObjectiveGet(char* out, int cap) {
    ObjectiveFns f;
    if (!objectiveReady(&f, "hudObjectiveGet")) return -1;
    return objectiveReadGuarded(f, out, cap);
}

int checkingStacks() {
    uint32_t stacks = 0;
    return knownBuild() && onScriptThread() && bucketCash(VH_MONEY_CHECKING, &stacks) >= 0 ? static_cast<int>(stacks) : -1;
}

// Money as the game keeps it in build 1.0.2.1: the wallet is the player's own inventory's count of currency_cash; the
// stash and the bank accounts are the cash stacks of their buckets (bucketCash), else, when those can't be read, the
// stats the game keeps of them (a stat id is the stat's hash and the character's scope: Jason 25350e5c, Lucia b3634b85).
VH_API int64_t moneyGet(int which) {
    if (!knownBuild()) return -1;
    if (which == VH_MONEY_WALLET) {
        nativeInit(kPlayerPedId);
        const uint64_t* p = nativeCall();
        const uint64_t me[2] = {p[0], p[1]};
        nativeInit(kInventoryOfPed), nativePush64(me[0]), nativePush64(me[1]);
        const uint64_t inv = static_cast<uint32_t>(nativeCall()[0]);
        nativeInit(kItemCountById), nativePush64(inv), nativePush64(0x7C407083), nativePush64(1);
        return static_cast<int32_t>(nativeCall()[0]);
    }
    static const uint32_t kStat[][2] = {{0, 0}, {0xb2b08393, 0x25350e5c}, {0xf910bc27, 0xb3634b85}, {0x76ec53b8, 0xb3634b85}};
    if (which < VH_MONEY_STASH || which > VH_MONEY_SAVINGS) return -1;
    if (const int64_t cash = bucketCash(which); cash >= 0) return cash;
    alignas(16) uint64_t id[4] = {kStat[which][0], kStat[which][1]};
    alignas(16) int64_t got[2] = {};
    nativeInit(kStatGetInt), nativePush64(reinterpret_cast<uint64_t>(id)), nativePush64(reinterpret_cast<uint64_t>(got));
    return (nativeCall()[0] & 0xFF) ? static_cast<int32_t>(got[0]) : -1;
}

// How many of an item the ped's inventory holds, as moneyGet reads the wallet: the inventory of the ped, then the
// count of the item by the joaat of its name. A clothing piece the player owns (in the wardrobe) counts 1 or more.
// AWARD into INVENTORY through the game's own grant (flow.cpp grantAward), after the checks the scripts' grant method
// runs first, each of which makes it give up (08d17348 f_695540): the inventory is ready, the award is open to it, and
// not given already. Its transaction id, or 0 with the reason in the log under WHAT. Script thread, a known build.
static uint32_t awardInto(const char* what, uint32_t inventory, uint32_t award, const GrantAttr* attrs, int n) {
    if (!pattern(P_NO_TRANSACTION).at) return vhLog("%s: %s", what, patternNeed({P_NO_TRANSACTION}).c_str()), 0;
    uint32_t none = 0;  // the game's "no transaction" value: a refused grant can come back as that, not 0
    memcpy(&none, pattern(P_NO_TRANSACTION).at, 4);
    auto ask = [](uint64_t native, std::initializer_list<uint64_t> args) {
        nativeInit(native);
        for (uint64_t a : args) nativePush64(a);
        return static_cast<uint32_t>(nativeCall()[0]) & 0xFF;
    };
    const uint32_t ready = ask(0x966C9177B27F5C85ull, {inventory}), gate = ask(0xDFD713058BEEB473ull, {inventory}),
                   priority = gate ? ask(0xB3F7481910DAB0E5ull, {award, 0}) : 1, closed = ask(0x3E2BAA92DAD86190ull, {award, 0}),
                   given = ask(0x97EF00AE2929FDB1ull, {inventory, award});
    if (!ready || !priority || closed || given)
        return vhLog("%s: the game's own checks refuse award 0x%08X now (inventory %u ready %u, gate %u priority %u, closed %u, "
                     "already given %u)", what, award, inventory, ready, gate, priority, closed, given), 0;
    std::string why;
    const uint32_t tx = grantAward(inventory, award, attrs, n, why);
    if (!tx) return vhLog("%s: award 0x%08X: %s", what, award, why.c_str()), 0;
    if (tx == none) return vhLog("%s: the game made no transaction for award 0x%08X", what, award), 0;
    return tx;
}

// An award into the player's inventory (awardInto). An award's item list is how the game gives clothing (vh-reach):
// 0xA7328FCC gives 14 pieces, among them 0xE3C07CEB (in game 2026-12-18).
VH_API uint32_t itemAwardGrant(uint32_t award) {
    if (!onScriptThread()) return vhLog("itemAwardGrant: refused off the script thread"), 0;
    if (!award) return vhLog("itemAwardGrant: no award"), 0;
    if (!knownBuild()) return vhLog("itemAwardGrant: off on a game build ViceHook doesn't know"), 0;
    nativeInit(kPlayerPedId);
    const uint64_t* p = nativeCall();
    const uint64_t me[2] = {p[0], p[1]};
    nativeInit(kInventoryOfPed), nativePush64(me[0]), nativePush64(me[1]);
    return awardInto("itemAwardGrant", static_cast<uint32_t>(nativeCall()[0]), award, nullptr, 0);
}

VH_API int itemCount(Ped ped, uint32_t itemKey) {
    if (!knownBuild() || !itemKey || !ped.valid() || !onScriptThread()) return -1;
    nativeInit(kInventoryOfPed), nativePush64(ped.a), nativePush64(ped.b);
    const uint64_t inv = static_cast<uint32_t>(nativeCall()[0]);
    nativeInit(kItemCountById), nativePush64(inv), nativePush64(itemKey), nativePush64(1);
    return static_cast<int32_t>(nativeCall()[0]);
}

// Map markers (blips), with the game's own natives. What a marker needs to be drawn was seen in VISE 0.6.0
// (github.com/letilav0/VISE, MIT; scripts/lib/game_ui.luau): BLIP_ADD_FOR_COORDS with a style that draws, where
// _BLIP_ADD_FOR_STYLE and SET_BLIP_COORDS alone draw nothing (docs/research/peds-blips-mission-flag.md), and
// REMOVE_BLIP takes a pointer to the id, which it zeroes. BLIP_ADD_FOR_ENTITY gave no marker for a spawned ped (in
// game 2026-12-15), so a marker on an entity is one at a position that mapMarkersTick moves every frame.
namespace {
constexpr uint64_t kBlipAddForCoords = 0x09692FFDAAB262ACull, kSetBlipCoords = 0x1DC2B631B0098B0Aull,
                   kRemoveBlip = 0xB8555AB50D3C3625ull, kDoesEntityExist = 0xD1F0E9882BD42914ull,
                   kGetEntityCoords = 0x6C660BB25792A0F9ull,
                   kBlipLabel = 0xDDBB343E2839E45Eull;  // unnamed in NativeDB: see mapMarkerName
constexpr uint32_t kStyleWaypoint = VH_MARKER_WAYPOINT;
struct Marker {
    int id;
    Entity on;          // valid: the marker follows this entity
    uint32_t modifier;  // the colour's blip modifier mapMarkerColour put on, 0 for none
};
std::vector<Marker> g_markers;  // script thread: the markers mapMarkerAdd* made and the game still has

auto markerFind(int id) {
    return std::find_if(g_markers.begin(), g_markers.end(), [id](const Marker& m) { return m.id == id; });
}

bool markerTo(int id, Vector3 pos) {
    uint64_t cells[3] = {static_cast<uint32_t>(id), 0, 0};
    memcpy(&cells[1], &pos, 16);
    nativeInit(kSetBlipCoords);
    for (uint64_t c : cells) nativePush64(c);
    return (nativeCall()[0] & 0xFF) != 0;
}

bool entityAt(Entity e, Vector3* out) {
    nativeInit(kDoesEntityExist);
    nativePush64(e.a), nativePush64(e.b);
    if (!(nativeCall()[0] & 0xFF)) return false;
    nativeInit(kGetEntityCoords);
    nativePush64(e.a), nativePush64(e.b), nativePush64(0);
    memcpy(out, nativeCall(), 16);
    return true;
}

bool markerGone(int id) {  // the game zeroes the id when it removed the marker
    uint64_t cell = static_cast<uint32_t>(id);
    nativeInit(kRemoveBlip);
    nativePush64(reinterpret_cast<uint64_t>(&cell));
    nativeCall();
    return static_cast<uint32_t>(cell) == 0;
}

int markerAdd(const char* what, Vector3 pos, uint32_t style, Entity on) {
    if (!style) style = kStyleWaypoint;
    uint64_t cells[3] = {style, 0, 0};
    memcpy(&cells[1], &pos, 16);
    nativeInit(kBlipAddForCoords);
    for (uint64_t c : cells) nativePush64(c);
    const int id = static_cast<int>(nativeCall()[0]);
    if (id) g_markers.push_back({id, on});
    else vhLog("%s: the game made no marker for style 0x%08X", what, style);
    return id;
}
}  // namespace

// Off the script thread they return 0/FALSE: the natives would be refused, and g_markers is the script thread's.
VH_API int mapMarkerAdd(Vector3 pos, uint32_t style) {
    if (!scriptCanCall()) return 0;
    return markerAdd("mapMarkerAdd", pos, style, Entity{});
}

VH_API int mapMarkerAddForEntity(Entity entity, uint32_t style) {
    Vector3 pos;
    if (!scriptCanCall() || !entity.valid() || !entityAt(entity, &pos)) return 0;
    return markerAdd("mapMarkerAddForEntity", pos, style, entity);
}

VH_API BOOL mapMarkerMove(int id, Vector3 pos) {
    if (!scriptCanCall()) return FALSE;
    auto it = markerFind(id);
    if (it == g_markers.end()) return FALSE;
    it->on = Entity{};  // it stays where the caller puts it
    return markerTo(id, pos) ? TRUE : FALSE;
}

// The native is unnamed in NativeDB; what it does is VISE's finding (MAP::_BLIP_SET_TEXT_BY_HASH(id, label),
// docs/game-ui-framework.md there), seen working here on 2026-12-15. Its neighbour for a marker's colour
// (0xB8122E322D15FD34: id, on, colour) returned false for four styles and changed nothing, so there is no colour.
VH_API BOOL mapMarkerName(int id, uint32_t label) {
    if (!scriptCanCall() || !label || markerFind(id) == g_markers.end()) return FALSE;
    nativeInit(kBlipLabel);
    nativePush64(static_cast<uint32_t>(id)), nativePush64(label);
    nativeCall();
    return TRUE;
}

// B15: a marker's sprite, colour and size with the game's natives, and what the game holds for it read from its blip
// pool (entries at +0x00, stride +0x08, count +0x0C; slot = id >> 8; a blip's +0x140 is its id, +0x88 its style,
// +0x110 the pause map's filter row it shows under, +0x128 its sprite record with the hash at +0x08, +0xE8 its
// size), as VISE read them (MIT).
VH_API BOOL mapMarkerSprite(int id, uint32_t sprite) {
    if (!scriptCanCall() || !sprite || markerFind(id) == g_markers.end()) return FALSE;
    nativeInit(0xF812ADA38B08B2CDull);  // SET_BLIP_SPRITE: id, sprite, the name from the sprite
    nativePush64(static_cast<uint32_t>(id)), nativePush64(sprite), nativePush64(1);
    nativeCall();
    return TRUE;
}
// The colour goes on as one of the game's blip modifiers (blip_data.zmt: each VH_MARKER_COLOUR_* only sets a colour
// from the UI colour table). BLIP_ADD_MODIFIER finds the blip by its id in the game's own blip list, as
// SET_BLIP_SPRITE does; the colour native the game also has (0xB8122E322D15FD34) looks the id up among the calling
// script's resources and colours only a blip that has another object behind it, which a marker hasn't.
VH_API BOOL mapMarkerColour(int id, uint32_t colour) {
    if (!scriptCanCall()) return FALSE;
    auto it = markerFind(id);
    if (it == g_markers.end()) return FALSE;
    auto modifier = [id](uint64_t native, uint32_t hash) {  // BLIP_ADD_MODIFIER / BLIP_REMOVE_MODIFIER: id, modifier
        nativeInit(native);
        nativePush64(static_cast<uint32_t>(id)), nativePush64(hash);
        return (nativeCall()[0] & 0xFF) != 0;
    };
    if (it->modifier) modifier(0xC2873E904FA62842ull, it->modifier), it->modifier = 0;
    if (!colour) return TRUE;
    if (!modifier(0x40E921D099D2C9B5ull, colour)) return vhLog("mapMarkerColour: the game took no modifier 0x%08X", colour), FALSE;
    it->modifier = colour;
    return TRUE;
}
VH_API BOOL mapMarkerScale(int id, float scale) {
    if (!scriptCanCall() || !(scale > 0) || scale > 10 || markerFind(id) == g_markers.end()) return FALSE;
    uint32_t u;
    memcpy(&u, &scale, 4);
    nativeInit(0x84D05DA82C78BBE9ull);  // SET_BLIP_SCALE
    nativePush64(static_cast<uint32_t>(id)), nativePush64(u);
    nativeCall();
    return TRUE;
}
VH_API BOOL mapMarkerInfo(int id, VhMarkerInfo* out) {
    if (!out || !id || !pattern(P_BLIP_POOL).at) return FALSE;
    uint64_t poolAt = 0;
    struct { uint64_t entries; uint32_t stride, count; } pool{};
    if (!memRead(pattern(P_BLIP_POOL).at, &poolAt, 8) || !poolAt || !memRead(reinterpret_cast<void*>(poolAt), &pool, sizeof(pool)) ||
        pool.stride != 0x150 || !pool.entries)
        return FALSE;
    const uint32_t slot = static_cast<uint32_t>(id) >> 8;
    if (slot >= pool.count) return FALSE;
    uint8_t b[0x150];
    if (!memRead(reinterpret_cast<void*>(pool.entries + static_cast<uint64_t>(slot) * 0x150), b, sizeof(b))) return FALSE;
    int32_t handle;
    memcpy(&handle, b + 0x140, 4);
    if (handle != id || b[0x14A]) return FALSE;  // another blip in the slot now, or removed
    uint64_t spriteRec;
    memcpy(&out->style, b + 0x88, 4), memcpy(&out->category, b + 0x110, 4), memcpy(&out->scale, b + 0xE8, 4), memcpy(&spriteRec, b + 0x128, 8);
    out->sprite = 0;
    if (spriteRec) memRead(reinterpret_cast<void*>(spriteRec + 8), &out->sprite, 4);
    return TRUE;
}

VH_API BOOL mapMarkerRemove(int id) {
    if (!scriptCanCall()) return FALSE;
    auto it = markerFind(id);
    if (it == g_markers.end() || !markerGone(id)) return FALSE;  // one the game kept stays ours, for the reload
    g_markers.erase(it);
    return TRUE;
}

void mapMarkersTick() {  // a marker whose entity is gone stays at its last place, for its owner to remove
    Vector3 pos;
    for (Marker& m : g_markers) {
        if (!m.on.valid()) continue;
        if (entityAt(m.on, &pos)) markerTo(m.id, pos);
        else m.on = Entity{};  // gone: not asked again, and a handle the game reuses is not followed
    }
}

void mapMarkersDrop() {
    int kept = 0;
    for (const Marker& m : g_markers) kept += !markerGone(m.id);
    if (kept) vhLog("map markers: the game kept %d of %zu on the reload", kept, g_markers.size());
    g_markers.clear();
}

// Shops' item lists (docs/PLUGINS.md). The item database keeps catalog_shop_sp loaded behind P_SHOP_CATALOG: at +0x20 a
// sorted array of 24-byte records, one per shop (u32 shop key at +0, a list of 8-byte (item, category) pairs at +8, its
// u16 count at +0x10), the count of records a u16 at +0x28; whether a shop offers an item is read from that list
// (_0xD790C2F4B1F419C5). A changed shop gets a list of ViceHook's own; the game's own stays untouched, and goes back on
// reload.
namespace {
// committed, readable memory for N bytes at P (the catalogue is the game's heap; a wrong pointer is not followed)
bool shopReadable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mi;
    for (const uint8_t* q = static_cast<const uint8_t*>(p); p && q < static_cast<const uint8_t*>(p) + n; q = static_cast<const uint8_t*>(mi.BaseAddress) + mi.RegionSize)
        if (!VirtualQuery(q, &mi, sizeof(mi)) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_GUARD | PAGE_NOACCESS))) return false;
    return p != nullptr;
}
struct ShopList { uint8_t* record; uint32_t* gameList; uint16_t gameCount; std::vector<uint32_t> pairs; };
std::vector<ShopList> g_shops;
uint8_t* shopRecord(uint32_t shop) {
    if (!pattern(P_SHOP_CATALOG).at) return nullptr;
    uint8_t* mgr = *reinterpret_cast<uint8_t**>(pattern(P_SHOP_CATALOG).at);
    if (!mgr || !shopReadable(mgr + 0x20, 0x10)) return nullptr;
    uint8_t* recs = *reinterpret_cast<uint8_t**>(mgr + 0x20);
    const int n = *reinterpret_cast<uint16_t*>(mgr + 0x28);
    if (!recs || !shopReadable(recs, n * 24ull)) return nullptr;
    for (int i = 0; i < n; i++)
        if (*reinterpret_cast<uint32_t*>(recs + i * 24) == shop) return recs + i * 24;
    return nullptr;
}
// The shop's list as ViceHook keeps it: made from the game's on the first change.
ShopList* shopList(uint32_t shop, const char* what) {
    uint8_t* rec = shopRecord(shop);
    if (!rec) return vhLog("%s: no shop 0x%08X in the item database (%s)", what, shop, pattern(P_SHOP_CATALOG).at ? "not loaded yet, or another key" : patternNeed({P_SHOP_CATALOG}).c_str()), nullptr;
    for (ShopList& s : g_shops)
        if (s.record == rec) return &s;
    uint32_t* list = *reinterpret_cast<uint32_t**>(rec + 8);
    const uint16_t count = *reinterpret_cast<uint16_t*>(rec + 0x10);
    if (count && !shopReadable(list, count * 8ull)) return vhLog("%s: shop 0x%08X's list is not readable", what, shop), nullptr;
    g_shops.push_back({rec, list, count, std::vector<uint32_t>(list, list + count * 2)});
    return &g_shops.back();
}
void shopPublish(ShopList& s) {
    *reinterpret_cast<uint32_t**>(s.record + 8) = s.pairs.data();
    *reinterpret_cast<uint16_t*>(s.record + 0x10) = static_cast<uint16_t>(s.pairs.size() / 2);
}
}  // namespace

VH_API BOOL shopItemAdd(uint32_t shop, uint32_t item, uint32_t category) {
    if (!onScriptThread()) return vhLog("shopItemAdd: refused off the script thread"), FALSE;
    if (!item || !category) return vhLog("shopItemAdd: no item or category"), FALSE;
    ShopList* s = shopList(shop, "shopItemAdd");
    if (!s) return FALSE;
    for (size_t i = 0; i < s->pairs.size(); i += 2)
        if (s->pairs[i] == item && s->pairs[i + 1] == category) return TRUE;
    if (s->pairs.size() / 2 >= 0xFFFF) return vhLog("shopItemAdd: shop 0x%08X is full", shop), FALSE;
    s->pairs.push_back(item), s->pairs.push_back(category);
    shopPublish(*s);
    return TRUE;
}

VH_API BOOL shopItemRemove(uint32_t shop, uint32_t item, uint32_t category) {
    if (!onScriptThread()) return vhLog("shopItemRemove: refused off the script thread"), FALSE;
    ShopList* s = shopList(shop, "shopItemRemove");
    if (!s) return FALSE;
    bool found = false;
    for (size_t i = 0; i < s->pairs.size();)
        if (s->pairs[i] == item && (!category || s->pairs[i + 1] == category))
            s->pairs.erase(s->pairs.begin() + i, s->pairs.begin() + i + 2), found = true;
        else
            i += 2;
    if (found) shopPublish(*s);
    return found ? TRUE : FALSE;
}

VH_API int shopItems(uint32_t shop, uint32_t* out, int cap) {
    if (!onScriptThread()) return vhLog("shopItems: refused off the script thread"), -1;
    const uint8_t* rec = shopRecord(shop);
    if (!rec) return -1;
    const uint32_t* list = *reinterpret_cast<uint32_t* const*>(rec + 8);
    const int n = *reinterpret_cast<const uint16_t*>(rec + 0x10);
    if (n && !shopReadable(list, n * 8ull)) return -1;
    for (int i = 0; out && i < n && i < cap; i++) out[i * 2] = list[i * 2], out[i * 2 + 1] = list[i * 2 + 1];
    return n;
}

void shopItemsDrop() {
    for (ShopList& s : g_shops) {
        *reinterpret_cast<uint32_t**>(s.record + 8) = s.gameList;
        *reinterpret_cast<uint16_t*>(s.record + 0x10) = s.gameCount;
    }
    g_shops.clear();
}

// The loose streamed files the game registered through vicerpf_mods.dll (vicerpf-modloader 0.2.2 or newer: its export
// vicerpf_stream_files, README "For plugins"), its records copied as VhStreamFile, which has the loader's layout.
static_assert(sizeof(VhStreamFile) == 280, "VhStreamFile must have vicerpf_mods.dll's 280-byte layout");
VH_API int streamFiles(uint32_t type, VhStreamFile* out, int cap) {
    // the loader by its export, whatever its file is named (a renamed copy, a test kit's vicerpf_mods-<commit>.dll)
    using List = uint32_t (*)(VhStreamFile*, uint32_t);
    static std::atomic<List> s_list{nullptr};
    List list = s_list.load();
    if (!list) {
        std::vector<HMODULE> mods(1024);
        DWORD need = 0;
        if (EnumProcessModules(GetCurrentProcess(), mods.data(), 1024 * sizeof(HMODULE), &need))
            for (DWORD i = 0; i < std::min<DWORD>(need / sizeof(HMODULE), 1024) && !list; i++)
                list = reinterpret_cast<List>(GetProcAddress(mods[i], "vicerpf_stream_files"));
        if (!list) return -1;  // no loader, or one older than the export
        s_list = list;
    }
    const uint32_t n = list(nullptr, 0);
    if (!n) return 0;
    std::vector<VhStreamFile> all(n + 16);  // room for files registered meanwhile
    const uint32_t got = std::min<uint32_t>(list(all.data(), static_cast<uint32_t>(all.size())), static_cast<uint32_t>(all.size()));
    int found = 0;
    for (uint32_t i = 0; i < got; i++) {
        if (type && all[i].type != type) continue;
        all[i].name[255] = 0;
        if (out && found < cap) out[found] = all[i];
        found++;
    }
    return found;
}
