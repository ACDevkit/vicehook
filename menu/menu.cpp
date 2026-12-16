// ViceMenu: the cheat menu bundled with ViceHook.
//
// F4 opens it. Numpad 8/2 or the arrows move, 4/6 or Left/Right change a value,
// 5 or Enter selects, 0 or Backspace goes back; while it is open those keys
// don't reach the game. The Keys page (or ViceMenu.ini's [keys]) changes them,
// and gives any toggle or action a hotkey that works while the menu is closed.
// On a pad, RB + d-pad right opens it; the d-pad moves and changes values, A
// selects, B goes back, and those buttons don't reach the game while it is open.
// Toggles are re-applied while on, because the game's own scripts set the same
// state back. Settings, positions, keys, hotkeys, favourites and the garage are
// kept in ViceMenu.ini beside the .asi.
#include <windows.h>
#include <delayimp.h>
#include <winhttp.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <vector>

#include "../sdk/inc/natives.h"
#include "landmarks.h"
#include "luahost.h"
#include "lang_zh.h"
#include "perflist.h"
#include "places.h"
#include "settings.h"
#include "spawnlist.h"
#include "storylist.h"
#include "weaponlist.h"

#pragma comment(lib, "winhttp.lib")

namespace {

// ---------------------------------------------------------------------------
// Language: English, or zh-CN from lang_zh.h (keyed by the English text; a missing entry stays English). Log lines
// and the self-test stay English, so logs stay searchable.
// ---------------------------------------------------------------------------
int g_langChoice;  // 0 auto (the Windows display language), 1 English, 2 Chinese
bool g_zh;

const char* tr(const char* en) {
    static const std::map<std::string, const char*> table(std::begin(kZh), std::end(kZh));
    if (!g_zh) return en;
    auto it = table.find(en);
    return it == table.end() ? en : it->second;
}

// printf with a translated format: one whole sentence per message, so word order can change with the language.
std::string trf(const char* fmt, ...) {
    char b[512];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof(b), tr(fmt), a);
    va_end(a);
    return b;
}

void pickLanguage() {
    g_zh = g_langChoice == 2 || (g_langChoice == 0 && PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_CHINESE);
}

// ---------------------------------------------------------------------------
// ViceHook.dll is delay-loaded (CMakeLists.txt) and bound all at once in DllMain, so an export this ViceHook.dll lacks
// (an older ViceHook, or another project's build) is noted here instead of failing ViceMenu's load. ViceMenu then
// runs oldHostMain, which calls none of them.
// ---------------------------------------------------------------------------
const char* g_lacks[100];  // the names, in ViceMenu's own import table; more slots than ViceMenu has imports
size_t g_lackCount;
bool g_bound;  // DllMain bound ViceHook.dll's exports

bool lacks(const char* name) {
    for (size_t i = 0; i < g_lackCount; i++)
        if (strcmp(g_lacks[i], name) == 0) return true;
    return false;
}

// Bound in place of each export the DLL lacks. Never called: no stand-in can return every type an export does.
void missingExport() {}

FARPROC WINAPI onDelayFail(unsigned what, PDelayLoadInfo d) {
    if (what != dliFailGetProc || !d->dlp.fImportByName) return nullptr;  // the helper then raises: see bindViceHook
    if (g_lackCount < std::size(g_lacks)) g_lacks[g_lackCount++] = d->dlp.szProcName;
    return reinterpret_cast<FARPROC>(missingExport);
}

// ---------------------------------------------------------------------------
// Helpers
// ---------------------------------------------------------------------------
uint32_t joaat(const char* s) {
    uint32_t h = 0;
    for (; *s; s++) {
        h += static_cast<uint8_t>(tolower(static_cast<uint8_t>(*s)));
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}

Vector3 vec(float x, float y, float z) { return Vector3{x, y, z, 0}; }

// Shown in the menu's language, logged in English.
void notifyText(const std::string& shown, const std::string& logged) {
    if (!lacks("showNotification")) showNotification(shown.c_str());  // ViceHook 0.1.0 has no toasts (oldHostMain)
    logLine(("ViceMenu: " + logged).c_str());
}
void notify(const char* en) { notifyText(tr(en), en); }
void notifyf(const char* fmt, ...) {
    char en[512], shown[512];
    va_list a;
    va_start(a, fmt);
    vsnprintf(en, sizeof(en), fmt, a);
    va_end(a);
    va_start(a, fmt);
    vsnprintf(shown, sizeof(shown), tr(fmt), a);
    va_end(a);
    notifyText(shown, en);
}

Ped me() { return PLAYER::PLAYER_PED_ID(); }

Vehicle myVehicle() { return PED::GET_VEHICLE_PED_IS_USING(me(), FALSE); }

// What moves when the player moves: the vehicle when driving.
Entity mover() {
    Vehicle v = myVehicle();
    return v.valid() ? v : me();
}

void teleport(Entity e, Vector3 p) { ENTITY::SET_ENTITY_COORDS(e, p, FALSE, FALSE, FALSE, FALSE, -1.0f); }

bool groundZ(Vector3 at, float* z) {
    Vector3 normal;
    float found = 0;
    at.z = 1000.f;
    // The native writes through plain pointers (float*, vector*).
    if (!MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(at, reinterpret_cast<Any>(&found), reinterpret_cast<Any>(&normal)))
        return false;
    *z = found;
    return true;
}

bool keyDown(int vk) {
    HWND fg = GetForegroundWindow();
    DWORD pid = 0;
    GetWindowThreadProcessId(fg, &pid);
    return pid == GetCurrentProcessId() && GetAsyncKeyState(vk) < 0;
}

// ---------------------------------------------------------------------------
// State of the features
// ---------------------------------------------------------------------------
struct {
    bool god, neverWanted, policeIgnore, everyoneIgnore, noRagdoll, invisible, stamina, fastRun, freeze;
    int runRate = 2;  // index into kRates
    bool infAmmo;
    bool vehGod, vehAutoRepair, seatbelt, vehInvisible;
    bool noclip;
    bool clockFrozen, clockSync;
    int timeScale;  // index into kScales
    int weather;
    bool holdWeather;
    int traffic = 4, peds = 4;  // index into kDensity; 4 = 1.0 (normal)
    bool noCops, noTrains, noBoats;
    bool showCoords, showSpeed;
    int savedWanted = -1;
    int wanted;  // choice for "Set wanted level"
    bool superJump, explosiveAmmo, oneShot;
    bool walkOnWater;
    int power;   // index into kPower; 0 = normal
    bool fleePeds;
    int gravity; // SET_GRAVITY_LEVEL 0..3
    bool enterSpawned = true;
    int look[std::size(kLooks)];  // option per looks slot
} S;

const float kRates[] = {1.25f, 1.5f, 2.0f, 2.5f, 3.0f};
const float kScales[] = {1.0f, 0.75f, 0.5f, 0.25f};
const float kDensity[] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f};
const float kPower[] = {1.0f, 2.0f, 5.0f, 10.0f, 25.0f, 50.0f};
const char* kGravity[] = {"Normal", "Low", "Very low", "None"};
const float kRain[] = {0.0f, 0.25f, 0.5f, 1.0f};
const float kWind[] = {0.0f, 3.0f, 8.0f, 12.0f};
int g_rain, g_wind;
const char* kWeathers[] = {"sunny", "am_clear", "highpressure", "am_mixed", "fog", "am_fog", "am_heavyrain",
                           "am_thunder_storm", "am_thunder_lightning_au", "am_tropical_storm", "hurricane"};
const char* kWeatherNames[] = {"Sunny", "Clear", "High pressure", "Mixed", "Fog", "Heavy fog", "Heavy rain",
                               "Thunderstorm", "Lightning", "Tropical storm", "Hurricane"};

std::vector<vm::Place> g_places;  // saved positions: [teleports] in ViceMenu.ini, in the order saved

// Props spawned through ViceMenu (Spawn or a loaded set), for the prop editor; g_sel is the one being edited.
struct LiveProp { Entity e; uint64_t key; const char* name; };
std::vector<LiveProp> g_props;
int g_sel = -1;
int g_moveStep = 2, g_turnStep = 2;  // index into kMoveSteps, kTurnSteps
const float kMoveSteps[] = {0.05f, 0.25f, 1.0f, 5.0f};
const float kTurnSteps[] = {1.0f, 5.0f, 15.0f, 45.0f};  // degrees on screen and in set files
// The rotation natives take and give radians (in game 2026-12-11: 45 set read back 1.02, 45 rad wrapped).
constexpr float kRad = 3.14159265f / 180.f;
int g_perf[std::size(kPerf)];  // the option shown per performance slot (not kept; the page doesn't read the vehicle's own)

// Spawn favourites and the last spawned (model keys), and the garage: vehicles with the looks set on them here.
std::vector<uint64_t> g_favs, g_recent;
bool g_dirtyPages;  // search, favourites, recent, garage: built again at the next input pass
constexpr size_t kMaxFavs = 100, kMaxRecent = 20, kMaxGarage = 10;
constexpr int kLookSlots = static_cast<int>(std::size(kLooks));
struct GarageCar {
    uint64_t key;
    int look[kLookSlots];  // option per slot, -1 = not set here
};
std::vector<GarageCar> g_garage;
Vehicle g_lookVeh;            // the vehicle the looks below were set on
int g_lookSet[kLookSlots];    // option set through Looks on g_lookVeh, -1 = none
int g_perfSet[std::size(kPerf)];  // the same for performance parts (Lua mods read both: vh.vehicle_parts)

bool g_checkUpdates;     // off unless the user says yes: then one request to GitHub per launch (README: "Update check")
int g_updateAnswer = -1;  // -1 not asked yet (the menu asks once), 0 no, 1 yes

// Keys: two keyboard keys per menu key, and hotkeys, from [keys] and [hotkeys] (settings.h); the pad's are fixed.
using namespace vm;
using Key = int;
Bindings g_bind;

// ---------------------------------------------------------------------------
// Actions
// ---------------------------------------------------------------------------
void heal() {
    Ped p = me();
    ENTITY::SET_ENTITY_HEALTH(p, ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE), Entity{}, FALSE, FALSE);
    for (int i = 0; i < 6; i++) {  // the six per-ped vitals {current, max}
        float max = PED::VI_GET_PED_VITAL_MAX(p, i);
        if (max > 0) PED::VI_SET_PED_VITAL(p, max, i);
    }
}

void clearWanted() {
    PLAYER::CLEAR_PLAYER_WANTED_LEVEL(me());
}

void setWanted(int level) {
    clearWanted();
    if (level > 0) PLAYER::VI_RAISE_PLAYER_WANTED_LEVEL(me(), level);
}

// A push up (and forward): no velocity getter exists, so the direction comes from the heading.
void launch(Entity e, float forward, float up) {
    Vector3 f = ENTITY::GET_ENTITY_FORWARD_VECTOR(e);
    ENTITY::SET_ENTITY_VELOCITY(e, vec(f.x * forward, f.y * forward, up));
}

void enterNearestVehicle() {
    Vector3 p = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    Vehicle v = VEHICLE::GET_CLOSEST_VEHICLE(p, 50.f, 0, 70);
    if (!v.valid()) return notify("No vehicle within 50 m");
    PED::SET_PED_INTO_VEHICLE(me(), v, -1);
}

Ped otherCharacter() { return PLAYER::VI_GET_SECONDARY_PLAYER_PED(); }

void bringOtherCharacter() {
    Ped o = otherCharacter();
    if (!o.valid()) return notify("The other character is not available");
    teleport(o, ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me(), vec(0, 2.5f, 0)));
    notify("Brought the other character");
}

void goToOtherCharacter() {
    Ped o = otherCharacter();
    if (!o.valid()) return notify("The other character is not available");
    Vector3 p = ENTITY::GET_ENTITY_COORDS(o, FALSE);
    if (p.z < -100.f || p.z > 3000.f) return notify("The other character is parked off the map");
    teleport(mover(), ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(o, vec(0, -2.5f, 0)));
}

void vehicleDoors(bool open) {
    Vehicle v = myVehicle();
    if (!v.valid()) return notify("Not in a vehicle");
    if (!open) return VEHICLE::SET_VEHICLE_DOORS_SHUT(v, FALSE);
    for (int d = 0; d < 6; d++) VEHICLE::SET_VEHICLE_DOOR_OPEN(v, d, FALSE, FALSE);
}

void fixTyres() {
    Vehicle v = myVehicle();
    if (!v.valid()) return notify("Not in a vehicle");
    for (int t = 0; t < 8; t++) VEHICLE::SET_VEHICLE_TYRE_FIXED(v, t);
}

void repairVehicle() {
    Vehicle v = myVehicle();
    if (!v.valid()) return notify("Not in a vehicle");
    VEHICLE::SET_VEHICLE_FIXED(v);
    VEHICLE::SET_VEHICLE_ENGINE_HEALTH(v, 1000.f);
    VEHICLE::SET_VEHICLE_BODY_HEALTH(v, 1000.f);
    VEHICLE::SET_VEHICLE_PETROL_TANK_HEALTH(v, 1000.f);
    VEHICLE::SET_VEHICLE_DIRT_LEVEL(v, 0.f);
}

void flipVehicle() {
    Vehicle v = myVehicle();
    if (!v.valid()) return notify("Not in a vehicle");
    Vector3 r = ENTITY::GET_ENTITY_ROTATION(v, 2);
    ENTITY::SET_ENTITY_ROTATION(v, vec(0, 0, r.z), 2, TRUE);
}

void boost(float add) {
    Vehicle v = myVehicle();
    if (!v.valid()) return notify("Not in a vehicle");
    float speed = add == 0 ? 0 : ENTITY::GET_ENTITY_SPEED(v) + add;
    VEHICLE::SET_VEHICLE_FORWARD_SPEED(v, speed, FALSE);
}

void step(float fwd, float up) {
    Entity e = mover();
    Vector3 p = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(e, vec(0, fwd, up));
    teleport(e, p);
}

// Teleport to the map waypoint: wait above it, then lower onto the ground once its collision has streamed in.
// The game streams collision around the player: held at 800 m it never loaded (VIctory, 2026-12-10), held at 150 m
// it loaded in about 3 s. Under larp the ground native faults while it isn't loaded (issue #9), so it is only asked
// once HAS_COLLISION_LOADED_AROUND_ENTITY says so (in game it answered false, then true, exactly as the ground native).
struct {
    int phase;  // 0 idle, 1 waiting for ground
    bool landed;  // the last one found the ground
    const char* label;  // a landmark's name, or nullptr for the waypoint
    Vector3 dest;
    ULONGLONG until;
} g_tp;

float holdZ(Vector3 d) { return std::max(150.f, d.z + 50.f); }  // above most ground; inside a hill is fine, held

void teleportToward(Vector3 dest, const char* label = nullptr) {
    g_tp.label = label;
    g_tp.dest = dest;
    g_tp.phase = 1;
    g_tp.landed = false;
    g_tp.until = GetTickCount64() + 8000;
    teleport(mover(), vec(g_tp.dest.x, g_tp.dest.y, holdZ(dest)));
}

void startWaypointTeleport() {
    if (!HUD::IS_WAYPOINT_ACTIVE()) return notify("No waypoint set");
    teleportToward(MAP::_GET_WAYPOINT_COORDS());
}

void tickWaypointTeleport() {
    if (g_tp.phase != 1) return;
    Entity e = mover();
    Vector3 d = g_tp.dest;
    STREAMING::REQUEST_COLLISION_AT_COORD(vec(d.x, d.y, holdZ(d)));
    float z = 0;
    if (ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(e) && groundZ(d, &z)) {
        teleport(e, vec(d.x, d.y, z + 1.0f));
        g_tp.phase = 0;
        g_tp.landed = true;
        if (g_tp.label) notifyf("At %s", g_tp.label);
        else notify("Teleported to the waypoint");
    } else if (GetTickCount64() > g_tp.until) {
        // No ground found: the waypoint's own height, if it has one, else stay up high.
        g_tp.phase = 0;
        if (d.z > 1.f) {
            teleport(e, vec(d.x, d.y, d.z + 1.0f));
            if (g_tp.label) notifyf("At %s (its ground did not load: placed at its height)", g_tp.label);
            else notify("Ground did not load: placed at the waypoint height");
        } else {
            notify("Ground did not load: left above the waypoint");
        }
    } else {
        teleport(e, vec(d.x, d.y, holdZ(d)));  // hold position while the area loads
    }
}

// Spawning: 5 m in front of the player; vehicles face the player's way, peds face the player.
enum SpawnKind { SPAWN_VEHICLE, SPAWN_OBJECT, SPAWN_PED };
Entity spawnModel(int kind, const SpawnModel& m) {
    Ped p = me();
    Vector3 at = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(p, vec(0, 5, 0));
    float h = ENTITY::GET_ENTITY_HEADING(p);
    Entity e{};
    BOOL ok = kind == SPAWN_VEHICLE ? spawnVehicle(m.key, at, h, &e)
              : kind == SPAWN_PED   ? spawnPed(m.key, at, h + 180.f, &e)
                                    : spawnObject(m.key, at, &e);
    if (!ok) {
        notifyf("The game refused %s (ViceHook.log says why)", m.name);
        return Entity{};
    }
    if (kind == SPAWN_VEHICLE && S.enterSpawned) PED::SET_PED_INTO_VEHICLE(p, e, -1);
    notifyf("Spawned %s", m.name);
    if (kind == SPAWN_OBJECT) g_props.push_back({e, m.key, m.name});
    g_recent.erase(std::remove(g_recent.begin(), g_recent.end(), m.key), g_recent.end());
    g_recent.insert(g_recent.begin(), m.key);
    if (g_recent.size() > kMaxRecent) g_recent.resize(kMaxRecent);
    g_dirtyPages = true;
    return e;
}

// Every spawn list, with the kind each spawns as.
template <typename F> void forEachModel(F f) {
    auto shelf = [&](const SpawnShelf& s, int kind) {
        for (int g = 0; g < s.count; g++)
            for (int i = 0; i < s.groups[g].count; i++) f(s.groups[g].models[i], kind);
    };
    shelf(kVehicles, SPAWN_VEHICLE);
    shelf(kPeds, SPAWN_PED);
    for (auto& s : kProps) shelf(s, SPAWN_OBJECT);
}

const SpawnModel* findByKey(uint64_t key, int* kind) {
    const SpawnModel* found = nullptr;
    forEachModel([&](const SpawnModel& m, int k) {
        if (!found && m.key == key) found = &m, *kind = k;
    });
    return found;
}

bool isFav(uint64_t key) { return std::find(g_favs.begin(), g_favs.end(), key) != g_favs.end(); }

const SpawnModel* findModel(const char* name) {
    auto in = [name](const SpawnShelf& s) -> const SpawnModel* {
        for (int g = 0; g < s.count; g++)
            for (int i = 0; i < s.groups[g].count; i++)
                if (!strcmp(s.groups[g].models[i].name, name)) return &s.groups[g].models[i];
        return nullptr;
    };
    if (auto m = in(kVehicles)) return m;
    if (auto m = in(kPeds)) return m;
    for (auto& s : kProps)
        if (auto m = in(s)) return m;
    return nullptr;
}

// Vehicle looks are recipes, one per part slot (ids: the save editor's vehparts.json). Adding one replaces the
// slot's current one: seen in game 2026-12-10 (VIctory), the paint changed with each add and nothing was removed.
// The Looks page shows what was set here; the vehicle's own parts can be read (getVehicleParts), but it doesn't yet.
void addLook(Vehicle v, int slot, int option) {
    _UNNAMED::_0xF8D9720AB9633C40(v, static_cast<int>(kLooks[slot].ids[option]));
}

bool sameEntity(Entity a, Entity b) { return a.a == b.a && a.b == b.b; }

// The parts kept are for one vehicle: another one starts with none.
void noteVehicle(Vehicle v) {
    if (sameEntity(v, g_lookVeh)) return;
    g_lookVeh = v;
    std::fill(std::begin(g_lookSet), std::end(g_lookSet), -1);
    std::fill(std::begin(g_perfSet), std::end(g_perfSet), -1);
}

// ViceMenu's garage keeps the looks set here, on the vehicle they were set on (Garage, the Lua mod, keeps every part).
bool applyLook(int slot, int option) {
    Vehicle v = myVehicle();
    if (!v.valid()) { notify("Get in a vehicle first"); return false; }
    noteVehicle(v);
    addLook(v, slot, option);
    g_lookSet[slot] = option;
    return true;
}

// Gives each weapon of kWeapons groups [from, to) in turn (each waits a frame or more for the game's task). The game's
// LOADOUT_CHEAT_* sets that 0.6.0 offered are in no game file, so the sets are these groups now. everyOnly skips the
// groups "Give every weapon" leaves out (tools, sports items, Other: #18); they are still given alone or as a group.
int giveGroups(size_t from, size_t to, bool everyOnly = false) {
    int gave = 0, all = 0;
    for (size_t g = from; g < to; g++)
        if (!everyOnly || kWeapons[g].every)
            for (int i = 0; i < kWeapons[g].count; i++, all++) gave += giveWeapon(me(), kWeapons[g].weapons[i].key) != FALSE;
    notifyf("Gave %d of %d weapons", gave, all);
    return gave;
}

// The 64-bit model key (the natives header's GET_ENTITY_MODEL is typed 32-bit).
uint64_t modelKey(Entity e) { return vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, e); }

// Change model. SET_PLAYER_MODEL does nothing in 1.0.2.1 (it queues a request no code reads; docs/research/
// player-model.md), so the player moves into a new ped of the model, as the game's own lead switch does:
// _0x0AB768C90340657C is CHANGE_PLAYER_PED, and the game passes (GET_PLAYER_INDEX(), ped, FALSE, TRUE, FALSE).
void park(Ped p, bool on);
void deletePed(Ped p);
Ped g_ownPed;    // the player's own character, parked while they are another model; none while they are themselves
Ped g_modelPed;  // the ped made for the model they are now: the only one Change model ever deletes

// Kept in the process environment too, which outlives a plugin reload (Insert): the new ViceMenu reads it back, so
// Back to my own character still works after one.
void rememberPeds() {
    wchar_t v[80] = L"";
    if (g_ownPed.valid())
        swprintf(v, 80, L"%llx %llx %llx %llx", (unsigned long long)g_ownPed.a, (unsigned long long)g_ownPed.b,
                 (unsigned long long)g_modelPed.a, (unsigned long long)g_modelPed.b);
    SetEnvironmentVariableW(L"VICEMENU_CHANGED_MODEL", g_ownPed.valid() ? v : nullptr);
}

void recallPeds() {
    wchar_t v[80];
    unsigned long long n[4];
    if (GetEnvironmentVariableW(L"VICEMENU_CHANGED_MODEL", v, 80) && swscanf(v, L"%llx %llx %llx %llx", &n[0], &n[1], &n[2], &n[3]) == 4)
        g_ownPed = {n[0], n[1]}, g_modelPed = {n[2], n[3]};
}

// The game gave the player another ped since the change (a load, a respawn): nothing to undo, the own one is put back.
bool forgetIfReplaced() {
    if (!g_ownPed.valid() || sameEntity(me(), g_modelPed)) return false;
    if (ENTITY::DOES_ENTITY_EXIST(g_ownPed)) park(g_ownPed, false);
    deletePed(g_modelPed);  // ours, and the player has left it
    g_ownPed = g_modelPed = Ped{};
    rememberPeds();
    return true;
}

bool switchTo(Ped p) {
    BOOL said = _UNNAMED::_0x0AB768C90340657C(PLAYER::GET_PLAYER_INDEX(), p, FALSE, TRUE, FALSE);
    for (int i = 0; i < 10 && !sameEntity(me(), p); i++) WAIT(0);
    if (!sameEntity(me(), p)) {
        char l[96];
        snprintf(l, sizeof(l), "ViceMenu: CHANGE_PLAYER_PED returned %d and the player ped did not change", said);
        logLine(l);
        return false;
    }
    return true;
}

void deletePed(Ped p) {
    if (ENTITY::DOES_ENTITY_EXIST(p)) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&p));
}

// Parked: hidden, not solid, held where it is, unhurt.
void park(Ped p, bool on) {
    ENTITY::SET_ENTITY_VISIBLE(p, !on);
    ENTITY::SET_ENTITY_COLLISION(p, !on, !on, FALSE);
    ENTITY::FREEZE_ENTITY_POSITION(p, on);
    ENTITY::SET_ENTITY_INVINCIBLE(p, on);
}

// The game's saves read the player some frames after they are queued: one queued or running now would take the model.
bool gameSaving() {
    return autosaveRunning() == 1 || MISC::_GET_STATUS_OF_SAVEGAME_OPERATION(0) == 1 ||
           MISC::_GET_STATUS_OF_SAVEGAME_OPERATION(1) == 1;
}

// Long: the hold must outlast the pause menu, where scripts may not run. guardSaves ends it as soon as it can.
constexpr DWORD kSaveHoldMs = 600000;
// ViceMenu holds the game's saves: from changeModel until guardSaves lets them go. Idle, it leaves the hold alone, so a
// plugin can hold saves itself (holdGameSaves has one holder).
bool g_holdingSaves;

bool changeModel(const SpawnModel& m) {
    if (myVehicle().valid()) return notify("Get out of the vehicle first"), false;
    holdGameSaves(kSaveHoldMs);  // from now on the game's saves wait (guardSaves)
    g_holdingSaves = true;
    if (gameSaving()) return notify("The game is saving: try again in a moment"), false;
    forgetIfReplaced();
    Ped cur = me();
    Vector3 at = ENTITY::GET_ENTITY_COORDS(cur, FALSE);
    float h = ENTITY::GET_ENTITY_HEADING(cur);
    park(cur, true);  // out of the new ped's way
    Ped e{};
    if (!spawnPed(m.key, at, h, &e)) {
        park(cur, false);
        return notifyf("The game refused %s (ViceHook.log says why)", m.name), false;
    }
    // again: a save a game script queued on another thread as the hold went on has shown by now (spawnPed waits frames)
    if (gameSaving()) {
        deletePed(e);
        park(cur, false);
        return notify("The game is saving: try again in a moment"), false;
    }
    if (!switchTo(e)) {
        deletePed(e);
        park(cur, false);
        return notifyf("The game would not let you be %s", m.name), false;
    }
    if (!g_ownPed.valid()) g_ownPed = cur;
    else deletePed(cur);  // the last model's ped (forgetIfReplaced made sure it is)
    g_modelPed = e;
    rememberPeds();
    notifyf("You are now %s", m.name);
    return true;
}

bool backToOwn() {
    if (!g_ownPed.valid() || forgetIfReplaced()) return notify("You are already your own character"), false;
    Ped own = g_ownPed, cur = me();
    if (!ENTITY::DOES_ENTITY_EXIST(own)) {
        g_ownPed = Ped{};
        return notify("Your own character is gone: load a save"), false;
    }
    if (myVehicle().valid()) return notify("Get out of the vehicle first"), false;
    teleport(own, ENTITY::GET_ENTITY_COORDS(cur, FALSE));
    ENTITY::SET_ENTITY_HEADING(own, ENTITY::GET_ENTITY_HEADING(cur));
    park(cur, true);
    park(own, false);
    if (!switchTo(own)) {
        park(own, true);
        park(cur, false);
        return notify("The game would not switch you back"), false;
    }
    deletePed(cur);
    g_ownPed = g_modelPed = Ped{};
    rememberPeds();
    notify("You are your own character again");
    return true;
}

// A save made as a model loads as another lead (docs/research/player-model.md), so the game's own saves wait while
// the player is changed: back to the own character first; the save goes the frame after (ViceHook queues it then).
// shortcut: in a vehicle Back refuses, so the save waits until the player gets out; Back in a seat would end that.
// Returns the saves waiting (holdGameSaves).
uint32_t guardSaves() {
    Ped p = me();
    bool changed = g_ownPed.valid() && sameEntity(p, g_modelPed);
    // The game switched the player itself (a mission start, a load): an autosave held meanwhile is dropped, not made
    // then (the game holds its autosaves in missions; free roam asks again within 5 minutes). Ops 0 and 1 still go.
    // Only once the game has given the player another ped: on a frame with none (a load screen) the hold goes on.
    if (g_ownPed.valid() && !changed && p.valid()) {
        dropHeldSaves(4);
        forgetIfReplaced();
    }
    if (!g_ownPed.valid() && !g_holdingSaves) return 0;
    g_holdingSaves = g_ownPed.valid();
    uint32_t waiting = holdGameSaves(g_holdingSaves ? kSaveHoldMs : 0);
    if (!changed || !waiting || waiting == 0xFFFFFFFFu || myVehicle().valid()) return waiting;
    if (gameSaving()) return waiting;  // not while a save is being written, as the game's own lead switch checks
    logLine("ViceMenu: the game asked to save while the player is another model: back to the own character first");
    if (backToOwn()) notify("The game is saving: you are your own character again");
    return waiting;
}

void saveVehicle() {
    Vehicle v = myVehicle();
    if (!v.valid()) return notify("Get in a vehicle first");
    int kind = -1;
    uint64_t key = modelKey(v);
    const SpawnModel* m = findByKey(key, &kind);
    if (!m || kind != SPAWN_VEHICLE) return notify("This vehicle is not in the spawn list, so it can't be saved");
    if (g_garage.size() >= kMaxGarage) return notifyf("The garage is full (%d): forget one first", int(kMaxGarage));
    GarageCar c{key, {}};
    for (int i = 0; i < kLookSlots; i++) c.look[i] = sameEntity(v, g_lookVeh) ? g_lookSet[i] : -1;
    g_garage.push_back(c);
    int looks = 0;
    for (int l : c.look) looks += l >= 0;
    notifyf("Saved %s with %d looks set here", m->name, looks);
}

Entity spawnSaved(const GarageCar& c) {
    int kind = -1;
    const SpawnModel* m = findByKey(c.key, &kind);
    if (!m) return Entity{};
    Entity e = spawnModel(SPAWN_VEHICLE, *m);
    if (!e.valid()) return e;
    for (int i = 0; i < kLookSlots; i++)
        if (c.look[i] >= 0 && c.look[i] < kLooks[i].count) addLook(e, i, c.look[i]);
    noteVehicle(e);
    std::copy(std::begin(c.look), std::end(c.look), std::begin(g_lookSet));
    return e;
}

// Story cash is an inventory item, currency_cash, not a ped value.
int64_t cashBalance() {
    int inv = INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED(me());
    return INVENTORY::_INVENTORY_GET_INVENTORY_ITEM_COUNT_WITH_ITEMID(inv, 0x7C407083, TRUE);
}

void setWeather(int i) {
    MISC::SET_WEATHER_TYPE(joaat(kWeathers[i]), TRUE, FALSE, TRUE, 0.0f, FALSE, FALSE);
}

void addHours(int h) {
    int hour = ((CLOCK::GET_CLOCK_HOURS() + h) % 24 + 24) % 24;
    CLOCK::SET_CLOCK_TIME(hour, CLOCK::GET_CLOCK_MINUTES(), 0, FALSE);
    notifyf("Time %02d:%02d", hour, CLOCK::GET_CLOCK_MINUTES());
}

// ---------------------------------------------------------------------------
// Held features: re-applied while on
// ---------------------------------------------------------------------------
ULONGLONG g_lastSlow;

void tickNoclip() {
    Entity e = mover();
    ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
    ENTITY::SET_ENTITY_COLLISION(e, FALSE, FALSE, FALSE);
    Vector3 p = ENTITY::GET_ENTITY_COORDS(e, FALSE);
    Vector3 c = CAM::GET_GAMEPLAY_CAM_COORD();
    // The camera looks at the player, so camera -> player is the view direction
    // (no need to know whether camera angles are degrees or radians here).
    float dx = p.x - c.x, dy = p.y - c.y, dz = p.z - c.z;
    float len = sqrtf(dx * dx + dy * dy + dz * dz);
    if (len < 0.01f) return;
    dx /= len, dy /= len, dz /= len;
    float speed = (keyDown(VK_SHIFT) ? 60.f : 15.f) * MISC::GET_FRAME_TIME();
    float f = (keyDown('W') ? 1.f : 0.f) - (keyDown('S') ? 1.f : 0.f);
    float u = (keyDown(VK_SPACE) ? 1.f : 0.f) - (keyDown(VK_CONTROL) ? 1.f : 0.f);
    if (f == 0 && u == 0) return;
    teleport(e, vec(p.x + dx * f * speed, p.y + dy * f * speed, p.z + dz * f * speed + u * speed));
}

void stopNoclip() {
    Entity e = mover();
    ENTITY::FREEZE_ENTITY_POSITION(e, FALSE);
    ENTITY::SET_ENTITY_COLLISION(e, TRUE, TRUE, FALSE);
}

bool g_jumpBoosted;
void tickSuperJump(Ped p) {
    bool jumping = PED::IS_PED_JUMPING(p);
    if (jumping && !g_jumpBoosted) launch(p, 8.f, 16.f);
    g_jumpBoosted = jumping;
}

// Explosive bullets / one-shot kills: act on what the player aims at while shooting.
void tickAimedShots(Ped p) {
    if (!PED::IS_PED_SHOOTING(p)) return;
    Entity target;
    if (!PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(PLAYER::GET_PLAYER_INDEX(), reinterpret_cast<Any>(&target)) ||
        !target.valid())
        return;
    if (S.oneShot && ENTITY::IS_ENTITY_A_PED(target)) ENTITY::SET_ENTITY_HEALTH(target, 0, p, FALSE, FALSE);
    if (S.explosiveAmmo) FIRE::ADD_EXPLOSION(ENTITY::GET_ENTITY_COORDS(target, FALSE), 2, 1.0f, TRUE, FALSE, 0.5f);
}

// Walk on water: nine invisible 5 x 5 m level-design blocks (prop_am_code_block_5x5) lie in a 3 x 3 grid around the
// player at the calm water level. Only blocks the player is not on are moved: moving the one underfoot made the game
// take it for ground moving at ~90 m/s and threw the player forward (tested 2026-12-12, VODKA).
namespace water {
const uint64_t kBlock = 0x14FA14D4021F0FF4ull;
const float kCell = 4.5f;           // a bit under 5 m, so neighbouring blocks overlap
const float kPedAboveFeet = 1.0f;   // a ped's position is about 1 m above its feet
const float kParkedBelow = 50.f;    // where the blocks wait while the player is not on water
struct Block { Entity e; int cx = 0, cy = 0; bool placed = false; };
Block g_blocks[9];
float g_top = 0.5f;                 // a block's top above its origin: GET_MODEL_DIMENSIONS reads 0, so it is
bool g_topMeasured;                 // measured once while standing still on one (0.48-0.56 seen)
float g_level;                      // the calm water level the grid lies at
bool g_on;
ULONGLONG g_retryAt;

// The water height without waves; the native writes a float through its pointer (checked live 2026-12-12).
bool calmWater(Vector3 at, float* h) {
    uint64_t buf[2] = {};
    BOOL found = WATER::GET_WATER_HEIGHT_NO_WAVES(at, reinterpret_cast<Any>(buf));
    *h = *reinterpret_cast<float*>(buf);
    return found != FALSE;
}
int cellOf(float c) { return static_cast<int>(std::floor(c / kCell + 0.5f)); }
bool exists(const Block& b) { return b.e.valid() && ENTITY::DOES_ENTITY_EXIST(b.e); }
void moveTo(Block& b, float x, float y, float z) { ENTITY::SET_ENTITY_COORDS_NO_OFFSET(b.e, vec(x, y, z), FALSE, FALSE, FALSE, 0.f); }
void putInCell(Block& b, int cx, int cy) {
    b.cx = cx, b.cy = cy, b.placed = true;
    moveTo(b, cx * kCell, cy * kCell, g_level - g_top);
}

// One missing block per frame (each spawn is a game task); after a refusal, again in 30 s.
void spawnMissing(Vector3 at) {
    for (Block& b : g_blocks) {
        if (exists(b)) continue;
        if (GetTickCount64() < g_retryAt) return;
        b = Block{};
        if (!spawnObject(kBlock, vec(at.x, at.y, at.z - kParkedBelow), &b.e)) {
            logLine("walk on water: the game refused a block; trying again in 30 s");
            b = Block{};
            g_retryAt = GetTickCount64() + 30000;
            return;
        }
        ENTITY::FREEZE_ENTITY_POSITION(b.e, TRUE);
        ENTITY::SET_ENTITY_VISIBLE(b.e, FALSE);
        return;
    }
}

// Fills each empty cell around the player with a block from out of range (never the one underfoot).
void coverAround(int px, int py) {
    for (int dy = -1; dy <= 1; dy++)
        for (int dx = -1; dx <= 1; dx++) {
            int cx = px + dx, cy = py + dy;
            bool covered = false;
            for (Block& b : g_blocks) covered |= b.placed && b.cx == cx && b.cy == cy;
            if (covered) continue;
            for (Block& b : g_blocks)
                if (exists(b) && !(b.placed && std::abs(b.cx - px) <= 1 && std::abs(b.cy - py) <= 1)) {
                    putInCell(b, cx, cy);
                    break;
                }
        }
}

void placeAgain() {
    for (Block& b : g_blocks)
        if (b.placed && exists(b)) putInCell(b, b.cx, b.cy);
}

void park(Vector3 at) {
    for (Block& b : g_blocks)
        if (exists(b)) { b.placed = false; moveTo(b, at.x, at.y, at.z - kParkedBelow); }
}

// Switched off: the blocks are deleted (parked, they would stay in the world for the session).
void removeAll() {
    for (Block& b : g_blocks) {
        if (exists(b)) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&b.e));  // one cell: a pointer to the entity
        b = Block{};
    }
}

// The block's real top, from the feet the first time the player stands still on one: measured mid-step or
// mid-jump it read 0.12 to 1.56 m.
void measureTop(Ped p, Vector3 at) {
    if (g_topMeasured || PED::IS_PED_SWIMMING(p) || PED::IS_PED_FALLING(p) || PED::IS_PED_JUMPING(p) ||
        ENTITY::IS_ENTITY_IN_WATER(p) || ENTITY::GET_ENTITY_SPEED(p) > 0.5f)
        return;
    bool onBlock = false;
    for (Block& b : g_blocks) onBlock |= b.placed && exists(b) && ENTITY::IS_ENTITY_TOUCHING_ENTITY(p, b.e);
    float top = at.z - kPedAboveFeet - (g_level - g_top);
    if (!onBlock || top < 0.2f || top > 1.0f) return;
    g_top = top;
    g_topMeasured = true;
    placeAgain();
}

// Back onto the surface after going through it. Standing on the blocks already reads 0.3 m under the water, so only
// feet 0.8 m under count (0.3 lifted the player every frame).
void liftOut(Ped p, Vector3 at) {
    bool sunk = ENTITY::IS_ENTITY_IN_WATER(p) && at.z - kPedAboveFeet < g_level - 0.8f;
    if (PED::IS_PED_SWIMMING(p) || sunk)
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, vec(at.x, at.y, g_level + kPedAboveFeet + 0.05f), FALSE, FALSE, FALSE, 0.f);
}

// Every frame; with on false it deletes the blocks.
void tick(Ped p, bool on) {
    if (!on) {
        removeAll();
        g_on = false;
        return;
    }
    Vector3 at = ENTITY::GET_ENTITY_COORDS(p, FALSE);
    float h = 0.f;
    bool over = on && !PED::IS_PED_IN_ANY_VEHICLE(p, FALSE, FALSE, FALSE) && calmWater(at, &h) &&
                at.z > h - 2.f && at.z < h + 3.f;  // from 2 m under the surface to 3 m over it (room for jumps)
    if (!over) {
        if (g_on) park(at);  // out of the way of boats and swimmers
        g_on = false;
        return;
    }
    if (!g_on || std::fabs(h - g_level) > 0.5f) { g_level = h; placeAgain(); }
    g_on = true;
    spawnMissing(at);
    coverAround(cellOf(at.x), cellOf(at.y));
    measureTop(p, at);
    liftOut(p, at);
}
}  // namespace water

void tickHeld() {
    Ped p = me();
    if (!p.valid()) return;
    ULONGLONG now = GetTickCount64();
    // Every frame.
    if (S.fastRun) PED::SET_PED_MOVE_RATE_OVERRIDE(p, kRates[S.runRate]);
    if (S.noclip) tickNoclip();
    if (S.traffic != 4) {
        VEHICLE::SET_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[S.traffic]);
        VEHICLE::SET_RANDOM_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[S.traffic]);
        VEHICLE::SET_PARKED_VEHICLE_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[S.traffic]);
    }
    if (S.peds != 4) {
        PED::SET_PED_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[S.peds]);
        PED::SET_SCENARIO_PED_DENSITY_MULTIPLIER_THIS_FRAME(kDensity[S.peds]);
    }
    if (S.timeScale) MISC::SET_TIME_SCALE(kScales[S.timeScale]);
    if (S.neverWanted) {
        PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p);
        PLAYER::_SET_DISABLE_PLAYER_WANTED_LEVEL(p, TRUE);
    }
    if (S.fleePeds) PLAYER::SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME(p);
    if (S.superJump) tickSuperJump(p);
    water::tick(p, S.walkOnWater);
    if (S.explosiveAmmo || S.oneShot) tickAimedShots(p);
    if (S.power) {
        Vehicle v = myVehicle();
        if (v.valid()) VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(v, kPower[S.power]);
    }
    tickWaypointTeleport();

    // Every 500 ms: the game's scripts set these back now and then.
    if (now - g_lastSlow < 500) return;
    g_lastSlow = now;
    if (S.god) {
        ENTITY::SET_ENTITY_INVINCIBLE(p, TRUE);
        ENTITY::SET_ENTITY_CAN_BE_DAMAGED(p, FALSE);
    }
    if (S.neverWanted) PLAYER::SET_MAX_WANTED_LEVEL(0);
    if (S.policeIgnore) PLAYER::SET_POLICE_IGNORE_PLAYER(p, TRUE);
    if (S.everyoneIgnore) PLAYER::SET_EVERYONE_IGNORE_PLAYER(p, TRUE);
    if (S.noRagdoll) PED::SET_PED_CAN_RAGDOLL(p, FALSE);
    if (S.invisible) ENTITY::SET_ENTITY_VISIBLE(p, FALSE);
    if (S.stamina) PED::_RESTORE_PED_STAMINA(p, 100.f);
    if (S.freeze) ENTITY::FREEZE_ENTITY_POSITION(p, TRUE);
    if (S.infAmmo) WEAPON::SET_PED_INFINITE_AMMO_CLIP(p, TRUE);
    if (S.seatbelt) PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(p, 1);
    Vehicle v = myVehicle();
    if (v.valid()) {
        if (S.vehGod) {
            ENTITY::SET_ENTITY_INVINCIBLE(v, TRUE);
            VEHICLE::SET_VEHICLE_CAN_BE_VISIBLY_DAMAGED(v, FALSE);
            VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(v, FALSE);
        }
        if (S.vehAutoRepair) repairVehicle();
        if (S.vehInvisible) ENTITY::SET_ENTITY_VISIBLE(v, FALSE);
    }
    if (S.clockSync) {
        SYSTEMTIME t;
        GetLocalTime(&t);
        CLOCK::SET_CLOCK_TIME(t.wHour, t.wMinute, t.wSecond, FALSE);
    }
    if (S.holdWeather) setWeather(S.weather);
    if (S.noCops) PED::SET_CREATE_RANDOM_COPS(FALSE);
    if (S.noTrains) VEHICLE::SET_RANDOM_TRAINS(FALSE);
    if (S.noBoats) VEHICLE::SET_RANDOM_BOATS(FALSE);
}

// ---------------------------------------------------------------------------
// Lua mods (menu/luahost.h, docs/lua-api.md): what they reach of the game
// ---------------------------------------------------------------------------
lh::ModelKind kindOf(int spawnKind) {
    return spawnKind == SPAWN_VEHICLE ? lh::VEHICLE : spawnKind == SPAWN_PED ? lh::PED : lh::OBJECT;
}

std::vector<Entity> g_luaSpawned;  // what Lua mods spawned, in order (the self-test's Garage checks)

struct MenuGame : lh::Game {
    bool native(uint64_t id, const uint64_t* cells, int n, uint64_t* ret, std::string* why) override {
        if (!nativeExists(id)) return *why = "not in this game", false;
        nativeInit(id);
        for (int i = 0; i < n; i++) nativePush64(cells[i]);
        memcpy(ret, nativeCall(), 4 * sizeof(uint64_t));
        return true;
    }
    void notify(const std::string& t) override { notifyText(t, t); }
    void log(const std::string& t) override { logLine(("ViceMenu: " + t).c_str()); }
    bool spawn(lh::ModelKind k, uint64_t model, Vector3 at, float h, Entity* out) override {
        BOOL ok = k == lh::VEHICLE ? spawnVehicle(model, at, h, out) : k == lh::PED ? spawnPed(model, at, h, out)
                                                                                     : spawnObject(model, at, out);
        if (ok) g_luaSpawned.push_back(*out);
        return ok != FALSE;
    }
    bool modelInfo(uint64_t key, std::string* name, lh::ModelKind* kind) override {
        int k = -1;
        const SpawnModel* m = findByKey(key, &k);
        if (!m) return false;
        *name = m->name, *kind = kindOf(k);
        return true;
    }
    bool changeModel(uint64_t key) override {
        int k = -1;
        const SpawnModel* m = findByKey(key, &k);
        return m && k == SPAWN_PED && ::changeModel(*m);
    }
    bool backToOwn() override { return ::backToOwn(); }
    bool findModel(const std::string& name, uint64_t* key, lh::ModelKind* kind) override {
        bool found = false;
        forEachModel([&](const SpawnModel& m, int k) {
            if (!found && name == m.name) found = true, *key = m.key, *kind = kindOf(k);
        });
        return found;
    }
    // Every part the vehicle has, read from the game (getVehicleParts); else the ones set through ViceMenu.
    std::vector<uint32_t> parts(Entity v, bool* full) override {
        std::vector<uint32_t> ids(512);
        int n = v.valid() ? getVehicleParts(v, ids.data(), static_cast<int>(ids.size())) : -1;
        if (n > static_cast<int>(ids.size())) ids.resize(n), n = getVehicleParts(v, ids.data(), n);
        if (n >= 0 && n <= static_cast<int>(ids.size())) return *full = true, ids.resize(n), ids;
        *full = false;
        ids.clear();
        if (!v.valid() || !sameEntity(v, g_lookVeh)) return ids;
        for (int i = 0; i < kLookSlots; i++)
            if (g_lookSet[i] >= 0) ids.push_back(kLooks[i].ids[g_lookSet[i]]);
        for (size_t i = 0; i < std::size(kPerf); i++)
            if (g_perfSet[i] >= 0) ids.push_back(kPerf[i].ids[g_perfSet[i]]);
        return ids;
    }
    // Any part of the game's catalogue: put on as the add-a-part native does (addVehiclePart also takes the parts a
    // preset stands for). One of the Looks or Performance lists is also kept for those pages.
    bool addPart(Entity v, uint32_t id) override {
        if (!v.valid()) return false;
        if (addVehiclePart(v, id)) {
            for (int i = 0; i < kLookSlots; i++)
                for (int k = 0; k < kLooks[i].count; k++)
                    if (kLooks[i].ids[k] == id) noteVehicle(v), g_lookSet[i] = k;
            for (size_t i = 0; i < std::size(kPerf); i++)
                for (int k = 0; k < kPerf[i].count; k++)
                    if (kPerf[i].ids[k] == id) noteVehicle(v), g_perfSet[i] = k;
            return true;
        }
        for (int i = 0; i < kLookSlots; i++)
            for (int k = 0; k < kLooks[i].count; k++)
                if (kLooks[i].ids[k] == id) {
                    noteVehicle(v);
                    addLook(v, i, k);
                    g_lookSet[i] = k;
                    return true;
                }
        for (size_t i = 0; i < std::size(kPerf); i++)
            for (int k = 0; k < kPerf[i].count; k++)
                if (kPerf[i].ids[k] == id) {
                    noteVehicle(v);
                    _UNNAMED::_0xF8D9720AB9633C40(v, static_cast<int>(id));
                    g_perfSet[i] = k;
                    return true;
                }
        return false;
    }
    bool removePart(Entity v, uint32_t id) override {
        if (!v.valid() || !id) return false;
        if (!removeVehiclePart(v, id)) _UNNAMED::_0xBAF45734DD937C4E(v, static_cast<int>(id));
        if (sameEntity(v, g_lookVeh)) {
            for (int i = 0; i < kLookSlots; i++)
                if (g_lookSet[i] >= 0 && kLooks[i].ids[g_lookSet[i]] == id) g_lookSet[i] = -1;
            for (size_t i = 0; i < std::size(kPerf); i++)
                if (g_perfSet[i] >= 0 && kPerf[i].ids[g_perfSet[i]] == id) g_perfSet[i] = -1;
        }
        return true;
    }
    // When the game process started: one value per run of the game.
    uint64_t session() override {
        FILETIME made, ended, kernel, user;
        if (!GetProcessTimes(GetCurrentProcess(), &made, &ended, &kernel, &user)) return GetCurrentProcessId();
        return (static_cast<uint64_t>(made.dwHighDateTime) << 32 | made.dwLowDateTime) ^ GetCurrentProcessId();
    }
    uint64_t ticks() override { return GetTickCount64(); }
    uint32_t version() override { return getHookVersion(); }
} g_luaGame;
lh::Host g_lua(g_luaGame);
bool g_luaReload;  // "Reload Lua mods": done at the top of the next frame, never inside a mod's own callback

// ---------------------------------------------------------------------------
// Menu model
// ---------------------------------------------------------------------------
struct Item {
    std::string label;
    bool* flag = nullptr;                   // toggle
    std::function<void(bool)> onToggle;     // called when a toggle changes
    int* value = nullptr;                   // choice: index into options
    std::vector<std::string> options;
    std::function<void(int)> onChoice;      // called when the choice changes
    std::function<void()> action;           // select
    std::function<void(int)> onStep;        // a stepper: Left / Right call it with -1 / +1
    int page = -1;                          // select opens this page
    uint64_t model = 0;                     // a spawn list entry: its model key (for favourites)
    vm::Preview preview;                    // independent of actions, hotkeys and favourites
    std::string id;                         // the English label: hotkeys name the item by it ("" = no hotkey)
};

struct Page {
    std::string title;
    std::vector<Item> items;
};

std::vector<Page> g_pages;
std::vector<int> g_stack{0};
std::vector<int> g_cursor;
bool g_open;
bool g_rebuildAll;     // the language changed: every page is built again at the next input pass
bool g_offersDirty;    // the Story page's missions on offer: the flow is asked again then
bool g_queryChanged;   // the search text changed: the cursor goes to the first result
std::string g_query;   // the spawn search text
HMODULE g_module;

// Builders translate their label; a label that is not in the table (a model name, a number) stays as it is.
Item action(const std::string& l, std::function<void()> f) {
    Item i; i.label = tr(l.c_str()); i.id = l; i.action = std::move(f); return i;
}
Item toggle(const std::string& l, bool* b, std::function<void(bool)> f = nullptr) {
    Item i; i.label = tr(l.c_str()); i.id = l; i.flag = b; i.onToggle = std::move(f); return i;
}
// A hotkey id other than the label: "" for items that can't have a hotkey (they open a page, or their page is built
// again with other items), or the English text of a translated label.
Item named(Item i, std::string id) { i.id = std::move(id); return i; }
std::string en(const char* fmt, ...) {
    char b[256];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof(b), fmt, a);
    va_end(a);
    return b;
}
bool hotkeyable(const Item& it) { return !it.id.empty() && it.page < 0 && (it.flag || it.action); }
Item choice(const std::string& l, int* v, std::vector<std::string> o, std::function<void(int)> f = nullptr) {
    Item i; i.label = tr(l.c_str()); i.value = v; i.options = std::move(o); i.onChoice = std::move(f); return i;
}
Item stepper(const std::string& l, std::function<void(int)> f) {
    Item i; i.label = tr(l.c_str()); i.onStep = std::move(f); return i;
}
Item link(const std::string& l, int page) { Item i; i.label = tr(l.c_str()); i.page = page; return i; }
Item info(const std::string& l) { Item i; i.label = tr(l.c_str()); return i; }  // a line to read: select does nothing
Item spawnItem(const SpawnModel* m, int kind) {
    Item i; i.label = i.id = m->name; i.model = m->key;
    if (kind == SPAWN_VEHICLE) i.preview = {vm::Preview::Vehicle, m->key, m->name};
    if (kind == SPAWN_OBJECT) i.preview = {vm::Preview::Prop, m->key, m->name};
    i.action = [m, kind] { spawnModel(kind, *m); };
    return i;
}

std::vector<std::string> names(const char* const* a, size_t n) {
    std::vector<std::string> o;
    for (size_t k = 0; k < n; k++) o.push_back(tr(a[k]));
    return o;
}
template <size_t N> std::vector<std::string> floats(const float (&a)[N], const char* fmt) {
    std::vector<std::string> o;
    for (float f : a) { char b[16]; snprintf(b, sizeof(b), fmt, f); o.push_back(b); }
    return o;
}

enum { MAIN, PLAYER_P, WEAPONS_P, VEHICLE_P, TELEPORT_P, TIME_P, WEATHER_P, WORLD_P, MISC_P, SPAWN_P, LOOKS_P,
       SEARCH_P, FAV_P, RECENT_P, GARAGE_P, FORGET_P, STORY_P, OFFER_P, ARM_P, KEYS_P, HOTKEYS_P, ABOUT_P, ASK_P,
       LANDMARKS_P, PLACES_P, PLACES_FORGET_P, NAME_P, PROPS_P, PROPEDIT_P, SETS_P, PERF_P, MODS_P, kFixedPages };

int addPage(Page p) {
    g_pages.push_back(std::move(p));
    return static_cast<int>(g_pages.size()) - 1;
}

// One page per spawn group, one per shelf linking to them.
int shelfPage(const SpawnShelf& s, int kind) {
    Page shelf{s.title, {}};
    for (int g = 0; g < s.count; g++) {
        Page group{s.groups[g].title, {}};
        for (int i = 0; i < s.groups[g].count; i++) group.items.push_back(spawnItem(&s.groups[g].models[i], kind));
        shelf.items.push_back(link(s.groups[g].title, addPage(std::move(group))));
    }
    return addPage(std::move(shelf));
}

// Change model: the Peds shelf again, each model one to become. No hotkey ids and no favourites: the Spawn items have those.
int modelPage() {
    Page shelf{tr("Change model"), {
        info("Save first: missions expect your own character"),
        info("A save made as a model may load another lead"),
        action("Back to my own character", [] { backToOwn(); }),
    }};
    for (int g = 0; g < kPeds.count; g++) {
        Page group{kPeds.groups[g].title, {}};
        for (int i = 0; i < kPeds.groups[g].count; i++) {
            const SpawnModel* m = &kPeds.groups[g].models[i];
            Item it;
            it.label = m->name;
            it.id = "";
            it.action = [m] { changeModel(*m); };
            group.items.push_back(std::move(it));
        }
        shelf.items.push_back(link(kPeds.groups[g].title, addPage(std::move(group))));
    }
    return addPage(std::move(shelf));
}

// ---------------------------------------------------------------------------
// Saved positions, the prop editor and its sets, performance parts (0.8.0)
// ---------------------------------------------------------------------------
std::wstring besideMe(const wchar_t* file);

void savePlace(const std::string& name, Vector3 at, float heading) {
    g_places.push_back({name, at.x, at.y, at.z, heading});
    notifyf("Saved position: %s", name.c_str());
    g_dirtyPages = true;
}

void savePlaceHere(const std::string& name) {
    Entity e = mover();
    savePlace(name, ENTITY::GET_ENTITY_COORDS(e, FALSE), ENTITY::GET_ENTITY_HEADING(e));
}

void goToPlace(size_t i) {
    if (i >= g_places.size()) return;
    const vm::Place& p = g_places[i];
    Entity e = mover();
    teleport(e, vec(p.x, p.y, p.z));
    ENTITY::SET_ENTITY_HEADING(e, p.heading);
}

// A name typed on the Name page, for a position (saved where the player was when the page opened) or a prop set.
enum { NAME_PLACE, NAME_SET, NAME_LUA };
int g_nameFor;
std::string g_name;
std::string g_nameTitle;  // NAME_LUA: the title a mod gave (vh.ask_text)
Vector3 g_namePos;
float g_nameHeading;
int g_propShelf;  // Spawn > Props
int g_modelShelf;  // Player > Change model

void startNaming(int what, const std::string& start) {
    g_nameFor = what;
    g_name = start;
    if (what == NAME_PLACE) {
        Entity e = mover();
        g_namePos = ENTITY::GET_ENTITY_COORDS(e, FALSE);
        g_nameHeading = ENTITY::GET_ENTITY_HEADING(e);
    }
    g_dirtyPages = true;
    g_stack.push_back(NAME_P);
    if (g_cursor.size() > NAME_P) g_cursor[NAME_P] = 1;  // on "Save"
}

void pruneProps() {
    for (size_t i = g_props.size(); i-- > 0;)
        if (!ENTITY::DOES_ENTITY_EXIST(g_props[i].e)) {
            g_props.erase(g_props.begin() + static_cast<ptrdiff_t>(i));
            if (g_sel == static_cast<int>(i)) g_sel = -1;
            else if (g_sel > static_cast<int>(i)) g_sel--;
        }
}

LiveProp* selectedProp() {
    if (g_sel >= 0 && g_sel < static_cast<int>(g_props.size()) && ENTITY::DOES_ENTITY_EXIST(g_props[g_sel].e)) return &g_props[g_sel];
    notify("That prop is gone");
    g_dirtyPages = true;
    return nullptr;
}

// World axes: 0 x (east), 1 y (north), 2 z (up). The prop is frozen, so it stays where it is put.
void moveProp(int axis, int dir) {
    LiveProp* p = selectedProp();
    if (!p) return;
    Vector3 c = ENTITY::GET_ENTITY_COORDS(p->e, FALSE);
    float d = kMoveSteps[g_moveStep] * static_cast<float>(dir);
    (axis == 0 ? c.x : axis == 1 ? c.y : c.z) += d;
    ENTITY::FREEZE_ENTITY_POSITION(p->e, TRUE);
    teleport(p->e, c);
}

// Rotation order 2, as flipVehicle uses it: 0 pitch, 1 roll, 2 yaw (heading); radians.
void turnProp(int axis, int dir) {
    LiveProp* p = selectedProp();
    if (!p) return;
    Vector3 r = ENTITY::GET_ENTITY_ROTATION(p->e, 2);
    float d = kTurnSteps[g_turnStep] * kRad * static_cast<float>(dir);
    (axis == 0 ? r.x : axis == 1 ? r.y : r.z) += d;
    ENTITY::FREEZE_ENTITY_POSITION(p->e, TRUE);
    ENTITY::SET_ENTITY_ROTATION(p->e, r, 2, TRUE);
}

// DELETE_ENTITY's one cell is a pointer to the 16-byte entity (its handler passes [cell 0] on), as in GTA V.
void deleteProp(size_t i) {
    if (i >= g_props.size()) return;
    Entity e = g_props[i].e;
    if (ENTITY::DOES_ENTITY_EXIST(e)) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&e));
    g_props.erase(g_props.begin() + static_cast<ptrdiff_t>(i));
    if (g_sel == static_cast<int>(i)) g_sel = -1;
    else if (g_sel > static_cast<int>(i)) g_sel--;
    g_dirtyPages = true;
}

std::wstring setsDir() { return besideMe(L"ViceMenu props"); }

std::string readFileText(const std::wstring& path, bool* ok) {
    std::string text;
    *ok = false;
    if (FILE* f = _wfopen(path.c_str(), L"rb")) {
        char b[4096];
        for (size_t n; (n = fread(b, 1, sizeof(b), f)) > 0 && text.size() < (1u << 20);) text.append(b, n);
        fclose(f);
        *ok = true;
    }
    return text;
}

// Every prop in the editor, where it is now, to "ViceMenu props\<name>.txt" (replaced if it exists).
bool saveSet(const std::string& name) {
    std::string file = vm::setFileName(name);
    if (file.empty()) { notify("Name the set with letters or digits"); return false; }
    pruneProps();
    if (g_props.empty()) { notify("No props to save: spawn some first"); return false; }
    std::vector<vm::PropRec> recs;
    for (auto& p : g_props) {
        Vector3 c = ENTITY::GET_ENTITY_COORDS(p.e, FALSE), r = ENTITY::GET_ENTITY_ROTATION(p.e, 2);
        recs.push_back({p.key, c.x, c.y, c.z, r.x / kRad, r.y / kRad, r.z / kRad});
    }
    CreateDirectoryW(setsDir().c_str(), nullptr);
    std::wstring path = setsDir() + L"\\" + std::wstring(file.begin(), file.end());  // ASCII only (setFileName)
    std::string t = vm::propSetText(recs);
    FILE* f = _wfopen(path.c_str(), L"wb");
    bool ok = f && fwrite(t.data(), 1, t.size(), f) == t.size();
    if (f) ok = fclose(f) == 0 && ok;
    if (ok) notifyf("Saved %d props as %s", static_cast<int>(recs.size()), file.c_str());
    else notifyf("%s could not be written", file.c_str());
    g_dirtyPages = true;
    return ok;
}

// Spawns a set's props where they were saved, frozen there; only props in the spawn list's props are made.
int loadSet(const std::wstring& path, const std::string& label) {
    bool read = false;
    std::string text = readFileText(path, &read);
    if (!read) { notifyf("%s could not be read", label.c_str()); return 0; }
    int bad = 0, made = 0, unknown = 0;
    std::vector<vm::PropRec> recs = vm::parsePropSet(text, &bad);
    for (auto& r : recs) {
        int kind = -1;
        const SpawnModel* m = findByKey(r.model, &kind);
        if (!m || kind != SPAWN_OBJECT) { unknown++; continue; }
        Entity e{};
        if (!spawnObject(m->key, vec(r.x, r.y, r.z), &e)) continue;
        ENTITY::FREEZE_ENTITY_POSITION(e, TRUE);
        teleport(e, vec(r.x, r.y, r.z));
        ENTITY::SET_ENTITY_ROTATION(e, vec(r.pitch * kRad, r.roll * kRad, r.yaw * kRad), 2, TRUE);
        g_props.push_back({e, m->key, m->name});
        made++;
    }
    notifyf("Loaded %s: %d of %d props", label.c_str(), made, static_cast<int>(recs.size()));
    if (bad || unknown)
        notifyf("%d lines not read, %d props not in the prop list", bad, unknown);
    g_dirtyPages = true;
    return made;
}

void commitName() {
    std::string n = vm::cleanName(g_name);
    if (g_nameFor == NAME_LUA) {
        if (g_stack.back() == NAME_P) g_stack.pop_back();
        return g_lua.answer(n);
    }
    if (g_nameFor == NAME_PLACE) savePlace(n.empty() ? vm::nextPlaceName(g_places) : n, g_namePos, g_nameHeading);
    else if (!saveSet(n)) return;  // stays on the page to fix the name
    if (g_stack.back() == NAME_P) g_stack.pop_back();
}

// Performance parts go on like looks: adding one replaces the slot's current part.
void applyPerf(int slot, int option) {
    Vehicle v = myVehicle();
    if (!v.valid()) return notify("Get in a vehicle first");
    _UNNAMED::_0xF8D9720AB9633C40(v, static_cast<int>(kPerf[slot].ids[option]));
    noteVehicle(v);
    g_perfSet[slot] = option;
}

// ---------------------------------------------------------------------------
// Pages built again while the menu runs: search, favourites, recent, garage, story
// ---------------------------------------------------------------------------
constexpr int kMaxResults = 200;

void buildSearch() {
    Page& p = g_pages[SEARCH_P];
    p.title = tr("Search");
    p.items.clear();
    p.items.push_back(info(trf("Type a name: %s_", g_query.c_str())));
    if (g_query.empty()) {
        p.items.push_back(info("Letters, digits and - (for _); Backspace deletes"));
        return;
    }
    int found = 0;
    forEachModel([&](const SpawnModel& m, int kind) {
        if (vm::matchesQuery(m.name, g_query) && found++ < kMaxResults) p.items.push_back(spawnItem(&m, kind));
    });
    if (!found) p.items.push_back(info("Nothing found"));
    else if (found > kMaxResults) p.items.push_back(info(trf("%d more: type more of the name", found - kMaxResults)));
}

void buildKeyPage(int page, const char* title, const std::vector<uint64_t>& keys, const char* empty) {
    Page& p = g_pages[page];
    p.title = tr(title);
    p.items.clear();
    for (uint64_t k : keys) {
        int kind = 0;
        if (const SpawnModel* m = findByKey(k, &kind)) p.items.push_back(spawnItem(m, kind));
    }
    if (p.items.empty()) p.items.push_back(info(empty));
}

std::string garageLabel(const GarageCar& c, vm::Preview* preview = nullptr) {
    int kind = 0, looks = 0;
    const SpawnModel* m = findByKey(c.key, &kind);
    if (preview && m && kind == SPAWN_VEHICLE) *preview = {vm::Preview::Vehicle, m->key, m->name};
    for (int l : c.look) looks += l >= 0;
    return trf("%s (%d looks)", m ? m->name : vm::hex64(c.key).c_str(), looks);
}

void buildGarage() {
    Page& p = g_pages[GARAGE_P];
    p.title = tr("Garage (saved vehicles)");
    p.items.clear();
    p.items.push_back(action("Save this vehicle (with the looks set here)", [] { saveVehicle(); g_dirtyPages = true; }));
    for (size_t i = 0; i < g_garage.size(); i++) {
        vm::Preview preview;
        const std::string label = garageLabel(g_garage[i], &preview);
        p.items.push_back(action(label, [i] { if (i < g_garage.size()) spawnSaved(g_garage[i]); }));
        p.items.back().preview = preview;
    }
    if (!g_garage.empty()) p.items.push_back(link("Forget a saved vehicle", FORGET_P));
    Page& f = g_pages[FORGET_P];
    f.title = tr("Forget a saved vehicle");
    f.items.clear();
    for (size_t i = 0; i < g_garage.size(); i++)
        f.items.push_back(action(garageLabel(g_garage[i]), [i] {
            if (i >= g_garage.size()) return;
            g_garage.erase(g_garage.begin() + static_cast<ptrdiff_t>(i));
            notify("Forgotten");
            g_dirtyPages = true;
        }));
    if (f.items.empty()) f.items.push_back(info("The garage is empty"));
    for (Page* pg : {&p, &f})
        for (auto& it : pg->items) it.id.clear();  // built again as the garage changes: no hotkeys here
}


std::string flowText(const char* line, bool* ok = nullptr) {
    static char out[65536];
    int r = flowRun(line, out, sizeof(out));
    if (ok) *ok = r != 0;
    return out;
}

// The flow's answer, as the console prints it (English): its first lines as notifications, all of it in the log.
void notifyLines(const std::string& text, int max) {
    size_t at = 0;
    for (int n = 0; at < text.size(); n++) {
        size_t nl = text.find('\n', at);
        std::string line = text.substr(at, nl == std::string::npos ? std::string::npos : nl - at);
        at = nl == std::string::npos ? text.size() : nl + 1;
        if (n < max) notifyText(line, line);
        else logLine(("ViceMenu: " + line).c_str());
    }
}

void flowNode(const char* verb, uint32_t node, int lines) {
    char l[40];
    snprintf(l, sizeof(l), "%s 0x%08X", verb, node);
    notifyLines(flowText(l), lines);
}

void buildStory() {
    Page& p = g_pages[STORY_P];
    p.title = tr("Story");
    p.items.clear();
    Page& a = g_pages[ARM_P];
    a.title = tr("Arm a mission that starts by itself");
    a.items.clear();
    if (!gameStoryKnown()) {
        p.items.push_back(info("The story tools know game build 1.0.2.1 only"));
        a.items.push_back(info("The story tools know game build 1.0.2.1 only"));
        return;
    }
    p.items.push_back(action("Flow status", [] { notifyLines(flowText(""), 3); }));
    p.items.push_back(named(action("Missions on offer: pass one", [] { g_offersDirty = true; g_stack.push_back(OFFER_P); }), ""));
    p.items.push_back(link("Arm a mission that starts by itself", ARM_P));
    p.items.push_back(action("Show armed missions", [] { notifyLines(flowText("arm"), 3); }));
    p.items.push_back(action("Clear armed missions", [] { notifyLines(flowText("arm clear"), 1); }));
    p.items.push_back(info("Save first: a pass can't be undone"));
    p.items.push_back(info("Pass only missions on offer, never one in progress"));
    for (const StoryMission& m : kStory)
        if (m.selfStart && *m.title)
            a.items.push_back(named(action(trf("Chapter %d: %s", m.chapter, m.title), [&m] { flowNode("arm", m.node, 2); }),
                                    en("Chapter %d: %s", m.chapter, m.title)));
}

// Missions whose node is active now, to pass with `flow pass` (an idle offer only).
void buildOffers() {
    Page& p = g_pages[OFFER_P];
    p.title = tr("Missions on offer");
    p.items.clear();
    static uint32_t ids[5000];
    int n = getFlowActiveNodes(ids, static_cast<int>(std::size(ids)));
    bool ok = n >= 0;
    std::set<uint32_t> active(ids, ids + std::clamp(n, 0, static_cast<int>(std::size(ids))));
    for (const StoryMission& m : kStory)
        if (*m.title && active.count(m.node))
            p.items.push_back(action(trf("Pass: %s (chapter %d)", m.title, m.chapter), [&m] {
                flowNode("pass", m.node, 3);
                g_offersDirty = true;
            }));
    if (p.items.empty()) p.items.push_back(info(ok ? "No named mission is on offer" : "The flow did not answer (ViceHook.log says why)"));
    for (auto& it : p.items) it.id.clear();  // what is on offer changes: no hotkeys here
}

// ---------------------------------------------------------------------------
// Keys, hotkeys, About, and the update question asked once
// ---------------------------------------------------------------------------
// Waiting for a key: for menu key K (its first or second key: SLOT), or for the hotkey of the item ID.
struct Capture { bool active; int k, slot; std::string id, label; };
Capture g_capture;

std::string keyName(int vk) { return vk ? vkLabel(vk) : tr("none"); }
std::string keyLabel(Key k) { return vkLabel(g_bind.key[k][0]); }

// ViceHook's console and reload keys never reach the menu, and a plugin can move them at any time (Kerosene's Hotkeys
// page does), so they are read again every frame: no binding takes one, and an open key that became one is said once.
int g_openTaken;  // the open key ViceHook has, as last said; 0 for none
void readHookKeys() {
    g_bind.hookKey[0] = getHookKey(VH_KEY_CONSOLE);
    g_bind.hookKey[1] = getHookKey(VH_KEY_RELOAD);
    int taken = 0;
    for (int vk : g_bind.key[K_OPEN])
        if (vk && (vk == g_bind.hookKey[0] || vk == g_bind.hookKey[1])) taken = vk;
    if (taken && taken != g_openTaken) {  // two short toasts: a toast's box is 0.30 of the window wide
        notifyf("%s is ViceHook's key now: RB + d-pad right opens ViceMenu", vkLabel(taken).c_str());
        notify("Pick another key for Open / close on the Keys page");
    }
    g_openTaken = taken;
}

// A menu key's keys for the screen: "Num 5, Enter".
std::string keysText(Key k) {
    std::string s = keyName(g_bind.key[k][0]);
    if (g_bind.key[k][1] && g_bind.key[k][1] != g_bind.key[k][0]) s += ", " + vkLabel(g_bind.key[k][1]);
    return s;
}

// Two menu keys for the footer: "Num 8/2, Up/Down".
std::string pairText(Key a, Key b) {
    auto pair = [](int x, int y) {
        std::string p = vkLabel(x), q = vkLabel(y);
        return p.rfind("Num ", 0) == 0 && q.rfind("Num ", 0) == 0 ? p + "/" + q.substr(4) : p + "/" + q;
    };
    std::string s = pair(g_bind.key[a][0], g_bind.key[b][0]);
    if (g_bind.key[a][1] && g_bind.key[b][1]) s += ", " + pair(g_bind.key[a][1], g_bind.key[b][1]);
    return s;
}

// The item a hotkey runs: a toggle or action with that id.
Item* findItem(const std::string& id) {
    for (auto& pg : g_pages)
        for (auto& it : pg.items)
            if (hotkeyable(it) && it.id == id) return &it;
    return nullptr;
}

void buildKeys() {
    Page& p = g_pages[KEYS_P];
    p.title = tr("Keys");
    p.items.clear();
    p.items.push_back(info("Select one, then press the new key"));
    for (int k = K_OPEN; k < K_COUNT; k++)
        for (int s = 0; s < 2; s++) {
            std::string name = keyName(g_bind.key[k][s]);
            std::string label = s ? trf("%s, second key: %s", tr(kKeyTitle[k]), name.c_str())
                                  : trf("%s: %s", tr(kKeyTitle[k]), name.c_str());
            p.items.push_back(action(label, [k, s] { g_capture = {true, k, s, "", tr(kKeyTitle[k])}; }));
        }
    p.items.push_back(action("Put the menu keys back to the defaults", [] {
        g_bind.resetKeys();
        notify("Menu keys back to the defaults");
        g_dirtyPages = true;
    }));
    p.items.push_back(link("Hotkeys", HOTKEYS_P));
    p.items.push_back(info(trf("On a toggle or action, %s sets its hotkey", keysText(K_HOTKEY).c_str())));
    p.items.push_back(info("The pad's buttons are fixed"));
    for (auto& it : p.items) it.id.clear();
}

void buildHotkeys() {
    Page& p = g_pages[HOTKEYS_P];
    p.title = tr("Hotkeys");
    p.items.clear();
    for (auto& h : g_bind.hot) {
        int vk = h.vk;
        std::string id = h.id;
        Item* target = findItem(id);
        p.items.push_back(action(vkLabel(vk) + ": " + (target ? target->label : id), [vk, id] {
            g_bind.setHotkey(id, 0, nullptr);
            notifyf("Hotkey %s removed", vkLabel(vk).c_str());
            g_dirtyPages = true;
        }));
    }
    if (p.items.empty()) p.items.push_back(info(trf("No hotkeys yet: on a toggle or action, %s sets one", keysText(K_HOTKEY).c_str())));
    else p.items.push_back(info("Select one to remove it"));
    for (auto& it : p.items) it.id.clear();
}

// ViceHook's build, "0.9.1 release 1a2b3c4": About, Copy for bug report and the self-test's last line.
std::string hookBuild() {
    char b[128] = "";
    getHookBuild(b, sizeof(b));
    return b;
}

// For the About page and a bug report: English, so a report reads the same whatever the menu's language.
std::vector<std::string> aboutLines() {
    uint32_t game = getGameVersion();
    char layer[512] = "", log[1024] = "", pats[256] = "", build[128] = "";
    getLayerName(layer, sizeof(layer));
    getGameBuildName(build, sizeof(build));
    getLogPath(log, sizeof(log));
    getPatterns(pats, sizeof(pats));
    return {"ViceHook " + hookBuild(),
            en("Game build: %u (%s)", game, build[0] ? build : game ? "a build ViceHook does not know" : "no game found"),
            std::string("Layer: ") + layer, en("Natives bound: %d", getNativeCount()), std::string("Patterns: ") + pats,
            std::string("Log: ") + log};
}


void buildAbout() {
    Page& p = g_pages[ABOUT_P];
    p.title = tr("About");
    p.items.clear();
    for (auto& l : aboutLines())
        for (auto& row : wrapRows(l, 40)) {  // the layer and the log's path are wider than the panel
            Item i;
            i.label = row;
            p.items.push_back(i);
        }
    p.items.push_back(info("Like ViceMenu? Star ViceHook on GitHub"));  // not in aboutLines: not in bug reports
    p.items.push_back(action("Copy for bug report", [] {
        std::string text;
        for (auto& l : aboutLines()) text += l + "\r\n";
        if (copyText(text)) notify("Copied: paste it into the bug report, with ViceHook.log");
        else notify("The clipboard could not be opened");
    }));
}

void startUpdateCheck();

void answerUpdates(bool yes) {
    g_updateAnswer = yes;
    g_checkUpdates = yes;
    if (yes) {
        startUpdateCheck();
        notify("Update check on: once per start (Misc turns it off)");
    } else {
        notify("No update check (Misc turns it on)");
    }
    if (g_stack.back() == ASK_P) g_stack.pop_back();
}

void buildAsk() {
    g_pages[ASK_P] = {tr("Check for new versions at start?"), {
        named(action("Yes", [] { answerUpdates(true); }), ""),
        named(action("No", [] { answerUpdates(false); }), ""),
        info("Yes: at each start, ViceMenu asks GitHub"),
        info("for the latest release; nothing else is sent"),
    }};
}

void buildPlaces() {
    Page& p = g_pages[PLACES_P];
    p.title = tr("Saved positions");
    p.items.clear();
    p.items.push_back(named(action("Save this position (type a name)", [] { startNaming(NAME_PLACE, ""); }), ""));
    p.items.push_back(action("Save this position now", [] { savePlaceHere(vm::nextPlaceName(g_places)); }));
    for (size_t i = 0; i < g_places.size(); i++)  // a hotkey names a position by its name: "Go to Home"
        p.items.push_back(named(action(g_places[i].name, [i] { goToPlace(i); }), "Go to " + g_places[i].name));
    if (!g_places.empty()) p.items.push_back(link("Forget a saved position", PLACES_FORGET_P));
    Page& f = g_pages[PLACES_FORGET_P];
    f.title = tr("Forget a saved position");
    f.items.clear();
    for (size_t i = 0; i < g_places.size(); i++)
        f.items.push_back(named(action(g_places[i].name, [i] {
            if (i >= g_places.size()) return;
            notifyf("Forgot %s", g_places[i].name.c_str());
            g_places.erase(g_places.begin() + static_cast<ptrdiff_t>(i));
            g_dirtyPages = true;
        }), ""));
    if (f.items.empty()) f.items.push_back(info("No saved positions"));
}

void buildName() {
    Page& p = g_pages[NAME_P];
    p.title = g_nameFor == NAME_LUA ? g_nameTitle : g_nameFor == NAME_SET ? tr("Name the prop set") : tr("Name this position");
    p.items.clear();
    p.items.push_back(info(trf("Name: %s_", g_name.c_str())));
    p.items.push_back(named(action("Save", [] { commitName(); }), ""));
    p.items.push_back(info("Letters, digits, space, - and _ (Shift: capitals)"));
    p.items.push_back(info("Backspace deletes a letter"));
}

void buildProps() {
    pruneProps();
    Page& p = g_pages[PROPS_P];
    p.title = tr("Prop editor");
    p.items.clear();
    p.items.push_back(link("Spawn a prop", g_propShelf));
    for (size_t i = 0; i < g_props.size(); i++)
        p.items.push_back(named(action(trf("Edit: %s", g_props[i].name), [i] {
            g_sel = static_cast<int>(i);
            g_dirtyPages = true;
            g_stack.push_back(PROPEDIT_P);
        }), ""));
    p.items.push_back(named(action("Save these props as a set", [] { startNaming(NAME_SET, ""); }), ""));
    p.items.push_back(link("Load a set", SETS_P));
    if (!g_props.empty())
        p.items.push_back(action("Delete all these props", [] {
            int n = static_cast<int>(g_props.size());
            while (!g_props.empty()) deleteProp(g_props.size() - 1);
            notifyf("Deleted %d props", n);
        }));
    else p.items.push_back(info("No props yet: spawn one first"));

    Page& e = g_pages[PROPEDIT_P];
    e.title = g_sel >= 0 && g_sel < static_cast<int>(g_props.size()) ? trf("Edit: %s", g_props[g_sel].name) : tr("Edit a prop");
    e.items.clear();
    e.items.push_back(choice("Move step", &g_moveStep, floats(kMoveSteps, "%.2f m")));
    e.items.push_back(stepper("Move east / west", [](int d) { moveProp(0, d); }));
    e.items.push_back(stepper("Move north / south", [](int d) { moveProp(1, d); }));
    e.items.push_back(stepper("Move up / down", [](int d) { moveProp(2, d); }));
    e.items.push_back(choice("Turn step", &g_turnStep, floats(kTurnSteps, "%.0f deg")));
    e.items.push_back(stepper("Turn (heading)", [](int d) { turnProp(2, d); }));
    e.items.push_back(stepper("Tilt forward / back", [](int d) { turnProp(0, d); }));
    e.items.push_back(stepper("Roll left / right", [](int d) { turnProp(1, d); }));
    e.items.push_back(action("Level it (no tilt or roll)", [] {
        if (LiveProp* lp = selectedProp()) {
            Vector3 r = ENTITY::GET_ENTITY_ROTATION(lp->e, 2);
            ENTITY::SET_ENTITY_ROTATION(lp->e, vec(0, 0, r.z), 2, TRUE);
        }
    }));
    e.items.push_back(action("Delete this prop", [] {
        if (selectedProp()) {
            deleteProp(static_cast<size_t>(g_sel));
            notify("Prop deleted");
            if (g_stack.back() == PROPEDIT_P) g_stack.pop_back();
        }
    }));
}

std::string narrow(const std::wstring& w) {
    std::string s(w.size() * 3 + 1, '\0');
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), &s[0], static_cast<int>(s.size()), nullptr, nullptr);
    s.resize(static_cast<size_t>(std::max(0, n)));
    return s;
}

void buildSets() {
    Page& p = g_pages[SETS_P];
    p.title = tr("Load a prop set");
    p.items.clear();
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((setsDir() + L"\\*.txt").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::wstring file = fd.cFileName;
            std::string label = narrow(file.substr(0, file.size() - 4));
            p.items.push_back(named(action(label, [file, label] { loadSet(setsDir() + L"\\" + file, label); }), ""));
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (p.items.empty()) p.items.push_back(info("No sets yet: save one from the prop editor"));
}

void buildDynamic() {
    buildPlaces();
    buildName();
    buildProps();
    buildSets();
    buildKeys();
    buildHotkeys();
    buildSearch();
    buildKeyPage(FAV_P, "Favourites", g_favs, "No favourites yet: Num * or Y on a spawn list entry adds one");
    buildKeyPage(RECENT_P, "Recently spawned", g_recent, "Nothing spawned yet");
    buildGarage();
}

// Lua mods' pages: the Lua mods page lists the mods, each links to its first page. Menu indexes for mod pages come from
// g_modSlots (pages added since build()); a page given up (a reload, a mod turned off) frees its slot.
std::vector<int> g_modSlots;

Item modItem(uint32_t gen, size_t mi, size_t pi, size_t ii, const lh::Mod& m) {
    const lh::Item& h = m.pages[pi].items[ii];
    Item it;
    it.label = h.label;
    auto use = [gen, mi, pi, ii] { g_lua.select(gen, mi, pi, ii); };
    switch (h.kind) {
    case lh::Item::ACTION: it.id = m.name + ": " + h.label; it.action = use; break;
    case lh::Item::TOGGLE:
        it.id = m.name + ": " + h.label;
        it.flag = h.on.get();
        it.onToggle = [use, keep = h.on](bool) { use(); };
        break;
    case lh::Item::CHOICE:
        it.value = h.value.get();
        it.options = h.options;
        it.onChoice = [use, keep = h.value](int) { use(); };
        break;
    case lh::Item::LINK: it.page = m.pages[h.page].menu; break;
    default: break;
    }
    return it;
}

void buildMods() {
    auto& mods = g_lua.mods();
    std::set<int> used;
    for (auto& m : mods)
        for (auto& p : m->pages)
            if (p.menu >= 0) used.insert(p.menu);
    std::vector<int> spare;
    for (int s : g_modSlots)
        if (!used.count(s)) spare.push_back(s), g_pages[s] = {tr("Lua mods"), {info("This page is gone (the mod was reloaded or turned off)")}};
    for (auto& m : mods)
        for (auto& p : m->pages)
            if (p.menu < 0) {
                if (spare.empty()) g_modSlots.push_back(p.menu = addPage(Page{}));
                else p.menu = spare.back(), spare.pop_back();
            }
    Page& list = g_pages[MODS_P];
    list = {tr("Lua mods"), {}};
    uint32_t gen = g_lua.generation();
    for (size_t mi = 0; mi < mods.size(); mi++) {
        lh::Mod& m = *mods[mi];
        for (size_t pi = 0; pi < m.pages.size(); pi++) {
            Page p{m.pages[pi].title, {}};
            for (size_t ii = 0; ii < m.pages[pi].items.size(); ii++) p.items.push_back(modItem(gen, mi, pi, ii, m));
            if (p.items.empty()) p.items.push_back(info("(empty)"));
            g_pages[m.pages[pi].menu] = std::move(p);
        }
        std::string label = m.version.empty() ? m.name : m.name + " " + m.version;
        if (!m.on) {
            std::string why = m.error.substr(0, m.error.find('\n'));
            if (why.size() > 70) why = why.substr(0, 67) + "...";
            list.items.push_back(info(trf("%s: off (%s)", label.c_str(), why.c_str())));
        } else if (m.pages.empty()) {
            list.items.push_back(info(trf("%s: running, no page", label.c_str())));
        } else {
            Item l;
            l.label = label;
            l.page = m.pages[0].menu;
            list.items.push_back(std::move(l));
        }
    }
    if (mods.empty()) list.items.push_back(info("No Lua mods: each goes in scripts\\<name>\\main.lua beside ViceMenu.asi"));
    list.items.push_back(action("Reload Lua mods", [] { g_luaReload = true; }));
    g_cursor.resize(g_pages.size(), 0);
}

void reloadLua() {
    int running = g_lua.loadAll(besideMe(L"scripts"));
    notifyf("Lua mods: %d of %d running", running, static_cast<int>(g_lua.mods().size()));
    g_stack = g_open ? std::vector<int>{MAIN, MODS_P} : std::vector<int>{MAIN};
}

void clampCursors() {
    g_cursor.resize(g_pages.size(), 0);
    for (size_t p = 0; p < g_pages.size(); p++)
        g_cursor[p] = std::max(0, std::min(g_cursor[p], static_cast<int>(g_pages[p].items.size()) - 1));
}

void startUpdateCheck();

void build() {
    g_pages.assign(kFixedPages, Page{});
    g_pages[MAIN] = {tr("ViceMenu"), {link("Player", PLAYER_P), link("Weapons", WEAPONS_P), link("Vehicle", VEHICLE_P),
                                  link("Spawn", SPAWN_P), link("Story", STORY_P), link("Teleport", TELEPORT_P), link("Time", TIME_P),
                                  link("Weather", WEATHER_P), link("World", WORLD_P), link("Misc", MISC_P),
                                  link("Lua mods", MODS_P), link("Keys", KEYS_P), link("About", ABOUT_P)}};
    g_pages[PLAYER_P] = {tr("Player"), {
        toggle("God mode", &S.god, [](bool on) {
            if (!on) { ENTITY::SET_ENTITY_INVINCIBLE(me(), FALSE); ENTITY::SET_ENTITY_CAN_BE_DAMAGED(me(), TRUE); }
        }),
        action("Heal and restore vitals", [] { heal(); notify("Healed"); }),
        toggle("Never wanted", &S.neverWanted, [](bool on) {
            if (on) { S.savedWanted = PLAYER::GET_MAX_WANTED_LEVEL(); PLAYER::SET_MAX_WANTED_LEVEL(0); clearWanted(); }
            else {
                PLAYER::_SET_DISABLE_PLAYER_WANTED_LEVEL(me(), FALSE);
                PLAYER::SET_MAX_WANTED_LEVEL(S.savedWanted > 0 ? S.savedWanted : 5);
            }
        }),
        action("Clear wanted level", [] { clearWanted(); notify("Wanted level cleared"); }),
        choice("Wanted level to set", &S.wanted, {"0", "1", "2", "3", "4", "5"}),
        action("Set wanted level", [] {
            setWanted(S.wanted);
            notifyf("Wanted level %d", PLAYER::GET_PLAYER_WANTED_LEVEL(me()));
        }),
        toggle("Police ignore you", &S.policeIgnore, [](bool on) { if (!on) PLAYER::SET_POLICE_IGNORE_PLAYER(me(), FALSE); }),
        toggle("Everyone ignores you", &S.everyoneIgnore, [](bool on) { if (!on) PLAYER::SET_EVERYONE_IGNORE_PLAYER(me(), FALSE); }),
        toggle("No ragdoll", &S.noRagdoll, [](bool on) { if (!on) PED::SET_PED_CAN_RAGDOLL(me(), TRUE); }),
        toggle("Invisible", &S.invisible, [](bool on) { if (!on) ENTITY::SET_ENTITY_VISIBLE(me(), TRUE); }),
        toggle("Unlimited stamina", &S.stamina),
        toggle("Fast run", &S.fastRun, [](bool on) { if (!on) PED::SET_PED_MOVE_RATE_OVERRIDE(me(), 1.0f); }),
        choice("Run speed", &S.runRate, floats(kRates, "x%.2f")),
        toggle("Freeze in place", &S.freeze, [](bool on) { if (!on) ENTITY::FREEZE_ENTITY_POSITION(me(), FALSE); }),
        toggle("Super jump", &S.superJump),
        toggle("Walk on water (on foot)", &S.walkOnWater),
        action("Launch up", [] { launch(me(), 0.f, 25.f); }),
        action("Bring the other character here", [] { bringOtherCharacter(); }),
        link("Change model", g_modelShelf = modelPage()),
        action("Show cash", [] { notifyf("Cash: $%lld", static_cast<long long>(cashBalance())); }),
        action("Add cash (story cheat, +$250,000)", [] {
            int64_t before = cashBalance();
            if (!addStoryCash()) return notify("The cash cheat did not run (ViceHook.log says why)");
            for (int i = 0; i < 40 && cashBalance() == before; i++) WAIT(50);  // it lands a few frames later
            notifyf("Cash: $%lld -> $%lld", static_cast<long long>(before), static_cast<long long>(cashBalance()));
        }),
    }};
    g_pages[WEAPONS_P] = {tr("Weapons"), {
        toggle("Explosive bullets (aimed target)", &S.explosiveAmmo),
        toggle("One-shot kills (aimed target)", &S.oneShot),
        toggle("Infinite ammo (no reload)", &S.infAmmo, [](bool on) { if (!on) WEAPON::SET_PED_INFINITE_AMMO_CLIP(me(), FALSE); }),
        action("Give every weapon", [] { giveGroups(0, std::size(kWeapons), true); }),
    }};
    {
        Page give{tr("Give weapons"), {}};
        for (size_t gi = 0; gi < std::size(kWeapons); gi++) {
            auto& g = kWeapons[gi];
            Page group{tr(g.title), {named(action("Give all of these", [gi] { giveGroups(gi, gi + 1); }),
                                           std::string("Give all ") + g.title)}};
            for (int i = 0; i < g.count; i++) {
                const GiveWeapon* w = &g.weapons[i];
                group.items.push_back(action(w->name, [w] {
                    if (giveWeapon(me(), w->key)) notifyf("Gave %s", w->name);
                    else notifyf("The game refused %s (ViceHook.log says why)", w->name);
                }));
                group.items.back().preview = {vm::Preview::Weapon, w->key};
            }
            give.items.push_back(link(g.title, addPage(std::move(group))));
        }
        g_pages[WEAPONS_P].items.push_back(link("Give weapons", addPage(std::move(give))));
    }
    g_pages[VEHICLE_P] = {tr("Vehicle"), {
        link("Looks", LOOKS_P),
        link("Performance parts", PERF_P),
        link("Garage (saved vehicles)", GARAGE_P),
        action("Repair and clean", [] { repairVehicle(); if (myVehicle().valid()) notify("Vehicle repaired"); }),
        toggle("Indestructible", &S.vehGod, [](bool on) {
            Vehicle v = myVehicle();
            if (!on && v.valid()) {
                ENTITY::SET_ENTITY_INVINCIBLE(v, FALSE);
                VEHICLE::SET_VEHICLE_CAN_BE_VISIBLY_DAMAGED(v, TRUE);
                VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(v, TRUE);
            }
        }),
        toggle("Auto repair", &S.vehAutoRepair),
        choice("Engine power", &S.power, floats(kPower, "x%.0f"), [](int i) {
            Vehicle v = myVehicle();
            if (i == 0 && v.valid()) VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(v, 1.0f);
        }),
        action("Speed boost", [] { boost(15.f); }),
        action("Jump", [] {
            Vehicle v = myVehicle();
            if (v.valid()) launch(v, ENTITY::GET_ENTITY_SPEED(v), 9.f);
        }),
        action("Fix tyres", [] { fixTyres(); }),
        action("Open all doors", [] { vehicleDoors(true); }),
        action("Close all doors", [] { vehicleDoors(false); }),
        action("Lock doors", [] {
            Vehicle v = myVehicle();
            if (v.valid()) { VEHICLE::SET_VEHICLE_DOORS_LOCKED(v, 2); notify("Doors locked"); }
        }),
        action("Unlock doors", [] {
            Vehicle v = myVehicle();
            if (v.valid()) { VEHICLE::SET_VEHICLE_DOORS_LOCKED(v, 1); notify("Doors unlocked"); }
        }),
        action("Lights on", [] { Vehicle v = myVehicle(); if (v.valid()) VEHICLE::SET_VEHICLE_LIGHTS(v, 3); }),
        action("Lights normal", [] { Vehicle v = myVehicle(); if (v.valid()) VEHICLE::SET_VEHICLE_LIGHTS(v, 0); }),
        action("Stop", [] { boost(0.f); }),
        action("Flip upright", [] { flipVehicle(); }),
        action("Engine on", [] {
            Vehicle v = myVehicle();
            if (v.valid()) VEHICLE::SET_VEHICLE_ENGINE_ON(v, TRUE, TRUE, FALSE);
        }),
        toggle("Seatbelt (never fall off)", &S.seatbelt, [](bool on) { if (!on) PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(me(), 0); }),
        toggle("Invisible vehicle", &S.vehInvisible, [](bool on) {
            Vehicle v = myVehicle();
            if (!on && v.valid()) ENTITY::SET_ENTITY_VISIBLE(v, TRUE);
        }),
        action("Explode", [] {
            Vehicle v = myVehicle();
            if (v.valid()) VEHICLE::EXPLODE_VEHICLE(v, TRUE, FALSE, Entity{});
        }),
    }};
    g_pages[TELEPORT_P] = {tr("Teleport"), {
        action("To map waypoint", [] { startWaypointTeleport(); }),
        link("Saved positions", PLACES_P),
        link("Landmarks (mission starts)", LANDMARKS_P),
        action("Into the nearest vehicle", [] { enterNearestVehicle(); }),
        action("To the other character", [] { goToOtherCharacter(); }),
        action("Forward 5 m", [] { step(5, 0); }),
        action("Up 5 m", [] { step(0, 5); }),
        action("Down 5 m", [] { step(0, -5); }),
        toggle("No-clip (W/S, Space/Ctrl, Shift)", &S.noclip, [](bool on) { if (!on) stopNoclip(); }),
    }};
    g_pages[LANDMARKS_P].title = tr("Landmarks (mission starts)");
    for (const Landmark& l : kLandmarks)  // held above, then lowered onto the ground once it loads, as the waypoint
        g_pages[LANDMARKS_P].items.push_back(action(l.name, [&l] { teleportToward(vec(l.x, l.y, l.z), l.name); }));
    g_pages[PERF_P].title = tr("Performance parts");
    for (int i = 0; i < static_cast<int>(std::size(kPerf)); i++) {
        std::vector<std::string> o;
        for (int k = 1; k <= kPerf[i].count; k++) o.push_back(std::to_string(k));
        g_pages[PERF_P].items.push_back(choice(kPerf[i].title, &g_perf[i], o, [i](int k) { applyPerf(i, k); }));
    }
    g_pages[PERF_P].items.push_back(info("Not tried in game yet: what each part"));
    g_pages[PERF_P].items.push_back(info("does is not known (README)"));
    g_pages[TIME_P] = {tr("Time"), {
        action("Hour +1", [] { addHours(1); }),
        action("Hour -1", [] { addHours(-1); }),
        action("Morning (07:00)", [] { CLOCK::SET_CLOCK_TIME(7, 0, 0, FALSE); }),
        action("Noon (12:00)", [] { CLOCK::SET_CLOCK_TIME(12, 0, 0, FALSE); }),
        action("Evening (19:00)", [] { CLOCK::SET_CLOCK_TIME(19, 0, 0, FALSE); }),
        action("Midnight (00:00)", [] { CLOCK::SET_CLOCK_TIME(0, 0, 0, FALSE); }),
        toggle("Freeze clock", &S.clockFrozen, [](bool on) { CLOCK::PAUSE_CLOCK(on ? TRUE : FALSE, FALSE); }),
        toggle("Follow PC clock", &S.clockSync),
        choice("Game speed", &S.timeScale, floats(kScales, "x%.2f"), [](int i) { if (i == 0) MISC::SET_TIME_SCALE(1.0f); }),
    }};
    g_pages[WEATHER_P] = {tr("Weather"), {
        choice("Weather", &S.weather, names(kWeatherNames, 11)),
        action("Apply", [] { setWeather(S.weather); notifyf("Weather: %s", tr(kWeatherNames[S.weather])); }),
        toggle("Keep this weather", &S.holdWeather),
        action("Back to normal weather", [] { S.holdWeather = false; MISC::CLEAR_WEATHER_TYPE_PERSIST(); }),
        choice("Rain", &g_rain, floats(kRain, "%.2f"), [](int i) { MISC::SET_RAIN(kRain[i]); }),
        choice("Wind speed", &g_wind, floats(kWind, "%.0f m/s"), [](int i) { MISC::SET_WIND_SPEED(kWind[i]); }),
    }};
    g_pages[WORLD_P] = {tr("World"), {
        choice("Traffic", &S.traffic, floats(kDensity, "x%.2f")),
        choice("Pedestrians", &S.peds, floats(kDensity, "x%.2f")),
        toggle("No random police", &S.noCops, [](bool on) { if (!on) PED::SET_CREATE_RANDOM_COPS(TRUE); }),
        toggle("No random trains", &S.noTrains, [](bool on) { if (!on) VEHICLE::SET_RANDOM_TRAINS(TRUE); }),
        toggle("No random boats", &S.noBoats, [](bool on) { if (!on) VEHICLE::SET_RANDOM_BOATS(TRUE); }),
        toggle("Pedestrians flee", &S.fleePeds),
        choice("Gravity", &S.gravity, names(kGravity, 4), [](int i) { MISC::SET_GRAVITY_LEVEL(i); }),
        action("Clear the area (50 m)", [] { MISC::CLEAR_AREA(ENTITY::GET_ENTITY_COORDS(me(), FALSE), 50.f, 0); }),
        action("Explosion ahead", [] {
            Vector3 p = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me(), vec(0, 12, 0));
            FIRE::ADD_EXPLOSION(p, 2, 1.0f, TRUE, FALSE, 1.0f);
        }),
    }};
    g_pages[MISC_P] = {tr("Misc"), {
        toggle("Show position", &S.showCoords),
        toggle("Speedometer", &S.showSpeed),
        action("Clear screen effects", [] { GRAPHICS::CLEAR_TIMECYCLE_MODIFIER(); }),
        action("Next radio track", [] { AUDIO::SKIP_RADIO_FORWARD(); }),
        action("Stop camera shake", [] { CAM::STOP_GAMEPLAY_CAM_SHAKING(TRUE); }),
        action("Log position", [] {
            Vector3 p = ENTITY::GET_ENTITY_COORDS(mover(), FALSE);
            notifyf("Position %.2f %.2f %.2f", p.x, p.y, p.z);
        }),
        choice("Language", &g_langChoice, {tr("Automatic"), "English", "中文 (简体)"}, [](int) { g_rebuildAll = true; }),
        toggle("Check for a new version at start", &g_checkUpdates, [](bool on) {
            g_updateAnswer = on;
            if (on) startUpdateCheck();
        }),
    }};
    g_pages[SPAWN_P] = {tr("Spawn"), {
        named(action("Search", [] { g_query.clear(); g_dirtyPages = true; g_stack.push_back(SEARCH_P); }), ""),
        link("Favourites", FAV_P),
        link("Recently spawned", RECENT_P),
        link("Prop editor", PROPS_P),
        toggle("Put me in spawned vehicles", &S.enterSpawned),
        link("Vehicles", shelfPage(kVehicles, SPAWN_VEHICLE)),
        link("Peds", shelfPage(kPeds, SPAWN_PED)),
    }};
    {
        Page props{tr("Props"), {}};
        for (auto& s : kProps) props.items.push_back(link(s.title, shelfPage(s, SPAWN_OBJECT)));
        g_propShelf = addPage(std::move(props));
        g_pages[SPAWN_P].items.push_back(link("Props", g_propShelf));
    }
    for (int i = 0; i < static_cast<int>(std::size(kLooks)); i++) {
        std::vector<std::string> o;
        for (int k = 1; k <= kLooks[i].count; k++)   // the colour's name where the game's data gives one, else its number
            o.push_back(kLooks[i].names && kLooks[i].names[k - 1] ? kLooks[i].names[k - 1] : std::to_string(k));
        if (o.size() <= 30) {
            g_pages[LOOKS_P].items.push_back(choice(kLooks[i].title, &S.look[i], o, [i](int k) { applyLook(i, k); }));
            continue;
        }
        // Rims (475): a page per first letter, as stepping through them one by one would take too long.
        std::map<std::string, Page> byLetter;
        for (int k = 0; k < static_cast<int>(o.size()); k++) {
            unsigned char c = o[k][0];
            std::string letter = isdigit(c) ? "0-9" : std::string(1, static_cast<char>(toupper(c)));
            Page& p = byLetter[letter];
            if (p.title.empty()) p.title = std::string(tr(kLooks[i].title)) + ": " + letter;
            Item it;
            it.label = o[k];
            it.id = std::string(kLooks[i].title) + ": " + o[k];
            it.action = [i, k] { if (applyLook(i, k)) S.look[i] = k; };
            p.items.push_back(std::move(it));
        }
        Page slot{tr(kLooks[i].title), {}};
        for (auto& [letter, p] : byLetter) {
            std::string label = letter + " (" + std::to_string(p.items.size()) + ")";
            int at = addPage(std::move(p));
            Item l;
            l.label = label;
            l.page = at;
            slot.items.push_back(std::move(l));
        }
        g_pages[LOOKS_P].items.push_back(link(kLooks[i].title, addPage(std::move(slot))));
    }
    g_pages[LOOKS_P].title = tr("Looks");
    if (!g_pages[OFFER_P].items.size()) g_pages[OFFER_P] = {tr("Missions on offer"), {info("Open it from the Story page")}};
    buildStory();
    buildAbout();
    buildAsk();
    buildDynamic();
    g_modSlots.clear();
    for (auto& m : g_lua.mods())
        for (auto& p : m->pages) p.menu = -1;
    buildMods();
    g_cursor.assign(g_pages.size(), 0);
}

// The language changed: build every page again, keeping where the menu is.
void rebuildAll() {
    std::vector<int> stack = g_stack, cursor = g_cursor;
    pickLanguage();
    build();
    if (cursor.size() == g_cursor.size()) g_cursor = cursor;
    g_stack = stack;
    clampCursors();
}

// ---------------------------------------------------------------------------
// ViceMenu.ini beside the .asi: read at start, written (temp file, then renamed) within 2 s of a change
// ---------------------------------------------------------------------------
std::wstring besideMe(const wchar_t* file) {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(g_module, path, MAX_PATH);  // ViceHook reports the mods folder, not its temp copy
    std::wstring p = path;
    return p.substr(0, p.find_last_of(L"\\/")) + L"\\" + file;
}

struct Saved { const char* key; bool* b; int* i; int n; };
std::vector<Saved> savedFields() {  // freeze and no-clip always start off
    return {
        {"god", &S.god}, {"neverWanted", &S.neverWanted}, {"policeIgnore", &S.policeIgnore},
        {"everyoneIgnore", &S.everyoneIgnore}, {"noRagdoll", &S.noRagdoll}, {"invisible", &S.invisible},
        {"stamina", &S.stamina}, {"fastRun", &S.fastRun}, {"runRate", nullptr, &S.runRate, int(std::size(kRates))},
        {"superJump", &S.superJump}, {"walkOnWater", &S.walkOnWater}, {"wanted", nullptr, &S.wanted, 6},
        {"explosiveAmmo", &S.explosiveAmmo}, {"oneShot", &S.oneShot}, {"infAmmo", &S.infAmmo},
        {"vehGod", &S.vehGod}, {"vehAutoRepair", &S.vehAutoRepair}, {"power", nullptr, &S.power, int(std::size(kPower))},
        {"seatbelt", &S.seatbelt}, {"vehInvisible", &S.vehInvisible}, {"enterSpawned", &S.enterSpawned},
        {"clockFrozen", &S.clockFrozen}, {"clockSync", &S.clockSync}, {"timeScale", nullptr, &S.timeScale, int(std::size(kScales))},
        {"weather", nullptr, &S.weather, int(std::size(kWeathers))}, {"holdWeather", &S.holdWeather},
        {"rain", nullptr, &g_rain, int(std::size(kRain))}, {"wind", nullptr, &g_wind, int(std::size(kWind))},
        {"traffic", nullptr, &S.traffic, int(std::size(kDensity))}, {"peds", nullptr, &S.peds, int(std::size(kDensity))},
        {"noCops", &S.noCops}, {"noTrains", &S.noTrains}, {"noBoats", &S.noBoats}, {"fleePeds", &S.fleePeds},
        {"gravity", nullptr, &S.gravity, int(std::size(kGravity))},
        {"showCoords", &S.showCoords}, {"showSpeed", &S.showSpeed},
    };
}
const char* const kLangIni[] = {"auto", "en", "zh-CN"};

std::string joinKeys(const std::vector<uint64_t>& keys) {
    std::string s;
    for (uint64_t k : keys) s += (s.empty() ? "" : ",") + vm::hex64(k);
    return s;
}

std::string settingsText() {
    vm::Ini ini;
    ini.set("menu", "language", kLangIni[g_langChoice]);
    if (g_updateAnswer >= 0) ini.set("menu", "checkUpdates", g_updateAnswer ? "1" : "0");  // none yet: asked again
    for (auto& f : savedFields()) ini.set("menu", f.key, f.b ? (*f.b ? "1" : "0") : std::to_string(*f.i));
    vm::writePlaces(ini, g_places);
    g_bind.write(ini);
    ini.set("spawn", "favourites", joinKeys(g_favs));
    ini.set("spawn", "recent", joinKeys(g_recent));
    for (size_t i = 0; i < g_garage.size(); i++) {
        std::string v = vm::hex64(g_garage[i].key);
        for (int l : g_garage[i].look) v += " " + std::to_string(l);
        ini.set("garage", "car" + std::to_string(i + 1), v);
    }
    return "; ViceMenu's settings, written by ViceMenu (README: \"Settings\"). A line it can't read keeps its default.\n" +
           ini.text();
}

std::string g_lastSaved;  // what the file holds now
int g_iniBad;             // values in it ViceMenu could not read

bool readSettingsFile(std::string* text) {
    FILE* f = _wfopen(besideMe(L"ViceMenu.ini").c_str(), L"rb");
    if (!f) return false;
    char b[4096];
    for (size_t n; (n = fread(b, 1, sizeof(b), f)) > 0 && text->size() < (1u << 20);) text->append(b, n);
    fclose(f);
    return true;
}

// The settings from TEXT, the whole of ViceMenu.ini as read (at start, and again when it changed on disk).
void applySettings(const std::string& text) {
    g_lastSaved = text;
    vm::Ini ini = vm::Ini::parse(text);
    int bad = ini.bad;
    auto badIf = [&](const std::string* v, bool ok) { if (v && !ok) bad++; };
    if (const std::string* v = ini.get("menu", "language")) {
        int found = -1;
        for (int i = 0; i < 3; i++)
            if (_stricmp(v->c_str(), kLangIni[i]) == 0) found = i;
        badIf(v, found >= 0);
        if (found >= 0) g_langChoice = found;
    }
    const std::string* up = ini.get("menu", "checkUpdates");
    g_updateAnswer = vm::updateAnswer(up);
    g_checkUpdates = g_updateAnswer == 1;
    badIf(up, g_updateAnswer >= 0);
    for (auto& f : savedFields()) {
        const std::string* v = ini.get("menu", f.key);
        if (f.b) {
            badIf(v, vm::boolOr(v, true) == vm::boolOr(v, false));
            *f.b = vm::boolOr(v, *f.b);
        } else {
            badIf(v, vm::choiceOr(v, f.n, -1) >= 0);
            *f.i = vm::choiceOr(v, f.n, *f.i);
        }
    }
    g_places = vm::readPlaces(ini, &bad);  // [teleports], or a 0.7 ini's [positions] p1..p3
    g_bind.read(ini, &bad);
    for (auto& h : g_bind.hot) h.id = vm::upgradeHotkeyId(h.id);  // 0.7's "Go to position 1" is now Position 1's
    g_favs = vm::keyList(ini.get("spawn", "favourites"), kMaxFavs);
    g_recent = vm::keyList(ini.get("spawn", "recent"), kMaxRecent);
    std::vector<GarageCar> garage;  // the file's whole list replaces the one in memory
    for (size_t i = 1; i <= kMaxGarage; i++) {
        const std::string* v = ini.get("garage", "car" + std::to_string(i));
        if (!v) continue;
        GarageCar c{};
        size_t sp = v->find(' ');
        bool ok = vm::parseU64(v->substr(0, sp), &c.key);
        std::string rest = sp == std::string::npos ? "" : v->substr(sp + 1);
        for (int s = 0, at = 0; s < kLookSlots; s++) {  // a missing or bad look is "not set"
            int n = 0, used = 0;
            c.look[s] = -1;
            if (sscanf(rest.c_str() + at, "%d%n", &n, &used) == 1) {
                at += used;
                if (n >= 0 && n < kLooks[s].count) c.look[s] = n;
            }
        }
        badIf(v, ok);
        if (ok) garage.push_back(c);
    }
    g_garage = garage;
    g_iniBad = bad;
}

void loadSettings() {
    std::string text;
    if (readSettingsFile(&text)) applySettings(text);  // else first start: every default
}

ULONGLONG g_nextSave;
bool g_saveFailed;

void saveSettings(bool now) {
    if (!now && GetTickCount64() < g_nextSave) return;
    g_nextSave = GetTickCount64() + 2000;
    std::string t = settingsText();
    if (t == g_lastSaved) return;
    std::wstring path = besideMe(L"ViceMenu.ini"), tmp = path + L".tmp";
    FILE* f = _wfopen(tmp.c_str(), L"wb");
    bool ok = f && fwrite(t.data(), 1, t.size(), f) == t.size();
    if (f) ok = fclose(f) == 0 && ok;
    if (ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        g_lastSaved = t;
        return;
    }
    DeleteFileW(tmp.c_str());
    g_lastSaved = t;  // don't try again on every pass; the next change tries again
    if (!g_saveFailed) logLine("ViceMenu: ViceMenu.ini could not be written (Windows error); settings are not kept");
    g_saveFailed = true;
}

// ViceMenu.ini changed by something else while the game runs (a mod manager, or by hand): read it again and act on
// what changed, as if it had been set in the menu. Looked at twice a second; a file ViceMenu wrote itself is skipped.
ULONGLONG g_nextWatch;
vm::FileWatch g_watch;

void watchSettings() {
    if (GetTickCount64() < g_nextWatch) return;
    g_nextWatch = GetTickCount64() + 500;
    WIN32_FILE_ATTRIBUTE_DATA a{};
    if (!GetFileAttributesExW(besideMe(L"ViceMenu.ini").c_str(), GetFileExInfoStandard, &a)) return;
    const uint64_t now = (static_cast<uint64_t>(a.ftLastWriteTime.dwHighDateTime) << 32) | a.ftLastWriteTime.dwLowDateTime;
    if (!g_watch.moved(now)) return;
    std::string text;
    if (!readSettingsFile(&text) || text.empty()) {
        g_watch.retry();  // in use, or caught as it was rewritten: look again next time
        return;
    }
    if (!vm::FileWatch::changed(text, g_lastSaved)) return;
    // What every toggle and choice holds now, to act on the ones the file changes.
    std::vector<std::pair<const Item*, int>> before;
    for (const Page& p : g_pages)
        for (const Item& it : p.items) {
            if (it.flag && it.onToggle) before.emplace_back(&it, *it.flag ? 1 : 0);
            else if (it.value && it.onChoice) before.emplace_back(&it, *it.value);
        }
    const int lang = g_langChoice;
    // shortcut: an outside write wins over a menu change made in the 2 s before it that isn't saved yet; a key-by-key
    // merge with g_lastSaved would keep both.
    applySettings(text);
    for (auto& [it, was] : before) {
        if (it->flag && (*it->flag ? 1 : 0) != was) it->onToggle(*it->flag);
        else if (it->value && *it->value != was) it->onChoice(*it->value);
    }
    if (g_langChoice != lang) g_rebuildAll = true;
    g_dirtyPages = true;
    logLine("ViceMenu: ViceMenu.ini changed on disk, read again");
}

// Restored toggles and choices that act when set (clock freeze, gravity, rain, wind, ...): once the player exists.
void applyRestored() {
    for (int pg : {PLAYER_P, WEAPONS_P, VEHICLE_P, TELEPORT_P, TIME_P, WEATHER_P, WORLD_P})
        for (auto& it : g_pages[pg].items) {
            if (it.flag && *it.flag && it.onToggle) it.onToggle(true);
            if (it.value && *it.value && it.onChoice) it.onChoice(*it.value);
        }
}

// ---------------------------------------------------------------------------
// Update check: off unless turned on; then one HTTPS request per launch to GitHub's latest-release API (no data
// sent but the request itself and the User-Agent "ViceHook"). shortcut: a hot reload while the request runs would
// unload this code under the thread; the 5 s timeouts keep that window short.
// ---------------------------------------------------------------------------
std::atomic<int> g_latest{0};  // 0 not known yet, -1 no answer, else 0xMMmmpp
bool g_updateStarted, g_updateShown;

DWORD WINAPI updateThread(void*) {
    int version = -1;
    std::string body;
    HINTERNET s = WinHttpOpen(L"ViceHook", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (s) WinHttpSetTimeouts(s, 5000, 5000, 5000, 5000);
    HINTERNET c = s ? WinHttpConnect(s, L"api.github.com", INTERNET_DEFAULT_HTTPS_PORT, 0) : nullptr;
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", L"/repos/0x000NULL/vicehook/releases/latest", nullptr,
                                         WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE)
                    : nullptr;
    if (r && WinHttpSendRequest(r, L"Accept: application/vnd.github+json\r\n", static_cast<DWORD>(-1), nullptr, 0, 0, 0) &&
        WinHttpReceiveResponse(r, nullptr)) {
        char b[4096];
        DWORD n = 0;
        while (body.size() < (256u << 10) && WinHttpReadData(r, b, sizeof(b), &n) && n) body.append(b, n);
    }
    for (HINTERNET h : {r, c, s})
        if (h) WinHttpCloseHandle(h);
    size_t at = body.find("\"tag_name\"");
    if (at != std::string::npos) at = body.find('"', body.find(':', at));
    int a = 0, b = 0, p = 0;
    if (at != std::string::npos && sscanf(body.c_str() + at + 1, "v%d.%d.%d", &a, &b, &p) == 3) version = (a << 16) | (b << 8) | p;
    g_latest = version;
    return 0;
}

void startUpdateCheck() {
    if (g_updateStarted) return;
    g_updateStarted = true;
    logLine("ViceMenu: update check: asking GitHub for the latest ViceHook release");
    if (HANDLE t = CreateThread(nullptr, 0, updateThread, nullptr, 0, nullptr)) CloseHandle(t);
}

void tickUpdate() {
    int v = g_latest;
    if (!v || g_updateShown) return;
    g_updateShown = true;
    uint32_t mine = getHookVersion();
    if (v < 0) return logLine("ViceMenu: update check: no answer from GitHub");
    if (static_cast<uint32_t>(v) <= mine) return logLine("ViceMenu: update check: this is the latest ViceHook");
    notifyf("ViceHook %d.%d.%d is out (this is %d.%d.%d): github.com/0x000NULL/vicehook/releases", v >> 16, (v >> 8) & 0xFF,
            v & 0xFF, mine >> 16, (mine >> 8) & 0xFF, mine & 0xFF);
}

// ---------------------------------------------------------------------------
// Input
// ---------------------------------------------------------------------------
volatile LONG g_pressed[K_COUNT];
volatile LONG g_held[K_COUNT];
std::vector<int> g_hotPressed;  // hotkeys pressed while the menu was closed: run at the next input pass
std::set<int> g_menuDown;       // keys the menu kept from the game, still down: kept until let go, menu closed or not
bool g_numLock = true;          // read at start, then followed from the keys seen (Num 5 with NumLock off is VK_CLEAR)
bool g_asked;                   // the update question was put this run

Key padKey(DWORD vk) {
    switch (vk) {
        case VK_GAMEPAD_DPAD_UP: return K_UP;
        case VK_GAMEPAD_DPAD_DOWN: return K_DOWN;
        case VK_GAMEPAD_DPAD_LEFT: return K_LEFT;
        case VK_GAMEPAD_DPAD_RIGHT: return K_RIGHT;
        case VK_GAMEPAD_A: return K_SELECT;
        case VK_GAMEPAD_B: return K_BACK;
        case VK_GAMEPAD_Y: return K_FAV;
        default: return K_NONE;
    }
}

bool g_rbHeld;

bool searching() { return g_open && g_stack.back() == SEARCH_P; }
bool naming() { return g_open && g_stack.back() == NAME_P; }
bool g_shift;

void noteNumLock(DWORD vk) {
    if (vk == VK_NUMLOCK) g_numLock = !g_numLock;
    else if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9) g_numLock = true;
    else if (vk == VK_CLEAR) g_numLock = false;
}

// A key down while a menu key or hotkey is being set.
void captureKey(DWORD vk) {
    if (vk == VK_ESCAPE || vk == VK_GAMEPAD_B) {
        g_capture.active = false;
        return notify("Not changed");
    }
    if (vk <= VK_XBUTTON2 || (vk >= VK_GAMEPAD_A && vk <= VK_GAMEPAD_RIGHT_THUMBSTICK_LEFT)) return;  // mouse, pad
    int set = vk == VK_DELETE ? 0 : static_cast<int>(vk);  // Delete clears a second key or removes a hotkey
    std::string why;
    bool ok = g_capture.id.empty() ? g_bind.setMenuKey(g_capture.k, g_capture.slot, set, &why)
                                   : g_bind.setHotkey(g_capture.id, set, &why);
    if (!ok) return notifyf("%s: %s; press another key (Esc cancels)", vkLabel(static_cast<int>(vk)).c_str(), why.c_str());
    g_capture.active = false;
    g_dirtyPages = true;
    if (g_capture.id.empty()) notifyf("%s: %s", g_capture.label.c_str(), keyName(set).c_str());
    else if (set) notifyf("Hotkey %s: %s", vkLabel(set).c_str(), g_capture.label.c_str());
    else notifyf("%s: hotkey removed", g_capture.label.c_str());
}

void onKey(DWORD vk, WORD, BYTE, BOOL, BOOL, BOOL, BOOL isUpNow) {
    if (vk == VK_GAMEPAD_RIGHT_SHOULDER) g_rbHeld = !isUpNow;
    if (vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT) g_shift = !isUpNow;
    int v = static_cast<int>(vk);
    if (isUpNow) {
        g_menuDown.erase(v);
        if (Key k = g_bind.menuKey(v) ? g_bind.menuKey(v) : padKey(vk)) g_held[k] = 0;
        return;
    }
    noteNumLock(vk);
    if (g_capture.active) return captureKey(vk);
    if (searching()) {  // typing into the search field
        if (vk == VK_BACK && !g_query.empty()) {
            g_query.pop_back();
            g_dirtyPages = g_queryChanged = true;
            return;
        }
        if (char c = vm::searchChar(static_cast<int>(vk))) {
            if (g_query.size() < 40) g_query += c;
            g_dirtyPages = g_queryChanged = true;
            return;
        }
    }
    if (naming()) {  // typing a name
        if (vk == VK_BACK && !g_name.empty()) {
            g_name.pop_back();
            g_dirtyPages = true;
            return;
        }
        if (char c = vm::nameChar(static_cast<int>(vk), g_shift)) {
            if (g_name.size() < vm::kMaxName) g_name += c;
            g_dirtyPages = true;
            return;
        }
    }
    Route r = route(g_bind, v, g_open);
    if (r.keepFromGame) g_menuDown.insert(v);
    if (r.hot) return g_hotPressed.push_back(v);
    if (!g_open && r.menuKey == K_NONE && g_lua.bound(v)) return g_hotPressed.push_back(v);  // a Lua mod's key
    Key k = r.menuKey ? r.menuKey : padKey(vk);
    if (k == K_RIGHT && vk == VK_GAMEPAD_DPAD_RIGHT && g_rbHeld) k = K_OPEN;  // RB + d-pad right
    if (k == K_NONE) return;
    g_held[k] = 1;
    InterlockedIncrement(&g_pressed[k]);
}

void runHotkey(int vk) {
    const Hotkey* h = g_bind.hotkey(vk);
    if (!h) {
        g_lua.hotkey(vk);
        return;
    }
    Item* it = findItem(h->id);
    if (!it) return notifyf("Hotkey %s: no menu item \"%s\"", vkLabel(vk).c_str(), h->id.c_str());
    if (!it->flag) return it->action();
    *it->flag = !*it->flag;
    if (it->onToggle) it->onToggle(*it->flag);
    notifyText(it->label + ": " + tr(*it->flag ? "ON" : "OFF"), h->id + (*it->flag ? ": ON" : ": OFF"));
}

ULONGLONG g_repeatAt[K_COUNT];
bool take(Key k) {
    if (InterlockedExchange(&g_pressed[k], 0)) {
        g_repeatAt[k] = GetTickCount64() + 350;
        return true;
    }
    // Auto-repeat for held navigation keys.
    if (g_held[k] && k >= K_UP && k <= K_RIGHT && GetTickCount64() >= g_repeatAt[k]) {
        g_repeatAt[k] = GetTickCount64() + 70;
        return true;
    }
    return false;
}

// Pages are only built again here, before any item is used: never from inside an item's own callback.
void refreshPages() {
    if (g_rebuildAll) {
        g_rebuildAll = false;
        rebuildAll();
    }
    if (g_dirtyPages) {
        g_dirtyPages = false;
        buildDynamic();
        clampCursors();
        if (g_queryChanged) g_cursor[SEARCH_P] = g_pages[SEARCH_P].items.size() > 1 ? 1 : 0;
        g_queryChanged = false;
    }
    if (g_offersDirty) {
        g_offersDirty = false;
        buildOffers();
        clampCursors();
    }
    if (g_lua.takeDirty()) {
        buildMods();
        clampCursors();
    }
    size_t mi, pi;
    if (g_lua.takeOpen(&mi, &pi) && mi < g_lua.mods().size() && pi < g_lua.mods()[mi]->pages.size()) {
        int at = g_lua.mods()[mi]->pages[pi].menu;
        if (at >= 0 && g_stack.back() != at) g_stack.push_back(at);
        g_open = true;
    }
    if (g_lua.takeBack() && g_stack.size() > 1) g_stack.pop_back();
    std::string title, start;
    if (g_lua.takeAsk(&title, &start)) {
        g_nameTitle = title;
        g_open = true;
        startNaming(NAME_LUA, start);
    }
}

void handleInput() {
    refreshPages();
    std::vector<int> hot;
    hot.swap(g_hotPressed);
    if (!g_open)
        for (int vk : hot) runHotkey(vk);
    if (take(K_OPEN)) {
        g_open = !g_open;
        if (!g_open) saveSettings(true);
        else if (g_updateAnswer < 0 && !g_asked) {  // asked once a run, until answered (then it is in the ini)
            g_asked = true;
            g_stack.push_back(ASK_P);
            g_cursor[ASK_P] = 0;
        }
    }
    if (!g_open) {  // presses made while closed (the d-pad is in use by the game) don't count later
        for (auto& p : g_pressed) InterlockedExchange(&p, 0);
        return;
    }
    Page& page = g_pages[g_stack.back()];
    int& cur = g_cursor[g_stack.back()];
    int n = static_cast<int>(page.items.size());
    if (take(K_UP)) cur = (cur + n - 1) % n;
    if (take(K_DOWN)) cur = (cur + 1) % n;
    Item& it = page.items[cur];
    int dir = take(K_RIGHT) ? 1 : take(K_LEFT) ? -1 : 0;
    if (dir && it.onStep) it.onStep(dir);
    if (dir && it.value) {
        int m = static_cast<int>(it.options.size());
        *it.value = (*it.value + dir + m) % m;
        if (it.onChoice) it.onChoice(*it.value);
    }
    if (take(K_FAV) && it.model) {
        bool had = isFav(it.model);
        if (had) g_favs.erase(std::remove(g_favs.begin(), g_favs.end(), it.model), g_favs.end());
        else if (g_favs.size() < kMaxFavs) g_favs.push_back(it.model);
        notifyf(had ? "Removed %s from favourites" : "Added %s to favourites", it.label.c_str());
        g_dirtyPages = true;
    }
    if (take(K_HOTKEY) && hotkeyable(it)) g_capture = {true, K_NONE, 0, it.id, it.label};
    if (take(K_SELECT)) {
        if (it.page >= 0) g_stack.push_back(it.page);
        else if (it.flag) {
            *it.flag = !*it.flag;
            if (it.onToggle) it.onToggle(*it.flag);
        } else if (it.action) {
            it.action();
            // Presses made while it ran (a long one hides the menu and frees the pad) don't count: they re-ran it (#18).
            for (auto& p : g_pressed) InterlockedExchange(&p, 0);
        } else if (it.value && it.onChoice) it.onChoice(*it.value);
    }
    if (take(K_BACK)) {
        if (g_stack.size() > 1) g_stack.pop_back();
        else g_open = false, saveSettings(true);
    }
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------
constexpr uint32_t kPanel = 0x0E1118E8, kRow = 0x00000000, kSel = 0xFF3E9AFF, kText = 0xF2F2F7FF,
                   kDim = 0x9AA0B4FF, kOn = 0x2EE6D6FF, kHeader = 0x1A1030F5;
constexpr float X = 0.025f, Y = 0.10f, W = 0.21f, HEAD = 0.06f, ROW = 0.032f, TS = 0.019f;
constexpr int kRows = 14;

void drawPreview(const Item& row) {
    if (row.preview.kind == vm::Preview::None) return;
    static const DWORD attr = GetFileAttributesW(besideMe(L"VicePreviews").c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) return;

    static vm::PreviewCache cache;
    const int id = cache.texture(row.preview, [](const std::string& path) {
        const std::wstring local(path.begin(), path.end());
        const DWORD file = GetFileAttributesW(besideMe(local.c_str()).c_str());
        // A missing optional file is normal. Avoid createTexture's missing-file log.
        if (file == INVALID_FILE_ATTRIBUTES || (file & FILE_ATTRIBUTE_DIRECTORY)) return -1;
        return createTexture(path.c_str());
    });
    if (id < 0) return;

    constexpr float left = X + W + 0.008f;
    const std::string label = row.preview.model ? row.preview.model : row.label;
    const float font = TS * (label.size() > 34 ? 0.65f : label.size() > 26 ? 0.80f : 1.f);
    drawRect(left, Y, W, ROW, kHeader);
    drawText(label.c_str(), left + 0.008f, Y + 0.005f, font, kOn, 0);
    drawRect(left, Y + ROW, W, 0.003f, kSel);
    drawImage(id, left, Y + ROW + 0.003f, W, 0.f, 1.f);
}

void draw() {
    Page& page = g_pages[g_stack.back()];
    int cur = g_cursor[g_stack.back()];
    int n = static_cast<int>(page.items.size());
    int first = std::max(0, std::min(cur - kRows / 2, n - kRows));
    int shown = std::min(n, kRows);
    if (cur >= 0 && cur < n) drawPreview(page.items[cur]);

    drawRect(X, Y, W, HEAD, kHeader);
    drawRect(X, Y + HEAD - 0.004f, W, 0.004f, kSel);
    drawText("VICEMENU", X + W / 2, Y + 0.006f, 0.030f, kSel, 1);
    char count[32];
    snprintf(count, sizeof(count), "%d / %d", cur + 1, n);
    drawRect(X, Y + HEAD, W, ROW, 0x07080CF0);
    drawText(page.title.c_str(), X + 0.008f, Y + HEAD + 0.005f, TS, kOn, 0);
    drawText(count, X + W - 0.008f, Y + HEAD + 0.005f, TS, kDim, 2);

    float y = Y + HEAD + ROW;
    drawRect(X, y, W, ROW * shown, kPanel);
    for (int i = first; i < first + shown; i++, y += ROW) {
        Item& it = page.items[i];
        bool sel = i == cur;
        if (sel) drawRect(X, y, W, ROW, kSel);
        uint32_t tc = sel ? 0x0E1118FF : kText;
        drawText(it.label.c_str(), X + 0.008f, y + 0.005f, TS, tc, 0);
        std::string right;
        uint32_t rc = sel ? 0x0E1118FF : kDim;
        if (it.page >= 0) right = ">";
        else if (it.flag) { right = *it.flag ? tr("ON") : tr("OFF"); if (*it.flag && !sel) rc = kOn; }
        else if (it.value) right = "< " + it.options[*it.value] + " >";
        else if (it.onStep) right = "< >";
        else if (it.model && isFav(it.model)) { right = "*"; if (!sel) rc = kOn; }
        if (const Hotkey* hk = it.id.empty() ? nullptr : g_bind.hotkeyFor(it.id))
            right = "[" + vkLabel(hk->vk) + "]" + (right.empty() ? "" : "  " + right);
        if (!right.empty()) drawText(right.c_str(), X + W - 0.008f, y + 0.005f, TS, rc, 2);
    }
    // Lines in kOn first (a key to press now, NumLock), then the keys.
    std::vector<std::string> note, foot;
    if (g_capture.active) {
        note.push_back(trf("Press a key for: %s", g_capture.label.c_str()));
        note.push_back(g_capture.id.empty() && g_capture.slot == 0 ? tr("Esc cancels")
                                                                   : tr("Delete removes it, Esc cancels"));
    }
    if (numLockHint(g_bind, g_numLock)) {
        note.push_back(tr("NumLock is off: the Num keys act as arrows"));
        note.push_back(tr("Turn it on, or use arrows, Enter, Backspace"));
    }
    foot.push_back(trf("%s or d-pad: move", pairText(K_UP, K_DOWN).c_str()));
    foot.push_back(trf("%s or d-pad: change", pairText(K_LEFT, K_RIGHT).c_str()));
    foot.push_back(trf("%s or A: select", keysText(K_SELECT).c_str()));
    foot.push_back(trf("%s or B: back", keysText(K_BACK).c_str()));
    if (n && page.items[cur].model) foot.push_back(trf("%s or Y: favourite", keysText(K_FAV).c_str()));
    if (n && hotkeyable(page.items[cur])) foot.push_back(trf("%s: set a hotkey", keysText(K_HOTKEY).c_str()));
    size_t lines = note.size() + foot.size();
    drawRect(X, y, W, 0.006f + 0.02f * lines, 0x07080CF0);
    for (size_t i = 0; i < lines; i++) {
        bool isNote = i < note.size();
        drawText((isNote ? note[i] : foot[i - note.size()]).c_str(), X + W / 2, y + 0.004f + 0.02f * i, 0.014f,
                 isNote ? kOn : kDim, 1);
    }
}

void drawHud() {
    if (S.showCoords) {
        Entity e = mover();
        Vector3 p = ENTITY::GET_ENTITY_COORDS(e, FALSE);
        char b[96];
        snprintf(b, sizeof(b), "X %.1f  Y %.1f  Z %.1f", p.x, p.y, p.z);
        drawRect(0.40f, 0.005f, 0.20f, 0.03f, 0x0E1118D0);
        drawText(b, 0.50f, 0.009f, 0.018f, kText, 1);
    }
    if (S.showSpeed) {
        char b[48];
        snprintf(b, sizeof(b), "%.0f km/h", ENTITY::GET_ENTITY_SPEED(mover()) * 3.6f);
        drawRect(0.86f, 0.86f, 0.12f, 0.05f, 0x0E1118D0);
        drawText(b, 0.92f, 0.866f, 0.030f, kOn, 1);
    }
}

// With ViceMenu.selftest beside the .asi: once in the world, check reads and
// writes by reading them back, open the menu for a while, log PASS/FAIL.
bool selftestAsked() { return GetFileAttributesW(besideMe(L"ViceMenu.selftest").c_str()) != INVALID_FILE_ATTRIBUTES; }
// A word in ViceMenu.selftest runs one part instead of the whole self-test: "garage" the Lua mods and Garage checks
// (0.9.0), "model" Change model and what dying as another model does, "edge" Change model, a story autosave while
// changed, then 20 minutes of watching while the tester drives the story from the console; "guard" Change model,
// then the game's own autosave, which must wait for Back to my own character and then go through; "phone" a tile of
// phoneAppAdd on the phone, which it opens itself, and the frame rate without and with the tile; "marker" the map
// markers of mapMarkerAdd, which stay 20 s for the tester to look at.
bool selftestOnly(const char* word) {
    bool ok = false;
    return readFileText(besideMe(L"ViceMenu.selftest"), &ok).find(word) != std::string::npos;
}

int g_stPass, g_stFail;
void check(const char* what, bool ok, const char* detail) {
    char b[1200];
    snprintf(b, sizeof(b), "selftest %s: %s (%s)", ok ? "PASS" : "FAIL", what, detail);
    logLine(b);
    (ok ? g_stPass : g_stFail)++;
}
// The last line: what a compatibility report quotes (docs/COMPAT.md). PART names a partial run.
void selftestDone(const char* part = "") {
    char layer[512] = "", build[128] = "", b[1024];
    getLayerName(layer, sizeof(layer));
    getGameBuildName(build, sizeof(build));
    snprintf(b, sizeof(b), "selftest: done%s%s: %d PASS, %d FAIL; ViceHook %s; game build %u (%s); layer %s",
             *part ? " " : "", part, g_stPass, g_stFail, hookBuild().c_str(), getGameVersion(),
             build[0] ? build : "unknown", layer);
    logLine(b);
}

// ---- 0.9.0 self-test: a vehicle's parts read from the game, and the Garage Lua mod (examples/garage, installed in
// scripts\garage) driven through its own menu items, as the menu does when a player selects them.
namespace gt {

std::vector<uint32_t> partsOf(Vehicle v) {
    std::vector<uint32_t> ids(1024);
    int n = v.valid() ? getVehicleParts(v, ids.data(), static_cast<int>(ids.size())) : -1;
    ids.resize(n < 0 ? 0 : std::min<size_t>(n, ids.size()));
    std::sort(ids.begin(), ids.end());
    return ids;
}
std::string hexList(const std::vector<uint32_t>& ids, size_t max = 60) {
    std::string s;
    char b[16];
    for (size_t i = 0; i < ids.size() && i < max; i++) snprintf(b, sizeof(b), "%s%08x", i ? "," : "", ids[i]), s += b;
    if (ids.size() > max) s += ",...";
    return s;
}
// A - B, as sorted lists.
std::vector<uint32_t> minus(const std::vector<uint32_t>& a, const std::vector<uint32_t>& b) {
    std::vector<uint32_t> d;
    std::set_difference(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(d));
    return d;
}
// MS of game frames, with the Lua mods' frame functions running; what a mod asks of the menu is dropped.
void pump(int ms) {
    for (ULONGLONG end = GetTickCount64() + ms; GetTickCount64() < end;) {
        g_lua.frame();
        std::string t, st;
        size_t a, b;
        g_lua.takeAsk(&t, &st), g_lua.takeOpen(&a, &b), g_lua.takeBack(), g_lua.takeDirty();
        WAIT(0);
    }
}
std::wstring garageFile() { return besideMe(L"scripts\\garage\\garage.txt"); }
std::string garageText() {
    bool ok = false;
    return readFileText(garageFile(), &ok);
}
void writeGarage(const std::string& text) {
    if (FILE* f = _wfopen(garageFile().c_str(), L"wb")) fwrite(text.data(), 1, text.size(), f), fclose(f);
}
long modIndex(const char* folder) {
    auto& mods = g_lua.mods();
    for (size_t i = 0; i < mods.size(); i++)
        if (mods[i]->folder == folder && mods[i]->on) return static_cast<long>(i);
    return -1;
}
// The item of Garage's page PAGE whose label starts with LABEL, or -1.
long itemIndex(long mod, size_t page, const std::string& label) {
    if (mod < 0 || page >= g_lua.mods()[mod]->pages.size()) return -1;
    auto& items = g_lua.mods()[mod]->pages[page].items;
    for (size_t i = 0; i < items.size(); i++)
        if (items[i].label.rfind(label, 0) == 0) return static_cast<long>(i);
    return -1;
}
// Selects it as the menu does (a toggle flips first). False when it isn't there.
bool use(long mod, size_t page, const std::string& label) {
    long i = itemIndex(mod, page, label);
    if (i < 0) {
        logLine(("selftest: Garage has no item \"" + label + "\"").c_str());
        return false;
    }
    lh::Item& it = g_lua.mods()[mod]->pages[page].items[i];
    if (it.kind == lh::Item::TOGGLE) *it.on = !*it.on;
    g_lua.select(g_lua.generation(), mod, page, i);
    pump(100);
    return true;
}
// A part list as Garage writes it: "=" first for a full one, "-" for none, else ids in decimal with commas.
std::vector<uint32_t> listOf(const char* p, bool* full) {
    std::vector<uint32_t> ids;
    *full = *p == '=';
    if (*full) p++;
    for (char* end; *p && *p != '-' && *p != ' '; p = *end == ',' ? end + 1 : end) {
        unsigned long v = strtoul(p, &end, 10);
        if (end == p) break;
        ids.push_back(static_cast<uint32_t>(v));
    }
    std::sort(ids.begin(), ids.end());
    return ids;
}
std::string lineOf(const std::string& text, const char* key, bool newest = false) {
    std::string k = std::string("\n") + key + "=";
    size_t at = newest ? ("\n" + text).rfind(k) : ("\n" + text).find(k);
    if (at == std::string::npos) return "";
    std::string t = "\n" + text;
    return t.substr(at + k.size(), t.find('\n', at + 1) - at - k.size());
}
// The "last=" line's car: model, place, heading and parts.
struct Last { bool ok = false, full = false; uint64_t model = 0; Vector3 at{}; float heading = 0; std::vector<uint32_t> parts; };
Last lastOf(const std::string& text) {
    Last l;
    std::string line = lineOf(text, "last");
    unsigned long long model = 0;
    int n = 0;
    if (line.empty() || sscanf(line.c_str(), "%llx %f %f %f %f %n", &model, &l.at.x, &l.at.y, &l.at.z, &l.heading, &n) != 5 || !n) return l;
    l.model = model, l.ok = true;
    l.parts = listOf(line.c_str() + n, &l.full);
    return l;
}
float dist(Vector3 a, Vector3 b) {
    float x = a.x - b.x, y = a.y - b.y, z = a.z - b.z;
    return std::sqrt(x * x + y * y + z * z);
}
// A fixed camera looking at E from OFF (world offset) for MS, for a PrintWindow picture taken when the log says so.
void picture(const char* name, Entity e, Vector3 off, int ms) {
    if (!ENTITY::DOES_ENTITY_EXIST(e)) return;
    Vector3 c = ENTITY::GET_ENTITY_COORDS(e, FALSE);
    int cam = CAM::CREATE_CAMERA_WITH_PARAMS(joaat("DEFAULT_SCRIPTED_CAMERA"), vec(c.x + off.x, c.y + off.y, c.z + off.z), vec(0, 0, 0),
                                             50.f, TRUE, 2);
    CAM::POINT_CAM_AT_ENTITY(cam, e, vec(0, 0, 0), TRUE);
    CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
    pump(1500);
    logLine((std::string("selftest: picture ") + name).c_str());
    pump(ms);
    CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
    CAM::DESTROY_CAM(cam, FALSE);
}

// At the start, before the world has settled: what the last run of the game left Garage to bring back.
Last g_waiting;
std::vector<Entity> g_spawnedBefore;
void start() {
    std::string text = garageText();
    char sess[32];
    snprintf(sess, sizeof(sess), "\nrestored=%lld\n", static_cast<long long>(g_luaGame.session()));
    Last l = lastOf(text);
    if (l.ok && text.find("\nkeep_last=1") != std::string::npos && text.find(sess) == std::string::npos) g_waiting = l;
    g_lua.loadAll(besideMe(L"scripts"));
    char d[200];
    snprintf(d, sizeof(d), "selftest: Lua mods loaded: %ld Garage; a last car %s", modIndex("garage"),
             g_waiting.ok ? "is to come back" : "is not waiting");
    logLine(d);
}

void run() {
    char d[1024];
    long g = modIndex("garage");
    snprintf(d, sizeof(d), "%zu mods, garage at %ld", g_lua.mods().size(), g);
    check("lua: Garage loaded and running", g >= 0, d);
    if (g < 0) return;
    Ped p = me();
    // 1. The last car of the previous run (written by this self-test there): back, on the ground, with its parts.
    if (g_waiting.ok) {
        auto backNow = [] {
            Entity back{};
            for (Entity e : g_luaSpawned)
                if (ENTITY::DOES_ENTITY_EXIST(e) && dist(ENTITY::GET_ENTITY_COORDS(e, FALSE), g_waiting.at) < 5.f) back = e;
            return back;
        };
        Entity back = backNow();
        // The game may load the player anywhere: far from where the car was left, it must wait, and come back once
        // the player is there.
        float away = dist(ENTITY::GET_ENTITY_COORDS(mover(), FALSE), g_waiting.at);
        if (away > 100.f) {
            snprintf(d, sizeof(d), "the game loaded the player %.0f m from it; %zu Lua spawns", away, g_luaSpawned.size());
            check("garage after a game restart: far from the last car, it waits", !back.valid(), d);
            teleportToward(g_waiting.at);
            for (ULONGLONG end = GetTickCount64() + 30000; GetTickCount64() < end && !(back = backNow()).valid();) {
                if (g_tp.phase == 1) tickWaypointTeleport();
                pump(50);
            }
            pump(1000);  // the car settles from its spawn height
        }
        Vector3 c0 = back.valid() ? ENTITY::GET_ENTITY_COORDS(back, FALSE) : Vector3{};
        pump(13000);  // Garage watches it 10 s (2 more while it holds it) and puts it back if it falls through a floor
        Vector3 c1 = back.valid() ? ENTITY::GET_ENTITY_COORDS(back, FALSE) : Vector3{};
        auto now = partsOf(back);
        snprintf(d, sizeof(d), "%zu Lua spawns; car at %.2f %.2f %.2f, 13 s later %.2f %.2f %.2f, left at %.2f %.2f %.2f; parts %zu, saved %zu (%s)",
                 g_luaSpawned.size(), c0.x, c0.y, c0.z, c1.x, c1.y, c1.z, g_waiting.at.x, g_waiting.at.y, g_waiting.at.z,
                 now.size(), g_waiting.parts.size(), g_waiting.full ? "full" : "not full");
        check("garage after a game restart: the last car is back where it was left", back.valid(), d);
        check("garage after a game restart: it stands on the ground (not fallen through)",
              back.valid() && std::fabs(c1.z - g_waiting.at.z) < 1.5f, d);
        check("garage after a game restart: it has exactly its saved parts", back.valid() && now == g_waiting.parts, d);
        if (now != g_waiting.parts)
            logLine(("selftest: missing " + hexList(minus(g_waiting.parts, now)) + " extra " + hexList(minus(now, g_waiting.parts))).c_str());
        if (back.valid()) picture("restored-last-car", back, vec(5, 5, 2), 5000);
    } else {
        logLine("selftest: no last car was waiting (the first run of this series)");
    }
    // The cars go on open ground: the first landmark, on the street in both layers. Where the larp test save puts the
    // player (on top of a tall building), cars fall through the floors even when spawned the usual way (seen 2026-12-11).
    Vector3 home = vec(kLandmarks[0].x, kLandmarks[0].y, kLandmarks[0].z);
    if (dist(ENTITY::GET_ENTITY_COORDS(mover(), FALSE), home) > 20.f) {
        teleportToward(home);
        for (ULONGLONG end = GetTickCount64() + 15000; g_tp.phase == 1 && GetTickCount64() < end; pump(16)) tickWaypointTeleport();
        pump(1000);
    }
    home = ENTITY::GET_ENTITY_COORDS(mover(), FALSE);
    // 2. Read-back: a fresh banshee's parts, then the parts ViceMenu adds: paint, tint, neon, rims, engine.
    const SpawnModel* banshee = findModel("banshee");
    if (!banshee) return check("garage: banshee in the spawn list", false, "not found");
    bool keepIn = S.enterSpawned;
    S.enterSpawned = true;
    Vehicle car = spawnModel(SPAWN_VEHICLE, *banshee);
    pump(1000);
    auto own = partsOf(car);
    snprintf(d, sizeof(d), "%zu parts: %s", own.size(), hexList(own).c_str());
    check("vehicle parts: a fresh banshee's parts are read from the game", car.valid() && own.size() > 3, d);
    // Trims: a spawned banshee gets one of several sets of body parts. One of another trim than CAR's is made exactly
    // CAR as it came (OWN), as Garage does it: off what OWN hasn't, then on every part of OWN.
    {
        bool keep = S.enterSpawned;
        S.enterSpawned = false;
        Vehicle other{};
        std::vector<Vehicle> tried;
        for (int i = 0; i < 5 && !other.valid(); i++) {
            Vehicle t = spawnModel(SPAWN_VEHICLE, *banshee);
            pump(800);
            tried.push_back(t);
            if (minus(own, partsOf(t)).size() > 10) other = t;
        }
        S.enterSpawned = keep;
        if (other.valid()) {
            auto before = partsOf(other);
            for (uint32_t id : minus(before, own)) removeVehiclePart(other, id);
            for (uint32_t id : own) addVehiclePart(other, id);
            pump(1000);
            auto after = partsOf(other);
            snprintf(d, sizeof(d), "of %zu spawned, one differed in %zu parts; after: missing %s; extra %s", tried.size(),
                     minus(own, before).size(), hexList(minus(own, after)).c_str(), hexList(minus(after, own)).c_str());
            check("vehicle parts: a banshee of another trim is made exactly another (remove + add)", after == own, d);
            picture("trim-made-same", other, vec(5, 5, 2), 4000);
        } else {
            logLine("selftest: 5 banshees spawned, all of car's trim: the trim check was not run");
        }
        for (Vehicle t : tried)
            if (ENTITY::DOES_ENTITY_EXIST(t) && !sameEntity(t, other)) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&t));
        if (other.valid()) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&other));
        pump(300);
    }
    // Each look on its own: a plain part (rims, engine) is listed by its id; a preset (paints, tint: seen in game
    // 2026-12-11) by the parts it stands for, which replace the slot's old ones.
    struct { const char* what; int slot, option; bool perf; } looks[] = {
        {"paint 1", 0, 3, false}, {"paint 2", 1, 5, false}, {"window tint", 5, 10, false}, {"rims", 8, 123, false}, {"engine", 0, 2, true}};
    std::vector<uint32_t> looked = own;
    for (auto& l : looks) {
        l.perf ? (void)applyPerf(l.slot, l.option) : (void)applyLook(l.slot, l.option);
        uint32_t id = l.perf ? kPerf[l.slot].ids[l.option] : kLooks[l.slot].ids[l.option];
        pump(500);
        auto after = partsOf(car);
        auto added = minus(after, looked);
        bool listed = std::binary_search(after.begin(), after.end(), id);
        snprintf(d, sizeof(d), "%s %08x: %s; new %s; gone %s", l.what, id, listed ? "listed" : "not listed (a preset)", hexList(added).c_str(),
                 hexList(minus(looked, after)).c_str());
        char what[96];
        snprintf(what, sizeof(what), "vehicle parts: %s set through ViceMenu shows in the list", l.what);
        check(what, listed || !added.empty(), d);
        looked = after;
    }
    // The neon kit is a preset: the lights it stands for go on, and are what the list shows.
    applyLook(6, 2);
    pump(1000);
    auto mine = partsOf(car);
    auto neon = minus(mine, looked);
    snprintf(d, sizeof(d), "neon option 3 (part %08x, %s): new %s, gone %s", kLooks[6].ids[2],
             std::binary_search(mine.begin(), mine.end(), kLooks[6].ids[2]) ? "listed" : "not listed",
             hexList(neon).c_str(), hexList(minus(looked, mine)).c_str());
    check("vehicle parts: the neon kit's lights show in the list", !neon.empty(), d);
    // 3. Garage: save it by name; the file has every part, marked full.
    // A name of this run's own: Garage keeps the cars earlier runs saved.
    char name[48];
    snprintf(name, sizeof(name), "Selftest car %llu", static_cast<unsigned long long>(GetTickCount64() % 1000000));
    use(g, 0, "Save this vehicle");
    g_lua.answer(name);
    pump(300);
    std::string carLine = lineOf(garageText(), "car", true);  // "<model> <fav> <parts> <name>"; the newest is last
    unsigned long long model = 0;
    int fav = 0, n = 0;
    bool full = false;
    std::vector<uint32_t> saved;
    if (sscanf(carLine.c_str(), "%llx %d %n", &model, &fav, &n) == 2 && n) saved = listOf(carLine.c_str() + n, &full);
    snprintf(d, sizeof(d), "%.300s", carLine.c_str());
    check("garage: Save this vehicle writes every part, marked full",
          full && saved == mine && carLine.find(std::string(" ") + name) != std::string::npos, d);
    // 4. Spawn the saved car: a new banshee (with the model's own parts) made exactly the saved one.
    size_t spawns = g_luaSpawned.size();
    use(g, 0, std::string(name) + " (");
    use(g, 1, "Spawn");
    Vehicle copy = g_luaSpawned.size() > spawns ? g_luaSpawned.back() : Vehicle{};
    std::string timeline;  // how far the copy is from the saved car as the game puts its own parts on
    int at = 0;
    for (int ms : {0, 500, 1000, 2000, 3000, 5000}) {
        if (ms) pump(ms - at);
        at = ms;
        auto now = partsOf(copy);
        timeline += std::to_string(ms) + " ms: " + std::to_string(minus(mine, now).size()) + " missing, " +
                    std::to_string(minus(now, mine).size()) + " extra; ";
    }
    logLine(("selftest: the Garage copy " + timeline).c_str());
    auto copied = partsOf(copy);
    snprintf(d, sizeof(d), "copy %d, %zu parts, saved %zu; missing %s; extra %s", copy.valid(), copied.size(), mine.size(),
             hexList(minus(mine, copied)).c_str(), hexList(minus(copied, mine)).c_str());
    check("garage: the spawned copy has exactly the saved car's parts", copy.valid() && copied == mine, d);
    check("garage: the player is put in the copy", copy.valid() && sameEntity(myVehicle(), copy), "");
    if (copy.valid() && car.valid()) {
        Vector3 c = ENTITY::GET_ENTITY_COORDS(car, FALSE);
        teleport(copy, ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(car, vec(4.f, 0, 0)));
        ENTITY::SET_ENTITY_HEADING(copy, ENTITY::GET_ENTITY_HEADING(car));
        pump(500);
        (void)c;
        picture("saved-and-copy", car, vec(6.f, 7.f, 2.5f), 5000);
    }
    // 5. The favourite on F11 (F9 is the layers' key).
    use(g, 1, "Favourite");
    spawns = g_luaSpawned.size();
    bool f11 = g_lua.bound(VK_F11), f9 = g_lua.bound(VK_F9);
    g_lua.hotkey(VK_F11);
    pump(5000);
    auto favParts = g_luaSpawned.size() > spawns ? partsOf(g_luaSpawned.back()) : std::vector<uint32_t>{};
    snprintf(d, sizeof(d), "F11 bound %d, F9 bound %d, spawned %zu, parts match %d", f11, f9, g_luaSpawned.size() - spawns, favParts == mine);
    check("garage: F11 spawns the favourite with its parts", f11 && !f9 && g_luaSpawned.size() == spawns + 1 && favParts == mine, d);
    // 6. Keep my last car: get out of the favourite and it is the last car, with every part.
    if (itemIndex(g, 0, "Keep my last car") >= 0 && !*g_lua.mods()[g]->pages[0].items[itemIndex(g, 0, "Keep my last car")].on)
        use(g, 0, "Keep my last car");
    Vehicle last = myVehicle();
    pump(600);
    TASK::TASK_LEAVE_VEHICLE(me(), last, 16, Entity{}, 0, 0);
    for (int i = 0; i < 40 && myVehicle().valid(); i++) pump(100);  // Garage looks every 250 ms
    bool walked = !myVehicle().valid();
    if (!walked) TASK::CLEAR_PED_TASKS_IMMEDIATELY(me(), FALSE, FALSE), pump(500);
    if (myVehicle().valid()) teleport(me(), ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(last, vec(-3.f, 0, 0))), pump(500);
    logLine(walked ? "selftest: out of the car by TASK_LEAVE_VEHICLE" : "selftest: TASK_LEAVE_VEHICLE did not take the player out");
    pump(1000);
    Last l = lastOf(garageText());
    Vector3 lc = ENTITY::GET_ENTITY_COORDS(last, FALSE);
    snprintf(d, sizeof(d), "out %d; last= %d full %d, %zu parts, at %.1f %.1f %.1f, car at %.1f %.1f %.1f", !myVehicle().valid(), l.ok,
             l.full, l.parts.size(), l.at.x, l.at.y, l.at.z, lc.x, lc.y, lc.z);
    // Where it stood when the player got out (a car spawned onto another may roll a few metres after).
    check("garage: keep my last car records it when the player gets out", l.ok && l.full && l.parts == mine && dist(l.at, lc) < 10.f, d);
    // 7. A reload of the Lua mods in the same run brings no second copy.
    spawns = g_luaSpawned.size();
    g_lua.loadAll(besideMe(L"scripts"));
    g = modIndex("garage");
    pump(3000);
    snprintf(d, sizeof(d), "spawns after the reload: %zu", g_luaSpawned.size() - spawns);
    check("garage: Reload Lua mods brings no second copy of the last car", g >= 0 && g_luaSpawned.size() == spawns, d);
    // 8. Arriving from far away (as after a restart far from the car): nothing while far, then the car once the
    // player is near and the ground has loaded, standing on it.
    if (ENTITY::DOES_ENTITY_EXIST(last)) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&last));
    pump(200);
    std::string t2 = garageText();
    size_t r = t2.find("\nrestored=");
    if (r != std::string::npos) t2.erase(r, t2.find('\n', r + 1) - r);
    writeGarage(t2);
    teleportToward(vec(home.x + 1500.f, home.y + 1500.f, 0.f));
    for (ULONGLONG end = GetTickCount64() + 10000; g_tp.phase == 1 && GetTickCount64() < end; WAIT(0)) tickWaypointTeleport();
    spawns = g_luaSpawned.size();
    g_lua.loadAll(besideMe(L"scripts"));
    g = modIndex("garage");
    pump(5000);
    size_t whileFar = g_luaSpawned.size() - spawns;
    teleportToward(home);
    Entity arrived{};
    for (ULONGLONG end = GetTickCount64() + 30000; GetTickCount64() < end && g_luaSpawned.size() == spawns;) {
        if (g_tp.phase == 1) tickWaypointTeleport();
        pump(50);
    }
    if (g_luaSpawned.size() > spawns) arrived = g_luaSpawned.back();
    pump(1000);
    Vector3 a0 = arrived.valid() ? ENTITY::GET_ENTITY_COORDS(arrived, FALSE) : Vector3{};
    pump(12000);  // Garage's watch: a car that fell through a floor is put back
    Vector3 a1 = arrived.valid() ? ENTITY::GET_ENTITY_COORDS(arrived, FALSE) : Vector3{};
    snprintf(d, sizeof(d), "%zu spawns while 2 km away; then at %.2f %.2f %.2f, 12 s later %.2f %.2f %.2f; left at %.2f %.2f %.2f",
             whileFar, a0.x, a0.y, a0.z, a1.x, a1.y, a1.z, l.at.x, l.at.y, l.at.z);
    check("garage: far away, the last car waits; near, it comes back on the ground",
          whileFar == 0 && arrived.valid() && std::fabs(a1.z - l.at.z) < 1.5f, d);
    auto arrivedParts = partsOf(arrived);
    check("garage: it has exactly its saved parts", arrivedParts == mine, hexList(minus(mine, arrivedParts)).c_str());
    if (arrived.valid()) {
        int h0 = CLOCK::GET_CLOCK_HOURS();
        CLOCK::SET_CLOCK_TIME(23, 0, 0, FALSE);
        picture("last-car-at-night", arrived, vec(5, 5, 2), 5000);
        CLOCK::SET_CLOCK_TIME(h0, 0, 0, FALSE);
    }
    // Left for the next run of the game: this last car (restored= this run), so the next run checks 1.
    S.enterSpawned = keepIn;
    logLine(("selftest: garage.txt now: " + garageText().substr(0, 600)).c_str());
}

}  // namespace gt

// Out of the vehicle for a Change model check: as a player gets out, else by moving the ped (on 2026-12-12
// CLEAR_PED_TASKS_IMMEDIATELY left a seated player in the car; SET_ENTITY_COORDS took him out).
void leaveVehicleForTest() {
    Vehicle car = myVehicle();
    if (!car.valid()) return;
    TASK::TASK_LEAVE_VEHICLE(me(), car, 16, Entity{}, 0, 0);
    for (int i = 0; i < 40 && myVehicle().valid(); i++) WAIT(100);
    if (myVehicle().valid()) teleport(me(), ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(car, vec(-3.f, 0, 0))), WAIT(500);
}

// Change model, then dying as that model: what the game does is logged for docs/research/player-model.md, then back.
void selftestModelDeath() {
    char d[200];
    leaveVehicleForTest();
    Ped own = me();
    uint64_t ownKey = modelKey(own);
    const SpawnModel* pm = findModel("a_f_m_aa_corporate_formal_mixed_high_00");
    bool changed = pm && changeModel(*pm);
    Ped as = me();
    snprintf(d, sizeof(d), "ped %016llx:%016llx model %016llx, own %016llx:%016llx", (unsigned long long)as.a,
             (unsigned long long)as.b, (unsigned long long)modelKey(as), (unsigned long long)own.a, (unsigned long long)own.b);
    check("model: changed to an ambient ped", changed && pm && modelKey(as) == pm->key, d);
    if (!changed) return;  // never the own character: only the model's ped dies here
    logLine("selftest: picture model-changed");
    WAIT(3000);
    bool god = S.god;
    S.god = false;  // so the death happens
    ENTITY::SET_ENTITY_INVINCIBLE(as, FALSE);
    ENTITY::SET_ENTITY_CAN_BE_DAMAGED(as, TRUE);
    ENTITY::SET_ENTITY_HEALTH(as, 0, Entity{}, FALSE, FALSE);
    for (int t = 2; t <= 40; t += 2) {
        WAIT(2000);
        Ped now = me();
        snprintf(d, sizeof(d), "selftest: model death +%ds: player ped %016llx:%016llx model %016llx dead %d; the model's ped "
                 "exists %d; own exists %d", t, (unsigned long long)now.a, (unsigned long long)now.b,
                 (unsigned long long)modelKey(now), ENTITY::IS_ENTITY_DEAD(now), ENTITY::DOES_ENTITY_EXIST(as),
                 ENTITY::DOES_ENTITY_EXIST(own));
        logLine(d);
        if (t == 10) logLine("selftest: picture model-after-death");
    }
    bool back = backToOwn();
    WAIT(500);
    snprintf(d, sizeof(d), "back %d, player is own %d, model %016llx (own %016llx), dead %d", back, sameEntity(me(), own),
             (unsigned long long)modelKey(me()), (unsigned long long)ownKey, ENTITY::IS_ENTITY_DEAD(me()));
    check("model: own character again after dying as another model", sameEntity(me(), own) && modelKey(me()) == ownKey &&
              !ENTITY::IS_ENTITY_DEAD(me()), d);
    S.god = god;
    logLine("selftest: picture model-back");
}

// What the game makes of a changed player: a story autosave while changed (queued as the game's own scripts queue it,
// _QUEUE_SAVEGAME_OPERATION 0), then the player's ped, model and character hash every 10 s for 20 minutes, while the
// tester starts a mission from the console (flow pass). A file ViceMenu.back beside the .asi asks for Back.
void selftestEdge() {
    char d[240];
    auto state = [&](const std::string& when) {
        Ped p = me();
        snprintf(d, sizeof(d), "selftest: edge %s: ped %016llx:%016llx model %016llx character %08x dead %d; own exists %d, "
                 "model ped exists %d", when.c_str(), (unsigned long long)p.a, (unsigned long long)p.b,
                 (unsigned long long)modelKey(p), PLAYER::VI_GET_PLAYER_CHARACTER_HASH(PLAYER::GET_PLAYER_INDEX()),
                 ENTITY::IS_ENTITY_DEAD(p), g_ownPed.valid() && ENTITY::DOES_ENTITY_EXIST(g_ownPed),
                 g_modelPed.valid() && ENTITY::DOES_ENTITY_EXIST(g_modelPed));
        logLine(d);
    };
    leaveVehicleForTest();
    state("before");
    const SpawnModel* pm = findModel("a_f_m_aa_corporate_formal_mixed_high_00");
    bool changed = pm && changeModel(*pm);
    check("edge: changed to an ambient ped", changed, changed ? "" : "refused");
    state("changed");
    if (!changed) return;
    holdGameSaves(0);  // edge watches the game unguarded (guardSaves doesn't run during a self-test)
    BOOL queued = MISC::_QUEUE_SAVEGAME_OPERATION(0);
    int status = -1;
    bool ran = false;
    for (int i = 0; queued && i < 360; i++) {  // up to 3 minutes; it took 57 s on 2026-12-10
        WAIT(500);
        status = MISC::_GET_STATUS_OF_SAVEGAME_OPERATION(0);
        if (status == 1) ran = true;
        else if (ran) break;
    }
    snprintf(d, sizeof(d), "queued %d, seen running %d, status %d (0 saved, 2 failed)", queued, ran, status);
    check("edge: a story autosave while changed", queued && ran && status == 0, d);
    state("after the save");
    logLine("selftest: picture edge-saved");
    selftestDone("(edge: watching for 20 minutes)");
    for (int t = 1; t <= 1200; t++) {
        WAIT(1000);
        if (t % 10 == 0) state("+" + std::to_string(t) + "s");
        if (DeleteFileW(besideMe(L"ViceMenu.back").c_str())) {
            bool back = backToOwn();
            state(std::string("back ") + (back ? "done" : "refused"));
        }
    }
    logLine("selftest: edge watch over");
}

// The save guard in game: changed, the game's own autosave (it comes about a minute after a load in free roam) is held
// until ViceMenu has switched back, then goes through.
// Frames a second over MS, as this script's fiber sees them (one WAIT(0) a frame).
double framesPerSecond(DWORD ms) {
    ULONGLONG start = GetTickCount64();
    int n = 0;
    for (; GetTickCount64() < start + ms; WAIT(0)) n++;
    return n * 1000.0 / ms;
}

// The phone script's own EVENTS_UI_PEEK_MESSAGE calls, for selftestPhone: what has focus and what was selected.
// A watcher runs on the game's thread: it only copies two cells out (the script's buffer may be gone) and returns.
std::atomic<uint32_t> g_stPhoneFocus{0}, g_stPhoneSelect{0}, g_stPhoneSelectOn{0};
bool copyCells(uint64_t at, uint64_t* out) {
    __try {
        out[0] = reinterpret_cast<const uint64_t*>(at)[0], out[1] = reinterpret_cast<const uint64_t*>(at)[1];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
void phonePeek(uint64_t, const uint64_t* args, int argc, const uint64_t* ret) {
    uint64_t cell[2];
    if (argc < 2 || !ret || !(ret[0] & 0xFF) || static_cast<uint32_t>(args[0]) != 0xC44A10D7 /* CELLPHONE */ ||
        !copyCells(args[1], cell))
        return;
    uint32_t event = static_cast<uint32_t>(cell[0]), param = static_cast<uint32_t>(cell[1]);
    if (event == 0x984750E7) g_stPhoneFocus = param;                                            // ITEM_FOCUSED
    if (event == 0xB841988C) g_stPhoneSelectOn = g_stPhoneFocus.load(), g_stPhoneSelect = param;  // ITEM_SELECTED
}

// phoneAppAdd in the game, with no tester at the keys: the phone is opened, the tile reached and selected by setting
// the game's own controls (INPUT_* names from its UI files), and the phone script's events say what happened. The
// id is no app's and the icon is the game's placeholder (APP_ICON_DEFAULT). Selecting the tile opens nothing without
// a UI mod (examples/phone-app); what is checked is that the game reports the select on our id and carries on.
void selftestPhone() {
    const uint32_t id = 0x56485401;  // "VHT" 1
    const uint32_t launch = 0xE15DE0A1;  // the home screen's select parameter, LaunchFocusedApp
    const Hash phone = joaat("INPUT_PHONE");
    char d[400];
    if (lacks("phoneAppAdd") || lacks("phoneAppShown") || lacks("nativeWatch"))
        return check("phone: this ViceHook has phoneAppAdd", false, "an older ViceHook.dll");
    double before = framesPerSecond(20000);
    bool added = phoneAppAdd(id, 0x7F76BAFA77B67264ull), watching = nativeWatch(0x0D8086C86FDC8EFCull, &phonePeek);
    check("phone: phoneAppAdd takes a tile", added && watching && phoneAppShown(id) == 0, added ? "added, shown 0 times" : "FALSE");
    if (!added || !watching) {
        if (added) phoneAppRemove(id);
        return;
    }
    setPerfLog(TRUE);  // the watcher's own cost goes to the log every 10 s while a tile is there (off again at the end)
    double closed = framesPerSecond(20000);
    int pad = 0;
    auto press = [&](const char* control) {
        BOOL took = FALSE;
        for (int f = 0; f < 3; f++, WAIT(0)) took |= PAD::SET_CONTROL_VALUE_NEXT_FRAME(pad, joaat(control), 1.0f);
        for (ULONGLONG t = GetTickCount64(); GetTickCount64() < t + 500;) WAIT(0);
        return took;
    };
    int tries = 0;
    BOOL took = FALSE;
    for (; phoneAppShown(id) < 1 && tries < 6; tries++) {  // pads 0, 1, 2, twice
        pad = tries % 3;
        took = press("INPUT_PHONE");
        for (ULONGLONG t = GetTickCount64(); phoneAppShown(id) < 1 && GetTickCount64() < t + 5000;) WAIT(100);
    }
    int shown = phoneAppShown(id);
    snprintf(d, sizeof(d), "shown %d times; INPUT_PHONE %08X set on pad %d (try %d), the native said %d", shown, phone, pad, tries, took);
    check("phone: the tile is in the list once the phone is open", shown >= 1, d);
    double open = shown >= 1 ? framesPerSecond(20000) : 0;
    snprintf(d, sizeof(d), "selftest: phone: frames a second over 20 s: %.1f without a tile, %.1f with one (phone closed), %.1f with the phone open",
             before, closed, open);
    logLine(d);
    if (shown >= 1) {
        // Ours is the last tile, four to a row: down to the last row, then right; then right again in case the rows differ.
        std::string path;
        static const char* const kMoves[] = {"INPUT_GAME_MENU_DOWN", "INPUT_GAME_MENU_DOWN", "INPUT_GAME_MENU_DOWN",
                                             "INPUT_GAME_MENU_RIGHT", "INPUT_GAME_MENU_RIGHT", "INPUT_GAME_MENU_RIGHT",
                                             "INPUT_GAME_MENU_RIGHT", "INPUT_GAME_MENU_RIGHT", "INPUT_GAME_MENU_RIGHT"};
        for (size_t m = 0; g_stPhoneFocus != id && m < std::size(kMoves); m++) {
            press(kMoves[m]);
            char b[40];
            snprintf(b, sizeof(b), " %s>%08X", kMoves[m] + 16, g_stPhoneFocus.load());
            path += b;
        }
        snprintf(d, sizeof(d), "focus %08X after:%s", g_stPhoneFocus.load(), path.c_str());
        check("phone: the tile takes focus, and ITEM_FOCUSED carries its id", g_stPhoneFocus == id, d);
        if (g_stPhoneFocus == id) {
            g_stPhoneSelect = 0;
            press("INPUT_GAME_MENU_ACCEPT");
            snprintf(d, sizeof(d), "ITEM_SELECTED %08X while %08X had focus", g_stPhoneSelect.load(), g_stPhoneSelectOn.load());
            check("phone: selecting the tile is reported on its id", g_stPhoneSelect == launch && g_stPhoneSelectOn == id, d);
            press("INPUT_GAME_MENU_LEFT");
            snprintf(d, sizeof(d), "focus %08X after a move left", g_stPhoneFocus.load());
            check("phone: the home screen still works after the select", g_stPhoneFocus != id && g_stPhoneFocus != 0, d);
        }
    }
    check("phone: phoneAppRemove takes it off", phoneAppRemove(id) && phoneAppShown(id) == -1, "");
    setPerfLog(FALSE);
    if (shown >= 1) press("INPUT_GAME_MENU_CANCEL");  // put the phone away (unopened, it would go to the game)
}

// mapMarkerAdd in the game: three markers 60 m from the player and one on a spawned ped, read back with
// GET_BLIP_COORDS (which gives 0, 0, 0 for a marker the game does not have). They stay 20 s, for a tester's eyes.
void selftestMarker() {
    char d[300];
    if (lacks("mapMarkerAdd")) return check("marker: this ViceHook has mapMarkerAdd", false, "an older ViceHook.dll");
    const Vector3 p = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    auto at = [&](float dx, float dy) { Vector3 v = p; v.x += dx, v.y += dy; return v; };
    auto dist = [](Vector3 a, Vector3 b) { return sqrtf((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); };
    int north = mapMarkerAdd(at(60, 0), 0);
    Vector3 got = HUD::GET_BLIP_COORDS(north);
    snprintf(d, sizeof(d), "id %d, %.1f m from where it was put", north, dist(got, at(60, 0)));
    check("marker: mapMarkerAdd gives an id, and the game has the marker there", north && dist(got, at(60, 0)) < 2, d);
    BOOL moved = mapMarkerMove(north, at(0, 60));
    got = HUD::GET_BLIP_COORDS(north);
    snprintf(d, sizeof(d), "moved %d, %.1f m from the new place", moved, dist(got, at(0, 60)));
    check("marker: mapMarkerMove moves it", moved && dist(got, at(0, 60)) < 2, d);
    const SpawnModel* sm = findModel("a_f_m_aa_corporate_formal_mixed_high_00");
    Entity ped = sm ? spawnModel(SPAWN_PED, *sm) : Entity{};
    int onPed = ped.valid() ? mapMarkerAddForEntity(ped, VH_MARKER_FRIENDLY) : 0;
    WAIT(500);
    got = HUD::GET_BLIP_COORDS(onPed);
    const Vector3 pedAt = ped.valid() ? ENTITY::GET_ENTITY_COORDS(ped, FALSE) : Vector3{};
    snprintf(d, sizeof(d), "ped %d, id %d, %.1f m from the ped", ped.valid(), onPed, dist(got, pedAt));
    check("marker: mapMarkerAddForEntity gives one that is where the ped is", onPed && dist(got, pedAt) < 5, d);
    if (ped.valid()) {  // ViceHook moves it each frame: move the ped 30 m and look again
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(ped, vec(pedAt.x + 30, pedAt.y, pedAt.z), FALSE, FALSE, FALSE, 0.f);
        WAIT(500);
        const Vector3 movedTo = ENTITY::GET_ENTITY_COORDS(ped, FALSE);
        got = HUD::GET_BLIP_COORDS(onPed);
        snprintf(d, sizeof(d), "ped moved %.1f m, the marker is %.1f m from it", dist(movedTo, pedAt), dist(got, movedTo));
        check("marker: the ped's marker follows it", onPed && dist(movedTo, pedAt) > 20 && dist(got, movedTo) < 5, d);
    }
    int east = mapMarkerAdd(at(60, 0), VH_MARKER_OBJECTIVE), west = mapMarkerAdd(at(-60, 0), VH_MARKER_SAFEHOUSE);
    int south = mapMarkerAdd(at(0, -60), VH_MARKER_FRIENDLY);
    BOOL named = !lacks("mapMarkerName") && mapMarkerName(south, joaat("CT_CONTACTS"));
    snprintf(d, sizeof(d), "id %d, said %d; a name for an id not given said %d", south, named,
             !lacks("mapMarkerName") && mapMarkerName(123456789, joaat("CT_CONTACTS")));
    check("marker: mapMarkerName takes a name (60 m south: a blue dot the map names Contacts)",
          south && named && !mapMarkerName(123456789, joaat("CT_CONTACTS")), d);
    snprintf(d, sizeof(d), "selftest: marker: on the map for 20 s: 60 m north a pin (id %d), on the ped a blue dot (id %d), "
             "60 m east a pink dot (id %d), 60 m west a house (id %d)", north, onPed, east, west);
    logLine(d);
    showNotification("Self-test: five markers are on the map for 20 s");
    WAIT(20000);
    int removed = 0, left = 0, made = 0;
    for (int id : {north, onPed, east, west, south}) {
        if (!id) continue;
        made++;
        removed += mapMarkerRemove(id) ? 1 : 0;
        const Vector3 c = HUD::GET_BLIP_COORDS(id);
        left += c.x != 0 || c.y != 0 || c.z != 0;
    }
    snprintf(d, sizeof(d), "%d made, %d removed, %d still in the game; a second remove said %d", made, removed, left,
             mapMarkerRemove(north));
    check("marker: mapMarkerRemove takes each off, and refuses an id it no longer has", made == 5 && removed == made && !left &&
          !mapMarkerRemove(north), d);
}

void selftestGuard() {
    char d[240];
    leaveVehicleForTest();
    Ped own = me();
    const SpawnModel* pm = findModel("a_f_m_aa_corporate_formal_mixed_high_00");
    bool changed = pm && changeModel(*pm);
    check("guard: changed to an ambient ped", changed, changed ? "" : "refused");
    if (!changed) return;
    uint32_t seen = 0;
    ULONGLONG start = GetTickCount64(), backAt = 0;
    for (; GetTickCount64() < start + 300000 && (!backAt || GetTickCount64() < backAt + 8000); WAIT(100)) {
        uint32_t w = guardSaves();
        if (w != 0xFFFFFFFFu) seen |= w;
        if (!backAt && !g_ownPed.valid()) {
            backAt = GetTickCount64();
            snprintf(d, sizeof(d), "selftest: guard: back after %llu s, saves waiting 0x%X", (backAt - start) / 1000, seen);
            logLine(d);
        }
    }
    uint32_t left = holdGameSaves(0);
    int character = PLAYER::VI_GET_PLAYER_CHARACTER_HASH(PLAYER::GET_PLAYER_INDEX());
    snprintf(d, sizeof(d), "saves waited 0x%X, back %d, own again %d, character %08x, still held %u, status %d/%d, autosave %d",
             seen, backAt != 0, sameEntity(me(), own), character, left, MISC::_GET_STATUS_OF_SAVEGAME_OPERATION(0),
             MISC::_GET_STATUS_OF_SAVEGAME_OPERATION(1), autosaveRunning());
    check("guard: the game's autosave waited for Back to my own character, then went through",
          (seen & 4) && backAt && sameEntity(me(), own) && character != 0 && left == 0, d);
    logLine("selftest: picture guard-back");
}

std::atomic<int> g_timerWatched;
void timerWatcher(uint64_t, const uint64_t*, int, const uint64_t*) { g_timerWatched++; }

// nativeWatch on GET_GAME_TIMER: my own calls must not show; how often the game's scripts call it is only reported.
void selftestWatch() {
    BOOL ok = nativeWatch(0x582C0998B0981713ull, &timerWatcher);
    gt::pump(2000);
    int game = g_timerWatched;
    for (int i = 0; i < 50; i++) MISC::GET_GAME_TIMER();
    int mine = g_timerWatched - game;
    char d[120];
    snprintf(d, sizeof(d), "registered %d, %d calls by game scripts in 2 s, %d more during 50 of mine", ok, game, mine);
    check("watch: nativeWatch takes GET_GAME_TIMER and doesn't show my own calls", ok && mine == 0, d);
}

void selftest() {
    // Checked when the plugins are reloaded (Insert) after the self-test: natives work in an unload handler.
    unloadHandlerRegister(g_module, [] {
        char d[96];
        Vector3 at = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
        snprintf(d, sizeof(d), "player ped valid %d at %.1f %.1f %.1f", me().valid(), at.x, at.y, at.z);
        check("unload handler: natives work before the reload unloads ViceMenu", me().valid() && (at.x != 0 || at.y != 0), d);
    });
    logLine("selftest: waiting for the player ped");
    for (int i = 0; !me().valid(); i++) {
        if (i % 20 == 0) logLine("selftest: no player ped yet");
        WAIT(500);
    }
    logLine("selftest: player ped found, checking in 15 s");
    gt::start();
    gt::pump(15000);  // let the world settle after loading (Garage may bring the last car back meanwhile)
    // Garage first: the checks after teleport the player, and the last car comes back while the player is near.
    if (selftestOnly("edge")) {
        selftestEdge();
        return;
    }
    if (selftestOnly("guard")) {
        selftestGuard();
        selftestDone("(part)");
        return;
    }
    if (selftestOnly("phone")) {
        selftestPhone();
        selftestDone("(part)");
        return;
    }
    if (selftestOnly("marker")) {
        selftestMarker();
        selftestDone("(part)");
        return;
    }
    if (selftestOnly("model")) {
        selftestModelDeath();
        selftestDone("(part)");
        return;
    }
    gt::run();
    if (selftestOnly("garage")) {
        selftestDone("(part)");
        return;
    }
    selftestWatch();
    char d[160];
    Ped p = me();
    Vector3 pos = ENTITY::GET_ENTITY_COORDS(p, FALSE);
    snprintf(d, sizeof(d), "ped %016llx:%016llx at %.1f %.1f %.1f", (unsigned long long)p.a, (unsigned long long)p.b,
             pos.x, pos.y, pos.z);
    check("player ped and position", p.valid() && (pos.x != 0 || pos.y != 0), d);
    int hp = ENTITY::GET_ENTITY_HEALTH(p), max = ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE);
    snprintf(d, sizeof(d), "health %d / %d", hp, max);
    check("health", max > 0, d);
    int h0 = CLOCK::GET_CLOCK_HOURS();
    addHours(1);
    WAIT(100);
    int h1 = CLOCK::GET_CLOCK_HOURS();
    snprintf(d, sizeof(d), "%d -> %d", h0, h1);
    check("clock +1 hour", h1 == (h0 + 1) % 24, d);
    Entity m = mover();
    Vector3 a = ENTITY::GET_ENTITY_COORDS(m, FALSE);
    step(0, 5);
    WAIT(50);
    Vector3 b = ENTITY::GET_ENTITY_COORDS(m, FALSE);
    snprintf(d, sizeof(d), "z %.2f -> %.2f", a.z, b.z);
    check("teleport up 5 m", b.z - a.z > 4.f && b.z - a.z < 7.f, d);  // the offset native measures from the entity root
    S.god = true;
    heal();
    snprintf(d, sizeof(d), "health %d / %d", ENTITY::GET_ENTITY_HEALTH(p), ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE));
    check("heal", ENTITY::GET_ENTITY_HEALTH(p) >= hp, d);
    snprintf(d, sizeof(d), "%d", PLAYER::GET_MAX_WANTED_LEVEL());
    check("max wanted level read", true, d);
    snprintf(d, sizeof(d), "%s", HUD::IS_WAYPOINT_ACTIVE() ? "set" : "not set");
    check("waypoint query", true, d);
    // The waypoint teleport's ground wait (issue #9), toward a point 300 m away: no native sets a waypoint.
    Vector3 from = ENTITY::GET_ENTITY_COORDS(m, FALSE);
    teleportToward(vec(from.x + 300.f, from.y + 300.f, 0.f));
    for (ULONGLONG end = GetTickCount64() + 10000; g_tp.phase == 1 && GetTickCount64() < end; WAIT(0))
        tickWaypointTeleport();
    Vector3 to = ENTITY::GET_ENTITY_COORDS(m, FALSE);
    float dx = to.x - g_tp.dest.x, dy = to.y - g_tp.dest.y;
    snprintf(d, sizeof(d), "at %.1f %.1f %.1f, toward %.1f %.1f", to.x, to.y, to.z, g_tp.dest.x, g_tp.dest.y);
    check("waypoint teleport", g_tp.phase == 0 && dx * dx + dy * dy < 9.f, d);
    check("waypoint teleport found the ground", g_tp.landed, d);
    snprintf(d, sizeof(d), "$%lld", static_cast<long long>(cashBalance()));
    check("cash balance read", true, d);
    int64_t cash0 = cashBalance();
    BOOL ran = addStoryCash();
    for (int i = 0; ran && i < 40 && cashBalance() == cash0; i++) WAIT(50);  // the transaction lands a few frames later
    snprintf(d, sizeof(d), "ran %d, $%lld -> $%lld", ran, static_cast<long long>(cash0), static_cast<long long>(cashBalance()));
    check("cash cheat", ran && cashBalance() > cash0, d);
    for (const char* n : {"prop_am_gurney_01a", "a_f_m_aa_corporate_formal_mixed_high_00", "banshee"}) {
        const SpawnModel* sm = findModel(n);
        int kind = !sm ? -1 : n[0] == 'p' ? SPAWN_OBJECT : n[0] == 'a' ? SPAWN_PED : SPAWN_VEHICLE;
        Entity e = sm ? spawnModel(kind, *sm) : Entity{};
        BOOL seen = e.valid() && ENTITY::IS_ENTITY_VISIBLE(e);  // a ped the game made was there, but hidden
        snprintf(d, sizeof(d), "%s %016llx:%016llx visible %d", n, (unsigned long long)e.a, (unsigned long long)e.b, seen);
        // a vehicle reads not visible the moment it is made and visible seconds later (seen in game 2026-12-14)
        check(kind == SPAWN_OBJECT ? "spawn prop" : kind == SPAWN_PED ? "spawn ped" : "spawn vehicle",
              kind == SPAWN_VEHICLE ? e.valid() : seen, d);
    }
    WAIT(500);  // the spawned car (we are in it) settles
    check("looks: in the spawned vehicle to paint it", myVehicle().valid() && applyLook(0, 1), "paint 1 option 2");
    // 0.6.0: settings, search, garage, story.
    std::string t = settingsText();
    vm::Ini back = vm::Ini::parse(t);
    snprintf(d, sizeof(d), "%zu rows, %d bad", back.rows.size(), back.bad);
    check("settings text reads back", back.bad == 0 && back.rows.size() > 30, d);
    saveSettings(true);
    std::string onDisk;
    if (FILE* f = _wfopen(besideMe(L"ViceMenu.ini").c_str(), L"rb")) {
        char buf[4096];
        for (size_t got; (got = fread(buf, 1, sizeof(buf), f)) > 0;) onDisk.append(buf, got);
        fclose(f);
    }
    snprintf(d, sizeof(d), "%zu bytes on disk, %zu expected", onDisk.size(), t.size());
    check("ViceMenu.ini written", onDisk == t, d);
    g_query = "banshee";
    buildSearch();
    const SpawnModel* banshee = findModel("banshee");
    bool hit = false;
    for (auto& it : g_pages[SEARCH_P].items) hit |= banshee && it.model == banshee->key;
    snprintf(d, sizeof(d), "%zu rows for \"banshee\"", g_pages[SEARCH_P].items.size());
    check("search", hit, d);
    g_query.clear();
    buildSearch();
    size_t cars = g_garage.size();
    saveVehicle();
    bool saved = g_garage.size() == cars + 1 && g_garage.back().look[0] == 1;
    Entity again = saved ? spawnSaved(g_garage.back()) : Entity{};
    snprintf(d, sizeof(d), "saved %d, spawned %016llx:%016llx", saved, (unsigned long long)again.a, (unsigned long long)again.b);
    check("garage: save the painted vehicle and spawn it again with its looks", saved && again.valid(), d);
    if (saved) g_garage.pop_back();
    BOOL gave = giveWeapon(me(), 0x63701876);  // WEAPONSPEC_PISTOL_SERVICE_DEFAULT, the Duke 1922
    WAIT(100);
    snprintf(d, sizeof(d), "gave %d, HAS_PED_GOT_WEAPON %d", gave, WEAPON::HAS_PED_GOT_WEAPON(me(), 0x63701876, 0, FALSE));
    check("give one weapon (Duke 1922)", gave, d);
    int pistols = giveGroups(0, 1);
    snprintf(d, sizeof(d), "%d of %d %s", pistols, kWeapons[0].count, kWeapons[0].title);
    check("give a whole weapon group", pistols == kWeapons[0].count, d);
    {
        // getTextWidth: a bar as wide as it says under a text, and the same text right-aligned to the bar's end.
        const char* sample = "getTextWidth: this bar is as wide as this text";
        float one = getTextWidth("Vice", 0.03f), two = getTextWidth("ViceVice", 0.03f), wide = getTextWidth(sample, 0.03f);
        snprintf(d, sizeof(d), "Vice %.4f, ViceVice %.4f, the sample %.4f of the window's width; empty %.4f", one, two, wide,
                 getTextWidth("", 0.03f));
        check("overlay: getTextWidth measures text", one > 0 && std::abs(two - 2 * one) < 0.1f * one && wide > two &&
                                                         wide < 1 && getTextWidth("", 0.03f) == 0, d);
        logLine("selftest: picture text-width");
        for (ULONGLONG until = GetTickCount64() + 3000; GetTickCount64() < until;) {
            drawRect(0.3f, 0.3f, wide, 0.09f, 0x0E1118E8);
            drawText(sample, 0.3f, 0.3f, 0.03f, 0xFFFFFFFF, 0);
            drawText(sample, 0.3f + wide, 0.345f, 0.03f, 0x2EE6D6FF, 2);
            WAIT(0);
        }
    }
    if (gameStoryKnown()) {
        bool ok = false;
        std::string status = flowText("", &ok);
        snprintf(d, sizeof(d), "%.150s", status.substr(0, status.find('\n')).c_str());
        check("story: flow status", ok && !status.empty(), d);
        // The flow exports. The script thread of a frame may not run the story program: a few frames are tried.
        VhFlow fl{}, stopped{}, started{};
        BOOL read = FALSE;
        for (int i = 0; i < 100 && !(read = getFlowState(&fl)); i++) WAIT(0);
        static uint32_t nodes[5000];
        int count = getFlowActiveNodes(nodes, static_cast<int>(std::size(nodes)));
        snprintf(d, sizeof(d), "read %d: running %d ticking %d busy %d active %d; getFlowActiveNodes %d, first %08X",
                 read, fl.running, fl.ticking, fl.busy, fl.activeNodes, count, count > 0 ? nodes[0] : 0);
        check("story: getFlowState and getFlowActiveNodes agree", read && count == fl.activeNodes && count > 0, d);
        // Stop and start only from free roam (running, ticking, no jump). StopFlow clears ticking too (seen in game
        // 2026-12-14), so setFlowRunning starts what it stopped itself; `flow start` puts the flow back if it doesn't.
        if (read && fl.running && fl.ticking && !fl.busy) {
            BOOL stop = FALSE, start = FALSE;
            for (int i = 0; i < 100 && !(stop = setFlowRunning(FALSE)); i++) WAIT(0);
            for (int i = 0; i < 100 && !getFlowState(&stopped); i++) WAIT(0);
            for (int i = 0; i < 100 && !(start = setFlowRunning(TRUE)); i++) WAIT(0);
            if (!start) flowText("start");
            for (int i = 0; i < 100 && !getFlowState(&started); i++) WAIT(0);
            snprintf(d, sizeof(d), "stop %d: running %d ticking %d; start %d: running %d ticking %d", stop,
                     stopped.running, stopped.ticking, start, started.running, started.ticking);
            check("story: setFlowRunning stops and starts the flow", stop && !stopped.running && start && started.running, d);
        } else {
            logLine("selftest: setFlowRunning not tried: the flow is not running, ticking and idle");
        }
    }
    // 0.8.0: saved positions, a landmark, the prop editor and its sets, performance parts. Each is put back after.
    {
        Entity mv = mover();
        Vector3 here = ENTITY::GET_ENTITY_COORDS(mv, FALSE);
        size_t places = g_places.size();
        savePlaceHere("Selftest spot");
        step(0, 5);
        WAIT(50);
        goToPlace(g_places.size() - 1);
        WAIT(50);
        Vector3 there = ENTITY::GET_ENTITY_COORDS(mv, FALSE);
        int bad = 0;
        std::vector<vm::Place> reread = vm::readPlaces(vm::Ini::parse(settingsText()), &bad);
        snprintf(d, sizeof(d), "%zu -> %zu positions, back at %.1f %.1f %.1f (saved %.1f %.1f %.1f), ini reads %zu, %d bad", places,
                 g_places.size(), there.x, there.y, there.z, here.x, here.y, here.z, reread.size(), bad);
        // 1.5 m: saved in a car that has just been spawned, it is still settling (1.1 m off under VIctory, 2026-12-12)
        check("saved position: named, gone to, in the ini", g_places.size() == places + 1 && std::fabs(there.z - here.z) < 1.5f &&
                  reread.size() == g_places.size() && reread.back().name == "Selftest spot", d);
        g_places.resize(places);
        const Landmark& lm = kLandmarks[0];
        teleportToward(vec(lm.x, lm.y, lm.z), lm.name);
        for (ULONGLONG end = GetTickCount64() + 10000; g_tp.phase == 1 && GetTickCount64() < end; WAIT(0)) tickWaypointTeleport();
        Vector3 at = ENTITY::GET_ENTITY_COORDS(mover(), FALSE);
        snprintf(d, sizeof(d), "%s: at %.1f %.1f %.1f, landmark %.1f %.1f %.1f, ground %d", lm.name, at.x, at.y, at.z, lm.x, lm.y, lm.z,
                 g_tp.landed);
        check("landmark teleport", g_tp.phase == 0 && std::fabs(at.x - lm.x) < 3.f && std::fabs(at.y - lm.y) < 3.f, d);
        teleport(mover(), here);
        WAIT(500);
        // The prop editor: a gurney spawned, moved up 1 m and turned 15 degrees, saved as a set, deleted, loaded again.
        const SpawnModel* gurney = findModel("prop_am_gurney_01a");
        size_t propsBefore = g_props.size();
        Entity pe = gurney ? spawnModel(SPAWN_OBJECT, *gurney) : Entity{};
        bool listed = g_props.size() == propsBefore + 1;
        g_sel = static_cast<int>(g_props.size()) - 1;
        int ms = g_moveStep, ts = g_turnStep;
        g_moveStep = 2, g_turnStep = 2;  // 1 m, 15 degrees
        Vector3 c0 = ENTITY::GET_ENTITY_COORDS(pe, FALSE), r0 = ENTITY::GET_ENTITY_ROTATION(pe, 2);
        moveProp(2, 1);
        turnProp(2, 1);
        WAIT(100);
        Vector3 c1 = ENTITY::GET_ENTITY_COORDS(pe, FALSE), r1 = ENTITY::GET_ENTITY_ROTATION(pe, 2);
        float turned = std::fmod((r1.z - r0.z) / kRad + 540.f, 360.f) - 180.f;
        snprintf(d, sizeof(d), "listed %d, z %.2f -> %.2f, yaw %.3f -> %.3f rad (turned %.1f deg)", listed, c0.z, c1.z, r0.z, r1.z, turned);
        check("prop editor: the spawned prop moves up 1 m and turns 15 degrees", listed && std::fabs(c1.z - c0.z - 1.f) < 0.1f &&
                  std::fabs(turned - 15.f) < 1.f, d);
        // Only the test prop goes in the set.
        std::vector<LiveProp> others(g_props.begin(), g_props.end() - (listed ? 1 : 0));
        if (listed) g_props.erase(g_props.begin(), g_props.end() - 1);
        bool setSaved = listed && saveSet("ViceMenu selftest");
        std::wstring file = setsDir() + L"\\ViceMenu selftest.txt";
        bool ok = false;
        std::string text = readFileText(file, &ok);
        if (listed) deleteProp(0);
        WAIT(100);
        bool gone = !ENTITY::DOES_ENTITY_EXIST(pe);
        int made = setSaved ? loadSet(file, "ViceMenu selftest") : 0;
        WAIT(100);
        Vector3 c2{}, r2{};
        if (!g_props.empty()) c2 = ENTITY::GET_ENTITY_COORDS(g_props.back().e, FALSE), r2 = ENTITY::GET_ENTITY_ROTATION(g_props.back().e, 2);
        snprintf(d, sizeof(d), "saved %d (%zu bytes), deleted %d, loaded %d at z %.2f yaw %.3f rad", setSaved, text.size(), gone, made, c2.z, r2.z);
        check("prop set: saved to a file, the prop deleted, loaded back where it was",
              setSaved && ok && gone && made == 1 && std::fabs(c2.z - c1.z) < 0.1f && std::fabs(r2.z - r1.z) < 0.02f, d);
        if (listed)
            while (!g_props.empty()) deleteProp(g_props.size() - 1);
        g_props = others;
        g_sel = -1;
        g_moveStep = ms, g_turnStep = ts;
        DeleteFileW(file.c_str());
        RemoveDirectoryW(setsDir().c_str());  // only if empty
        // Performance parts: added to the car as looks are; read back in the Garage section (gt::run).
        Vehicle car = myVehicle();
        if (car.valid()) applyPerf(0, 1);
        snprintf(d, sizeof(d), "in a vehicle %d, engine part 0x%08X added", car.valid(), kPerf[0].ids[1]);
        check("performance part added without a fault", car.valid(), d);
        g_dirtyPages = true;
        refreshPages();
    }
    // 0.7.0: Keys page, hotkeys, the update question, About. Each change is put back after.
    {
        auto iniOnDisk = [] {
            std::string s;
            if (FILE* f = _wfopen(besideMe(L"ViceMenu.ini").c_str(), L"rb")) {
                char buf[4096];
                for (size_t got; (got = fread(buf, 1, sizeof(buf), f)) > 0;) s.append(buf, got);
                fclose(f);
            }
            return s;
        };
        Bindings keep = g_bind;
        int answer = g_updateAnswer;
        bool god = S.god;
        // The keys the open menu keeps from the game, and NumLock as the menu sees it.
        std::string kept;
        for (int vk = 1; vk < 256; vk++)
            if (route(g_bind, vk, true).keepFromGame) kept += vkLabel(vk) + " ";
        snprintf(d, sizeof(d), "%.200s", kept.c_str());
        check("keys kept from the game while open", kept.find("Up ") != std::string::npos && kept.find("Enter ") != std::string::npos &&
                  kept.find("Backspace ") != std::string::npos, d);
        snprintf(d, sizeof(d), "NumLock %s (GetKeyState %d), hint %s", g_numLock ? "on" : "off", GetKeyState(VK_NUMLOCK) & 1,
                 numLockHint(g_bind, g_numLock) ? "shown" : "not shown");
        check("NumLock as the menu sees it", true, d);
        // Keys page: Up's second key set to I as the page does it, then written to the ini.
        g_capture = {true, K_UP, 1, "", "Up"};
        captureKey('I');
        saveSettings(true);
        std::string disk = iniOnDisk();
        snprintf(d, sizeof(d), "second Up key %s, ini %s up2=I", vkName(g_bind.key[K_UP][1]).c_str(),
                 disk.find("up2=I\n") != std::string::npos ? "has" : "lacks");
        check("keys page: a key set in game is written to the ini", g_bind.key[K_UP][1] == 'I' && disk.find("up2=I\n") != std::string::npos, d);
        // Hotkey: F13 for God mode (no layer uses it), pressed with the menu closed.
        g_capture = {true, K_NONE, 0, "God mode", "God mode"};
        captureKey(VK_F13);
        g_capture = {true, K_NONE, 0, "Repair and clean", "Repair and clean"};
        captureKey(VK_F13);  // refused: already God mode's
        bool refused = g_capture.active && !g_bind.hotkeyFor("Repair and clean");
        g_capture.active = false;
        g_open = false;
        S.god = false;
        g_hotPressed.push_back(VK_F13);
        handleInput();
        saveSettings(true);
        disk = iniOnDisk();
        snprintf(d, sizeof(d), "god %d after F13, F13 refused for a second item %d, ini %s F13=God mode", S.god, refused,
                 disk.find("F13=God mode\n") != std::string::npos ? "has" : "lacks");
        check("hotkey: F13 turns God mode on with the menu closed, saved, a taken key refused",
              S.god && refused && disk.find("F13=God mode\n") != std::string::npos, d);
        // The update question: shown at the first open when unanswered, answered No, then not shown again.
        g_updateAnswer = -1;
        g_asked = false;
        g_stack = {0};
        InterlockedIncrement(&g_pressed[K_OPEN]);
        handleInput();
        bool asked = g_open && g_stack.back() == ASK_P;
        answerUpdates(false);
        saveSettings(true);
        disk = iniOnDisk();
        g_open = false;
        InterlockedIncrement(&g_pressed[K_OPEN]);
        handleInput();
        bool askedTwice = g_stack.back() == ASK_P;
        snprintf(d, sizeof(d), "asked %d, answer %d, ini %s checkUpdates=0, asked again %d", asked, g_updateAnswer,
                 disk.find("checkUpdates=0\n") != std::string::npos ? "has" : "lacks", askedTwice);
        check("update question: asked once, the answer kept, checks off",
              asked && g_updateAnswer == 0 && !g_checkUpdates && !askedTwice && disk.find("checkUpdates=0\n") != std::string::npos, d);
        // Copy for bug report, selected on the About page as a key press would, then the clipboard read back. The text
        // the clipboard held before is put back.
        auto clip = [] {
            std::wstring w;
            if (OpenClipboard(nullptr)) {
                if (HANDLE h = GetClipboardData(CF_UNICODETEXT))
                    if (auto p = static_cast<const wchar_t*>(GlobalLock(h))) w = p, GlobalUnlock(h);
                CloseClipboard();
            }
            std::string s(w.size() * 3 + 1, '\0');
            s.resize(static_cast<size_t>(std::max(0, WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, &s[0], static_cast<int>(s.size()), nullptr, nullptr) - 1)));
            return s;
        };
        std::string before = clip();
        g_open = true;
        g_stack = {0, ABOUT_P};
        g_cursor[ABOUT_P] = static_cast<int>(g_pages[ABOUT_P].items.size()) - 1;
        bool onCopy = g_pages[ABOUT_P].items[g_cursor[ABOUT_P]].label == tr("Copy for bug report");
        InterlockedIncrement(&g_pressed[K_SELECT]);
        handleInput();
        std::string copied = clip();
        if (!before.empty()) copyText(before);
        g_open = false;
        for (size_t at; (at = copied.find("\r\n")) != std::string::npos;) copied.replace(at, 2, " / ");
        logLine(("selftest: clipboard after Copy for bug report: " + copied).c_str());
        snprintf(d, sizeof(d), "selected %d, %zu chars, starts \"%.20s\"", onCopy, copied.size(), copied.c_str());
        check("about: Copy for bug report puts the lines on the clipboard",
              onCopy && copied.rfind("ViceHook " + hookBuild() + " / Game build: ", 0) == 0 &&
                  copied.find("Natives bound: ") != std::string::npos &&
                  copied.find("Log: ") != std::string::npos,
              d);
        // About.
        auto about = aboutLines();
        std::string joined;
        for (auto& l : about) joined += l + " | ";
        snprintf(d, sizeof(d), "%.240s", joined.c_str());
        check("about page", getNativeCount() > 6000 && joined.find("unknown layer") == std::string::npos &&
                                  joined.find("Patterns: 7 of 7 engine patterns resolved") != std::string::npos,
              d);
        g_bind = keep;
        g_updateAnswer = answer;
        g_checkUpdates = answer == 1;
        S.god = god;
        g_open = false;
        g_stack = {0};
        g_dirtyPages = true;
        refreshPages();
        saveSettings(true);
    }
    // 0.9.0: a press made while an action runs doesn't run it again (#18); Change model there and back.
    {
        int runs = 0;
        int page = addPage({"selftest", {}});
        g_cursor.resize(g_pages.size(), 0);
        Item once;
        once.label = once.id = "selftest action";
        once.action = [&runs] { runs++, InterlockedIncrement(&g_pressed[K_SELECT]); };  // pressed again while it runs
        g_pages[page].items.push_back(once);
        g_open = true;
        g_stack = {0, page};
        InterlockedIncrement(&g_pressed[K_SELECT]);
        handleInput();
        handleInput();
        snprintf(d, sizeof(d), "ran %d time(s)", runs);
        check("a press made while an action runs doesn't run it again (#18)", runs == 1, d);
        g_stack = {0};
        g_open = false;
        g_rebuildAll = true;  // drops the test page, whatever was added after it
        refreshPages();
        // ViceMenu.ini written by something else (#17): the toggle it flips is read again, and the garage is kept.
        bool was = S.enterSpawned;
        size_t carsBefore = g_garage.size();
        saveSettings(true);
        std::string ini = settingsText();
        std::string flag = std::string("enterSpawned=") + (was ? "1" : "0") + "\n";
        size_t at = ini.find(flag);
        bool wrote = false;
        if (at != std::string::npos) {
            ini.replace(at, flag.size(), std::string("enterSpawned=") + (was ? "0" : "1") + "\n");
            if (FILE* f = _wfopen(besideMe(L"ViceMenu.ini").c_str(), L"wb")) {
                wrote = fwrite(ini.data(), 1, ini.size(), f) == ini.size();
                fclose(f);
            }
        }
        for (int i = 0; i < 8 && S.enterSpawned == was; i++, WAIT(100)) g_nextWatch = 0, watchSettings();
        snprintf(d, sizeof(d), "wrote %d, enterSpawned %d -> %d, garage %zu -> %zu", wrote, was, S.enterSpawned, carsBefore, g_garage.size());
        check("ViceMenu.ini changed on disk is read again, the garage kept (#17)", wrote && S.enterSpawned != was &&
                  g_garage.size() == carsBefore, d);
        S.enterSpawned = was;
        g_lastSaved.clear();  // written again from memory, whatever the step left in the file
        saveSettings(true);
        Vehicle car = myVehicle();
        leaveVehicleForTest();  // Change model wants the player on foot
        Ped own = me();
        uint64_t ownKey = modelKey(own);
        const SpawnModel* pm = findModel("a_f_m_aa_corporate_formal_mixed_high_00");
        bool changed = pm && changeModel(*pm);
        Ped as = me();
        snprintf(d, sizeof(d), "on foot %d, ped %016llx:%016llx model %016llx (want %016llx), own %016llx parked %d", !car.valid() ||
                 !myVehicle().valid(), (unsigned long long)as.a, (unsigned long long)as.b, (unsigned long long)modelKey(as),
                 (unsigned long long)(pm ? pm->key : 0), (unsigned long long)ownKey, sameEntity(g_ownPed, own));
        check("change model: the player is a new ped of the chosen model", changed && !sameEntity(as, own) && pm &&
                  modelKey(as) == pm->key && sameEntity(g_ownPed, own), d);
        logLine("selftest: picture change-model");
        for (ULONGLONG end = GetTickCount64() + 3000; GetTickCount64() < end; WAIT(0)) tickHeld();  // while it is taken
        bool returned = backToOwn();
        WAIT(100);
        snprintf(d, sizeof(d), "own again %d, model %016llx (own %016llx), the model's ped gone %d", sameEntity(me(), own),
                 (unsigned long long)modelKey(me()), (unsigned long long)ownKey, !ENTITY::DOES_ENTITY_EXIST(as));
        check("change model: back to the player's own character", returned && sameEntity(me(), own) && modelKey(me()) == ownKey &&
                  !ENTITY::DOES_ENTITY_EXIST(as), d);
        if (car.valid() && ENTITY::DOES_ENTITY_EXIST(car)) PED::SET_PED_INTO_VEHICLE(me(), car, -1), WAIT(500);  // painted below
    }
    g_open = true;
    g_stack = {0, PLAYER_P};
    logLine("selftest: menu open on the Player page for 60 s; paint 1 and the rims change every 8 s");
    constexpr int kRims = kLookSlots - 1;  // the last slot (spawnlist.py)
    ULONGLONG until = GetTickCount64() + 60000, nextPaint = GetTickCount64() + 8000;
    for (int k = 2; GetTickCount64() < until;) {
        if (GetTickCount64() >= nextPaint && myVehicle().valid()) {
            int rim = k * 61 % kLooks[kRims].count;  // spread over the list
            snprintf(d, sizeof(d), "selftest: paint 1 option %d, rims %s", k % kLooks[0].count + 1,
                     kLooks[kRims].names[rim]);
            applyLook(0, k % kLooks[0].count);
            applyLook(kRims, rim);
            logLine(d);
            k++, nextPaint += 8000;
        }
        tickHeld();
        draw();
        drawHud();
        WAIT(0);
    }
    // Each 0.6.0 page for 10 s, for pictures: the search for "banshee", the garage, the story page, then the main
    // page in Chinese (the language is put back after).
    struct Show { const char* what; std::vector<int> stack; std::function<void()> before; };
    bool numLock = g_numLock;
    std::vector<Show> shows = {
        // 0.7.0: the Keys page as it looks with NumLock off (the state is set here: no key may be pressed), and About.
        {"keys page, NumLock off", {0, KEYS_P}, [] { g_numLock = false; }},
        {"about page", {0, ABOUT_P}, [] { g_numLock = true; }},
        {"search \"banshee\"", {0, SPAWN_P, SEARCH_P}, [] { g_query = "banshee"; g_dirtyPages = g_queryChanged = true; }},
        {"garage", {0, VEHICLE_P, GARAGE_P}, nullptr},
        {"story", {0, STORY_P}, nullptr},
        {"saved positions", {0, TELEPORT_P, PLACES_P}, nullptr},
        {"landmarks", {0, TELEPORT_P, LANDMARKS_P}, nullptr},
        {"prop editor", {0, SPAWN_P, PROPS_P}, nullptr},
        {"performance parts", {0, VEHICLE_P, PERF_P}, nullptr},
        {"change model", {0, PLAYER_P, g_modelShelf}, nullptr},
        {"zh-CN main page", {0}, [] { g_langChoice = 2; g_rebuildAll = true; }},
    };
    int lang = g_langChoice;
    for (auto& sh : shows) {
        if (sh.before) sh.before();
        refreshPages();
        g_stack = sh.stack;
        snprintf(d, sizeof(d), "selftest: showing %s for 10 s", sh.what);
        logLine(d);
        const Page& pg = g_pages[g_stack.back()];  // what the page holds, for the log (pictures can't see the overlay)
        std::string rows = pg.title + " (" + std::to_string(pg.items.size()) + "):";
        for (size_t i = 0; i < pg.items.size() && i < 4; i++) rows += " | " + pg.items[i].label;
        logLine(("selftest: page " + rows).c_str());
        for (ULONGLONG end = GetTickCount64() + 10000; GetTickCount64() < end; WAIT(0)) {
            tickHeld();
            draw();
            drawHud();
        }
    }
    g_langChoice = lang;
    g_numLock = numLock;
    g_query.clear();
    g_rebuildAll = g_dirtyPages = true;
    refreshPages();
    g_stack = {0};
    g_open = false;
    selftestDone();
}

void scriptMain() {
    g_numLock = (GetKeyState(VK_NUMLOCK) & 1) != 0;
    recallPeds();
    loadSettings();
    pickLanguage();
    build();
    char hello[160];
    snprintf(hello, sizeof(hello), "ViceMenu ready on game build %u, %s; ViceMenu.ini: %d values not read", getGameVersion(),
             g_zh ? "zh-CN" : "English", g_iniBad);
    logLine(hello);
    if (selftestAsked()) selftest();
    uint32_t v = getHookVersion();
    notifyf("ViceHook %d.%d.%d loaded: %s (or RB + d-pad right) opens ViceMenu", v >> 16, (v >> 8) & 0xFF, v & 0xFF,
            keyLabel(K_OPEN).c_str());
    if (g_iniBad) notifyf("ViceMenu.ini: %d values not understood, left at their defaults", g_iniBad);
    if (g_checkUpdates) startUpdateCheck();
    g_lua.loadAll(besideMe(L"scripts"));
    bool restored = false;
    for (;;) {
        if (!restored && me().valid()) {
            applyRestored();
            restored = true;
        }
        if (g_luaReload) {
            g_luaReload = false;
            reloadLua();
        }
        readHookKeys();
        handleInput();
        g_lua.frame();
        tickHeld();
        tickUpdate();
        if (g_open) {
            draw();
            blockGameInput(VH_BLOCK_PAD_NAV | (searching() || naming() || g_capture.active ? VH_BLOCK_KEYBOARD : 0));
            for (int vk = 1; vk < 256; vk++)  // the menu's own keys (numpad, arrows, Enter, Backspace ...); not the rest
                if (route(g_bind, vk, true).keepFromGame) blockGameKey(vk);
        }
        for (int vk : g_menuDown) blockGameKey(vk);  // until let go, also after the menu closed
        drawHud();
        saveSettings(false);
        if (restored) watchSettings();
        guardSaves();
        WAIT(0);
    }
}

// The script under a ViceHook.dll that lacks some of ViceMenu's imports (DllMain logged which): no menu, Lua mods,
// update check or ini writes, only a toast at start and on each press of the open key. It calls only the exports
// DllMain checked, and showNotification where there is one (notifyText); loadSettings and pickLanguage only parse.
void oldHostMain() {
    loadSettings();  // the open key and the language
    pickLanguage();
    g_bind.hot.clear();  // hotkeys do nothing here (onKey would only queue them)
    uint32_t v = getHookVersion();
    for (;;) {  // two short lines: a toast's box is 0.30 of the window wide, and the log line has the rest
        notifyf("ViceHook %d.%d.%d can't run this ViceMenu: see ViceHook.log", v >> 16, (v >> 8) & 0xFF, v & 0xFF);
        notify("Get ViceHook from github.com/0x000NULL/vicehook/releases");
        while (!take(K_OPEN)) WAIT(0);
    }
}

// One ViceHook.log line: the ViceHook.dll ViceMenu bound to, found by an address in it (another copy may be loaded,
// or sit beside ViceMenu), and the exports it lacks.
void logLacks() {
    wchar_t path[MAX_PATH] = L"?";
    HMODULE host;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           reinterpret_cast<LPCWSTR>(&scriptRegister), &host))
        GetModuleFileNameW(host, path, MAX_PATH);
    uint32_t v = getHookVersion();
    char version[64];
    snprintf(version, sizeof(version), " (it reports ViceHook %u.%u.%u) lacks ", v >> 16, (v >> 8) & 0xFF, v & 0xFF);
    std::string line = "ViceMenu: " + narrow(path) + version;
    for (size_t i = 0; i < g_lackCount; i++) line += (i ? ", " : "") + std::string(g_lacks[i]);
    line += ": it is older than this ViceMenu, or another project's build, and a mod's installer may have replaced it. "
            "ViceMenu stays off: get ViceHook from github.com/0x000NULL/vicehook/releases";
    logLine(line.c_str());
}

// Binds every ViceHook.dll import now, so onDelayFail notes each one it lacks; false when no ViceHook.dll loads (the
// helper raises). The helper's reference to ViceHook.dll is never released, as ViceHook itself is never unloaded.
// No C++ objects here: __try can't share a function with them (C2712; ViceMenu builds with /EHsc).
// shortcut: when an ASI loader loads ViceMenu before ViceHook (the untested PC path), this loads ViceHook.dll inside
// DllMain, from the exe's folder (the helper's LoadLibraryEx gets no path), not ViceMenu's; give the helper a notify
// hook that loads it from beside ViceMenu.asi if a PC layout puts them apart.
bool bindViceHook() {
    __try {
        return SUCCEEDED(__HrLoadAllImportsForDll("ViceHook.dll"));  // spelled as in the import table: case-sensitive
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

}  // namespace

// The delay-load helper asks onDelayFail when an export is missing.
extern "C" const PfnDliHook __pfnDliFailureHook2 = onDelayFail;

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        if (!bindViceHook()) return FALSE;
        // What DllMain and oldHostMain call, which every ViceHook since 0.1.0 exports. A DLL without one of them isn't
        // ViceHook at all: call nothing, and the load fails.
        for (const char* f : {"scriptRegister", "scriptUnregister", "scriptWait", "keyboardHandlerRegister",
                              "keyboardHandlerUnregister", "logLine", "getHookVersion"})
            if (lacks(f)) return FALSE;
        g_bound = true;
        g_module = module;
        if (g_lackCount) logLacks();
        scriptRegister(module, g_lackCount ? oldHostMain : scriptMain);
        keyboardHandlerRegister(onKey);
    } else if (reason == DLL_PROCESS_DETACH && g_bound) {  // also sent after a failed attach, maybe with nothing bound
        scriptUnregister(module);
        keyboardHandlerUnregister(onKey);
    }
    return TRUE;
}
