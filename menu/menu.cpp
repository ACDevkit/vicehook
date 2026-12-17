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
#include <d3d12.h>
#include <winhttp.h>

#include <algorithm>
#include <atomic>
#include <shlobj.h>
#include <shellapi.h>
#include <bcrypt.h>

#include <atomic>
#include <cmath>
#include <limits>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <functional>
#include <iterator>
#include <deque>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "../sdk/inc/natives.h"
#include "landmarks.h"
#include "placelist.h"
#include "interiornames.h"
#include "interiorlabels.h"
#include "weatherlist.h"
#include "scenariolist.h"
#include "luahost.h"
#include "modlist.h"
#include "perflist.h"
#include "places.h"
#include "loadouts.h"
#include "hash64.h"
#include "profiles.h"
#include "settings.h"
#include "preview.h"
#include "spawnlist.h"
#include "storylist.h"
#include "help.h"
#include "theme.h"
#include "vh_builtins.h"
#include "vh_langs.h"
#include "weaponlist.h"

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "ole32.lib")

namespace {

// ---------------------------------------------------------------------------
// Languages: English, and each language file: lang/*.txt, built in (vh_langs.h), and ViceMenu-lang\*.txt beside
// ViceMenu.asi, read at start (a file there adds a language, or replaces a built-in one with its code). Keyed by the
// English text; a missing entry stays English. Log lines and the self-test stay English, so logs stay searchable.
// ---------------------------------------------------------------------------
std::vector<vm::Language> g_langs;
int g_langChoice;               // 0 auto (the Windows display language), 1 English, then g_langs[choice - 2]
const vm::Language* g_lang;     // the language in use; null for English

const char* tr(const char* en) {
    if (!g_lang) return en;
    auto it = g_lang->text.find(en);
    return it == g_lang->text.end() ? en : it->second.c_str();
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

// Automatic: the language whose code is Windows' display language (de-DE), else its first part (de); Chinese in
// Taiwan, Hong Kong and Macau is zh-TW.
void pickLanguage() {
    g_lang = nullptr;
    if (g_langChoice >= 2) {
        if (g_langChoice - 2 < static_cast<int>(g_langs.size())) g_lang = &g_langs[g_langChoice - 2];
        return;
    }
    if (g_langChoice != 0) return;
    wchar_t w[LOCALE_NAME_MAX_LENGTH] = L"";
    if (!LCIDToLocaleName(MAKELCID(GetUserDefaultUILanguage(), SORT_DEFAULT), w, LOCALE_NAME_MAX_LENGTH, 0)) return;
    std::string want;
    for (const wchar_t* p = w; *p; p++) want += static_cast<char>(*p < 128 ? *p : '?');
    const std::string primary = want.substr(0, want.find('-'));
    if (primary == "zh")
        want = want.find("TW") != std::string::npos || want.find("HK") != std::string::npos ||
                       want.find("MO") != std::string::npos || want.find("Hant") != std::string::npos
                   ? "zh-TW"
                   : "zh-CN";
    for (auto& l : g_langs)
        if (_stricmp(l.code.c_str(), want.c_str()) == 0) return void(g_lang = &l);
    for (auto& l : g_langs)
        if (_stricmp(l.code.substr(0, l.code.find('-')).c_str(), primary.c_str()) == 0) return void(g_lang = &l);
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

namespace water { bool calmWater(Vector3 at, float* h); }
// The ground under AT. The native writes the height on every return it makes; when it faults (ViceHook catches it) the
// height stays NaN, and FAULTED says so. Three faults in a row and ViceHook stops calling it for the session, so the
// callers stop at two (2026-12-16: it faulted in game at a county's point although collision read as loaded).
bool groundZ(Vector3 at, float* z, bool* faulted = nullptr) {
    // 16-byte aligned: the game writes through these with aligned stores, and a 4-byte aligned buffer faulted in some
    // builds and not others, as the stack layout moved (2026-12-16)
    alignas(16) float normal[4] = {};
    alignas(16) float found = std::numeric_limits<float>::quiet_NaN();
    at.z = 1000.f;
    // The native writes through plain pointers (float*, vector*).
    const bool ok = MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(at, reinterpret_cast<Any>(&found), reinterpret_cast<Any>(normal)) != FALSE;
    if (faulted) *faulted = !ok && std::isnan(found);
    if (!ok) return false;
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
    int weather;
    bool holdWeather;
    bool thermalVision, nightVision;
    int traffic = 4, peds = 4;  // index into kDensity; 4 = 1.0 (normal)
    bool noCops, noTrains, noBoats;
    bool showCoords, showSpeed;
    int accent = 0, layout = 0;  // Misc: the accent preset and the layout (theme.h); ViceMenu.theme wins over both
    int savedWanted = -1;
    int wanted;  // choice for "Set wanted level"
    bool superJump, explosiveAmmo, oneShot;
    bool focus;  // M15: unlimited focus
    int regen;   // M15: health regeneration, an index into kRegen
    bool walkOnWater;
    int power;   // index into kPower; 0 = normal
    bool fly, autoDrive;  // M17: the vehicle flies where the camera points; the game drives it
    int gunMode;          // M16: what a shot does to what the player aims at, an index into kGunModes
    bool fleePeds;
    int gravity; // SET_GRAVITY_LEVEL 0..3
    bool enterSpawned = true;
    int look[std::size(kLooks)];  // option per looks slot
} S;

const float kRates[] = {1.25f, 1.5f, 2.0f, 2.5f, 3.0f};
const float kDensity[] = {0.0f, 0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f};
const float kPower[] = {1.0f, 2.0f, 5.0f, 10.0f, 25.0f, 50.0f};
const char* kGravity[] = {"Normal", "Low", "Very low", "None"};
const float kRain[] = {0.0f, 0.25f, 0.5f, 1.0f};
const float kWind[] = {0.0f, 3.0f, 8.0f, 12.0f};
const float kWaves[] = {0.0f, 0.5f, 1.0f, 2.0f, 3.0f};
int g_rain, g_wind, g_waves = 2;
const char* kWeathers[] = {"sunny", "am_clear", "highpressure", "am_mixed", "fog", "am_fog", "am_heavyrain",
                           "am_thunder_storm", "am_thunder_lightning_au", "am_tropical_storm", "hurricane"};
const char* kWeatherNames[] = {"Sunny", "Clear", "High pressure", "Mixed", "Fog", "Heavy fog", "Heavy rain",
                               "Thunderstorm", "Lightning", "Tropical storm", "Hurricane"};

std::vector<vm::Loadout> g_loadouts;  // Weapons > Loadouts: [loadouts] in ViceMenu.ini, in the order saved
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
std::vector<std::string> g_favItems;  // favourite options, by their English names (the ids hotkeys use)
bool g_dirtyPages;  // search, favourites, recent, garage: built again at the next input pass
constexpr size_t kMaxFavs = 100, kMaxRecent = 20, kMaxGarage = 200, kMaxFavItems = 50, kMaxLooks = 200;
constexpr int kLookSlots = static_cast<int>(std::size(kLooks));
struct GarageCar {
    uint64_t key;
    int look[kLookSlots];          // option per slot, -1 = not set here
    std::vector<uint32_t> parts;   // every part it had (getVehicleParts), put back with addVehiclePart
};
std::vector<GarageCar> g_garage;
std::vector<uint64_t> g_savedLooks;  // Change model's saved looks: ped model keys, newest first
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

// Switch to the other lead, as the game's own lead switch does (CHANGE_PLAYER_PED, switchTo below).
bool switchTo(Ped p);
Ped g_ownPedFwd();
bool switchCharacter() {
    Ped o = otherCharacter();
    if (!o.valid() || !ENTITY::DOES_ENTITY_EXIST(o)) return notify("The other character is not available"), false;
    if (myVehicle().valid()) return notify("Get out of the vehicle first"), false;
    if (g_ownPedFwd().valid()) return notify("Go back to your own character first"), false;
    Vector3 at = ENTITY::GET_ENTITY_COORDS(o, FALSE);
    if (at.z < -100.f || at.z > 3000.f) teleport(o, ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me(), vec(0, 2.5f, 0)));
    if (!switchTo(o)) return notify("The game would not switch you"), false;
    notify("You are the other character now");
    return true;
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
    ULONGLONG loadedAt;  // when collision first read as loaded around the player, 0 while it doesn't
    int faults;          // ground probes of this teleport that faulted
} g_tp;

float holdZ(Vector3 d) { return std::max(150.f, d.z + 50.f); }  // above most ground; inside a hill is fine, held

// Where the player was before each teleport of the menu's own (Teleport > Places > Back to where I was), newest last.
std::vector<Vector3> g_undo;
void rememberSpot() {
    g_undo.push_back(ENTITY::GET_ENTITY_COORDS(mover(), FALSE));
    if (g_undo.size() > 20) g_undo.erase(g_undo.begin());
}

void teleportToward(Vector3 dest, const char* label = nullptr, DWORD waitMs = 8000) {
    rememberSpot();
    g_tp.label = label;
    g_tp.dest = dest;
    g_tp.phase = 1;
    g_tp.landed = false;
    g_tp.until = GetTickCount64() + waitMs;
    g_tp.loadedAt = 0;
    g_tp.faults = 0;
    // One probe where the player stands, on loaded ground: a probe that returns ends any run of faults ViceHook counts
    float here;
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(mover(), FALSE);
    if (ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(mover())) groundZ(at, &here);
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
    // Collision must read as loaded for half a second before the ground is asked: right after a hop it can still
    // speak for the old spot. After two faults this teleport stops asking.
    const bool loaded = ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(e) != FALSE;
    const ULONGLONG now = GetTickCount64();
    g_tp.loadedAt = loaded ? (g_tp.loadedAt ? g_tp.loadedAt : now) : 0;
    bool faulted = false;
    const bool got = loaded && now - g_tp.loadedAt >= 500 && g_tp.faults < 2 && groundZ(d, &z, &faulted);
    if (faulted) {
        char l[128];
        snprintf(l, sizeof(l), "ViceMenu: the ground probe faulted at %.0f %.0f (%d for this teleport)", d.x, d.y, ++g_tp.faults);
        logLine(l);
    }
    if (got) {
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
        } else if (float w; water::calmWater(vec(d.x, d.y, holdZ(d)), &w)) {
            teleport(e, vec(d.x, d.y, w + 1.0f));
            if (g_tp.label) notifyf("At %s (no ground found: on the water)", g_tp.label);
            else notify("No ground found: on the water");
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
Ped g_ownPedFwd() { return g_ownPed; }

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

uint64_t g_modelAgain;                 // #72: the model a save took the player out of (modelAfterSave)
Ped g_againOwn;                        // the own ped that Back gave: another one (a load, a mission) cancels it
ULONGLONG g_againSince, g_quietSince;  // when no save was held any more; when the game last stopped saving
bool g_againSaw;                       // a save was seen running since none was held

bool backToOwn() {
    g_modelAgain = 0;  // Back by hand: they stay themselves (guardSaves sets it again after its own Back)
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

// The ped the player aims at, else the nearest other ped within 30 m: GET_CLOSEST_PED writes it through its pointer.
Ped nearestPed() {
    Ped p = me();
    alignas(16) Ped t{};  // the game writes through these with aligned stores: see groundZ
    if (PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(PLAYER::GET_PLAYER_INDEX(), reinterpret_cast<Any>(&t)) && t.valid() &&
        ENTITY::IS_ENTITY_A_PED(t) && t != p)
        return t;
    // The own character, parked where the player became another model, would be the nearest: out of the way meanwhile
    const bool parked = g_ownPed.valid() && g_ownPed != p && ENTITY::DOES_ENTITY_EXIST(g_ownPed);
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(p, FALSE), ownAt = parked ? ENTITY::GET_ENTITY_COORDS(g_ownPed, FALSE) : at;
    if (parked) ENTITY::SET_ENTITY_COORDS_NO_OFFSET(g_ownPed, vec(ownAt.x, ownAt.y, ownAt.z - 200.f), FALSE, FALSE, FALSE, 0.f);
    alignas(16) uint64_t out[2] = {};
    BOOL found = PED::GET_CLOSEST_PED(at, 30.f, TRUE, TRUE, reinterpret_cast<Any>(out), FALSE, FALSE, FALSE, FALSE);
    if (parked) ENTITY::SET_ENTITY_COORDS_NO_OFFSET(g_ownPed, ownAt, FALSE, FALSE, FALSE, 0.f);
    if (!found) return Ped{};
    Ped c{out[0], out[1]};
    return c.valid() && c != p && c != g_ownPed && ENTITY::DOES_ENTITY_EXIST(c) ? c : Ped{};
}

// Play as the nearest NPC: the player moves into that ped itself, with its own look. Back to my own character deletes
// it as it deletes a model's ped, as Change model does.
bool playAs(Ped t) {
    if (myVehicle().valid()) return notify("Get out of the vehicle first"), false;
    if (!t.valid()) return notify("No one near you: aim at someone or go closer"), false;
    holdGameSaves(kSaveHoldMs);
    g_holdingSaves = true;
    if (gameSaving()) return notify("The game is saving: try again in a moment"), false;
    forgetIfReplaced();
    Ped cur = me();
    TASK::CLEAR_PED_TASKS_IMMEDIATELY(t, FALSE, TRUE);
    if (!switchTo(t)) return notify("The game would not let you be that ped"), false;
    park(cur, true);
    if (!g_ownPed.valid()) g_ownPed = cur;
    else deletePed(cur);
    g_modelPed = t;
    rememberPeds();
    notify("You are now the nearest NPC");
    return true;
}

// Wear the nearest NPC's look: a new ped of that NPC's model, as Change model makes one.
bool wearLook(Ped t) {
    if (!t.valid()) return notify("No one near you: aim at someone or go closer"), false;
    int kind = -1;
    const uint64_t key = modelKey(t);
    const SpawnModel* m = findByKey(key, &kind);
    static std::string name;
    name = m ? m->name : vm::hex64(key);
    return changeModel(SpawnModel{name.c_str(), key});
}

// Animal abilities, for the animal the player is. TASK_JUMP does nothing on an animal the player controls and neither
// does SET_ENTITY_VELOCITY (tried in game 2026-12-16), so the jump is a hop the menu makes: unfrozen, then lifted.
void animalJump() {
    Ped a = me();
    ENTITY::FREEZE_ENTITY_POSITION(a, FALSE);
    teleport(a, ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(a, vec(0, 1.f, 1.6f)));
}
// A bite (40 health) on a ped within 3 m; one further off gets the game's own animal charge first.
bool animalAttack(Ped t) {
    if (!t.valid()) return notify("No one near you: aim at someone or go closer"), false;
    Ped a = me();
    Vector3 p = ENTITY::GET_ENTITY_COORDS(a, FALSE), q = ENTITY::GET_ENTITY_COORDS(t, FALSE);
    if ((p.x - q.x) * (p.x - q.x) + (p.y - q.y) * (p.y - q.y) + (p.z - q.z) * (p.z - q.z) > 9.f) {
        TASK::TASK_COMBAT_ANIMAL_CHARGE_PED(a, t, 0, TRUE);
        return notify("Too far to bite: get within 3 m"), false;
    }
    const int hp = ENTITY::GET_ENTITY_HEALTH(t);
    ENTITY::SET_ENTITY_HEALTH(t, hp > 40 ? hp - 40 : 0, a, FALSE, FALSE);
    return true;
}
bool animalFly() {
    Ped p = me();
    if (!ENTITY::_GET_IS_BIRD(p)) return notify("Only birds fly"), false;
    TASK::TASK_FLY_TO_COORD(p, 1.f, ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(p, vec(0, 60, 25)), TRUE, FALSE);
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
    uint64_t key = modelKey(g_modelPed);
    if (backToOwn()) {
        notify("The game is saving: you are your own character until it's done");
        g_modelAgain = key;
        g_againOwn = me();
        g_againSince = g_quietSince = 0;
        g_againSaw = false;
    }
    return waiting;
}

// #72: once the save guardSaves went Back for is written, the same model again. Waits until no save is held, then for
// one seen running to end (2 s quiet), or 15 s with none seen (the game refused it, and ViceHook dropped it).
// shortcut: forgotten on a plugin reload (Insert) in between; keep it in VICEMENU_CHANGED_MODEL if that matters.
void modelAfterSave() {
    if (!g_modelAgain) return;
    if (g_ownPed.valid() || !sameEntity(me(), g_againOwn)) {  // a model chosen by hand, or the game gave another ped
        g_modelAgain = 0;
        return;
    }
    // Still ViceMenu's hold (Change model is in use until this ends), so releasing it here takes no plugin's hold.
    uint32_t held = holdGameSaves(0);
    ULONGLONG now = GetTickCount64();
    if (held && held != 0xFFFFFFFFu) {
        g_againSince = g_quietSince = 0;
        g_againSaw = false;
        return;
    }
    if (!g_againSince) g_againSince = now;
    if (gameSaving()) {
        g_againSaw = true;
        g_quietSince = 0;
        return;
    }
    if (!g_quietSince) g_quietSince = now;
    if (!(g_againSaw ? now - g_quietSince >= 2000 : now - g_againSince >= 15000)) return;
    if (myVehicle().valid() || PED::IS_PED_DEAD_OR_DYING(me(), TRUE)) return;  // Change model wants them on foot
    int kind = -1;
    const SpawnModel* m = findByKey(g_modelAgain, &kind);
    g_modelAgain = 0;
    logLine("ViceMenu: the save is done: the model again");
    if (m && kind == SPAWN_PED) changeModel(*m);
}

void saveVehicle() {
    Vehicle v = myVehicle();
    if (!v.valid()) return notify("Get in a vehicle first");
    int kind = -1;
    uint64_t key = modelKey(v);
    const SpawnModel* m = findByKey(key, &kind);
    if (!m || kind != SPAWN_VEHICLE) return notify("This vehicle is not in the spawn list, so it can't be saved");
    if (g_garage.size() >= kMaxGarage) return notifyf("The garage is full (%d): forget one first", int(kMaxGarage));
    GarageCar c{key, {}, {}};
    for (int i = 0; i < kLookSlots; i++) c.look[i] = sameEntity(v, g_lookVeh) ? g_lookSet[i] : -1;
    c.parts.resize(512);
    int n = getVehicleParts(v, c.parts.data(), static_cast<int>(c.parts.size()));
    if (n > static_cast<int>(c.parts.size())) c.parts.resize(n), n = getVehicleParts(v, c.parts.data(), n);
    c.parts.resize(n > 0 && n <= static_cast<int>(c.parts.size()) ? n : 0);
    g_garage.push_back(c);
    notifyf("Saved %s with %d parts", m->name, static_cast<int>(c.parts.size()));
}

Entity spawnSaved(const GarageCar& c) {
    int kind = -1;
    const SpawnModel* m = findByKey(c.key, &kind);
    if (!m) return Entity{};
    Entity e = spawnModel(SPAWN_VEHICLE, *m);
    if (!e.valid()) return e;
    for (int i = 0; i < kLookSlots; i++)
        if (c.look[i] >= 0 && c.look[i] < kLooks[i].count) addLook(e, i, c.look[i]);
    for (uint32_t part : c.parts) addVehiclePart(e, part);  // every part it had when saved
    noteVehicle(e);
    std::copy(std::begin(c.look), std::end(c.look), std::begin(g_lookSet));
    return e;
}

// M15. Health regeneration: the game's multiplier for the player (the menu keeps it; Normal is 1).
const float kRegen[] = {1.f, 0.f, 2.f, 5.f, 10.f};
const char* kRegenNames[] = {"Normal", "Off", "x2", "x5", "x10"};
// The game gives the player no health back by itself on this build: none in 15 s from 105, 120 or 150 of 170, with the
// player's or the ped's multiplier at x10 (2026-12-17). So x2, x5 and x10 are the menu's own: that many health points
// a second, while alive. The game's multiplier is still set, for a build where it works.
int g_regenNow = -1;  // the choice in force: setRegen's, else the saved one
float g_regenCarry = 0.f;
ULONGLONG g_lastRegen = 0;
void setRegen(int i) {
    g_regenNow = i;
    PLAYER::SET_PLAYER_HEALTH_RECHARGE_MULTIPLIER(PLAYER::GET_PLAYER_INDEX(), kRegen[i]);
}
void tickRegen() {
    const ULONGLONG now = GetTickCount64();
    const float dt = g_lastRegen ? (now - g_lastRegen) / 1000.f : 0.f;
    g_lastRegen = now;
    const int i = g_regenNow >= 0 ? g_regenNow : S.regen;
    const Ped p = me();
    if (i < 2 || !p.valid() || ENTITY::IS_ENTITY_DEAD(p)) return void(g_regenCarry = 0.f);
    const int h = ENTITY::GET_ENTITY_HEALTH(p), max = ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE);
    if (h >= max) return void(g_regenCarry = 0.f);
    g_regenCarry += kRegen[i] * std::min(dt, 0.5f);
    if (g_regenCarry >= 1.f) {
        const int add = static_cast<int>(g_regenCarry);
        g_regenCarry -= add;
        ENTITY::SET_ENTITY_HEALTH(p, std::min(max, h + add), Ped{}, FALSE, FALSE);
    }
}
// Focus: the leads' special ability 0 (read 11 of 100 in game at the start of a save); charged to full.
void fillFocus() { PLAYER::VI_CHARGE_SPECIAL_ABILITY(me(), 0, 100.f, TRUE, FALSE); }
float focusAmount() { return PLAYER::VI_GET_PLAYER_SPECIAL_ABILITY_AMOUNT(me(), 0); }

// Story cash is an inventory item, currency_cash, not a ped value; the wallet is the player's own inventory's.
// The game keeps a copy of each amount in its stats (the save editor's research/pso/findings/money.md). A stat id is two
// 64-bit cells, the stat's hash and its scope: Jason 25350e5c, Lucia b3634b85 (read in game 2026-12-17; the other
// layouts tried are not valid ids). The stash is a stack in inventory 0xC0000002 too, but that inventory's count of
// the item reads 0, so the stat is used.
const uint32_t kJason = 0x25350e5c, kLucia = 0xb3634b85;
int64_t statInt(uint32_t stat, uint32_t scope, bool* ok = nullptr) {
    alignas(16) uint64_t id[4] = {stat, scope};
    alignas(16) int64_t out[2] = {};
    const bool got = STATS::STAT_ID_GET_INT(reinterpret_cast<Any>(id), reinterpret_cast<Any>(out)) != FALSE;
    if (ok) *ok = got;
    return got ? static_cast<int32_t>(out[0]) : 0;
}
int64_t stashBalance() { return statInt(0xb2b08393, kJason); }     // Jason's home stash
int64_t checkingBalance() { return statInt(0xf910bc27, kLucia); }  // BuckMe checking
int64_t savingsBalance() { return statInt(0x76ec53b8, kLucia); }   // Family Savings
// Jason and Lucia's relationship, the game's "Running on Empty (1/4)" to "Hot Together (4/4)": the native the story
// reads for it at Protective Custody's deal (the save editor's research/pso/findings/wf2.md)
int relationshipLevel() { return static_cast<int>(PLAYER::_0x1042FF45EADB37E1()); }
int64_t cashBalance() {
    int inv = INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED(me());
    return INVENTORY::_INVENTORY_GET_INVENTORY_ITEM_COUNT_WITH_ITEMID(inv, 0x7C407083, TRUE);
}

// Set at once and kept: the setter's path with both flags (tried in game 2026-12-16: with only the first flag, most
// types did not take).
void setWeatherName(const char* name) { MISC::SET_WEATHER_TYPE(joaat(name), TRUE, TRUE, TRUE, 0.0f, TRUE, FALSE); }
void setWeather(int i) { setWeatherName(kWeathers[i]); }

template <class F> F* hookProc(const char* name);  // below


// Thermal vision: a native with no name in the native list, found as the setter of what GET_USINGSEETHROUGH reads
// (game+0x3C236B0 in 1.0.2.1, called by one native's handler). Night vision's setter (0x2F40D851A5AE175E) starts an
// effect stack, 0xBA6F5E18, that is not in the game's animpostfx_stacks: on 1.0.2.1 it shows nothing, so it is left out.
// Night vision: the game's own night-vision look, its time-cycle preset EquipmentNightVision (the setter of the
// effect that GET_USINGNIGHTVISION reads starts an effect this build's data doesn't have).
void setNightVision(bool on) {
    if (on) GRAPHICS::SET_TRANSITION_TIMECYCLE_MODIFIER(static_cast<int>(joaat("EquipmentNightVision")), 0.f);
    else GRAPHICS::CLEAR_TIMECYCLE_MODIFIER();
}
void setThermalVision(bool on) { vh::invoke<void>(0xC9A1158E603136A2ull, on ? TRUE : FALSE); }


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
// M16: gun modes, what a shot does to what the player aims at. Never the player itself.
const char* kGunModes[] = {"Normal", "Delete", "Push", "Freeze", "Set on fire", "Teleport to"};
bool applyGunMode(int mode, Entity target) {
    if (!target.valid() || !ENTITY::DOES_ENTITY_EXIST(target) || sameEntity(target, me()) || sameEntity(target, myVehicle())) return false;
    switch (mode) {
    case 1: {
        alignas(16) Entity t = target;
        ENTITY::SET_ENTITY_AS_MISSION_ENTITY(t, TRUE, TRUE);
        ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&t));
        return true;
    }
    case 2: {
        const Vector3 r = CAM::GET_GAMEPLAY_CAM_ROT(2);
        const float pitch = r.x * 0.0174533f, yaw = r.z * 0.0174533f;
        // a car took the push a ped takes and moved under a metre (M29 run, 2026-12-17): four times as hard for one
        const float k = ENTITY::IS_ENTITY_A_VEHICLE(target) ? 240.f : 60.f;
        const Vector3 f = vec(-std::sin(yaw) * std::cos(pitch) * k, std::cos(yaw) * std::cos(pitch) * k, k / 4.f + std::sin(pitch) * k);
        ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(target, 1, f, FALSE, FALSE, TRUE, FALSE);
        return true;
    }
    case 3: ENTITY::FREEZE_ENTITY_POSITION(target, TRUE); return true;
    case 4: FIRE::START_ENTITY_FIRE(target, 1.f, 0, 0); return true;
    case 5: {
        const Vector3 at = ENTITY::GET_ENTITY_COORDS(target, FALSE);
        teleport(mover(), vec(at.x, at.y, at.z + 2.f));
        return true;
    }
    }
    return false;
}

void tickAimedShots(Ped p) {
    if (!PED::IS_PED_SHOOTING(p)) return;
    alignas(16) Entity target;
    if (!PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(PLAYER::GET_PLAYER_INDEX(), reinterpret_cast<Any>(&target)) ||
        !target.valid())
        return;
    if (S.oneShot && ENTITY::IS_ENTITY_A_PED(target)) ENTITY::SET_ENTITY_HEALTH(target, 0, p, FALSE, FALSE);
    if (S.explosiveAmmo) FIRE::ADD_EXPLOSION(ENTITY::GET_ENTITY_COORDS(target, FALSE), 2, 1.0f, TRUE, FALSE, 0.5f);
    if (S.gunMode) applyGunMode(S.gunMode, target);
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
    alignas(16) uint64_t buf[2] = {};  // aligned, as groundZ's buffers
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

// M17: a flying vehicle. No gravity; W goes the way the camera points (S back), nothing held keeps it where it is.
Vehicle g_flying;
void tickFly() {
    const Vehicle v = myVehicle();
    if (g_flying.valid() && (!S.fly || !sameEntity(v, g_flying))) {  // off, or out of it: gravity back
        if (ENTITY::DOES_ENTITY_EXIST(g_flying)) VEHICLE::SET_VEHICLE_GRAVITY(g_flying, TRUE);
        g_flying = Vehicle{};
    }
    if (!S.fly || !v.valid()) return;
    g_flying = v;
    VEHICLE::SET_VEHICLE_GRAVITY(v, FALSE);
    const Vector3 r = CAM::GET_GAMEPLAY_CAM_ROT(2);
    const float pitch = r.x * 0.0174533f, yaw = r.z * 0.0174533f;
    const Vector3 dir = vec(-std::sin(yaw) * std::cos(pitch), std::cos(yaw) * std::cos(pitch), std::sin(pitch));
    const float speed = keyDown('W') ? 40.f : keyDown('S') ? -15.f : 0.f;
    ENTITY::SET_ENTITY_VELOCITY(v, vec(dir.x * speed, dir.y * speed, dir.z * speed));
}

// M17: the game drives the player's vehicle: around (wander) or to the waypoint.
// Siren: off, lights only, or lights and sound. SET_VEHICLE_SIREN has no name in the native list: it is the (vehicle,
// bool) native 1B9107B9A2DDFF65, found between SET_VEHICLE_SHOOT_AT_TARGET and SET_VEHICLE_STAYS_FROZEN_WHEN_CLEANED_UP in
// the game's handler order, and the one of the five there that turned a car's siren on in game (2026-12-17).
const char* kSirenNames[] = {"Off", "Lights only", "Lights and sound"};
int g_siren = 0;
bool setSiren(int stage) {
    const Vehicle v = myVehicle();
    if (!v.valid()) return notify("Get in a vehicle first"), false;
    VEHICLE::_0x1B9107B9A2DDFF65(v, stage > 0);
    VEHICLE::SET_VEHICLE_HAS_MUTED_SIRENS(v, stage == 1);
    return true;
}

bool autoDrive(bool on) {
    const Vehicle v = myVehicle();
    if (!on) return TASK::CLEAR_PED_TASKS(me(), TRUE, FALSE), true;
    if (!v.valid()) return notify("Get in a vehicle first"), false;
    TASK::TASK_VEHICLE_DRIVE_WANDER(me(), v, 20.f, 786603, FALSE);  // GTA V's usual style: obey lights, avoid cars
    TASK::SET_DRIVE_TASK_CRUISE_SPEED(me(), 20.f);
    return true;
}
bool driveToWaypoint() {
    const Vehicle v = myVehicle();
    if (!v.valid()) return notify("Get in a vehicle first"), false;
    if (!HUD::IS_WAYPOINT_ACTIVE()) return notify("No waypoint set"), false;
    TASK::TASK_VEHICLE_DRIVE_TO_COORD(me(), v, MAP::_GET_WAYPOINT_COORDS(), 25.f, 0, 0, 0, 10.f, -1.f);
    notify("Driving to the waypoint");
    return true;
}

void tickHeld() {
    Ped p = me();
    if (!p.valid()) return;
    ULONGLONG now = GetTickCount64();
    // Every frame.
    tickRegen();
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
    if (S.neverWanted) {
        PLAYER::CLEAR_PLAYER_WANTED_LEVEL(p);
        PLAYER::_SET_DISABLE_PLAYER_WANTED_LEVEL(p, TRUE);
    }
    if (S.fleePeds) PLAYER::SET_ALL_RANDOM_PEDS_FLEE_THIS_FRAME(p);
    if (S.superJump) tickSuperJump(p);
    water::tick(p, S.walkOnWater);
    if (S.explosiveAmmo || S.oneShot || S.gunMode) tickAimedShots(p);
    if (S.power) {
        Vehicle v = myVehicle();
        if (v.valid()) VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(v, kPower[S.power]);
    }
    tickFly();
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
    if (S.focus && PLAYER::VI_GET_PLAYER_SPECIAL_ABILITY_AMOUNT(p, 0) < 100.f) fillFocus();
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
std::string narrow(const std::wstring& w);

// An export newer than ViceHook 0.10.0, from the ViceHook.dll ViceMenu bound to, or null. Imported, one a
// ViceHook.dll lacks would turn the whole menu off (DllMain).
template <class F>
F* hookProc(const char* name) {
    HMODULE host = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&scriptRegister), &host);
    return host ? reinterpret_cast<F*>(GetProcAddress(host, name)) : nullptr;
}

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
    // vh.draw. Line, polygon and fonts are ViceHook 0.11.0's: under an older ViceHook.dll they draw nothing.
    void drawRect(float x, float y, float w, float h, uint32_t rgba) override { ::drawRect(x, y, w, h, rgba); }
    void drawLine(float x1, float y1, float x2, float y2, float width, uint32_t rgba) override {
        static auto fn = hookProc<decltype(::drawLine)>("drawLine");
        if (fn) fn(x1, y1, x2, y2, width, rgba);
    }
    void drawPoly(const float* xy, int n, uint32_t rgba) override {
        static auto fn = hookProc<decltype(::drawPoly)>("drawPoly");
        if (fn) fn(xy, n, rgba);
    }
    void drawText(const std::string& s, float x, float y, float size, uint32_t rgba, int align, int font) override {
        static auto fn = hookProc<decltype(::drawTextFont)>("drawTextFont");
        if (font == 0) ::drawText(s.c_str(), x, y, size, rgba, align);
        else if (fn) fn(s.c_str(), x, y, size, rgba, align, font);
    }
    void drawImage(int id, float x, float y, float w, float h, float opacity) override {
        ::drawImage(id, x, y, w, h, opacity);
    }
    float textWidth(const std::string& s, float size) override { return getTextWidth(s.c_str(), size); }
    int texture(const std::wstring& path) override {
        if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) return -1;  // createTexture logs a missing file
        return createTexture(narrow(path).c_str());
    }
    bool pad(VhPad* out) override { return getPadState(out) != FALSE; }
    // The cursor over the game's window, while it is in front.
    bool mouse(float* x, float* y, bool* inside, int* buttons) override {
        VhMouse m{};
        m.size = sizeof(m);
        if (!getMouseState(&m)) return false;  // its buttons count clicks kept from the game too
        *x = m.x, *y = m.y, *inside = m.inside != FALSE, *buttons = static_cast<int>(m.buttons);
        return true;
    }
    void block(uint32_t what, int vk) override { what ? blockGameInput(what) : blockGameKey(vk); }
    int markerAdd(Vector3 p, uint32_t s) override { return mapMarkerAdd(p, s); }
    int markerAddFor(Entity e, uint32_t s) override { return mapMarkerAddForEntity(e, s); }
    bool markerMove(int id, Vector3 p) override { return mapMarkerMove(id, p) != FALSE; }
    bool markerRemove(int id) override { return mapMarkerRemove(id) != FALSE; }
    bool markerName(int id, uint32_t label) override { return mapMarkerName(id, label) != FALSE; }
    bool phoneAdd(uint32_t id, uint64_t icon) override { return phoneAppAdd(id, icon) != FALSE; }
    bool phoneRemove(uint32_t id) override { return phoneAppRemove(id) != FALSE; }
    int phoneShown(uint32_t id) override { return phoneAppShown(id); }
    bool flowState(VhFlow* f) override { return getFlowState(f) != FALSE; }
    int flowActive(std::vector<uint32_t>* ids) override {
        ids->resize(512);
        const int n = getFlowActiveNodes(ids->data(), 512);
        ids->resize(static_cast<size_t>(std::clamp(n, 0, 512)));
        return n;
    }
    int flowRun(const std::string& line, std::string* out) override {
        std::string buf(8192, '\0');
        const int ok = ::flowRun(line.c_str(), buf.data(), static_cast<int>(buf.size()));
        buf.resize(strlen(buf.c_str()));
        *out = buf;
        return ok;
    }
    uint32_t holdSaves(uint32_t ms) override { return holdGameSaves(ms); }
    int autosaveRunning() override { return ::autosaveRunning(); }
    bool giveWeapon(Entity ped, uint32_t key) override { return ::giveWeapon(ped, key) != FALSE; }
    bool memRead(uint64_t at, void* out, size_t n) override {
        static auto fn = hookProc<decltype(::memRead)>("memRead");
        return fn && fn(reinterpret_cast<const void*>(at), out, n) != FALSE;
    }
    uint64_t gameBase() override { return reinterpret_cast<uint64_t>(getGameBase()); }
    int soundPlay(const std::wstring& path, float v, bool loop, const Vector3* at, float range, std::string* why) override {
        const int id = at ? audioPlayAt(path.c_str(), *at, range, v, loop) : audioPlay(path.c_str(), v, loop);
        if (!id) {
            char b[256];
            audioError(b, sizeof(b));
            *why = b;
        }
        return id;
    }
    bool soundStop(int id) override { return audioStop(id) != FALSE; }
    bool soundVolume(int id, float v) override { return audioVolume(id, v) != FALSE; }
    int soundPlaying(int id) override { return audioPlaying(id); }
    int hudShow(int kind, const std::string& title, const std::string& text, float s) override {
        switch (kind) {
        case 0: return hudObjective(text.c_str(), static_cast<int>(s * 1000)) ? 1 : 0;
        case 7: return ::hudHint(title.empty() ? nullptr : title.c_str(), text.c_str(), s);
        case 100: return static_cast<int>(::hudSubtitle(text.c_str(), static_cast<int>(s * 1000)));
        case 200: return ::hudPrompt(text.c_str());
        default: return hudNotice(kind, text.c_str(), s);
        }
    }
    void hudClear(int kind, int id) override {
        if (kind == 0) hudObjectiveClear();
        else if (kind == 7) hudHintClear(id);
        else if (kind == 100) hudSubtitleClear(static_cast<uint32_t>(id));
        else if (kind == 200) hudPromptDelete(id);
        else hudNoticeClear(kind, id);
    }
    bool hudPromptPressed(int id) override { return ::hudPromptPressed(id) != FALSE; }
    std::string hudObjectiveText() override {
        char b[300] = "";
        hudObjectiveGet(b, sizeof(b));
        return b;
    }
    int emit(const std::string& name, const std::string& json) override {
        static auto fn = hookProc<decltype(::eventEmit)>("eventEmit");
        return fn ? fn(name.c_str(), json.c_str()) != FALSE : -1;
    }
} g_luaGame;
lh::Host g_lua(g_luaGame);
// The Lua mods built into ViceMenu (menu/mods/): each loads unless scripts\ has a folder of its name.
const bool g_builtinsAdded = [] {
    for (auto& b : kBuiltinMods) g_lua.addBuiltin(b.id, b.manifest, b.main);
    return true;
}();
// The fixed page a built-in mod's first page is: Main > Time is the time mod's. -1 for a mod of your own.
int builtinPage(const lh::Mod& m);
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
    std::string en;                         // the English label as built, kept when id is cleared: help.h finds it by it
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
    Item i; i.label = tr(l.c_str()); i.id = i.en = l; i.action = std::move(f); return i;
}
Item toggle(const std::string& l, bool* b, std::function<void(bool)> f = nullptr) {
    Item i; i.label = tr(l.c_str()); i.id = i.en = l; i.flag = b; i.onToggle = std::move(f); return i;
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
// Any row that does something: a toggle, an action, a choice (the next option), a stepper (one step) or a page link
// (opens the menu there). A spawn model has a spawn action.
bool hotkeyable(const Item& it) { return !it.id.empty() && (it.flag || it.action || it.value || it.onStep || it.page >= 0); }
bool favouritable(const Item& it) { return !it.model && !it.id.empty() && it.page < 0 && (it.flag || it.action || it.value); }
Item choice(const std::string& l, int* v, std::vector<std::string> o, std::function<void(int)> f = nullptr) {
    Item i; i.label = tr(l.c_str()); i.id = i.en = l; i.value = v; i.options = std::move(o); i.onChoice = std::move(f); return i;
}
Item stepper(const std::string& l, std::function<void(int)> f) {
    Item i; i.label = tr(l.c_str()); i.id = i.en = l; i.onStep = std::move(f); return i;
}
// A link's id says it is a page: "Weather (page)", apart from the Weather choice.
Item link(const std::string& l, int page) { Item i; i.label = tr(l.c_str()); i.id = l + " (page)"; i.en = l; i.page = page; return i; }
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
       LANDMARKS_P, PLACES_P, PLACES_FORGET_P, NAME_P, PROPS_P, PROPEDIT_P, SETS_P, PERF_P, MODS_P, PLUGINS_P, PROFILES_P, MODLIST_P, MODZIP_P,
       LOOKS_SAVED_P, LOOKS_FORGET_P, ANIMAL_P, PLACES_NEAR_P, INTERIORS_P, LOADOUTS_P, LOADOUTS_FORGET_P, kFixedPages };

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

#include "pages/model.cpp"
#include "pages/animations.cpp"
#include "pages/loadouts.cpp"
#include "pages/guards.cpp"

#include "pages/places.cpp"

#include "pages/dynamic.cpp"

#include "pages/keys.cpp"

#include "pages/profiles.cpp"

void buildNearest();  // pages/teleport.cpp
void buildDynamic() {
    buildProfiles();
    buildPlaces();
    buildName();
    buildProps();
    buildSets();
    buildKeys();
    buildHotkeys();
    buildSearch();
    buildKeyPage(FAV_P, "Favourites", g_favs, "No favourites yet: Num * or Y on an option or a spawn list entry adds one");
    // Favourite options first, each working as the row itself; one whose row is gone (a Lua mod removed) is left out
    std::vector<Item> opts;
    for (auto& id : g_favItems)
        for (size_t pi = 0; pi < g_pages.size() && opts.size() < kMaxFavItems; pi++) {
            if (pi == FAV_P || pi == SEARCH_P) continue;
            auto& items = g_pages[pi].items;
            auto it = std::find_if(items.begin(), items.end(), [&](const Item& x) { return favouritable(x) && x.id == id; });
            if (it == items.end()) continue;
            opts.push_back(*it);
            opts.back().label = it->label + "  (" + g_pages[pi].title + ")";
            break;
        }
    Page& fav = g_pages[FAV_P];
    if (!opts.empty() && g_favs.empty()) fav.items.clear();  // not "No favourites yet"
    fav.items.insert(fav.items.begin(), opts.begin(), opts.end());
    buildKeyPage(RECENT_P, "Recently spawned", g_recent, "Nothing spawned yet");
    buildGarage();
    buildSavedLooks();
    buildLoadouts();
    buildNearest();
}

#include "pages/mods.cpp"
#include "pages/modlist.cpp"

void reloadLua() {
    int running = g_lua.loadAll(besideMe(L"scripts"));
    notifyf("Lua mods: %d of %d running", running, static_cast<int>(g_lua.mods().size()));
    g_stack = g_open ? std::vector<int>{MAIN, g_keepModsPage ? MODLIST_P : MODS_P} : std::vector<int>{MAIN};
    g_keepModsPage = false;
}

void clampCursors() {
    g_cursor.resize(g_pages.size(), 0);
    for (size_t p = 0; p < g_pages.size(); p++)
        g_cursor[p] = std::max(0, std::min(g_cursor[p], static_cast<int>(g_pages[p].items.size()) - 1));
}

void startUpdateCheck();

// The pages, one file each (menu/pages/), in the order build() calls them.
#include "pages/main.cpp"
#include "pages/player.cpp"
#include "pages/weapons.cpp"
#include "pages/vehicle.cpp"
#include "pages/teleport.cpp"
#include "pages/weather.cpp"
#include "pages/world.cpp"
#include "pages/misc.cpp"
#include "pages/spawn.cpp"

void build() {
    g_pages.assign(kFixedPages, Page{});
    g_modListSlots.clear();
    buildMainPage();
    buildPlayerPage();
    buildWeaponsPage();
    buildVehiclePage();
    buildTeleportPage();
    buildPerfPage();
    // TIME_P: the built-in time mod's page (menu/mods/time), filled by buildMods
    buildWeatherPage();
    buildWorldPage();
    buildMiscPage();
    buildSpawnPage();
    buildLooksPage();
    if (!g_pages[OFFER_P].items.size()) g_pages[OFFER_P] = {tr("Missions on offer"), {info("Open it from the Story page")}};
    buildStory();
    buildAbout();
    buildAsk();
    buildDynamic();
    g_modSlots.clear();
    for (auto& m : g_lua.mods())
        for (auto& p : m->pages) p.menu = -1;
    buildMods();
    buildModList();
    g_pluginSlot.clear(), g_pluginSlotsFree.clear();
    buildPlugins();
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
        {"stamina", &S.stamina}, {"focus", &S.focus}, {"regen", nullptr, &S.regen, int(std::size(kRegen))}, {"gunMode", nullptr, &S.gunMode, int(std::size(kGunModes))}, {"fastRun", &S.fastRun}, {"runRate", nullptr, &S.runRate, int(std::size(kRates))},
        {"superJump", &S.superJump}, {"walkOnWater", &S.walkOnWater}, {"wanted", nullptr, &S.wanted, 6},
        {"explosiveAmmo", &S.explosiveAmmo}, {"oneShot", &S.oneShot}, {"infAmmo", &S.infAmmo},
        {"vehGod", &S.vehGod}, {"vehAutoRepair", &S.vehAutoRepair}, {"power", nullptr, &S.power, int(std::size(kPower))},
        {"seatbelt", &S.seatbelt}, {"vehInvisible", &S.vehInvisible}, {"enterSpawned", &S.enterSpawned},
        {"weather", nullptr, &S.weather, int(std::size(kWeathers))}, {"holdWeather", &S.holdWeather},
        {"rain", nullptr, &g_rain, int(std::size(kRain))}, {"wind", nullptr, &g_wind, int(std::size(kWind))},
        {"accent", nullptr, &S.accent, vm::kPresetCount}, {"layout", nullptr, &S.layout, vm::kLayoutCount},
        {"traffic", nullptr, &S.traffic, int(std::size(kDensity))}, {"peds", nullptr, &S.peds, int(std::size(kDensity))},
        {"noCops", &S.noCops}, {"noTrains", &S.noTrains}, {"noBoats", &S.noBoats}, {"fleePeds", &S.fleePeds},
        {"gravity", nullptr, &S.gravity, int(std::size(kGravity))},
        {"showCoords", &S.showCoords}, {"showSpeed", &S.showSpeed},
    };
}
// The built-in languages, then ViceMenu-lang\*.txt beside ViceMenu.asi (one with a built-in code replaces it). Once:
// tr's answers point into these, so they stay put while ViceMenu runs (AGAIN for the self-test, which then picks again).
void loadLanguages(bool again = false) {
    static bool done;
    if (done && !again) return;
    done = true;
    g_lang = nullptr;
    g_langs.clear();
    auto add = [](vm::Language&& l) {
        for (auto& had : g_langs)
            if (_stricmp(had.code.c_str(), l.code.c_str()) == 0) return void(had = std::move(l));
        g_langs.push_back(std::move(l));
    };
    for (const char* const* f = kShippedLangs; *f; f++) {
        vm::Language l;
        if (vm::parseLanguage(*f, l)) add(std::move(l));
    }
    WIN32_FIND_DATAW fd;
    const std::wstring dir = besideMe(L"ViceMenu-lang");
    HANDLE h = FindFirstFileW((dir + L"\\*.txt").c_str(), &fd);
    for (BOOL more = h != INVALID_HANDLE_VALUE; more; more = FindNextFileW(h, &fd)) {
        std::string text;
        if (FILE* f = _wfopen((dir + L"\\" + fd.cFileName).c_str(), L"rb")) {
            char b[4096];
            for (size_t got; (got = fread(b, 1, sizeof(b), f)) > 0;) text.append(b, got);
            fclose(f);
        }
        vm::Language l;
        int bad = 0;
        char d[300];
        if (vm::parseLanguage(text, l, &bad)) {
            snprintf(d, sizeof(d), "ViceMenu: language %s (%s) from ViceMenu-lang\\%s, %zu texts, %d bad lines", l.name.c_str(),
                     l.code.c_str(), narrow(fd.cFileName).c_str(), l.text.size(), bad);
            add(std::move(l));
        } else {
            snprintf(d, sizeof(d), "ViceMenu: ViceMenu-lang\\%s has no \"# language:\" or \"# code:\" line: not read",
                     narrow(fd.cFileName).c_str());
        }
        logLine(d);
    }
    if (h != INVALID_HANDLE_VALUE) FindClose(h);
}
std::string languageIni() { return g_langChoice == 0 ? "auto" : g_langChoice == 1 ? "en" : g_langs[g_langChoice - 2].code; }

std::string joinKeys(const std::vector<uint64_t>& keys) {
    std::string s;
    for (uint64_t k : keys) s += (s.empty() ? "" : ",") + vm::hex64(k);
    return s;
}

std::string settingsText() {
    vm::Ini ini;
    ini.set("menu", "language", languageIni());
    if (g_updateAnswer >= 0) ini.set("menu", "checkUpdates", g_updateAnswer ? "1" : "0");  // none yet: asked again
    for (auto& f : savedFields()) ini.set("menu", f.key, f.b ? (*f.b ? "1" : "0") : std::to_string(*f.i));
    vm::writePlaces(ini, g_places);
    vm::writeLoadouts(ini, g_loadouts);
    g_bind.write(ini);
    ini.set("spawn", "favourites", joinKeys(g_favs));
    if (!g_favItems.empty()) ini.set("favourites", "items", vm::joinNames(g_favItems));
    ini.set("spawn", "recent", joinKeys(g_recent));
    if (!g_savedLooks.empty()) ini.set("looks", "saved", joinKeys(g_savedLooks));
    vm::writeProfiles(ini, g_profiles);
    if (!g_luaOff.empty()) ini.set("mods", "off", vm::joinNames(g_luaOff));
    for (size_t i = 0; i < g_garage.size(); i++) {
        std::string v = vm::hex64(g_garage[i].key);
        for (int l : g_garage[i].look) v += " " + std::to_string(l);
        if (!g_garage[i].parts.empty()) {  // " | <part>,<part>..." in hex: every part it had
            v += " |";
            char b[12];
            for (size_t k = 0; k < g_garage[i].parts.size(); k++) snprintf(b, sizeof(b), "%s%X", k ? "," : " ", g_garage[i].parts[k]), v += b;
        }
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
    loadLanguages();
    if (const std::string* v = ini.get("menu", "language")) {
        int found = _stricmp(v->c_str(), "auto") == 0 ? 0 : _stricmp(v->c_str(), "en") == 0 ? 1 : -1;
        for (size_t i = 0; i < g_langs.size(); i++)
            if (_stricmp(v->c_str(), g_langs[i].code.c_str()) == 0) found = static_cast<int>(i) + 2;
        badIf(v, found >= 0);
        if (found >= 0) g_langChoice = found;
    }
    if (const std::string* v = ini.get("lua", "memory_mb")) {
        long long mb = 0;
        badIf(v, vm::parseInt(*v, &mb) && mb >= 8 && mb <= 1024);
        if (vm::parseInt(*v, &mb) && mb >= 8 && mb <= 1024) g_lua.setMemoryCap(static_cast<size_t>(mb) << 20);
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
    g_loadouts = vm::readLoadouts(ini, &bad);
    g_bind.read(ini, &bad);
    for (auto& h : g_bind.hot) h.id = vm::upgradeHotkeyId(h.id);  // 0.7's "Go to position 1" is now Position 1's
    g_favs = vm::keyList(ini.get("spawn", "favourites"), kMaxFavs);
    g_favItems = vm::splitNames(ini.get("favourites", "items"), kMaxFavItems);
    g_savedLooks = vm::keyList(ini.get("looks", "saved"), kMaxLooks);
    g_recent = vm::keyList(ini.get("spawn", "recent"), kMaxRecent);
    g_profiles = vm::readProfiles(ini, &bad);
    g_luaOff = vm::splitNames(ini.get("mods", "off"), 64);
    g_lua.setOff(g_luaOff);
    // Up to 0.11 the Time page's three settings were [menu] lines; the time mod keeps them in its store.json now.
    // Moved once, while that file doesn't exist yet: the next save leaves the old lines out.
    const std::string *frozen = ini.get("menu", "clockFrozen"), *sync = ini.get("menu", "clockSync"),
                      *scale = ini.get("menu", "timeScale");
    const std::wstring timeStore = besideMe(L"scripts\\time\\store.json");
    if ((frozen || sync || scale) && GetFileAttributesW(timeStore.c_str()) == INVALID_FILE_ATTRIBUTES) {
        CreateDirectoryW(besideMe(L"scripts").c_str(), nullptr);
        CreateDirectoryW(besideMe(L"scripts\\time").c_str(), nullptr);
        const int speed = vm::choiceOr(scale, 4, 0) + 1;  // the mod counts its options from 1
        if (FILE* f = _wfopen(timeStore.c_str(), L"wb")) {
            fprintf(f, "{\"frozen\":%s,\"sync\":%s,\"speed\":%d}", vm::boolOr(frozen, false) ? "true" : "false",
                    vm::boolOr(sync, false) ? "true" : "false", speed);
            fclose(f);
        }
    }
    std::vector<GarageCar> garage;  // the file's whole list replaces the one in memory
    for (size_t i = 1; i <= kMaxGarage; i++) {
        const std::string* v = ini.get("garage", "car" + std::to_string(i));
        if (!v) continue;
        GarageCar c{};
        size_t sp = v->find(' ');
        bool ok = vm::parseU64(v->substr(0, sp), &c.key);
        std::string rest = sp == std::string::npos ? "" : v->substr(sp + 1);
        if (const size_t bar = rest.find(" | "); bar != std::string::npos) {  // every part it had, in hex
            for (size_t at = bar + 3; at < rest.size();) {
                const size_t end = std::min(rest.find(',', at), rest.size());
                const std::string hex = rest.substr(at, end - at);
                char* stop = nullptr;
                const unsigned long part = strtoul(hex.c_str(), &stop, 16);
                if (!hex.empty() && !*stop && c.parts.size() < 2048) c.parts.push_back(static_cast<uint32_t>(part));
                at = end + 1;
            }
            rest.resize(bar);
        }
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

// Runs CHANGE, then acts on every toggle and choice it changed as if it had been set in the menu (onToggle, onChoice):
// the file read again, or a profile used.
void actOnChanges(const std::function<void()>& change) {
    std::vector<std::pair<const Item*, int>> before;
    for (const Page& p : g_pages)
        for (const Item& it : p.items) {
            if (it.flag && it.onToggle) before.emplace_back(&it, *it.flag ? 1 : 0);
            else if (it.value && it.onChoice) before.emplace_back(&it, *it.value);
        }
    change();
    for (auto& [it, was] : before) {
        if (it->flag && (*it->flag ? 1 : 0) != was) it->onToggle(*it->flag);
        else if (it->value && *it->value != was) it->onChoice(*it->value);
    }
    g_dirtyPages = true;
}

// Every saved setting as [menu] writes it, and back (a key not in VALUES keeps its value), acted on at once.
std::map<std::string, std::string> fieldValues() {
    std::map<std::string, std::string> v;
    for (auto& f : savedFields()) v[f.key] = f.b ? (*f.b ? "1" : "0") : std::to_string(*f.i);
    return v;
}
void setFields(const std::map<std::string, std::string>& values) {
    actOnChanges([&] {
        for (auto& f : savedFields()) {
            auto it = values.find(f.key);
            if (it == values.end()) continue;
            if (f.b) *f.b = vm::boolOr(&it->second, *f.b);
            else *f.i = vm::choiceOr(&it->second, f.n, *f.i);
        }
    });
}
void useProfile(const std::string& name) {
    for (const vm::Profile& p : g_profiles)
        if (p.name == name) return setFields(p.values), notifyf("Profile %s in use", name.c_str());
    notifyf("No profile %s", name.c_str());
}
void settingsOff() {  // every saved toggle off; choices stay
    actOnChanges([] {
        for (auto& f : savedFields())
            if (f.b) *f.b = false;
    });
}
void settingsReset() {  // every saved setting as a first start has it
    const auto keep = S;
    const int rain = g_rain, wind = g_wind;
    S = decltype(S){};
    g_rain = g_wind = 0;
    const auto defaults = fieldValues();
    S = keep, g_rain = rain, g_wind = wind;
    setFields(defaults);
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
    const int lang = g_langChoice;
    // shortcut: an outside write wins over a menu change made in the 2 s before it that isn't saved yet; a key-by-key
    // merge with g_lastSaved would keep both.
    actOnChanges([&] { applySettings(text); });
    if (g_langChoice != lang) g_rebuildAll = true;
    g_dirtyPages = true;
    logLine("ViceMenu: ViceMenu.ini changed on disk, read again");
}

// Restored toggles and choices that act when set (clock freeze, gravity, rain, wind, ...): once the player exists.
void applyRestored() {
    for (int pg : {PLAYER_P, WEAPONS_P, VEHICLE_P, TELEPORT_P, WEATHER_P, WORLD_P})  // the time mod restores its own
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

// What Enter does on a row: open its page, switch its toggle, run its action, or tell its choice again.
void useItem(Item& it) {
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
volatile LONG g_held[K_COUNT];
std::vector<vm::Hotkey> g_hotPressed;  // keys pressed while the menu was closed (vk, mods, pad): run at the next input pass
int g_mods;     // Ctrl, Shift and Alt held (vm::CH_)
int g_padHeld;  // pad buttons held (vm::padBit)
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
    // A hotkey takes a pad combo: two or more buttons held (B alone cancels, as Esc).
    const bool combo = !g_capture.id.empty() && vm::bitCount(g_padHeld) >= 2 && vm::padBit(static_cast<int>(vk));
    if (vk == VK_ESCAPE || (vk == VK_GAMEPAD_B && g_padHeld == vm::padBit(VK_GAMEPAD_B))) {
        g_capture.active = false;
        return notify("Not changed");
    }
    if (!combo && (vk <= VK_XBUTTON2 || (vk >= VK_GAMEPAD_A && vk <= VK_GAMEPAD_RIGHT_THUMBSTICK_LEFT))) return;  // mouse, pad
    switch (vk) {  // Ctrl, Shift and Alt: held for the key that comes next
        case VK_SHIFT: case VK_CONTROL: case VK_MENU: case VK_LSHIFT: case VK_RSHIFT: case VK_LCONTROL: case VK_RCONTROL:
        case VK_LMENU: case VK_RMENU:
            return;
    }
    int set = combo || vk == VK_DELETE ? 0 : static_cast<int>(vk);  // Delete clears a second key or removes a hotkey
    const int mods = g_capture.id.empty() || combo ? 0 : g_mods, pad = combo ? g_padHeld : 0;
    const vm::Hotkey keys{set, "", mods, pad};
    std::string why;
    bool ok = g_capture.id.empty() ? g_bind.setMenuKey(g_capture.k, g_capture.slot, set, &why)
                                   : g_bind.setHotkey(g_capture.id, set, &why, mods, pad);
    if (!ok) return notifyf("%s: %s; press another key (Esc cancels)", vm::chordName(keys, true).c_str(), why.c_str());
    g_capture.active = false;
    g_dirtyPages = true;
    if (g_capture.id.empty()) notifyf("%s: %s", g_capture.label.c_str(), keyName(set).c_str());
    else if (set || pad) notifyf("Hotkey %s: %s", vm::chordName(keys, true).c_str(), g_capture.label.c_str());
    else notifyf("%s: hotkey removed", g_capture.label.c_str());
}

LONG g_keyUps[256];  // key-ups seen here, per key: the self-test's press() waits for its key's
void onKey(DWORD vk, WORD, BYTE, BOOL, BOOL, BOOL, BOOL isUpNow) {
    if (isUpNow && vk < 256) InterlockedIncrement(&g_keyUps[vk]);
    // Lua mods see every key (vh.key_down); vh.on_key only those the menu isn't using.
    g_lua.key(static_cast<int>(vk), !isUpNow, g_open || g_capture.active || searching() || naming());
    if (vk == VK_GAMEPAD_RIGHT_SHOULDER) g_rbHeld = !isUpNow;
    if (vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT) g_shift = !isUpNow;
    int v = static_cast<int>(vk);
    const int mod = vk == VK_CONTROL || vk == VK_LCONTROL || vk == VK_RCONTROL ? vm::CH_CTRL
                    : vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT    ? vm::CH_SHIFT
                    : vk == VK_MENU || vk == VK_LMENU || vk == VK_RMENU       ? vm::CH_ALT
                                                                              : 0;
    g_mods = isUpNow ? g_mods & ~mod : g_mods | mod;
    g_padHeld = isUpNow ? g_padHeld & ~vm::padBit(v) : g_padHeld | vm::padBit(v);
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
    if (!g_open && vm::padBit(v) && vm::bitCount(g_padHeld) >= 2 && g_bind.hotkey(0, 0, g_padHeld))  // a pad combo
        return g_hotPressed.push_back({0, "", 0, g_padHeld});
    Route r = route(g_bind, v, g_open, g_mods);
    if (r.keepFromGame) g_menuDown.insert(v);
    if (r.hot) return g_hotPressed.push_back({v, "", g_mods});
    if (!g_open && r.menuKey == K_NONE && g_lua.bound(v)) return g_hotPressed.push_back({v, ""});  // a Lua mod's key
    Key k = r.menuKey ? r.menuKey : padKey(vk);
    if (k == K_RIGHT && vk == VK_GAMEPAD_DPAD_RIGHT && g_rbHeld) k = K_OPEN;  // RB + d-pad right
    if (k == K_NONE) return;
    g_held[k] = 1;
    InterlockedIncrement(&g_pressed[k]);
}

void stepItem(Item& it, int dir);
// Keys pressed with the menu closed: the hotkey on them that works now (on foot or in a vehicle), else a Lua mod's.
void runHotkey(const vm::Hotkey& keys) {
    if (!g_bind.match(keys.vk, keys.mods, keys.pad, -1)) {
        if (!keys.pad) g_lua.hotkey(keys.vk);
        return;
    }
    const Ped me = PLAYER::PLAYER_PED_ID();
    const Hotkey* h = g_bind.match(keys.vk, keys.mods, keys.pad, PED::IS_PED_IN_ANY_VEHICLE(me, FALSE, FALSE, FALSE) ? 2 : 1);
    if (!h) return;  // it works only in a vehicle, or only on foot
    Item* it = findItem(h->id);
    if (!it) return notifyf("Hotkey %s: no menu item \"%s\"", vm::chordName(*h, true).c_str(), h->id.c_str());
    if (it->page >= 0) {  // a page: the menu opens on it
        g_open = true;
        g_stack = {0, it->page};
        return;
    }
    if (it->value || it->onStep) {  // a choice: its next option; a stepper: one step
        stepItem(*it, 1);
        if (it->value) notifyText(it->label + ": " + it->options[*it->value], h->id + ": " + std::to_string(*it->value));
        return;
    }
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
    {   // Mods and its pages: built again each second while one is shown (time per frame, new zips, plugins)
        static ULONGLONG next;
        const int top = g_stack.back();
        const bool here = g_open && (top == MODLIST_P || top == MODZIP_P ||
                                     std::find(g_modListSlots.begin(), g_modListSlots.end(), top) != g_modListSlots.end());
        if (here && GetTickCount64() >= next) {
            next = GetTickCount64() + 1000;
            buildModList();
            clampCursors();
        }
    }
    static auto registryVersion = hookProc<decltype(::menuRegistryVersion)>("menuRegistryVersion");
    static auto takeOpen = hookProc<decltype(::menuTakeOpen)>("menuTakeOpen");
    if (registryVersion && registryVersion() != g_pluginVersion) {
        g_pluginVersion = registryVersion();
        buildPlugins();
        g_cursor.resize(g_pages.size(), 0);
        clampCursors();
    }
    if (const int asked = takeOpen ? takeOpen() : 0; asked && g_pluginSlot.count(asked)) {
        if (g_stack.back() != g_pluginSlot[asked]) g_stack.push_back(g_pluginSlot[asked]);
        g_open = true;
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

// Left and Right on a row: a stepper's step, a choice's next or last option
void stepItem(Item& it, int dir) {
    if (dir && it.onStep) it.onStep(dir);
    if (dir && it.value) {
        int m = static_cast<int>(it.options.size());
        *it.value = ((*it.value + dir) % m + m) % m;
        if (it.onChoice) it.onChoice(*it.value);
    }
}
void goBack() {
    if (g_stack.size() > 1) g_stack.pop_back();
    else g_open = false, saveSettings(true);
}
std::map<int, int> g_firstRow;  // page -> the row the mouse scrolled to show first (none: the cursor centred)
void mouseMenu();  // below, with the menu's layout

void handleInput() {
    refreshPages();
    std::vector<vm::Hotkey> hot;
    hot.swap(g_hotPressed);
    if (!g_open)
        for (const vm::Hotkey& keys : hot) runHotkey(keys);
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
    mouseMenu();
    if (take(K_UP)) cur = (cur + n - 1) % n, g_firstRow.erase(g_stack.back());
    if (take(K_DOWN)) cur = (cur + 1) % n, g_firstRow.erase(g_stack.back());
    Item& it = page.items[cur];
    stepItem(it, take(K_RIGHT) ? 1 : take(K_LEFT) ? -1 : 0);
    if (it.model && take(K_FAV)) {
        bool had = isFav(it.model);
        if (had) g_favs.erase(std::remove(g_favs.begin(), g_favs.end(), it.model), g_favs.end());
        else if (g_favs.size() < kMaxFavs) g_favs.push_back(it.model);
        notifyf(had ? "Removed %s from favourites" : "Added %s to favourites", it.label.c_str());
        g_dirtyPages = true;
    } else if (favouritable(it) && take(K_FAV)) {
        auto at = std::find(g_favItems.begin(), g_favItems.end(), it.id);
        const bool had = at != g_favItems.end();
        if (had) g_favItems.erase(at);
        else if (g_favItems.size() < kMaxFavItems) g_favItems.push_back(it.id);
        notifyf(had ? "Removed %s from favourites" : "Added %s to favourites", tr(it.id.c_str()));
        g_dirtyPages = true;
    }
    if (take(K_HOTKEY) && hotkeyable(it)) g_capture = {true, K_NONE, 0, it.id, it.label};
    if (take(K_SELECT)) useItem(it);
    if (take(K_BACK)) goBack();
}

// ---------------------------------------------------------------------------
// Drawing
// ---------------------------------------------------------------------------
// The look (theme.h): Misc's accent and layout, unless ViceMenu.theme beside ViceMenu.asi says otherwise. That file is
// read again when it changes, so a theme is tried without a restart. applyTheme sets these each frame.
vm::Theme g_theme;
uint32_t kSel, kText, kDim, kOn;     // the theme's accent, text, dim and ON colours, for the other drawing here
float X, Y, W, HEAD, ROW, TS;        // the layout: top left, width, header and row height, text size
int kRows;
int g_banner = -1;                   // the theme's banner picture, -1: none
struct ThemeFile {
    vm::FileWatch watch;
    bool have = false;
    vm::Theme theme;
    int layout = -1;
    std::string banner;
} g_themeFile;
ULONGLONG g_themeLook;
void applyTheme() {
    if (GetTickCount64() - g_themeLook >= 1000) {  // the file, once a second
        g_themeLook = GetTickCount64();
        const std::wstring path = besideMe(L"ViceMenu.theme");
        WIN32_FILE_ATTRIBUTE_DATA a{};
        if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a)) {
            g_themeFile.have = false, g_themeFile.watch = {};  // no file (any more): Misc's accent and layout
        } else if (g_themeFile.watch.moved(uint64_t(a.ftLastWriteTime.dwHighDateTime) << 32 | a.ftLastWriteTime.dwLowDateTime)) {
            std::string text;
            if (FILE* f = _wfopen(path.c_str(), L"rb")) {
                char b[4096];
                for (size_t got; (got = fread(b, 1, sizeof(b), f)) > 0;) text.append(b, got);
                fclose(f);
            }
            int bad = 0, layout = -1;
            g_themeFile.theme = vm::readTheme(text, &layout, &bad);
            g_themeFile.layout = layout, g_themeFile.have = true;
            char d[96];
            snprintf(d, sizeof(d), "ViceMenu: ViceMenu.theme read (%d lines skipped: not known or not valid)", bad);
            logLine(d);
        }
    }
    if (g_themeFile.have) {
        g_theme = g_themeFile.theme;
    } else {
        g_theme = vm::Theme{};
        const vm::Preset& p = vm::kPresets[std::clamp(S.accent, 0, vm::kPresetCount - 1)];
        g_theme.accent = p.accent, g_theme.header = p.header;
    }
    if (g_theme.banner != g_themeFile.banner) {
        g_themeFile.banner = g_theme.banner;
        g_banner = g_theme.banner.empty() ? -1 : createTexture(narrow(besideMe(std::wstring(g_theme.banner.begin(), g_theme.banner.end()).c_str())).c_str());
    }
    const vm::Layout& l = vm::kLayouts[std::clamp(g_themeFile.have && g_themeFile.layout >= 0 ? g_themeFile.layout : S.layout, 0, vm::kLayoutCount - 1)];
    X = l.x, Y = l.y, W = l.w, HEAD = l.head, ROW = l.row, TS = l.ts, kRows = l.rows;
    kSel = g_theme.accent, kText = g_theme.text, kDim = g_theme.dim, kOn = g_theme.on;
}

// The mouse on the open menu: the row under it is highlighted, a click uses it (on a choice or stepper: the next option,
// or drag left and right through them), the wheel scrolls, a right click goes back. Clicks and the wheel over the menu
// are kept from the game.
struct MouseMenu {
    uint32_t buttons = 0;
    int32_t wheel = 0;
    float x = -1, y = -1, dragX = 0;
    int dragRow = -1, dragPage = -1;
    bool dragged = false;
} g_mm;
void mouseMenu() {
    applyTheme();
    VhMouse m{};
    m.size = sizeof(m);
    const bool have = getMouseState(&m) != FALSE;
    const uint32_t pressed = m.buttons & ~g_mm.buttons, released = g_mm.buttons & ~m.buttons;
    const int notches = (m.wheel - g_mm.wheel) / WHEEL_DELTA;
    g_mm.wheel += notches * WHEEL_DELTA;  // a part of a notch waits for the rest
    const bool moved = m.x != g_mm.x || m.y != g_mm.y;
    g_mm.buttons = m.buttons, g_mm.x = m.x, g_mm.y = m.y;
    if (!have || !m.inside) return void(g_mm.dragRow = -1);
    const int pg = g_stack.back();
    Page& page = g_pages[pg];
    const int n = static_cast<int>(page.items.size());
    int& cur = g_cursor[pg];
    auto wanted = g_firstRow.find(pg);
    const int first = vm::menuFirstRow(wanted == g_firstRow.end() ? -1 : wanted->second, cur, n, kRows);
    const int shown = std::min(n, kRows);
    const float top = Y + HEAD + ROW;
    const bool over = m.x >= X && m.x <= X + W && m.y >= Y && m.y < top + ROW * shown;
    if (over || g_mm.dragRow >= 0) blockGameInput(VH_BLOCK_MOUSE);
    if (over && notches) {
        const int f = std::max(0, std::min(first - notches * 3, std::max(0, n - kRows)));
        g_firstRow[pg] = f;
        cur = std::max(f, std::min(cur, f + kRows - 1));  // the cursor stays in view
        return;
    }
    const int row = over ? vm::menuRowAt(m.y, top, ROW, first, shown) : -1;
    if (row >= 0 && moved && g_mm.dragRow < 0) g_firstRow[pg] = first, cur = row;
    if ((pressed & 1) && row >= 0) {
        g_firstRow[pg] = first, cur = row;
        Item& it = page.items[row];
        if (it.value || it.onStep) g_mm = {g_mm.buttons, g_mm.wheel, g_mm.x, g_mm.y, m.x, row, pg, false};
        else useItem(it);
        return;
    }
    if (g_mm.dragRow >= 0 && g_mm.dragPage == pg && g_mm.dragRow < n) {
        Item& it = page.items[g_mm.dragRow];
        const int steps = static_cast<int>((m.x - g_mm.dragX) / 0.015f);
        for (int i = 0; i < std::abs(steps); i++) stepItem(it, steps > 0 ? 1 : -1);
        if (steps) g_mm.dragX += steps * 0.015f, g_mm.dragged = true;
        if (released & 1) {
            if (!g_mm.dragged) stepItem(it, 1);
            g_mm.dragRow = -1;
        }
    } else if (released & 1) {
        g_mm.dragRow = -1;
    }
    if ((pressed & 2) && over) goBack();
}

int previewTexture(const vm::Preview& preview) {
    static vm::native::Requests requests;
    const int native = requests.get(preview, [](const char* path) { return createTexture(path); });
    if (native != -1) return native;  // -2 while the overlay opens the store
    // Continue to support the existing optional files on unmapped rows,
    // a missing store, an unsupported codec or a previous ViceHook build.
    static const DWORD attr = GetFileAttributesW(besideMe(L"VicePreviews").c_str());
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) return -1;

    static vm::PreviewCache cache;
    return cache.texture(preview, [](const std::string& path) {
        const std::wstring local(path.begin(), path.end());
        const DWORD file = GetFileAttributesW(besideMe(local.c_str()).c_str());
        // A missing optional file is normal. Avoid createTexture's missing-file log.
        if (file == INVALID_FILE_ATTRIBUTES || (file & FILE_ATTRIBUTE_DIRECTORY)) return -1;
        return createTexture(path.c_str());
    });
}

void drawPreview(const Item& row) {
    if (row.preview.kind == vm::Preview::None) return;
    const int id = previewTexture(row.preview);
    if (id < 0) return;

    const float left = X + W * 2 + 0.008f <= 1 ? X + W + 0.008f : X - W - 0.008f;  // beside the menu, on the side with room
    const std::string label = row.preview.model ? row.preview.model : row.label;
    const float font = TS * (label.size() > 34 ? 0.65f : label.size() > 26 ? 0.80f : 1.f);
    drawRect(left, Y, W, ROW, g_theme.header);
    drawText(label.c_str(), left + 0.008f, Y + 0.005f, font, kOn, 0);
    drawRect(left, Y + ROW, W, 0.003f, kSel);
    drawImage(id, left, Y + ROW + 0.003f, W, 0.f, 1.f);
}

// The pad's names for its buttons in the key hints: PlayStation's shapes while that pad is the one in use.
const char* padButton(char b) {
    const bool ps = getPadKind() == VH_PAD_PLAYSTATION;
    switch (b) {
        case 'A': return ps ? "\xE2\x9C\x95" : "A";       // a cross
        case 'B': return ps ? "\xE2\x97\x8B" : "B";       // a circle
        case 'Y': return ps ? "\xE2\x96\xB3" : "Y";       // a triangle
        default: return "d-pad";
    }
}

// The highlighted row's help (help.h, by its English name), else a line for its kind; null for a line to read.
// help.h names a row by its English label: a link's id without " (page)".
std::string helpKey(const Item& it) {
    if (!it.en.empty()) return it.en;  // a builder's row, its id kept or cleared
    const size_t n = it.id.size();
    return it.page >= 0 && n > 7 && it.id.compare(n - 7, 7, " (page)") == 0 ? it.id.substr(0, n - 7) : it.id;
}
std::string helpOf(const Item& it) {
    static const std::map<std::string, const char*> table(std::begin(kHelp), std::end(kHelp));
    auto f = table.find(helpKey(it));
    if (f != table.end() && *f->second) return tr(f->second);
    if (it.model) return trf("Enter spawns it. Num * or %s adds it to Favourites.", padButton('Y'));
    if (it.page >= 0) return tr("Enter opens this page.");
    if (it.flag) return tr("Enter turns it on or off.");
    if (it.value || it.onStep) return tr("Left and Right change it.");
    if (it.action) return tr("Enter runs it.");
    return "";
}
int markOf(const Item& it) {
    static const std::map<std::string, int> table(std::begin(kMarks), std::end(kMarks));
    auto f = table.find(helpKey(it));
    return f == table.end() ? 0 : f->second;
}
// TEXT in lines no wider than WIDTH (a fraction of the window) at SIZE, broken after a space, or between two
// characters for a language without spaces; at most three lines. Whole when the window's width isn't known yet.
std::vector<std::string> fitLines(const std::string& text, float width, float size) {
    std::vector<std::string> lines;
    std::string line;
    size_t space = std::string::npos;  // in LINE: where it can break
    for (size_t i = 0; i < text.size();) {
        size_t n = 1;
        while (i + n < text.size() && (static_cast<unsigned char>(text[i + n]) & 0xC0) == 0x80) n++;  // one character
        std::string next = line + text.substr(i, n);
        if (!line.empty() && getTextWidth(next.c_str(), size) > width && lines.size() < 2) {
            if (space != std::string::npos && text[i] != ' ') {
                lines.push_back(line.substr(0, space));
                line = line.substr(space + 1) + text.substr(i, n);
            } else {
                lines.push_back(line);
                line = text[i] == ' ' ? "" : text.substr(i, n);
            }
            space = std::string::npos;
        } else {
            line = std::move(next);
        }
        if (text[i] == ' ') space = line.size() - 1;
        i += n;
    }
    if (!line.empty()) lines.push_back(line);
    return lines;
}

void draw() {
    applyTheme();
    Page& page = g_pages[g_stack.back()];
    int cur = g_cursor[g_stack.back()];
    int n = static_cast<int>(page.items.size());
    auto wanted = g_firstRow.find(g_stack.back());
    int first = vm::menuFirstRow(wanted == g_firstRow.end() ? -1 : wanted->second, cur, n, kRows);
    int shown = std::min(n, kRows);
    if (cur >= 0 && cur < n) drawPreview(page.items[cur]);

    vm::MenuView view;
    view.title = page.title;
    view.count = std::to_string(cur + 1) + " / " + std::to_string(n);
    for (int i = first; i < first + shown; i++) {
        Item& it = page.items[i];
        vm::MenuRow r;
        r.label = it.label, r.selected = i == cur;
        if (it.page >= 0) r.right = ">";
        else if (it.flag) r.right = *it.flag ? tr("ON") : tr("OFF"), r.on = *it.flag;
        else if (it.value) r.right = "< " + it.options[*it.value] + " >";
        else if (it.onStep) r.right = "< >";
        else if (it.model && isFav(it.model)) r.right = "*", r.on = true;
        if (const Hotkey* hk = it.id.empty() ? nullptr : g_bind.hotkeyFor(it.id))
            r.right = "[" + vm::chordName(*hk, true) + "]" + (r.right.empty() ? "" : "  " + r.right);
        if (const int mark = markOf(it)) r.badge = mark == kMarkNew ? tr("NEW") : tr("EXPERIMENTAL");
        view.rows.push_back(std::move(r));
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
    foot.push_back(trf("%s or %s: move", pairText(K_UP, K_DOWN).c_str(), padButton('D')));
    foot.push_back(trf("%s or %s: change", pairText(K_LEFT, K_RIGHT).c_str(), padButton('D')));
    foot.push_back(trf("%s or %s: select", keysText(K_SELECT).c_str(), padButton('A')));
    foot.push_back(trf("%s or %s: back", keysText(K_BACK).c_str(), padButton('B')));
    if (n && (page.items[cur].model || favouritable(page.items[cur])))
        foot.push_back(trf("%s or %s: favourite", keysText(K_FAV).c_str(), padButton('Y')));
    if (cur >= 0 && cur < n) view.help = fitLines(helpOf(page.items[cur]), W - 0.016f, TS * 0.74f);
    if (n && hotkeyable(page.items[cur])) foot.push_back(trf("%s: set a hotkey", keysText(K_HOTKEY).c_str()));
    view.notes = std::move(note), view.hints = std::move(foot);
    vm::drawMenu(g_theme, vm::kLayouts[std::clamp(g_themeFile.have && g_themeFile.layout >= 0 ? g_themeFile.layout : S.layout, 0, vm::kLayoutCount - 1)],
                 g_banner, view);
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
// markers of mapMarkerAdd, which stay 20 s for the tester to look at; "draw" the drawing calls of 0.11.0, each 2 s;
// "lua2" the 0.12.0 Lua API and plugin features with a test mod and the test plugins (tests/gameplug.cpp), and with
// "crash" after it, vh-crash.asi crashing the game for its crash report; "r5" the ViceMenu 2 rows of R5 (peds, places,
// weather, animations, player, weapons, vehicles, spawner, pictures); "keys" the menu driven by keys through the
// control pipe, one path per page (needs the run script); "hold" no checks, only in the world, for the console and the
// control pipe; "helpers" ViceHook's helpers for menus (B18: money, give an item, time-cycle, outfits); "hud" the game's own HUD
// from plugins (B11); "frame" drawing in the game's own frame (B10), with ViceHook.ini [overlay] in_frame on or off.
bool selftestOnly(const char* word) {
    bool ok = false;
    return readFileText(besideMe(L"ViceMenu.selftest"), &ok).find(word) != std::string::npos;
}

int g_stPass, g_stFail, g_stAccepted;
// A value the self-test reports without judging it: not counted as a check.
void stInfo(const char* what, const char* detail) {
    char b[1200];
    snprintf(b, sizeof(b), "selftest INFO: %s (%s)", what, detail);
    logLine(b);
}
// T1: a check is "strict" (what it shows is what a player gets) or "accepted: WHY" (passed under a looser rule, and why).
void checkAccepted(const char* what, bool ok, const char* detail, const char* why) {
    char b[1400];
    snprintf(b, sizeof(b), "selftest %s [%s%s]: %s (%s)", ok ? "PASS" : "FAIL", why ? "accepted: " : "strict", why ? why : "",
             what, detail);
    logLine(b);
    (ok ? g_stPass : g_stFail)++;
    if (ok && why) g_stAccepted++;
}
void check(const char* what, bool ok, const char* detail) { checkAccepted(what, ok, detail, nullptr); }

// T1: asks the run script for a picture of the step on screen, "selftest: picture NAME KIND" (KIND overlay: ViceHook's
// overlay through overlayshot; window: the game's own frame by PrintWindow; frame: the frame as presented, through
// frameshot), and waits for shots\NAME.done beside
// ViceMenu.asi, which the script writes once the PNG is saved (tools/shotcheck.py compares it). Without the script
// (no shots\.on) it only logs the line. False when no picture came within 15 s. FRAME, when given, runs each frame
// meanwhile (it draws what the picture is of, and waits a frame), else the self-test just waits.
void menuFrame(bool restored);
std::string shownNow();
// Why the run script didn't take the last picture, when it answered shots\NAME.none (a layer where it can't, e.g. a
// window picture under larp); empty when it took it. A check that needs the picture is then accepted with this reason.
std::string g_shotSkipped;
bool shot(const char* name, const char* kind = "window", const std::function<void()>& frame = nullptr) {
    logLine((std::string("selftest: picture ") + name + " " + kind).c_str());
    if (GetFileAttributesW(besideMe(L"shots\\.on").c_str()) == INVALID_FILE_ATTRIBUTES) return true;
    const std::wstring done = besideMe(L"shots\\") + std::wstring(name, name + strlen(name)) + L".done";
    const std::wstring none = besideMe(L"shots\\") + std::wstring(name, name + strlen(name)) + L".none";
    g_shotSkipped.clear();
    for (ULONGLONG end = GetTickCount64() + 15000; GetTickCount64() < end;) {
        if (DeleteFileW(done.c_str())) return true;
        if (GetFileAttributesW(none.c_str()) != INVALID_FILE_ATTRIBUTES) {
            bool ok = false;
            g_shotSkipped = readFileText(none, &ok);
            while (!g_shotSkipped.empty() && (g_shotSkipped.back() == '\n' || g_shotSkipped.back() == '\r')) g_shotSkipped.pop_back();
            if (g_shotSkipped.empty()) g_shotSkipped = "the run script took no picture";
            DeleteFileW(none.c_str());
            logLine((std::string("selftest: picture ") + name + ": not taken: " + g_shotSkipped).c_str());
            return false;
        }
        if (frame) frame();
        else WAIT(100);
    }
    logLine((std::string("selftest: picture ") + name + ": none came within 15 s").c_str());
    return false;
}
// The menu open on PAGE for an overlay picture (tests/shots/NAME.json), then as it was.
void stShowPage(const char* name, int page) {
    const bool wasOpen = g_open;
    const std::vector<int> stack = g_stack;
    g_open = true;
    g_stack = {0, page};
    // the menu draws only when its frame runs: run it while it settles and while the picture is taken
    for (ULONGLONG end = GetTickCount64() + 600; GetTickCount64() < end; WAIT(0)) menuFrame(false);
    shot(name, "overlay", [] { menuFrame(false); });
    g_open = wasOpen;
    g_stack = stack;
    WAIT(0);
}
// The last line: what a compatibility report quotes (docs/COMPAT.md). PART names a partial run.
void selftestDone(const char* part = "") {
    char layer[512] = "", build[128] = "", b[1024];
    getLayerName(layer, sizeof(layer));
    getGameBuildName(build, sizeof(build));
    snprintf(b, sizeof(b), "selftest: done%s%s: %d PASS (%d accepted), %d FAIL; ViceHook %s; game build %u (%s); layer %s",
             *part ? " " : "", part, g_stPass, g_stAccepted, g_stFail, hookBuild().c_str(), getGameVersion(),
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
// A picture with the player's own camera (no scripted one): after any fade, with the world around the player loaded.
void pictureHere(const char* name) {
    for (ULONGLONG end = GetTickCount64() + 5000; !CAM::IS_SCREEN_FADED_IN() && GetTickCount64() < end;) pump(100);
    for (ULONGLONG end = GetTickCount64() + 5000; !ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(me()) && GetTickCount64() < end;)
        STREAMING::REQUEST_COLLISION_AT_COORD(ENTITY::GET_ENTITY_COORDS(me(), FALSE)), pump(100);
    pump(1500);
    char st[220];
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    snprintf(st, sizeof(st), "selftest: picture %s: hour %d, faded in %d, loaded %d, at %.0f %.0f %.0f, gameplay cam %d", name,
             CLOCK::GET_CLOCK_HOURS(), CAM::IS_SCREEN_FADED_IN(), ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(me()), at.x, at.y, at.z,
             CAM::IS_GAMEPLAY_CAM_RENDERING());
    logLine(st);
    ::shot(name, "window", [] { pump(1); });
}
// A camera offset 3 m behind E and 1.2 m up, from E's heading: a fixed world offset could put the camera in a wall.
Vector3 behind(Entity e) {
    const Vector3 fw = ENTITY::GET_ENTITY_FORWARD_VECTOR(e);
    return vec(-fw.x * 3.f, -fw.y * 3.f, 1.2f);
}
// EACH runs every frame while the picture is set up and taken: what the menu's own frame would do (a flying car),
// as the menu's frame doesn't run while the self-test waits.
void picture(const char* name, Entity e, Vector3 off, int ms, const std::function<void()>& each = nullptr) {
    if (!ENTITY::DOES_ENTITY_EXIST(e)) return;
    auto frames = [&](int n) {
        for (ULONGLONG end = GetTickCount64() + n; GetTickCount64() < end;) {
            if (each) each();
            pump(1);
        }
    };
    Vector3 c = ENTITY::GET_ENTITY_COORDS(e, FALSE);
    off.z += 7.f;  // above roofs and trees: a camera inside a wall or a trunk shows black or bark (T1, 2026-12-17)
    int cam = CAM::CREATE_CAMERA_WITH_PARAMS(joaat("DEFAULT_SCRIPTED_CAMERA"), vec(c.x + off.x, c.y + off.y, c.z + off.z), vec(0, 0, 0),
                                             50.f, TRUE, 2);
    CAM::POINT_CAM_AT_ENTITY(cam, e, vec(0, 0, 0), TRUE);
    CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
    frames(4000);  // the session's first scripted camera still showed black after 1.5 s, in every T1 run (2026-12-17)
    // T1: a window picture taken while the screen is faded (a teleport, a model change) is black: wait for it, up to 5 s
    for (ULONGLONG end = GetTickCount64() + 5000; !CAM::IS_SCREEN_FADED_IN() && GetTickCount64() < end;) frames(100);
    if (!CAM::IS_SCREEN_FADED_IN()) logLine((std::string("selftest: picture ") + name + ": the screen is still faded").c_str());
    // the world around E loaded (a spot left unloaded draws black), up to 5 s
    for (ULONGLONG end = GetTickCount64() + 5000; !ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(e) && GetTickCount64() < end;) {
        STREAMING::REQUEST_COLLISION_AT_COORD(c);
        frames(100);
    }
    {   // what the frame should show, for a black picture's cause
        char st[300];
        const Vector3 at = ENTITY::GET_ENTITY_COORDS(e, FALSE);
        snprintf(st, sizeof(st), "selftest: picture %s: hour %d, time-cycle %d, thermal %d, faded in %d, loaded %d, at %.0f %.0f %.0f, "
                 "visible %d, interior %d, script cam %d, gameplay cam %d", name, CLOCK::GET_CLOCK_HOURS(),
                 GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX(), GRAPHICS::GET_USINGSEETHROUGH(), CAM::IS_SCREEN_FADED_IN(),
                 ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(e), at.x, at.y, at.z, ENTITY::IS_ENTITY_VISIBLE(e),
                 INTERIOR::GET_INTERIOR_FROM_ENTITY(e), CAM::IS_CAM_RENDERING(cam), CAM::IS_GAMEPLAY_CAM_RENDERING());
        logLine(st);
    }
    ::shot(name, "window", [&] { if (each) each(); pump(1); });
    frames(ms);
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
    // 6. Keep my last car: get out of the favourite and it is the last car, with every part. The toggle is on Garage's
    // settings page (1.2.0), whichever page that is.
    {
        size_t kp = 0;
        while (kp < g_lua.mods()[g]->pages.size() && itemIndex(g, kp, "Keep my last car") < 0) kp++;
        if (kp == g_lua.mods()[g]->pages.size()) logLine("selftest: Garage has no \"Keep my last car\" on any page");
        else if (!*g_lua.mods()[g]->pages[kp].items[itemIndex(g, kp, "Keep my last car")].on) use(g, kp, "Keep my last car");
        pump(300);
        logLine(garageText().find("\nkeep_last=1") != std::string::npos ? "selftest: Keep my last car is on (garage.txt)"
                                                                       : "selftest: Keep my last car is NOT on in garage.txt");
    }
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
    gt::picture("model-own", own, gt::behind(own), 300);  // the same camera before and after (tests/shots)
    bool changed = pm && changeModel(*pm);
    Ped as = me();
    snprintf(d, sizeof(d), "ped %016llx:%016llx model %016llx, own %016llx:%016llx", (unsigned long long)as.a,
             (unsigned long long)as.b, (unsigned long long)modelKey(as), (unsigned long long)own.a, (unsigned long long)own.b);
    check("model: changed to an ambient ped", changed && pm && modelKey(as) == pm->key, d);
    if (!changed) return;  // never the own character: only the model's ped dies here
    gt::picture("model-changed", as, gt::behind(own), 300);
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
        if (t == 10) shot("model-after-death");
    }
    bool back = backToOwn();
    WAIT(500);
    snprintf(d, sizeof(d), "back %d, player is own %d, model %016llx (own %016llx), dead %d", back, sameEntity(me(), own),
             (unsigned long long)modelKey(me()), (unsigned long long)ownKey, ENTITY::IS_ENTITY_DEAD(me()));
    check("model: own character again after dying as another model", sameEntity(me(), own) && modelKey(me()) == ownKey &&
              !ENTITY::IS_ENTITY_DEAD(me()), d);
    S.god = god;
    gt::picture("model-back", me(), gt::behind(me()), 300);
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
    shot("edge-saved");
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
    // B15: a sprite, a colour and a size on the first marker, read back from the game's blip pool; the filter row
    // (category) of each style
    {
        VhMarkerInfo before{}, after{};
        const BOOL infoBefore = mapMarkerInfo(north, &before);
        const BOOL sprite = mapMarkerSprite(north, 0x8A7166BC), colour = mapMarkerColour(north, 0x333FC632), scale = mapMarkerScale(north, 1.5f);
        WAIT(200);
        const BOOL infoAfter = mapMarkerInfo(north, &after);
        snprintf(d, sizeof(d), "info %d/%d; style 0x%08X; sprite 0x%08X -> 0x%08X (set %d); colour set %d; size %.2f -> %.2f (set %d); row 0x%08X",
                 infoBefore, infoAfter, after.style, before.sprite, after.sprite, sprite, colour, before.scale, after.scale, scale, after.category);
        check("B15: mapMarkerSprite changes the marker's sprite, read back from the game", infoAfter && sprite && after.sprite == 0x8A7166BCu, d);
        stInfo("B15: colour and size", d);
        char rows[200] = "";
        for (int id : {north, onPed, east, west, south}) {
            VhMarkerInfo i{};
            if (id && mapMarkerInfo(id, &i)) snprintf(rows + strlen(rows), sizeof(rows) - strlen(rows), "0x%08X:0x%08X ", i.style, i.category);
        }
        stInfo("B15: each style's filter row (style:row)", rows);
    }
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

// The drawing calls of 0.11.0, each drawn for 2 s for a tester's eyes. PASS when a
// call returned without a fault: what they draw is checked offline (tests/overlaytest.cpp, on both paint paths).
bool drawsCleanly(void (*fn)()) {
    __try {
        fn();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// The 0.11.0 drawing calls, bound by name in selftestDraw. Imported, any one a ViceHook.dll lacks would turn the whole
// menu off (DllMain), for a test a player never runs.
namespace st {
decltype(&::drawTextFont) drawTextFont;
decltype(&::drawPoly) drawPoly;
decltype(&::drawLine) drawLine;
decltype(&::beginMask) beginMask;
decltype(&::endMask) endMask;
decltype(&::drawImageAdd) drawImageAdd;
decltype(&::preloadTextures) preloadTextures;
decltype(&::releaseTexture) releaseTexture;
}  // namespace st

template <class F>
void bindDrawCall(HMODULE host, F*& fn, const char* name, std::string& missing) {
    fn = host ? reinterpret_cast<F*>(GetProcAddress(host, name)) : nullptr;
    if (!fn) missing += (missing.empty() ? "" : ", ") + std::string(name);
}

int g_stDrawTexture = -1;
void selftestDraw() {
    HMODULE host = nullptr;  // the ViceHook.dll ViceMenu bound to, as logLacks finds it
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&scriptRegister), &host);
    std::string missing;
    bindDrawCall(host, st::drawTextFont, "drawTextFont", missing);
    bindDrawCall(host, st::drawPoly, "drawPoly", missing);
    bindDrawCall(host, st::drawLine, "drawLine", missing);
    bindDrawCall(host, st::beginMask, "beginMask", missing);
    bindDrawCall(host, st::endMask, "endMask", missing);
    bindDrawCall(host, st::drawImageAdd, "drawImageAdd", missing);
    bindDrawCall(host, st::preloadTextures, "preloadTextures", missing);
    bindDrawCall(host, st::releaseTexture, "releaseTexture", missing);
    if (!missing.empty()) return check("draw: this ViceHook has the 0.11.0 drawing calls", false, missing.c_str());
    // drawImageAdd's picture: an 8 x 8 white BMP beside ViceMenu.
    const std::wstring white = besideMe(L"ViceMenu-selftest.bmp");
    if (FILE* f = _wfopen(white.c_str(), L"wb")) {
        const BITMAPFILEHEADER fh{0x4D42, 54 + 8 * 8 * 3, 0, 0, 54};
        const BITMAPINFOHEADER ih{sizeof(BITMAPINFOHEADER), 8, 8, 1, 24, BI_RGB, 8 * 8 * 3, 0, 0, 0, 0};
        const std::vector<BYTE> px(8 * 8 * 3, 0xFF);
        fwrite(&fh, sizeof fh, 1, f);
        fwrite(&ih, sizeof ih, 1, f);
        fwrite(px.data(), 1, px.size(), f);
        fclose(f);
    }
    g_stDrawTexture = createTexture(narrow(white).c_str());
    struct Step {
        const char* what;
        void (*fn)();
    };
    static const Step kSteps[] = {
        {"drawTextFont, fonts 0 to 5", [] {
             for (int f = 0; f < 6; f++)
                 st::drawTextFont("ViceHook drawTextFont 0123", 0.30f, 0.20f + f * 0.06f, 0.04f, 0xFFFFFFFF, 0, f);
         }},
        {"drawPoly, a blue star", [] {
             static const float star[] = {0.5f, 0.25f, 0.62f, 0.68f, 0.31f, 0.40f, 0.69f, 0.40f, 0.38f, 0.68f};
             st::drawPoly(star, 5, 0x3E9AFFFF);
         }},
        {"drawLine, an orange X and a white hairline", [] {
             st::drawLine(0.35f, 0.3f, 0.65f, 0.7f, 0.01f, 0xFF8000FF);
             st::drawLine(0.65f, 0.3f, 0.35f, 0.7f, 0.01f, 0xFF8000FF);
             st::drawLine(0.3f, 0.5f, 0.7f, 0.5f, 0, 0xFFFFFFFF);
         }},
        {"beginMask and endMask, a white panel fading in from the left", [] {
             static const uint8_t ramp[2] = {0, 255};
             st::beginMask(ramp, 2, 1);
             drawRect(0.25f, 0.3f, 0.5f, 0.4f, 0xFFFFFFFF);
             st::endMask();
         }},
        {"drawImageAdd, a red glow on a dark panel", [] {
             drawRect(0.3f, 0.3f, 0.4f, 0.4f, 0x101418FF);
             st::drawImageAdd(g_stDrawTexture, 0.35f, 0.35f, 0.3f, 0.3f, 0xFF2000C0);
         }},
        {"preloadTextures and releaseTexture, the white picture", [] {
             st::preloadTextures(&g_stDrawTexture, 1);
             st::releaseTexture(g_stDrawTexture);
             st::preloadTextures(&g_stDrawTexture, 1);
             drawImage(g_stDrawTexture, 0.45f, 0.4f, 0.1f, 0, 1.f);
         }},
    };
    for (size_t i = 0; i < std::size(kSteps); i++) {
        bool ok = true, pictured = false;
        const ULONGLONG start = GetTickCount64();
        for (ULONGLONG now = start; now < start + 2000; now = GetTickCount64()) {
            drawText(kSteps[i].what, 0.30f, 0.12f, 0.025f, 0xFFFFFFFF, 0);
            ok = drawsCleanly(kSteps[i].fn) && ok;
            if (!pictured && now >= start + 1000) {
                logLine(("selftest: picture draw-" + std::to_string(i + 1)).c_str());
                pictured = true;
            }
            WAIT(0);
        }
        check((std::string("draw: ") + kSteps[i].what).c_str(), ok,
              g_stDrawTexture >= 0 ? "drawn for 2 s" : "drawn for 2 s, no picture for drawImageAdd");
    }
    DeleteFileW(white.c_str());  // the texture keeps its decoded copy until it is released
}

// menu_opened and menu_closed, when the menu opened or closed since the last call
void tickMenuEvents() {
    if (static bool wasOpen; g_open != wasOpen) {
        wasOpen = g_open;
        g_luaGame.emit(g_open ? "menu_opened" : "menu_closed", "{}");
    }
}

// ---- part "lua2": the 0.12.0 Lua API and plugin features in the game (the R2 rows), with a Lua mod this part writes
// into scripts\vh-lua2\, and ViceMenu as the C++ plugin on the event bus. The test plugins vh-slow.asi, vh-fault.asi
// and the template's MyPlugin.asi are checked when they are beside ViceMenu (rt11 copies them in). ----
std::vector<std::string> g_l2Seen;  // events ViceMenu got on the bus: "name json"
void l2Handler(const char* name, const char* json, void*) {
    if (g_l2Seen.size() < 4000) g_l2Seen.push_back(std::string(name) + " " + (json ? json : ""));
}
// The JSON of the last event NAME ViceMenu got, or "".
std::string l2Last(const std::string& name) {
    for (size_t i = g_l2Seen.size(); i-- > 0;)
        if (g_l2Seen[i].rfind(name + " ", 0) == 0) return g_l2Seen[i].substr(name.size() + 1);
    return "";
}
// A number or true/false of a flat JSON object (as vh.json writes one); NAN when it isn't there.
double l2Num(const std::string& json, const std::string& key) {
    size_t at = json.find("\"" + key + "\"");
    if (at == std::string::npos || (at = json.find(':', at)) == std::string::npos) return NAN;
    while (++at < json.size() && json[at] == ' ') {}
    if (json.compare(at, 4, "true") == 0) return 1;
    if (json.compare(at, 5, "false") == 0) return 0;
    return atof(json.c_str() + at);
}
// Sends NAME to the bus and pumps frames until the event REPLY comes back (or MS pass); its JSON, or "".
std::string l2Ask(const char* name, const char* json, const std::string& reply, int ms = 3000) {
    const size_t before = g_l2Seen.size();
    eventEmit(name, json);
    for (ULONGLONG end = GetTickCount64() + ms; GetTickCount64() < end;) {
        gt::pump(50);
        for (size_t i = before; i < g_l2Seen.size(); i++)
            if (g_l2Seen[i].rfind(reply + " ", 0) == 0) return g_l2Seen[i].substr(reply.size() + 1);
    }
    return "";
}

const char* const kLua2Main = R"LUA(-- ViceMenu's self-test (part lua2). It answers the self-test's events with its own, "lua2.*".
local VERSION = 1
local tex = vh.texture("pic.bmp")
local drew, held = 0, 0
local seen = {}
local loads = (vh.store.get("loads", 0) or 0) + 1
vh.store.set("loads", loads)
vh.page("Lua2 test")
local cfg = vh.settings({{key = "loud", label = "Loud", default = false}})
vh.on("*", function(name) if not name:find("^lua2%.") and not name:find("^gameplug%.") then seen[#seen + 1] = name end end)
vh.on_frame(function()
  vh.draw.rect(0.02, 0.62, 0.24, 0.07, 0x202020C0)
  vh.draw.text("Lua HUD (self-test)", 0.03, 0.635, 0.025, 0xFFFFFFFF)
  if tex then vh.draw.image(tex, 0.22, 0.627, 0.03, 0) end
  drew = drew + 1
  if vh.key_down("F15") then held = held + 1 end
end)
vh.after(0, function()
  local t0, g0, f0 = vh.ticks(), vh.game_time(), drew
  vh.wait(500)
  vh.emit("lua2.waited", {ms = vh.ticks() - t0, game = vh.game_time() - g0, frames = drew - f0})
end)
vh.on("lua2.ping", function(_, v) vh.emit("lua2.pong", {got = v and v.n or -1, version = VERSION}) end)
vh.on("lua2.report", function()
  vh.emit("lua2.state", {drew = drew, tex = tex ~= nil, held = held, loads = loads, pad = vh.pad() ~= nil, loud = cfg.loud,
    seen = "," .. table.concat(seen, ",") .. ",", version = VERSION})
end)
vh.on("lua2.water", function(_, v)
  local h = vh.buffer(16)
  local ok = vh.native(0x5D9D3FC0230C96F5, {x = v.x, y = v.y, z = v.z}, h)  -- WATER::GET_WATER_HEIGHT_NO_WAVES
  vh.emit("lua2.waterh", {ok = ok, h = h:f32(0)})
end)
vh.on("lua2.features", function()
  local r = {}
  local me = vh.native("PLAYER::PLAYER_PED_ID")
  local at = vh.native("ENTITY::GET_ENTITY_COORDS", me, false)
  local ok, id = pcall(vh.marker_add, at, "objective")
  r.marker = ok and id ~= nil
  if r.marker then
    r.moved = pcall(vh.marker_move, id, {x = at.x + 5, y = at.y, z = at.z})
    r.removed = pcall(vh.marker_remove, id)
  end
  local okf, fs = pcall(vh.flow_state)
  r.flow = okf and fs ~= nil
  local okh, bits = pcall(vh.hold_saves, 0)
  r.hold = okh and bits ~= nil
  local oka, auto = pcall(vh.autosave_running)
  r.autosave = oka and auto ~= nil
  r.weapon = pcall(vh.give_weapon, me, "weapon_pistol")
  local okm, bytes = pcall(vh.mem_read, vh.game_base(), 2)
  r.mem = okm and bytes == "MZ"
  vh.emit("lua2.featured", r)
end)
local sounds = {}
vh.on("lua2.audio", function()  -- A11: a quiet tone, and three more 5, 15 and 40 m from the camera (range 20)
  local c = vh.native("CAM::GET_GAMEPLAY_CAM_COORD")
  local o = {volume = 0.1, loop = true}
  local a, why = vh.audio.play("tone.wav", o)
  local near = vh.audio.play_at("tone.wav", {x = c.x + 5, y = c.y, z = c.z}, 20, o)
  local far = vh.audio.play_at("tone.wav", {x = c.x + 15, y = c.y, z = c.z}, 20, o)
  local out = vh.audio.play_at("tone.wav", {x = c.x + 40, y = c.y, z = c.z}, 20, o)
  sounds = {a, near, far, out}
  vh.emit("lua2.audioed", {a = a or 0, near = near or 0, far = far or 0, out = out or 0, why = why or ""})
end)
vh.on("lua2.audiostop", function()
  local ok = #sounds == 4
  for _, id in ipairs(sounds) do ok = vh.audio.stop(id) and ok end
  vh.emit("lua2.audiostopped", {ok = ok})
end)
)LUA";

// Writes the test mod's main.lua (VERSION, or a syntax error when VERSION is 0).
void l2WriteMain(int version) {
    std::string text = version ? kLua2Main : "local VERSION = = 3\n";
    if (version > 1) text.replace(text.find("local VERSION = 1"), 17, "local VERSION = " + std::to_string(version) + " ");
    if (FILE* f = _wfopen(besideMe(L"scripts\\vh-lua2\\main.lua").c_str(), L"wb")) fputs(text.c_str(), f), fclose(f);
}

std::atomic<int> g_l2Hooked;
uint64_t (*g_l2Original)(uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t l2Detour(uint64_t a, uint64_t b, uint64_t c, uint64_t d) { g_l2Hooked++; return g_l2Original(a, b, c, d); }

int g_l2Sub;
// Before the world settles: VIctory autosaves about 4 s after the player is there, and the test mod and ViceMenu's
// subscription see that save's two events.
void selftestLua2Prepare() {
    const std::wstring dir = besideMe(L"scripts\\vh-lua2"), slow = besideMe(L"scripts\\vh-lua2slow");
    toRecycleBin(dir, false), toRecycleBin(slow, false);
    CreateDirectoryW(besideMe(L"scripts").c_str(), nullptr);
    CreateDirectoryW(dir.c_str(), nullptr);
    CreateDirectoryW(slow.c_str(), nullptr);
    if (FILE* f = _wfopen((dir + L"\\pic.bmp").c_str(), L"wb")) {  // the HUD's picture: 8 x 8, orange
        const BITMAPFILEHEADER fh{0x4D42, 54 + 8 * 8 * 3, 0, 0, 54};
        const BITMAPINFOHEADER ih{sizeof(BITMAPINFOHEADER), 8, 8, 1, 24, BI_RGB, 8 * 8 * 3, 0, 0, 0, 0};
        std::vector<BYTE> px;
        for (int i = 0; i < 64; i++) px.insert(px.end(), {0x20, 0x80, 0xFF});
        fwrite(&fh, sizeof fh, 1, f), fwrite(&ih, sizeof ih, 1, f), fwrite(px.data(), 1, px.size(), f), fclose(f);
    }
    if (FILE* f = _wfopen((dir + L"\\tone.wav").c_str(), L"wb")) {  // A11: 1 s of 440 Hz, 22,050 Hz mono 16-bit
        std::vector<int16_t> pcm(22050);
        for (size_t i = 0; i < pcm.size(); i++) pcm[i] = static_cast<int16_t>(8000 * sin(6.283185307 * 440 * i / 22050.0));
        const uint32_t data = static_cast<uint32_t>(pcm.size() * 2), riff = 36 + data, fmtLen = 16, rate = 22050, bps = 44100;
        const uint16_t pcmTag = 1, ch = 1, align = 2, bits = 16;
        fwrite("RIFF", 1, 4, f), fwrite(&riff, 4, 1, f), fwrite("WAVEfmt ", 1, 8, f), fwrite(&fmtLen, 4, 1, f);
        fwrite(&pcmTag, 2, 1, f), fwrite(&ch, 2, 1, f), fwrite(&rate, 4, 1, f), fwrite(&bps, 4, 1, f);
        fwrite(&align, 2, 1, f), fwrite(&bits, 2, 1, f), fwrite("data", 1, 4, f), fwrite(&data, 4, 1, f);
        fwrite(pcm.data(), 2, pcm.size(), f), fclose(f);
    }
    l2WriteMain(1);
    if (FILE* f = _wfopen((slow + L"\\main.lua").c_str(), L"wb"))  // 8 ms of Lua every frame
        fputs("vh.on_frame(function() local t = os.clock() while os.clock() - t < 0.008 do end end)\n", f), fclose(f);
    g_l2Sub = eventSubscribe(g_module, "*", l2Handler, nullptr);
    g_lua.loadAll(besideMe(L"scripts"));
    buildMods();
}

void selftestLua2() {
    char d[400];
    const std::wstring dir = besideMe(L"scripts\\vh-lua2"), slow = besideMe(L"scripts\\vh-lua2slow");
    const int sub = g_l2Sub;
    const lh::Mod* mod = g_lua.find("vh-lua2");
    check("lua2: the test mod loads", mod && mod->on && sub > 0, mod ? mod->error.c_str() : "not found");
    gt::pump(1500);

    // A4: a timer waits across frames
    const std::string waited = l2Last("lua2.waited");
    snprintf(d, sizeof(d), "%s", waited.c_str());
    check("A4: vh.wait(500) in a timer goes on half a second later, frames passing meanwhile",
          l2Num(waited, "ms") >= 450 && l2Num(waited, "frames") >= 2, d);

    // A3: a held key; the pad when there is one
    onKey(VK_F15, 1, 0, FALSE, FALSE, FALSE, FALSE);
    gt::pump(500);
    onKey(VK_F15, 1, 0, FALSE, FALSE, TRUE, TRUE);
    std::string state = l2Ask("lua2.report", "{}", "lua2.state");
    snprintf(d, sizeof(d), "F15 held in %g frames; a pad %s", l2Num(state, "held"), l2Num(state, "pad") == 1 ? "is there" : "is not there here (vh.pad() nil)");
    checkAccepted("A3: a mod reads a key held in the game (vh.key_down)", l2Num(state, "held") >= 5, d,
                  l2Num(state, "pad") == 1 ? nullptr : "no pad is connected, so only the key is read (the owner OKed A3 so)");

    // A1: the HUD with its picture, drawn every frame (a picture is taken)
    snprintf(d, sizeof(d), "drew %g frames, the picture %s", l2Num(state, "drew"), l2Num(state, "tex") == 1 ? "loaded" : "NOT loaded");
    check("A1: a Lua mod draws a HUD with a picture from its folder", l2Num(state, "drew") >= 10 && l2Num(state, "tex") == 1, d);
    check("A1: a picture of the HUD", shot("lua2-hud", "overlay", [] { gt::pump(1); }), "lua2-hud");

    // B1: ViceMenu (a C++ plugin) and the Lua mod, both ways
    const std::string pong = l2Ask("lua2.ping", "{\"n\":7}", "lua2.pong");
    snprintf(d, sizeof(d), "pong %s", pong.c_str());
    check("B1: a C++ plugin and a Lua mod exchange events (eventEmit, vh.on, vh.emit, eventSubscribe)", l2Num(pong, "got") == 7, d);

    // A8: a native that fills a pointer, read from Lua, against ViceMenu's own call: the water height at a point of
    // water near the player (calmWater, walk on water's call, read through its pointer in game on 2026-12-12)
    {
        const Vector3 here = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
        float h = 0, wx = 0, wy = 0;
        bool water = false;
        for (int r = 0; r <= 12 && !water; r++)
            for (int i = -r; i <= r && !water; i++)
                for (int j = -r; j <= r && !water; j++)
                    if (std::max(std::abs(i), std::abs(j)) == r && water::calmWater(vec(here.x + i * 250.f, here.y + j * 250.f, 0), &h))
                        water = true, wx = here.x + i * 250.f, wy = here.y + j * 250.f;
        char ask[128];
        snprintf(ask, sizeof(ask), "{\"x\":%.2f,\"y\":%.2f,\"z\":0}", wx, wy);
        const std::string wh = water ? l2Ask("lua2.water", ask, "lua2.waterh") : "";
        snprintf(d, sizeof(d), "water at %.0f %.0f: ViceMenu %.2f, Lua %s", wx, wy, h, water ? wh.c_str() : "(no water within 3 km)");
        check("A8: a native that fills a pointer is read from Lua (vh.buffer)", water && l2Num(wh, "ok") != 0 && fabs(l2Num(wh, "h") - h) < 0.05, d);
    }

    // A10: the game features from Lua
    const std::string feat = l2Ask("lua2.features", "{}", "lua2.featured");
    snprintf(d, sizeof(d), "%s", feat.c_str());
    check("A10: markers, the flow state, save holds, the autosave state, give weapon and memory from Lua",
          l2Num(feat, "marker") == 1 && l2Num(feat, "moved") == 1 && l2Num(feat, "removed") == 1 && l2Num(feat, "flow") == 1 &&
              l2Num(feat, "hold") == 1 && l2Num(feat, "autosave") == 1 && l2Num(feat, "weapon") == 1 && l2Num(feat, "mem") == 1, d);

    // A11: sound from Lua. Played: the voice has played samples; play_at: the volume falls with distance (0.1 at the
    // spot, range 20 m: 0.075 at 5 m, 0.025 at 15 m, 0 at 40 m). The camera may drift a little in 1 s: 0.01 of slack.
    {
        const std::string got = l2Ask("lua2.audio", "{}", "lua2.audioed");
        gt::pump(1000);
        const int ids[4] = {static_cast<int>(l2Num(got, "a")), static_cast<int>(l2Num(got, "near")),
                            static_cast<int>(l2Num(got, "far")), static_cast<int>(l2Num(got, "out"))};
        uint64_t played[4] = {};
        float vol[4] = {-1, -1, -1, -1};
        for (int i = 0; i < 4; i++) audioState(ids[i], &played[i], &vol[i]);
        snprintf(d, sizeof(d), "%s; played %llu samples; volumes %.3f %.3f %.3f %.3f", got.c_str(),
                 static_cast<unsigned long long>(played[0]), vol[0], vol[1], vol[2], vol[3]);
        check("A11, B17: a mod plays a WAV from its folder through audioPlay (the sound device took samples)",
              ids[0] > 0 && played[0] > 0 && audioPlaying(ids[0]) == 1, d);
        check("A11, B17: play_at (audioPlayAt) gets quieter with distance (5, 15 and 40 m of a 20 m range)",
              fabs(vol[1] - 0.075f) < 0.01f && fabs(vol[2] - 0.025f) < 0.01f && vol[3] == 0.0f && vol[1] > vol[2], d);
        const std::string stopped = l2Ask("lua2.audiostop", "{}", "lua2.audiostopped");
        check("A11, B17: vh.audio.stop (audioStop) stops them", l2Num(stopped, "ok") == 1 && audioPlaying(ids[0]) == -1, stopped.c_str());
        char why[128] = "";
        const int none = audioPlay((dir + L"\\no-such.wav").c_str(), 1, FALSE);
        audioError(why, sizeof(why));
        check("B17: audioPlay of a file that isn't there gives 0 and audioError says why", none == 0 && !strcmp(why, "no such file"), why);
    }

    // A15: the slow mod is named
    gt::pump(2500);
    const lh::Mod* sm = g_lua.find("vh-lua2slow");
    snprintf(d, sizeof(d), "%.1f ms a frame on average, named %d", sm ? sm->avgMs : -1.0, sm ? sm->slowSaid : 0);
    check("A15: a mod over 5 ms a frame is named", sm && sm->slowSaid, d);
    if (sm) {  // T1, on screen: the test clears the mod's "named" flag, so the same notice comes again now for a picture
        const_cast<lh::Mod*>(sm)->slowSaid = false;
        for (ULONGLONG end = GetTickCount64() + 5000; !sm->slowSaid && GetTickCount64() < end;) gt::pump(1);
        const bool again = sm->slowSaid;
        const bool pic = again && shot("lua2-slow", "overlay", [] { gt::pump(1); });
        check("A15: the slow mod's notice on screen (picture lua2-slow)", pic, again ? "named again" : "not named again within 5 s");
    }

    // A5: ViceHook's and ViceMenu's events, as the mod and ViceMenu see them
    g_open = true, tickMenuEvents(), gt::pump(300);
    g_open = false, tickMenuEvents(), gt::pump(300);
    setWanted(2), gt::pump(2500);
    const int wantedNow = PLAYER::GET_PLAYER_WANTED_LEVEL(me());  // under larp's save the game kept it at 0 (2026-12-16)
    snprintf(d, sizeof(d), "selftest: lua2: wanted level after raising it to 2: %d", wantedNow);
    logLine(d);
    clearWanted(), gt::pump(1500);
    if (const SpawnModel* car = findModel("banshee")) {
        Vehicle v;
        Vector3 at = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me(), vec(0, 6, 0));
        if (spawnVehicle(car->key, at, ENTITY::GET_ENTITY_HEADING(me()), &v)) {
            PED::SET_PED_INTO_VEHICLE(me(), v, -1);
            gt::pump(1000);
            leaveVehicleForTest();
            gt::pump(1000);
        }
    }
    MISC::_QUEUE_SAVEGAME_OPERATION(0);  // the free-roam autosave, on this save copy
    int lastSaving = -2;
    const ULONGLONG queued = GetTickCount64();
    auto noteSaving = [&] {  // each change of autosaveRunning, and the save events so far, for the log
        const int now = autosaveRunning();
        if (now == lastSaving) return;
        lastSaving = now;
        snprintf(d, sizeof(d), "selftest: lua2: %llu ms after queueing: autosaveRunning %d; save_started %s, save_done %s",
                 GetTickCount64() - queued, now, l2Last("save_started").empty() ? "no" : "yes", l2Last("save_done").empty() ? "no" : "yes");
        logLine(d);
    };
    // Until both save events were seen (a natural autosave counts too), queueing another after 45 s
    for (ULONGLONG end = GetTickCount64() + 240000, again = queued + 45000;  // under VIctory a queued save began after 3 min
         GetTickCount64() < end && (l2Last("save_started").empty() || l2Last("save_done").empty());) {
        noteSaving();
        if (GetTickCount64() >= again) {
            again = GetTickCount64() + 45000;
            MISC::_QUEUE_SAVEGAME_OPERATION(0);
            logLine("selftest: lua2: autosave queued again");
        }
        gt::pump(50);
    }
    noteSaving();
    ENTITY::SET_ENTITY_HEALTH(me(), 0, Entity{}, FALSE, FALSE);
    for (ULONGLONG end = GetTickCount64() + 45000; GetTickCount64() < end && l2Last("player_spawned").empty();) gt::pump(250);
    gt::pump(3000);
    const std::string beforeReload = l2Ask("lua2.report", "{}", "lua2.state");  // a reload starts the mod's list again
    g_lua.loadAll(besideMe(L"scripts"));  // mods_reloading, then mod_loaded
    buildMods();
    gt::pump(1000);
    state = l2Ask("lua2.report", "{}", "lua2.state");
    std::string both, onlyCpp, missing;
    for (const char* e : {"menu_opened", "menu_closed", "wanted_changed", "entered_vehicle", "left_vehicle", "save_started", "save_done",
                          "player_died", "player_spawned", "mods_reloading", "mod_loaded", "mission_started", "mission_ended"}) {
        const bool cpp = !l2Last(e).empty() || (std::string(e) == "mod_loaded" && !l2Last("mod_loaded").empty());
        const bool lua = (state + beforeReload).find(std::string(",") + e + ",") != std::string::npos;
        (cpp && lua ? both : cpp ? onlyCpp : missing) += std::string(e) + " ";
    }
    snprintf(d, sizeof(d), "seen by ViceMenu and the mod: %s| ViceMenu only: %s| not raised: %s", both.c_str(), onlyCpp.c_str(), missing.c_str());
    logLine((std::string("selftest: lua2 events: ") + d).c_str());
    std::string expectMissing = "mission_started mission_ended ";
    if (wantedNow == 0) expectMissing = "wanted_changed " + expectMissing;  // the game didn't change it here: no event is right
    checkAccepted("A5: the built-in events reach a Lua mod and a plugin", missing == expectMissing && onlyCpp.empty(), d,
                  wantedNow ? "missions are not started by this test, so mission_started and mission_ended are not raised"
                            : "missions are not started by this test, and the game kept the wanted level at 0 here, so "
                              "wanted_changed is not raised either");

    // A6: the store survived the reload; a broken store.json doesn't stop the mod
    snprintf(d, sizeof(d), "loads %g after one reload", l2Num(state, "loads"));
    check("A6: vh.store keeps a value through a reload", l2Num(state, "loads") >= 2, d);

    // A12: vh.settings' page is listed under the mod; a change made in the menu is kept through a reload
    {
        const std::string want = trf("%s: settings", "vh-lua2");
        int sp = -1;
        for (const Item& it : g_pages[MODS_P].items)
            if (it.label == want) sp = it.page;
        Item* loud = nullptr;
        if (sp >= 0)
            for (Item& it : g_pages[sp].items)
                if (it.label == "Loud") loud = &it;
        const bool was = l2Num(state, "loud") == 1;
        if (loud) useItem(*loud);
        gt::pump(500);
        const bool changed = l2Num(l2Ask("lua2.report", "{}", "lua2.state"), "loud") == 1;
        g_lua.loadAll(besideMe(L"scripts"));
        buildMods();
        gt::pump(1000);
        const bool kept = l2Num(l2Ask("lua2.report", "{}", "lua2.state"), "loud") == 1;
        snprintf(d, sizeof(d), "%s listed: %s, Loud %s, after the switch %s, after a reload %s", want.c_str(), sp >= 0 ? "yes" : "no",
                 was ? "on" : "off", changed ? "on" : "off", kept ? "on" : "off");
        check("A12: a Lua mod's settings page is listed under it, and a change in the menu is kept", sp >= 0 && loud && !was && changed && kept, d);
        if (sp >= 0) {  // T1, on screen: the page as a player opens it from the Mods page
            g_open = true, g_stack = {0, MODS_P, sp};
            const bool pic = shot("lua2-settings", "overlay", [] { menuFrame(false); });
            snprintf(d, sizeof(d), "shown: %s", shownNow().c_str());
            g_open = false, g_stack = {0};
            check("A12: the settings page on screen (picture lua2-settings)", pic, d);
        }
    }
    if (FILE* f = _wfopen((dir + L"\\store.json").c_str(), L"wb")) fputs("{broken", f), fclose(f);
    g_lua.loadAll(besideMe(L"scripts"));
    buildMods();
    mod = g_lua.find("vh-lua2");
    const bool bad = GetFileAttributesW((dir + L"\\store.json.bad").c_str()) != INVALID_FILE_ATTRIBUTES;
    check("A6: a broken store.json is set aside and the mod still loads", mod && mod->on && bad, bad ? "store.json.bad kept" : "no store.json.bad");

    // A9: an edit reloads only that mod; a syntax error leaves the last good version running
    gt::pump(600);
    l2WriteMain(2);
    gt::pump(1500);
    std::string v2 = l2Ask("lua2.ping", "{\"n\":2}", "lua2.pong");
    l2WriteMain(0);
    gt::pump(1500);
    std::string still = l2Ask("lua2.ping", "{\"n\":3}", "lua2.pong");
    mod = g_lua.find("vh-lua2");
    snprintf(d, sizeof(d), "after the edit %s; after a syntax error %s", v2.c_str(), still.c_str());
    check("A9: editing main.lua in the game reloads that mod; a syntax error leaves the last good version running",
          l2Num(v2, "version") == 2 && l2Num(still, "version") == 2 && l2Num(still, "got") == 3 && mod && mod->on, d);

    // B3: a game function found by pattern, hooked, then unhooked: its bytes as they were
    int matches = 0;
    void* pin = patternFind("41 57 41 56 41 54 56 57 53 48 83 EC 38 48 89 D7 8B 05 ? ? ? ?", &matches);
    BYTE before[14] = {}, during[14] = {}, after[14] = {};
    int hid = 0;
    if (pin) {
        memRead(pin, before, sizeof before);
        hid = hookInstall(g_module, pin, reinterpret_cast<void*>(&l2Detour), reinterpret_cast<void**>(&g_l2Original), before, 6);
        memRead(pin, during, sizeof during);
        if (hid) hookRemove(hid);
        memRead(pin, after, sizeof after);
    }
    snprintf(d, sizeof(d), "%d match(es), hook %d, first byte %02X then %02X then %02X, called %d times while hooked", matches, hid,
             before[0], during[0], after[0], g_l2Hooked.load());
    check("B3: a game function found by pattern is hooked and unhooked; its bytes come back",
          pin && hid > 0 && memcmp(before, during, sizeof before) != 0 && memcmp(before, after, sizeof before) == 0, d);

    // B2, B6, B9: the test plugins, when rt11 put them beside ViceMenu
    int myPlugin = -1, fault = -1, slowAsi = -1;
    for (int i = 0, n = getPluginCount(); i < n; i++) {
        char name[MAX_PATH] = {};
        uint32_t err = 0;
        getPluginInfo(i, name, sizeof name, &err);
        if (!_stricmp(name, "MyPlugin.asi")) myPlugin = i;
        if (!_stricmp(name, "vh-fault.asi")) fault = i;
        if (!_stricmp(name, "vh-slow.asi")) slowAsi = i;
    }
    if (myPlugin >= 0) {
        buildPlugins();
        bool listed = false;
        for (const Item& it : g_pages[PLUGINS_P].items) listed |= it.label == "My plugin";
        check("B2: the C++ template's page shows under ViceMenu > Plugins", listed, listed ? "My plugin" : "not listed");
        int mp = -1;
        for (const Item& it : g_pages[PLUGINS_P].items)
            if (it.label == "My plugin") mp = it.page;
        if (mp >= 0) {  // T1, on screen: the plugin's page as a player opens it from Plugins
            g_open = true, g_stack = {0, PLUGINS_P, mp};
            const bool pic = shot("b2-plugin-page", "overlay", [] { menuFrame(false); });
            snprintf(d, sizeof(d), "shown: %s", shownNow().c_str());
            g_open = false, g_stack = {0};
            check("B2: the plugin's page on screen (picture b2-plugin-page)", pic, d);
        }
    }
    if (slowAsi >= 0) {
        float most = 0, avg = getPluginTime(slowAsi, &most);
        snprintf(d, sizeof(d), "vh-slow.asi %.1f ms a frame on average, %.1f at most", avg, most);
        check("B9: a slow plugin's time per frame is measured (over 5 ms)", avg > 5, d);
    }
    if (fault >= 0) {
        eventEmit("gameplug.fault", "{}"), gt::pump(600);  // its three handlers fault once each
        char name[MAX_PATH] = {};
        uint32_t err = 0;
        getPluginInfo(fault, name, sizeof name, &err);
        snprintf(d, sizeof(d), "after 3 faults: error 0x%X", err);
        check("B6: a plugin that faults three times is switched off; the others run on", err == VH_PLUGIN_SWITCHED_OFF && me().valid(), d);
    }
    eventUnsubscribe(sub);
    toRecycleBin(dir, false), toRecycleBin(slow, false);
    g_lua.loadAll(besideMe(L"scripts"));
    buildMods();
}

// ---- R5 (ViceMenu 2, part one): the word "r5" runs these parts, one per row.
Ped stSpawnPed(uint64_t key, float ahead) {
    Ped p = me(), e{};
    Vector3 at = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(p, vec(0, ahead, 0));
    spawnPed(key, at, ENTITY::GET_ENTITY_HEADING(p) + 180.f, &e);
    return e;
}

bool stBack(const char* what) {
    const bool back = backToOwn() && !g_ownPed.valid();
    check((std::string(what) + ": back to the own character").c_str(), back, back ? "back" : "not back");
    return back;
}

// M11: one model of every ped category spawns; play as and wear the look of the nearest NPC; a saved look; animals.
void selftestPeds() {
    char d[400];
    int models = 0;
    for (int g = 0; g < kPeds.count; g++) models += kPeds.groups[g].count;
    snprintf(d, sizeof(d), "%d models in %d categories", models, kPeds.count);
    check("peds: the list holds every ped model of the game's files", models >= 2540, d);
    for (int g = 0; g < kPeds.count; g++) {
        const SpawnGroup& sg = kPeds.groups[g];
        std::string tried;
        Ped e{};
        for (int i = 0; i < sg.count && i < 3 && !e.valid(); i++) {  // the first that spawns of the first three
            e = stSpawnPed(sg.models[i].key, 4.f);
            BOOL seen = e.valid() && ENTITY::DOES_ENTITY_EXIST(e) && ENTITY::IS_ENTITY_VISIBLE(e);
            tried += std::string(tried.empty() ? "" : ", ") + sg.models[i].name + (seen ? " spawned" : e.valid() ? " hidden" : " refused");
            if (!seen) deletePed(e), e = Ped{};
        }
        snprintf(d, sizeof(d), "%s", tried.c_str());
        check((std::string("peds: ") + sg.title + " spawns").c_str(), e.valid(), d);
        deletePed(e);
        WAIT(0);
    }
    // Play as the nearest NPC: a ped made 3 m ahead is the nearest one
    const SpawnModel* amb = findModel("a_f_m_aa_corporate_formal_mixed_high_00");
    // On screen (tests/shots): from behind the player, the spot 3 m ahead before and after the ped is made
    const Vector3 fw = ENTITY::GET_ENTITY_FORWARD_VECTOR(me());
    const Vector3 behind = vec(-fw.x * 4.f, -fw.y * 4.f, 2.f);
    gt::picture("ped-before", me(), behind, 300);
    Ped own = me(), npc = amb ? stSpawnPed(amb->key, 3.f) : Ped{};
    WAIT(1000);
    gt::picture("ped-spawned", me(), behind, 300);
    WAIT(500);
    Ped near_ = nearestPed();
    // The one made 3 m ahead, or one measured closer than it (someone walking by)
    const Vector3 meAt = ENTITY::GET_ENTITY_COORDS(own, FALSE);
    const float dMade = npc.valid() ? gt::dist(meAt, ENTITY::GET_ENTITY_COORDS(npc, FALSE)) : 1e9f;
    const float dNear = near_.valid() ? gt::dist(meAt, ENTITY::GET_ENTITY_COORDS(near_, FALSE)) : 1e9f;
    const bool same = near_.valid() && near_ == npc, closer = near_.valid() && near_ != own && dNear <= dMade;
    snprintf(d, sizeof(d), "made one at %.1f m, found %s at %.1f m", dMade, same ? "it" : "another", dNear);
    checkAccepted("peds: the nearest NPC is found", same || closer, d, same || !closer ? nullptr : "a ped walking by was closer");
    const bool played = playAs(npc) && me() == npc && me() == g_modelPed;
    snprintf(d, sizeof(d), "player ped %016llx:%016llx, own %016llx:%016llx", (unsigned long long)me().a, (unsigned long long)me().b,
             (unsigned long long)own.a, (unsigned long long)own.b);
    check("peds: play as the nearest NPC", played, d);
    if (played) stBack("play as");
    deletePed(npc);
    // Wear the nearest NPC's look: the player becomes a new ped of that NPC's model
    npc = amb ? stSpawnPed(amb->key, 3.f) : Ped{};
    WAIT(500);
    const uint64_t want = npc.valid() ? modelKey(npc) : 0;
    const bool wore = wearLook(npc) && me() != npc && modelKey(me()) == want && want;
    snprintf(d, sizeof(d), "model %016llx, wanted %016llx", (unsigned long long)modelKey(me()), (unsigned long long)want);
    check("peds: wear the nearest NPC's look", wore, d);
    // Saved looks: kept in ViceMenu.ini, and one becomes the player again
    const auto lookWas = g_savedLooks;
    const bool saved = wore && saveLook() && g_savedLooks.front() == want &&
                       settingsText().find(vm::hex64(want)) != std::string::npos;
    check("peds: a look is saved in ViceMenu.ini", saved, saved ? "saved" : "not saved");
    deletePed(npc);
    if (wore) stBack("wear the look");
    bool again = false;
    if (saved) {
        buildSavedLooks();
        for (auto& it : g_pages[LOOKS_SAVED_P].items)
            if (!again && it.label == lookName(want) && it.action) it.action(), again = true;
        again = again && modelKey(me()) == want;
        check("peds: a saved look is put on again", again, again ? "the saved model" : "not");
        if (me() != own) stBack("saved look");
    }
    g_savedLooks = lookWas;
    // Animals: become one, and each ability does what it says
    const SpawnModel* dog = nullptr;
    const SpawnModel* bird = nullptr;
    for (int g = 0; g < kPeds.count; g++)
        for (int i = 0; i < kPeds.groups[g].count; i++) {
            const SpawnModel& m = kPeds.groups[g].models[i];
            if (!dog && !strncmp(m.name, "crm_dog_", 8)) dog = &m;
            if (!bird && !strncmp(m.name, "crb_crow_", 9)) bird = &m;
        }
    if (dog && changeModel(*dog)) {
        Ped a = me();
        check("animals: the player is an animal", ENTITY::GET_IS_ANIMAL(a) != FALSE, dog->name);
        float z0 = ENTITY::GET_ENTITY_COORDS(a, FALSE).z, top = z0;
        animalJump();
        for (int i = 0; i < 40; i++, WAIT(25)) top = std::max(top, ENTITY::GET_ENTITY_COORDS(a, FALSE).z);
        snprintf(d, sizeof(d), "z %.2f, highest %.2f", z0, top);
        check("animals: jump", top - z0 > 1.f, d);
        Ped victim = amb ? stSpawnPed(amb->key, 1.8f) : Ped{};
        const int hp0 = ENTITY::GET_ENTITY_HEALTH(victim);
        const bool bit = animalAttack(victim);
        WAIT(200);
        snprintf(d, sizeof(d), "%.1f m away, its health %d -> %d", gt::dist(ENTITY::GET_ENTITY_COORDS(a, FALSE), ENTITY::GET_ENTITY_COORDS(victim, FALSE)),
                 hp0, ENTITY::GET_ENTITY_HEALTH(victim));
        check("animals: bite a ped", bit && ENTITY::GET_ENTITY_HEALTH(victim) < hp0, d);
        deletePed(victim);
        stBack("dog");
    } else {
        check("animals: the player is an animal", false, dog ? dog->name : "no dog in the list");
    }
    if (bird && changeModel(*bird)) {
        Ped a = me();
        float z0 = ENTITY::GET_ENTITY_COORDS(a, FALSE).z, top = z0;
        bool flew = animalFly();
        for (int i = 0; i < 50; i++, WAIT(100)) top = std::max(top, ENTITY::GET_ENTITY_COORDS(a, FALSE).z);
        snprintf(d, sizeof(d), "%s: z %.1f, highest %.1f", bird->name, z0, top);
        check("animals: a bird flies", flew && top - z0 > 5.f, d);
        stBack("bird");
    } else {
        check("animals: a bird flies", false, bird ? bird->name : "no crow in the list");
    }
}

// Standing on something, judged apart from the teleport's own ground search: after a second the player is not in
// the air, not falling, under 3 m above the ground, and its height moved under half a metre in that second.
// Standing: still for a second, not in the air, near the ground. A player put down on a slope or a step can take a few
// seconds to come to rest, so it is asked up to five times, a second apart.
bool standsOnGround(char* why, size_t n) {
    const Entity e = mover();
    WAIT(1000);
    float z0 = ENTITY::GET_ENTITY_COORDS(e, FALSE).z;
    bool ok = false;
    for (int tries = 0; tries < 5 && !ok; tries++) {
        WAIT(1000);
        const float z1 = ENTITY::GET_ENTITY_COORDS(e, FALSE).z, above = ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(e, FALSE);
        const bool air = ENTITY::IS_ENTITY_IN_AIR(e) != FALSE, falling = PED::IS_PED_FALLING(me()) != FALSE;
        ok = !air && !falling && above < 3.f && std::fabs(z1 - z0) < 0.5f;
        snprintf(why, n, "z %.1f -> %.1f, %.1f m above ground, in air %d, falling %d, after %d s", z0, z1, above, air, falling, tries + 2);
        z0 = z1;
    }
    return ok;
}

// For tools/placelist.py: every land place, visited in turn, logged when the game has no ground and no water there, or
// its ground is under water ("noworld: <hash> <name>"). Word "noworld" visits the regions (about an hour), "noworldall"
// the activity spots too; it checks nothing.
void selftestNoWorld() {
    char l[200];
    int seen = 0, empty = 0;
    const Vector3 start = ENTITY::GET_ENTITY_COORDS(mover(), FALSE);
    const bool spots = selftestOnly("noworldall");  // the 2,190 activity spots too: about three hours, not one
    for (const MapPlace& p : kPlaces) {
        if (p.water || !p.in || (!spots && p.kind >= 7)) continue;
        seen++;
        const Vector3 d = vec(p.x, p.y, 0.f);
        float z = 0, w = 0;
        bool ground = false;
        // One hop, then frames go by before the first ground probe: in the frame of the hop the collision check still
        // speaks for the old spot, and a probe there faulted inside the game (2026-12-16, three in a row switch it off).
        teleport(mover(), vec(d.x, d.y, holdZ(d)));
        WAIT(500);
        int faults = 0, loadedFor = 0;
        for (ULONGLONG end = GetTickCount64() + 10000; !ground && faults < 2 && GetTickCount64() < end; WAIT(250)) {
            ENTITY::FREEZE_ENTITY_POSITION(mover(), TRUE);
            STREAMING::REQUEST_COLLISION_AT_COORD(vec(d.x, d.y, holdZ(d)));
            loadedFor = ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(mover()) ? loadedFor + 1 : 0;
            bool faulted = false;
            ground = loadedFor >= 2 && groundZ(d, &z, &faulted);
            faults += faulted;
        }
        ENTITY::FREEZE_ENTITY_POSITION(mover(), FALSE);
        if (faults) {
            snprintf(l, sizeof(l), "noworld fault: %08X %s: the ground probe faulted", p.hash, p.name);
            logLine(l);
            // back where the sweep started, loaded, for a probe that returns: it ends ViceHook's run of faults
            teleport(mover(), start);
            for (ULONGLONG end = GetTickCount64() + 5000; GetTickCount64() < end && !ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(mover()); WAIT(100)) {}
            WAIT(1000);
            float z2;
            groundZ(start, &z2);
            continue;
        }
        const bool wet = water::calmWater(vec(d.x, d.y, 500.f), &w);
        if (!ground && !wet) {
            empty++;
            snprintf(l, sizeof(l), "noworld: %08X %s", p.hash, p.name);
            logLine(l);
        } else if (ground && wet && w > z + 0.5f) {  // the ground there is under water: the player would land in it
            empty++;
            snprintf(l, sizeof(l), "noworld: %08X %s (ground %.1f under water at %.1f)", p.hash, p.name, z, w);
            logLine(l);
        }
    }
    snprintf(l, sizeof(l), "noworld: %d of %d land places have no ground and no water", empty, seen);
    logLine(l);
}

// M14: each scenario category plays a sample: the player's on the player, an animal one on an animal of the species
// its name gives (bird chicken: a chicken), made 4 m ahead. The game's own scenario state says it took.
bool usingScenario(Ped p) { return PED::IS_PED_USING_ANY_SCENARIO(p, FALSE) || TASK::PED_HAS_USE_SCENARIO_TASK(p); }
void selftestAnimations() {
    char d[300];
    int total = 0;
    for (const ScenarioGroup& g : kScenarioGroups) total += g.count;
    snprintf(d, sizeof(d), "%d scenarios in %zu categories", total, std::size(kScenarioGroups));
    check("animations: the list holds the game's scenarios (742 or more)", total >= 742, d);
    leaveVehicleForTest();
    const Vector3 fw = ENTITY::GET_ENTITY_FORWARD_VECTOR(me());
    const Vector3 side = vec(fw.y * 3.f, -fw.x * 3.f, 1.f);
    gt::picture("anim-before", me(), side, 300);
    // The picture: lying on the ground on the back, a pose that shows plainly from above. The first ones of Sit and Lie
    // down need a chair or a beach chair, so the ped stands, though the game says the scenario plays (M29 runs).
    for (const ScenarioGroup& g : kScenarioGroups)
        for (int i = 0; i < g.count; i++)
            if (!strcmp(g.items[i].name, "lying ground onback male average")) {
                playScenario(g.items[i].hash);
                bool on = false;
                for (int k = 0; k < 40 && !on; k++, WAIT(100)) on = usingScenario(me());
                WAIT(3000);  // down on the ground
                gt::picture("anim-playing", me(), side, 300);
                stopScenario();
                WAIT(1500);
            }
    for (const ScenarioGroup& g : kScenarioGroups) {
        std::string what = std::string("animations: ") + g.title + " plays";
        if (!g.animal) {
            // Up to five of the category in turn: some play only at a prop or a spot of their own (carry a box)
            std::string didnt;
            bool on = false, off = true;
            const Scenario* sc = nullptr;
            for (int i = 0; i < g.count && i < 5 && !on; i++) {
                sc = &g.items[i];
                playScenario(sc->hash);
                for (int k = 0; k < 40 && !on; k++, WAIT(100)) on = usingScenario(me());
                stopScenario();
                WAIT(800);
                off = !usingScenario(me());
                if (!on) didnt += std::string(didnt.empty() ? "" : ", ") + sc->name;
            }
            snprintf(d, sizeof(d), "%s: playing %d, stopped %d; didn't play: %s", sc ? sc->name : "none", on, off,
                     didnt.empty() ? "none" : didnt.substr(0, 150).c_str());
            check(what.c_str(), on && off, d);
            continue;
        }
        // an animal of the species the scenario's name gives ("land mammal armadillo ...": armadillo), up to five tries
        auto animalFor = [](const std::string& n) -> const SpawnModel* {
            const size_t a = n.find(' '), b = a == std::string::npos ? a : n.find(' ', a + 1);
            if (b == std::string::npos) return nullptr;
            const std::string sp = "_" + n.substr(b + 1, n.find(' ', b + 1) - b - 1) + "_";
            for (int gi = 0; gi < kPeds.count; gi++)
                for (int m = 0; m < kPeds.groups[gi].count; m++)
                    if (!strncmp(kPeds.groups[gi].models[m].name, "cr", 2) && strstr(kPeds.groups[gi].models[m].name, sp.c_str()))
                        return &kPeds.groups[gi].models[m];
            return nullptr;
        };
        std::string didnt, played;
        int tries = 0;
        bool on = false;
        for (int i = 0; i < g.count && tries < 5 && !on; i++) {
            const SpawnModel* who = animalFor(g.items[i].name);
            if (!who) continue;
            tries++;
            Ped a = stSpawnPed(who->key, 4.f);
            if (a.valid()) {
                TASK::TASK_START_SCENARIO_IN_PLACE_HASH(a, g.items[i].hash, -1, TRUE, 0, ENTITY::GET_ENTITY_HEADING(a), FALSE);
                for (int k = 0; k < 40 && !on; k++, WAIT(100)) on = usingScenario(a);
                deletePed(a);
            }
            (on ? played : didnt) += std::string((on ? played : didnt).empty() ? "" : ", ") + g.items[i].name + " on " + who->name;
        }
        snprintf(d, sizeof(d), "playing: %s; didn't play: %s", played.empty() ? "none" : played.c_str(),
                 didnt.empty() ? "none" : didnt.substr(0, 150).c_str());
        check(what.c_str(), on, tries ? d : "no animal model of a species these scenarios name");
    }
}

// M16: a loadout is saved, then given back to a ped with no weapons (Change model's new ped), and a preset gives its
// weapons. The game's own HAS_PED_GOT_WEAPON says what each ped holds. The list and the own character as before.
void selftestWeapons() {
    char d[300];
    leaveVehicleForTest();
    giveWeapon(me(), 0x63701876);  // the Duke 1922: at least one weapon to save
    WAIT(500);
    const auto loadoutsWere = g_loadouts;
    const std::vector<uint32_t> held = heldWeapons();
    const bool saved = saveLoadout() && g_loadouts.back().weapons == held;
    const std::string name = saved ? g_loadouts.back().name : "";
    snprintf(d, sizeof(d), "%zu weapons held, saved as %s; in ViceMenu.ini %d", held.size(), name.c_str(),
             saved && settingsText().find(" " + name + "\n") != std::string::npos);
    check("weapons: the weapons held are saved as a loadout", saved && settingsText().find(" " + name) != std::string::npos, d);
    // a new ped of another model holds nothing: the loadout gives every weapon back
    const Ped own = me();
    const SpawnModel* pm = findModel("a_f_m_aa_corporate_formal_mixed_high_00");
    // Change model refuses while the game saves, and a weapon given can start an autosave (M29 run, 2026-12-17)
    for (ULONGLONG end = GetTickCount64() + 20000; gameSaving() && GetTickCount64() < end; WAIT(250)) {}
    const bool changed = pm && changeModel(*pm);
    WAIT(1000);
    const size_t bare = heldWeapons().size();
    const int got = changed && saved ? giveLoadout(g_loadouts.back().weapons) : 0;
    snprintf(d, sizeof(d), "the new ped held %zu; after the loadout %d of %zu", bare, got, held.size());
    check("weapons: a saved loadout gives its weapons back", changed && saved && bare < held.size() && got == static_cast<int>(held.size()), d);
    // a preset: each of its weapons held afterwards
    const std::vector<uint32_t> heavy = presetWeapons(kLoadoutPresets[3]);
    const int heavyGot = giveLoadout(heavy);
    snprintf(d, sizeof(d), "%s: %d of %zu held", kLoadoutPresets[3].name, heavyGot, heavy.size());
    check("weapons: a preset gives its weapons", !heavy.empty() && heavyGot == static_cast<int>(heavy.size()), d);
    if (changed) backToOwn();
    // gun modes: each one's effect on a target 6 m ahead, applied as a shot at it would
    const char* why = "applied as a shot at the target would apply it: the self-test doesn't fire the gun";
    auto target = [] {
        Entity t{};
        const SpawnModel* box = findModel("prop_am_barrel_biohazard_01a");
        if (box) spawnObject(box->key, ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me(), vec(0, 6, 0)), &t);
        WAIT(500);
        return t;
    };
    Entity t = target();
    const bool deleted = applyGunMode(1, t) && (WAIT(300), !ENTITY::DOES_ENTITY_EXIST(t));
    checkAccepted("weapons: gun mode Delete deletes the target", deleted, deleted ? "gone" : "still there", why);
    // Push on a car: a spawned prop doesn't move at all, by a force or even a set velocity (probe, 2026-12-17)
    t = Entity{};
    if (kVehicles.count && kVehicles.groups[0].count)
        spawnVehicle(kVehicles.groups[0].models[0].key, ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me(), vec(0, 7, 0)), ENTITY::GET_ENTITY_HEADING(me()), &t);
    WAIT(1000);
    Vector3 a = ENTITY::GET_ENTITY_COORDS(t, FALSE);
    applyGunMode(2, t);
    WAIT(1000);
    const float pushed = t.valid() ? gt::dist(a, ENTITY::GET_ENTITY_COORDS(t, FALSE)) : 0.f;
    snprintf(d, sizeof(d), "a car moved %.1f m in 1 s", pushed);
    checkAccepted("weapons: gun mode Push throws the target", pushed > 1.f, d, why);
    applyGunMode(3, t);
    a = ENTITY::GET_ENTITY_COORDS(t, FALSE);
    ENTITY::APPLY_FORCE_TO_ENTITY_CENTER_OF_MASS(t, 1, vec(0, 0, 40.f), FALSE, FALSE, TRUE, FALSE);
    WAIT(1000);
    const float frozenMoved = t.valid() ? gt::dist(a, ENTITY::GET_ENTITY_COORDS(t, FALSE)) : 99.f;
    snprintf(d, sizeof(d), "moved %.2f m under a push once frozen", frozenMoved);
    checkAccepted("weapons: gun mode Freeze holds the target", t.valid() && frozenMoved < 0.2f, d, why);
    const Vector3 tAt = ENTITY::GET_ENTITY_COORDS(t, FALSE), meWas = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    applyGunMode(5, t);
    WAIT(500);
    const float toTarget = gt::dist(ENTITY::GET_ENTITY_COORDS(me(), FALSE), tAt);
    snprintf(d, sizeof(d), "%.1f m from the target after", toTarget);
    checkAccepted("weapons: gun mode Teleport to takes the player to the target", toTarget < 4.f, d, why);  // on a car's roof
    teleport(me(), meWas);
    if (t.valid()) applyGunMode(1, t);
    g_loadouts = loadoutsWere;
    g_dirtyPages = true;
    snprintf(d, sizeof(d), "own character %d, %zu loadouts as before", sameEntity(me(), own), g_loadouts.size());
    check("weapons: put back as it was", sameEntity(me(), own) && heldWeapons().size() >= held.size(), d);
}

// M18: one object of each category spawns 5 m ahead (up to three tried), then it is deleted. The game says it exists.
void selftestObjects() {
    char d[300];
    int total = 0;
    for (const SpawnShelf& s : kProps)
        for (int g = 0; g < s.count; g++) total += s.groups[g].count;
    snprintf(d, sizeof(d), "%d objects in %zu categories", total, std::size(kProps));
    check("objects: the list holds every object model of the game's files (26,531 or more)", total >= 26531, d);
    leaveVehicleForTest();
    for (const SpawnShelf& s : kProps) {
        std::string didnt, made;
        for (int g = 0, tried = 0; g < s.count && made.empty() && tried < 3; g++)
            for (int i = 0; i < s.groups[g].count && made.empty() && tried < 3; i++, tried++) {
                const SpawnModel& m = s.groups[g].models[i];
                const Vector3 at = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me(), vec(0, 5, 0));
                Entity e{};
                if (spawnObject(m.key, at, &e) && e.valid()) {
                    WAIT(300);
                    if (ENTITY::DOES_ENTITY_EXIST(e)) made = m.name;
                    ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&e));
                }
                if (made.empty()) didnt += std::string(didnt.empty() ? "" : ", ") + m.name;
            }
        snprintf(d, sizeof(d), "made %s; refused: %s", made.empty() ? "none" : made.c_str(), didnt.empty() ? "none" : didnt.substr(0, 180).c_str());
        check((std::string("objects: ") + s.title + " spawns").c_str(), !made.empty(), d);
    }
    // spawn by a typed name and by a typed key: each makes the object (the prop editor's list grows by one)
    const size_t before = g_props.size();
    const bool byName = spawnTyped("prop_am_barrel_biohazard_01a") && g_props.size() == before + 1;
    const bool byKey = spawnTyped(vm::hex64(vm::name64("prop_am_barrel_biohazard_01a"))) && g_props.size() == before + 2;
    snprintf(d, sizeof(d), "by name %d, by key %d (%zu -> %zu props)", byName, byKey, before, g_props.size());
    check("objects: spawn by a typed name and by a typed key", byName && byKey, d);
    while (g_props.size() > before) {
        Entity e = g_props.back().e;
        if (ENTITY::DOES_ENTITY_EXIST(e)) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&e));
        g_props.pop_back();
    }
}

// M18 bodyguards: one is made and is in the player's group, follows when the player moves 15 m off, and fights a ped
// it is sent at (the game says it is in combat with it, or the ped was hurt). Recruiting the nearest NPC adds it to
// the group. The squad and the peds made are gone afterwards.
void selftestGuards() {
    char d[300];
    leaveVehicleForTest();
    dismissGuards();
    const Ped g = spawnGuard();
    const bool member = g.valid() && PED::IS_PED_GROUP_MEMBER(g, playerGroup(), FALSE);
    snprintf(d, sizeof(d), "made %d, in the player's group %d", g.valid(), member);
    check("bodyguards: one is made and joins the player's group", member, d);
    if (!g.valid()) return;
    // follow: the player 15 m ahead, the guard comes after
    const Vector3 there = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me(), vec(0, 15, 0));
    teleport(me(), there);
    const float d0 = gt::dist(ENTITY::GET_ENTITY_COORDS(g, FALSE), ENTITY::GET_ENTITY_COORDS(me(), FALSE));
    float d1 = d0;
    for (int k = 0; k < 120 && d1 > 6.f; k++, WAIT(100)) d1 = gt::dist(ENTITY::GET_ENTITY_COORDS(g, FALSE), ENTITY::GET_ENTITY_COORDS(me(), FALSE));
    snprintf(d, sizeof(d), "%.1f m away after the player moved, %.1f m after up to 12 s", d0, d1);
    check("bodyguards: the bodyguard follows", d0 > 10.f && d1 <= 6.f, d);
    // fight: a ped 10 m ahead, the guard sent at it
    Ped t{};
    const SpawnModel* amb = findModel("a_f_m_aa_corporate_formal_mixed_high_00");
    if (amb) spawnPed(amb->key, ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me(), vec(0, 10, 0)), 0.f, &t);
    bool fought = false;
    int hp0 = t.valid() ? ENTITY::GET_ENTITY_HEALTH(t) : 0;
    if (t.valid() && guardsAttack(t))
        for (int k = 0; k < 100 && !fought; k++, WAIT(100))
            fought = PED::IS_PED_IN_COMBAT(g, t) || ENTITY::GET_ENTITY_HEALTH(t) < hp0 || ENTITY::IS_ENTITY_DEAD(t);
    snprintf(d, sizeof(d), "target made %d; in combat or hurt %d (health %d -> %d)", t.valid(), fought, hp0,
             t.valid() ? ENTITY::GET_ENTITY_HEALTH(t) : 0);
    check("bodyguards: the bodyguard fights the ped it is sent at", fought, d);
    if (t.valid()) deletePed(t);
    // recruit: a ped 3 m ahead is the nearest NPC
    Ped r = amb ? stSpawnPed(amb->key, 3.f) : Ped{};
    WAIT(500);
    const bool joined = r.valid() && addGuard(nearestPed()) && PED::IS_PED_GROUP_MEMBER(g_guards.back(), playerGroup(), FALSE);
    snprintf(d, sizeof(d), "%zu in the squad", g_guards.size());
    check("bodyguards: the nearest NPC is recruited", joined && g_guards.size() == 2, d);
    dismissGuards();
    if (r.valid() && ENTITY::DOES_ENTITY_EXIST(r)) deletePed(r);
    snprintf(d, sizeof(d), "squad %zu, guard exists %d", g_guards.size(), ENTITY::DOES_ENTITY_EXIST(g));
    check("bodyguards: dismissed, none left", g_guards.empty() && !ENTITY::DOES_ENTITY_EXIST(g), d);
}

// M17 controls: auto drive moves the car with no one at the keys; a flying car 30 m up stays up, and falls once fly
// is off. The car is gone afterwards and the player is on foot where it started.
void goToTestStart();  // below
void selftestVehicles() {
    char d[300];
    leaveVehicleForTest();
    // from the start beach: the game finds a road node only where its paths are loaded, and in the M29 runs the part
    // began wherever the parts before left the player (no node found); a probe from the beach found one 30 m off
    goToTestStart();
    const Vector3 start = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    const SpawnModel* m = kVehicles.count && kVehicles.groups[0].count ? &kVehicles.groups[0].models[0] : nullptr;
    Vehicle car{};
    // On the nearest road, facing along it: in the start's parking lot the game's driver barely moved with any style
    // (0 to 7 m in 8 s; M29 runs and a probe, 2026-12-17). Else 6 m ahead, as before.
    alignas(16) Vector3 node{};
    alignas(16) float nodeHeading[4] = {};
    const bool road = PATHFIND::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING(start, reinterpret_cast<Any>(&node), reinterpret_cast<Any>(nodeHeading), 1, 3.f, FALSE) &&
                      gt::dist(start, node) < 300.f;
    snprintf(d, sizeof(d), "nearest road %d at %.0f %.0f %.0f, %.0f m away, heading %.0f", road, node.x, node.y, node.z, gt::dist(start, node), nodeHeading[0]);
    stInfo("vehicles: where the car is made", d);
    if (m && road) spawnVehicle(m->key, vec(node.x, node.y, node.z + 0.5f), nodeHeading[0], &car);
    else if (m) spawnVehicle(m->key, ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me(), vec(0, 6, 0)), ENTITY::GET_ENTITY_HEADING(me()), &car);
    if (car.valid()) PED::SET_PED_INTO_VEHICLE(me(), car, -1), WAIT(1500);
    snprintf(d, sizeof(d), "%s, in it %d", m ? m->name : "no vehicle in the list", car.valid() && sameEntity(myVehicle(), car));
    check("vehicles: a car is made and the player is in it", car.valid() && sameEntity(myVehicle(), car), d);
    if (!car.valid() || !sameEntity(myVehicle(), car)) return;
    // siren: each stage read back with the game's own getters
    {
        int ok = 0;
        std::string got;
        for (int stage : {2, 1, 0}) {
            setSiren(stage);
            WAIT(1500);
            const bool on = VEHICLE::IS_VEHICLE_SIREN_ON(car) != FALSE, audio = VEHICLE::IS_VEHICLE_SIREN_AUDIO_ON(car) != FALSE;
            ok += on == (stage > 0) && audio == (stage == 2);  // the player drives, so sound plays when not muted
            got += std::string(got.empty() ? "" : ", ") + kSirenNames[stage] + ": on " + (on ? "1" : "0") + " audio " + (audio ? "1" : "0");
        }
        snprintf(d, sizeof(d), "%s", got.c_str());
        check("vehicles: siren stages (off, lights only, lights and sound)", ok == 3, d);
    }
    // auto drive
    const Vector3 a0 = ENTITY::GET_ENTITY_COORDS(car, FALSE);
    S.autoDrive = autoDrive(true);
    WAIT(8000);
    const float moved = gt::dist(a0, ENTITY::GET_ENTITY_COORDS(car, FALSE));
    S.autoDrive = false;
    autoDrive(false);
    snprintf(d, sizeof(d), "moved %.1f m in 8 s", moved);
    check("vehicles: auto drive drives the car", moved > 10.f, d);
    // fly
    const Vector3 c = ENTITY::GET_ENTITY_COORDS(car, FALSE);
    ENTITY::SET_ENTITY_COORDS(car, vec(c.x, c.y, c.z + 30.f), FALSE, FALSE, FALSE, FALSE, -1.f);
    // the menu's own frame (tickFly) doesn't run while the self-test waits: run it here, as the menu does each frame
    auto frames = [](int ms) { for (ULONGLONG end = GetTickCount64() + ms; GetTickCount64() < end; WAIT(0)) tickFly(); };
    S.fly = true;
    frames(500);
    const float z0 = ENTITY::GET_ENTITY_COORDS(car, FALSE).z;
    frames(3000);
    const float z1 = ENTITY::GET_ENTITY_COORDS(car, FALSE).z;
    S.fly = false;
    frames(3000);
    const float z2 = ENTITY::GET_ENTITY_COORDS(car, FALSE).z;
    snprintf(d, sizeof(d), "flying: %.1f -> %.1f m in 3 s; fly off: %.1f m 3 s later", z0, z1, z2);
    check("vehicles: a flying car stays up, and falls once fly is off", std::fabs(z1 - z0) < 2.f && z1 - z2 > 5.f, d);
    // as it was
    leaveVehicleForTest();
    Vehicle gone = car;
    ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&gone));
    teleport(me(), start);
    WAIT(500);
}

// For tools/scenariolist.py: every people scenario, played once where the player stands; the ones the game doesn't
// start are logged ("noplay: <hash> <name>"). Word "noplay"; it takes about 45 minutes and checks nothing.
void selftestNoPlay() {
    char l[200];
    int tried = 0, didnt = 0;
    leaveVehicleForTest();
    for (const ScenarioGroup& g : kScenarioGroups) {
        if (g.animal) continue;
        for (int i = 0; i < g.count; i++) {
            tried++;
            playScenario(g.items[i].hash);
            bool on = false;
            for (int k = 0; k < 30 && !on; k++, WAIT(100)) on = usingScenario(me());
            stopScenario();
            WAIT(300);
            if (!on) {
                didnt++;
                snprintf(l, sizeof(l), "noplay: %08X %s", g.items[i].hash, g.items[i].name);
                logLine(l);
            }
        }
    }
    snprintf(l, sizeof(l), "noplay: %d of %d people scenarios didn't start where the player stands", didnt, tried);
    logLine(l);
}

// M12: the map's regions as places; 50 of them, spread over the list, each lands on the ground. Water and the regions
// outside every county (open sea around the map) are left out of the sample.
void goToTestStart();  // below
void selftestPlaces() {
    char d[300];
    goToTestStart();  // the parts before can leave the player up high (22.7 m in an M29 run), a bad spot to come back to
    int land = 0, named = 0;
    for (const MapPlace& p : kPlaces) land += !p.water && p.in, named += p.named;
    snprintf(d, sizeof(d), "%zu places, %d named in the game's text, %d on land", std::size(kPlaces), named, land);
    check("places: the list holds the map's regions and activity spots", std::size(kPlaces) >= 2757 && named > 90, d);
    // a page for each kind, the bigger ones by region; and the menu search finds a place by its name
    {
        int kinds = 0, byRegion = 0;
        for (const char* t : kPlaceKindTitles)
            for (const Page& pg : g_pages)
                if (pg.title == tr(t) && !pg.items.empty()) {
                    kinds++;
                    const Item& first = pg.items[0];
                    byRegion += first.page >= 0 && !g_pages[first.page].items.empty();
                    break;
                }
        g_query = "Little Cuba";
        buildSearch();
        bool found = false;
        for (const Item& it : g_pages[SEARCH_P].items) found |= it.label.rfind("Little Cuba  (", 0) == 0;  // a row, then its page
        g_query.clear();
        snprintf(d, sizeof(d), "%d of %zu kinds have a page, %d of them by region; search \"Little Cuba\" found it %d", kinds,
                 std::size(kPlaceKindTitles), byRegion, found);
        check("places: a page for each kind, by region, and the search finds a place", kinds == static_cast<int>(std::size(kPlaceKindTitles)) &&
                  byRegion > 5 && found, d);
    }
    const Vector3 start = ENTITY::GET_ENTITY_COORDS(mover(), FALSE);
    int tried = 0, landed = 0;
    std::string missed;
    for (int i = 0, n = 0; i < static_cast<int>(std::size(kPlaces)) && tried < 50; i++) {
        const MapPlace& p = kPlaces[i];
        if (p.water || !p.in || n++ % (land / 50) != 0) continue;
        tried++;
        teleportToward(vec(p.x, p.y, 0.f), p.name, 30000);  // a far spot's ground can take more than 20 s to stream in
        for (ULONGLONG end = GetTickCount64() + 32000; g_tp.phase == 1 && GetTickCount64() < end; WAIT(0)) tickWaypointTeleport();
        char stand[160];
        const bool stands = g_tp.landed && standsOnGround(stand, sizeof(stand));
        if (stands) {
            landed++;
        } else if (g_tp.landed) {
            missed += std::string(missed.empty() ? "" : "; ") + p.name + " (found ground, but " + stand + ")";
            stInfo((std::string("places: missed ") + p.name).c_str(), (std::string("found ground, but ") + stand).c_str());
        } else {  // why: collision around the player, ground under the point, water there
            float gz = 0, w = 0;
            const bool col = ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(mover()) != FALSE;
            const bool gr = col && groundZ(vec(p.x, p.y, 0.f), &gz), wa = water::calmWater(vec(p.x, p.y, 500.f), &w);  // only on loaded collision
            char why[160];
            snprintf(why, sizeof(why), "%s (%.0f %.0f: collision %d, ground %d, water %d at %.1f)", p.name, p.x, p.y, col, gr, wa, w);
            missed += std::string(missed.empty() ? "" : "; ") + why;
            stInfo("places: missed", why);
        }
    }
    snprintf(d, sizeof(d), "%d of %d found the ground; missed: %s", landed, tried, missed.empty() ? "none" : missed.substr(0, 260).c_str());
    check("places: a sample of 50 lands on solid ground", tried == 50 && landed == 50, d);
    // Back to where I was: one teleport, then back to where it started
    teleport(mover(), start);
    WAIT(500);
    const Vector3 from = ENTITY::GET_ENTITY_COORDS(mover(), FALSE);
    teleportToward(vec(kPlaces[0].x, kPlaces[0].y, 0.f), kPlaces[0].name, 20000);
    for (ULONGLONG end = GetTickCount64() + 22000; g_tp.phase == 1 && GetTickCount64() < end; WAIT(0)) tickWaypointTeleport();
    Item* back = findItem("Back to where I was");
    if (back) back->action();
    WAIT(500);
    const Vector3 now = ENTITY::GET_ENTITY_COORDS(mover(), FALSE);
    snprintf(d, sizeof(d), "%.1f m from where the teleport started", gt::dist(now, from));
    check("places: back to where I was", back && gt::dist(now, from) < 3.f, d);
    // Go to coordinates: typed x y, then the ground
    startNaming(NAME_COORDS, "");
    g_name = std::to_string(static_cast<int>(start.x) + 40) + " " + std::to_string(static_cast<int>(start.y));
    commitName();
    for (ULONGLONG end = GetTickCount64() + 12000; g_tp.phase == 1 && GetTickCount64() < end; WAIT(0)) tickWaypointTeleport();
    const Vector3 typed = ENTITY::GET_ENTITY_COORDS(mover(), FALSE);
    char stand[160] = "";
    const bool stands = g_tp.landed && standsOnGround(stand, sizeof(stand));
    snprintf(d, sizeof(d), "at %.1f %.1f %.1f, landed %d: %s", typed.x, typed.y, typed.z, g_tp.landed, stand);
    check("places: go to typed coordinates", stands && std::fabs(typed.x - (static_cast<int>(start.x) + 40)) < 2.f, d);
    buildNearest();
    snprintf(d, sizeof(d), "%zu rows, the first %s", g_pages[PLACES_NEAR_P].items.size(),
             g_pages[PLACES_NEAR_P].items.empty() ? "none" : g_pages[PLACES_NEAR_P].items[0].label.c_str());
    check("places: the nearest places", g_pages[PLACES_NEAR_P].items.size() == 20, d);
    // Interiors: the game's own, walked in game; 20 of them, spread over the list, each one the player ends up inside
    buildInteriors();
    snprintf(d, sizeof(d), "%zu interiors, %d named", g_interiors.size(), [] {
        int n = 0;
        for (const FoundInterior& in : g_interiors) n += interiorName(in.key) != nullptr;
        return n;
    }());
    check("places: the game's interiors are listed (565 or more)", g_interiors.size() >= 565, d);
    int shownNames = 0;
    std::set<std::string> distinct;
    for (const FoundInterior& in : g_interiors)
        if (const char* l = interiorLabel(in.at)) shownNames++, distinct.insert(l);
    snprintf(d, sizeof(d), "%d of %zu interiors have the name the game shows, %zu different names", shownNames, g_interiors.size(), distinct.size());
    check("places: interiors named as the game shows them (565 or more)", static_cast<int>(distinct.size()) >= 565, d);
    int inside = 0, tried2 = 0;
    std::string out;
    for (size_t i = 0; i < g_interiors.size() && tried2 < 20; i += std::max<size_t>(1, g_interiors.size() / 20), tried2++) {
        const FoundInterior& in = g_interiors[i];
        goIntoInterior(in);
        WAIT(500);
        const int at = INTERIOR::GET_INTERIOR_FROM_ENTITY(me());
        const int here = INTERIOR::GET_INTERIOR_AT_COORDS(ENTITY::GET_ENTITY_COORDS(me(), FALSE));
        if (at == in.id || here == in.id) inside++;
        else {
            const char* n = interiorName(in.key);
            char s[160];
            snprintf(s, sizeof(s), "%s%s (%d at %.0f %.0f %.0f, ready %d, here %d)", out.empty() ? "" : ", ", n ? n : "?", in.id,
                     in.at.x, in.at.y, in.at.z, INTERIOR::IS_INTERIOR_READY(in.id), here);
            out += s;
        }
    }
    snprintf(d, sizeof(d), "%d of %d inside; not: %s", inside, tried2, out.empty() ? "none" : out.substr(0, 300).c_str());
    check("places: into the game's interiors", tried2 == 20 && inside == 20, d);
    // back out of the last interior: the start's collision streams in first, then the player is put there again. Right
    // after a hop the collision check still speaks for the old spot, so a second goes by before it is asked.
    teleport(mover(), start);
    WAIT(1000);
    for (ULONGLONG end = GetTickCount64() + 8000; !ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(mover()) && GetTickCount64() < end; WAIT(100))
        STREAMING::REQUEST_COLLISION_AT_COORD(start);
    const Vector3 hop = ENTITY::GET_ENTITY_COORDS(mover(), FALSE);
    teleport(mover(), start);
    WAIT(500);
    {
        const Vector3 now = ENTITY::GET_ENTITY_COORDS(mover(), FALSE);
        snprintf(d, sizeof(d), "start %.1f %.1f %.1f; after the first hop %.1f %.1f %.1f; after the second %.1f %.1f %.1f; interior %d, in a vehicle %d",
                 start.x, start.y, start.z, hop.x, hop.y, hop.z, now.x, now.y, now.z, INTERIOR::GET_INTERIOR_FROM_ENTITY(me()), myVehicle().valid());
        stInfo("places: putting the player back", d);
    }
    char standEnd[160];
    const bool standsEnd = standsOnGround(standEnd, sizeof(standEnd));
    const float off = gt::dist(ENTITY::GET_ENTITY_COORDS(mover(), FALSE), start);
    snprintf(d, sizeof(d), "%.1f m from the start; %s", off, standEnd);
    check("places: put back where the part started", off < 3.f && standsEnd, d);
}

// M13: every weather type set and read back (GET_PREV_WEATHER_TYPE_HASH_NAME is the weather now); a time-cycle preset of
// each group read back by its index; night and thermal vision.
void selftestWeather() {
    char d[600];
    std::string bad;
    int ok = 0;
    const Hash weatherWas = MISC::GET_PREV_WEATHER_TYPE_HASH_NAME();  // put back at the end
    // On screen (tests/shots): one fixed camera on the player, sunny, then fog
    const Vector3 camOff = vec(4.f, 4.f, 2.f);
    setWeatherName("SUNNY");
    WAIT(3000);
    gt::picture("weather-sunny", me(), camOff, 300);
    setWeatherName("FOG");
    WAIT(8000);
    gt::picture("weather-fog", me(), camOff, 300);
    for (const WeatherType& wt : kWeatherTypes) {
        const char* w = wt.name;
        setWeatherName(w);
        bool now = false;
        for (int k = 0; k < 40 && !now; k++, WAIT(100))
            now = MISC::GET_PREV_WEATHER_TYPE_HASH_NAME() == joaat(wt.becomes) || MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME() == joaat(wt.becomes);
        if (now) ok++;
        else bad += std::string(bad.empty() ? "" : ", ") + w;
        logLine((std::string("selftest: weather ") + w + (now ? " read back" : " not read back")).c_str());
    }
    snprintf(d, sizeof(d), "%d of %zu read back; not: %s", ok, std::size(kWeatherTypes), bad.empty() ? "none" : bad.substr(0, 400).c_str());
    check("weather: every weather type is set and read back", ok == static_cast<int>(std::size(kWeatherTypes)), d);
    MISC::CLEAR_WEATHER_TYPE_PERSIST();
    // Each group's first preset gives an index of its own (two presets on one index would mean the name was not
    // what the game used), and clearing gives -1 again.
    int tcOk = 0, tcAll = 0, cleared = 0;
    std::set<int> seen;
    for (const TimecycleGroup& g : kTimecycles) {
        GRAPHICS::SET_TRANSITION_TIMECYCLE_MODIFIER(static_cast<int>(joaat(g.names[0])), 0.f);
        WAIT(100);
        const int idx = GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX();
        tcAll++, tcOk += idx >= 0 && seen.insert(idx).second;
        GRAPHICS::CLEAR_TIMECYCLE_MODIFIER();
        WAIT(100);
        cleared += GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX() == -1;
    }
    tcOk = cleared == tcAll ? tcOk : 0;
    snprintf(d, sizeof(d), "%d of %d groups' first preset took an index of its own, %d cleared to -1, %d presets in all", tcOk, tcAll, cleared, [] {
        int n = 0;
        for (const TimecycleGroup& g : kTimecycles) n += g.count;
        return n;
    }());
    check("weather: time-cycle presets", tcOk == tcAll, d);
    setThermalVision(true);
    bool th = false;
    for (int k = 0; k < 30 && !th; k++, WAIT(100)) th = GRAPHICS::GET_USINGSEETHROUGH() != FALSE;
    setThermalVision(false);
    bool thOff = false;
    for (int k = 0; k < 30 && !thOff; k++, WAIT(100)) thOff = GRAPHICS::GET_USINGSEETHROUGH() == FALSE;
    snprintf(d, sizeof(d), "on %d, off again %d", th, thOff);
    check("weather: thermal vision", th && thOff, d);
    // On screen: plain (sunny), thermal vision, night vision, each from the same camera
    MISC::CLEAR_WEATHER_TYPE_PERSIST();
    setWeatherName("SUNNY");
    WAIT(3000);
    gt::picture("look-plain", me(), camOff, 300);
    setThermalVision(true);
    gt::picture("thermal-on", me(), camOff, 300);
    setThermalVision(false);
    setNightVision(true);
    WAIT(300);
    const int nvIdx = GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX();
    gt::picture("nightvision-on", me(), camOff, 300);
    setNightVision(false);
    WAIT(300);
    snprintf(d, sizeof(d), "time-cycle index on %d, off %d", nvIdx, GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX());
    check("weather: night vision", nvIdx >= 0 && GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX() == -1, d);
    // as it was: no time-cycle preset, thermal off, the weather from before
    GRAPHICS::CLEAR_TIMECYCLE_MODIFIER();
    setThermalVision(false);
    MISC::CLEAR_OVERRIDE_WEATHER();
    MISC::SET_WEATHER_TYPE(weatherWas, TRUE, TRUE, TRUE, 0.0f, TRUE, FALSE);
    MISC::CLEAR_WEATHER_TYPE_PERSIST();
    WAIT(500);
    snprintf(d, sizeof(d), "weather %08x, was %08x; time-cycle index %d; thermal %d", MISC::GET_PREV_WEATHER_TYPE_HASH_NAME(), weatherWas,
             GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX(), GRAPHICS::GET_USINGSEETHROUGH());
    check("weather: put back as it was", (MISC::GET_PREV_WEATHER_TYPE_HASH_NAME() == weatherWas || MISC::GET_NEXT_WEATHER_TYPE_HASH_NAME() == weatherWas) &&
          GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX() == -1 && !GRAPHICS::GET_USINGSEETHROUGH(), d);
}

// M15: each player control has a check, or a line saying why this build has nothing to read.
void selftestPlayer() {
    char d[300];
    Ped p = me();
    // regeneration: x10 brings a hurt player back up faster than Off does (with no wanted level, which stops it)
    clearWanted();
    WAIT(1500);
    const int max = ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE);
    auto gain = [&](int choice) {
        setRegen(choice);
        ENTITY::SET_ENTITY_HEALTH(p, max - 60, Ped{}, FALSE, FALSE);
        const int hurt = ENTITY::GET_ENTITY_HEALTH(p);
        g_lastRegen = 0;
        for (ULONGLONG end = GetTickCount64() + 8000; GetTickCount64() < end; WAIT(0)) tickRegen();  // the menu's frame work
        return ENTITY::GET_ENTITY_HEALTH(p) - hurt;
    };
    const int off = gain(1), x10 = gain(4);
    snprintf(d, sizeof(d), "from %d of %d, 8 s: off +%d, x10 +%d, wanted %d", max - 60, max, off, x10, PLAYER::GET_PLAYER_WANTED_LEVEL(me()));
    check("player: health regeneration", x10 > off, d);
    setRegen(S.regen);
    heal();
    // focus: filled
    const float f0 = focusAmount();
    fillFocus();
    WAIT(300);
    snprintf(d, sizeof(d), "focus %.1f -> %.1f", f0, focusAmount());
    check("player: fill focus", focusAmount() > f0 || focusAmount() >= 99.f, d);
    // stamina: used up a little, then refilled
    PED::_CHANGE_PED_STAMINA(p, -20.f);
    const float s0 = PED::_GET_PED_STAMINA(p);
    PED::_RESTORE_PED_STAMINA(p, 100.f);
    WAIT(100);
    snprintf(d, sizeof(d), "stamina %.1f -> %.1f of %.1f", s0, PED::_GET_PED_STAMINA(p), PED::_GET_PED_MAX_STAMINA(p));
    check("player: refill stamina", PED::_GET_PED_STAMINA(p) > s0, d);
    // wallet and stash read (the wallet is what the cash cheat changes)
    // wallet, stash and bank, each read against another of the game's own records: the stash stat against the stash's
    // cash stack in inventory 0xC0000002 (slot f8248dc6), and Jason's total stat (fac57990) against wallet + stash +
    // checking, as the save editor found it in every save
    {
        alignas(16) uint64_t parent[16] = {}, guid[16] = {};
        const bool found = INVENTORY::INVENTORY_GET_GUID_FROM_ITEMID(static_cast<int>(0xC0000002u), reinterpret_cast<Any>(parent), 0x7C407083,
                                                                     0xf8248dc6, reinterpret_cast<Any>(guid)) != FALSE;
        const int64_t stack = found ? INVENTORY::_INVENTORY_GET_INVENTORY_ITEM_COUNT_WITH_GUID(static_cast<int>(0xC0000002u), reinterpret_cast<Any>(guid), TRUE) : -1;
        bool okTotal = false;
        const int64_t wallet = cashBalance(), stash = stashBalance(), checking = checkingBalance(), total = statInt(0xfac57990, kJason, &okTotal);
        snprintf(d, sizeof(d), "wallet $%lld, stash $%lld (its stack $%lld), checking $%lld, savings $%lld; Jason's total $%lld",
                 static_cast<long long>(wallet), static_cast<long long>(stash), static_cast<long long>(stack), static_cast<long long>(checking),
                 static_cast<long long>(savingsBalance()), static_cast<long long>(total));
        check("player: wallet, stash and bank read", wallet > 0 && stash == stack && okTotal && total == wallet + stash + checking, d);
    }
    // heat: the wanted score with two stars
    setWanted(2);
    WAIT(1000);
    const int heat = LAW::GET_WANTED_SCORE(p);
    clearWanted();
    WAIT(1000);
    const int cool = LAW::GET_WANTED_SCORE(p);
    snprintf(d, sizeof(d), "wanted 2: heat %d; cleared: heat %d, wanted %d", heat, cool, PLAYER::GET_PLAYER_WANTED_LEVEL(me()));
    check("player: heat read", heat > 0 && cool == 0 && PLAYER::GET_PLAYER_WANTED_LEVEL(me()) == 0, d);
    // the other character: switched to, and back
    const Ped own = me();
    const bool there = switchCharacter() && me() != own;
    snprintf(d, sizeof(d), "player ped %016llx:%016llx, was %016llx:%016llx", (unsigned long long)me().a, (unsigned long long)me().b,
             (unsigned long long)own.a, (unsigned long long)own.b);
    check("player: switch to the other character", there, d);
    if (there) {
        WAIT(1000);
        const bool back = switchCharacter() && me() == own;
        check("player: and back", back, back ? "back" : "not back");
        // the next part's first picture came out black right after the switch back (M29 runs, 2026-12-17): the game's
        // own camera settles first
        for (ULONGLONG end = GetTickCount64() + 10000;
             (STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS() || !CAM::IS_SCREEN_FADED_IN()) && GetTickCount64() < end; WAIT(100)) {}
        WAIT(3000);
    }
    snprintf(d, sizeof(d), "selftest: player: first person active now: %d", CAM::IS_FIRST_PERSON_CAMERA_ACTIVE(TRUE, TRUE, TRUE));
    logLine(d);
    logLine("selftest: player: first person: read only on 1.0.2.1. The game picks it from the active camera's type (0xA2E92989), "
            "and no native of the 6,829 is known to set it");
    {   // Jason and Lucia's relationship: a level of 1 to 4, as the game shows it ("Running on Empty (1/4)")
        const int rel = relationshipLevel();
        snprintf(d, sizeof(d), "%d (%08x)", rel, static_cast<uint32_t>(rel));
        checkAccepted("player: relationship read", rel >= 1 && rel <= 4, d, "read only: nothing in the menu changes it to compare against");
    }
    logLine("selftest: player: armour: not read on 1.0.2.1. No native of the 6,829 is named for armour, and no armour value was found");
    logLine("selftest: player: training levels and criminal profile: not read on 1.0.2.1. The STAT_ID natives read a stat by its "
            "hash and scope, but the game's stats file (metadata_progression_stats) holds only unnamed, empty tables, so no hash is known");
}

// M19: a picture tools/previews.py drew from the game's files shows beside its row in the prop lists. The run puts a
// VicePreviews folder from the tool beside ViceMenu.asi (rt.ps1 -Extra); a prop with a file and one with none are shown,
// and the two overlay pictures must differ beside the menu.
void selftestPreviews() {
    char d[300];
    int withPage = -1, withRow = -1, withoutPage = -1, withoutRow = -1, files = 0;
    for (int pi = 0; pi < static_cast<int>(g_pages.size()); pi++)
        for (int r = 0; r < static_cast<int>(g_pages[pi].items.size()); r++) {
            const Item& it = g_pages[pi].items[r];
            if (it.preview.kind != vm::Preview::Prop) continue;
            const std::string stem = it.preview.stem() + ".png";
            const DWORD a = GetFileAttributesW(besideMe(std::wstring(stem.begin(), stem.end()).c_str()).c_str());
            const bool has = a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY);
            files += has;
            if (has && withPage < 0) withPage = pi, withRow = r;
            const bool native = std::any_of(std::begin(vm::native::props), std::end(vm::native::props),
                                            [&](const vm::native::Binding& b) { return b.row == it.preview.key; });  // the game's own picture
            if (!has && !native && withoutPage < 0 && withPage >= 0 && pi == withPage) withoutPage = pi, withoutRow = r;
        }
    auto show = [&](const char* name, int page, int row) {
        const bool wasOpen = g_open;
        const std::vector<int> stack = g_stack;
        g_open = true;
        g_stack = {0, page};
        g_cursor[page] = row;
        int tex = -2;
        for (ULONGLONG end = GetTickCount64() + 3000; GetTickCount64() < end && tex == -2; WAIT(0)) {
            menuFrame(false);
            tex = previewTexture(g_pages[page].items[row].preview);
        }
        for (ULONGLONG end = GetTickCount64() + 600; GetTickCount64() < end; WAIT(0)) menuFrame(false);
        shot(name, "overlay", [] { menuFrame(false); });
        g_open = wasOpen;
        g_stack = stack;
        WAIT(0);
        return tex;
    };
    if (withPage < 0 || withoutPage < 0) {
        snprintf(d, sizeof(d), "%d prop pictures beside ViceMenu.asi; run tools/previews.py into VicePreviews", files);
        return void(check("previews: a picture from tools/previews.py shows beside its row", false, d));
    }
    const int none = show("preview-none", withoutPage, withoutRow), with = show("preview-prop", withPage, withRow);
    snprintf(d, sizeof(d), "%d prop pictures; %s: texture %d; %s (no file): texture %d", files,
             g_pages[withPage].items[withRow].label.c_str(), with, g_pages[withoutPage].items[withoutRow].label.c_str(), none);
    check("previews: a picture from tools/previews.py shows beside its row", with >= 0 && none < 0, d);
}

// The beach where VIctory's save starts: open ground with a road a few metres off. Parts that need either go there.
void goToTestStart() {
    teleportToward(vec(-2376.f, -5621.f, 0.f), "the self-test's start", 30000);
    for (ULONGLONG end = GetTickCount64() + 32000; g_tp.phase == 1 && GetTickCount64() < end; WAIT(0)) tickWaypointTeleport();
    WAIT(2000);
}

// "r5" runs every R5 part; "peds", "places", "weather", "player", "anims", "weapons", "objects", "squad" and "vehicles" one each.
void selftestR5() {
    const bool all = selftestOnly("r5");
    // The parts expect to start outdoors on open ground. larp's save starts in a high-rise interior (z 194), where the
    // game sets no wanted level, a car has no room and a real armchair keeps a sit going (M29 larp runs, 2026-12-17), so
    // the player starts from the beach where VIctory's save starts, whichever save is loaded.
    if (INTERIOR::GET_INTERIOR_FROM_ENTITY(me()) != 0) {
        goToTestStart();
        char d[200];
        const Vector3 at = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
        snprintf(d, sizeof(d), "started in an interior; now at %.0f %.0f %.0f, landed %d, interior %d", at.x, at.y, at.z, g_tp.landed,
                 INTERIOR::GET_INTERIOR_FROM_ENTITY(me()));
        stInfo("r5: moved to the start outdoors", d);
    }
    if (all || selftestOnly("peds")) selftestPeds();
    if (all || selftestOnly("places")) selftestPlaces();
    if (all || selftestOnly("weather")) selftestWeather();
    if (all || selftestOnly("player")) selftestPlayer();
    if (all || selftestOnly("anims")) selftestAnimations();
    if (all || selftestOnly("weapons")) selftestWeapons();
    if (all || selftestOnly("objects")) selftestObjects();
    if (all || selftestOnly("squad")) selftestGuards();
    if (all || selftestOnly("vehicles")) selftestVehicles();
    if (all || selftestOnly("previews")) selftestPreviews();
}


// The unknown-build drill (docs/NEW-BUILD.md): run with ViceHook.ini [debug] pretend_build set to a build ViceHook
// doesn't know. Every feature tied to 1.0.2.1's layout must be off and say why; natives and the menu still work. It
// also logs what a few network natives answer in story mode, for the online stand-down.
void selftestDrill() {
    char d[400], name[64] = "x";
    const int named = getGameBuildName(name, sizeof(name));
    snprintf(d, sizeof(d), "build %u, name \"%s\", story layout %s", getGameVersion(), name, gameStoryKnown() ? "known" : "unknown");
    check("drill: the game is taken for a build ViceHook doesn't know", named == 0 && !gameStoryKnown(), d);
    std::string off;
    for (const char* f : {"spawnObject", "spawnVehicle", "spawnPed", "giveWeapon", "phoneAppAdd", "getFlowState",
                          "setFlowRunning", "getFlowActiveNodes", "addStoryCash", "flowRun"})
        if (getHookFeature(f) != 0) off += std::string(f) + " ";
    check("drill: getHookFeature says 0 for every feature tied to the build", off.empty(), off.empty() ? "all 0" : off.c_str());
    Ped p{};
    VhFlow fl{};
    const bool spawned = spawnPed(0x1, ENTITY::GET_ENTITY_COORDS(me(), TRUE), 0, &p), flowed = getFlowState(&fl);
    char path[MAX_PATH * 3] = "";
    getLogPath(path, sizeof(path));
    bool ok = false;
    std::wstring wpath(path, path + strlen(path));
    const std::string log = readFileText(wpath, &ok);
    const bool said = log.find("spawnPed: off: game build") != std::string::npos;
    snprintf(d, sizeof(d), "spawnPed %s, getFlowState %s, the log %s", spawned ? "RAN" : "refused", flowed ? "READ" : "refused",
             said ? "says why" : "does NOT say why");
    check("drill: spawning and the flow refuse, and ViceHook.log says why", !spawned && !flowed && said, d);
    const Ped self = me();
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(self, TRUE);
    snprintf(d, sizeof(d), "player at %.1f %.1f %.1f", at.x, at.y, at.z);
    check("drill: natives still work (PLAYER_PED_ID, GET_ENTITY_COORDS)", ENTITY::DOES_ENTITY_EXIST(self) && (at.x || at.y), d);
    struct { uint64_t id; const char* name; } net[] = {{0xBD224F14ACBC17C1ull, "IS_PLAYER_ONLINE"},
                                                       {0x7B86339EA7F31BBCull, "NETWORK_CAN_BAIL"},
                                                       {0x9616ACA1D6EF9966ull, "NETWORK_GET_THIS_SCRIPT_IS_NETWORK_SCRIPT"},
                                                       {0x19F9E54A7C32665Eull, "NETWORK_IS_HOST_OF_THIS_SCRIPT"}};
    for (auto& n : net) {
        nativeInit(n.id);
        snprintf(d, sizeof(d), "selftest: drill: in story mode %s answers %llu", n.name,
                 static_cast<unsigned long long>(nativeCall()[0] & 0xFFFFFFFF));
        logLine(d);
    }
}

// A native that faults holding the natives' lock: GET_INTERIOR_LOCATION_AND_NAMEHASH takes the lock, then its lookup
// first writes 16 bytes to the position it was given. Given an address nothing is mapped at, that write faults under the
// lock. ViceHook gives the lock back, so the game keeps running and the next natives answer.
void selftestLock() {
    char d[300], path[MAX_PATH * 3] = "";
    alignas(16) uint64_t out[4] = {};  // out[2]: the name hash, a real address
    nativeInit(0xC3D4FD797BAE1782ull);  // INTERIOR::GET_INTERIOR_LOCATION_AND_NAMEHASH
    nativePush64(0);
    nativePush64(0x10);  // nothing is mapped there: the lookup's first write faults
    nativePush64(reinterpret_cast<uint64_t>(&out[2]));
    nativeCall();
    const int frame0 = MISC::GET_FRAME_COUNT();
    scriptWait(2000);
    const int frames = MISC::GET_FRAME_COUNT() - frame0;
    getLogPath(path, sizeof(path));
    bool ok = false;
    const std::string log = readFileText(std::wstring(path, path + strlen(path)), &ok);
    const bool faulted = log.find("native 0xC3D4FD797BAE1782: faulted") != std::string::npos;
    const bool given = log.find("native 0xC3D4FD797BAE1782: faulted holding the natives' lock: given back") != std::string::npos;
    snprintf(d, sizeof(d), "the native %s; the lock %s; %d frames in the 2 s after", faulted ? "faulted" : "did NOT fault",
             given ? "was given back" : "was NOT given back (or never taken)", frames);
    check("lock: a native that faults holding the natives' lock gives it back, and the game keeps running",
          faulted && given && frames > 10, d);
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(me(), TRUE);
    snprintf(d, sizeof(d), "player at %.1f %.1f %.1f", at.x, at.y, at.z);
    check("lock: natives answer after it", ENTITY::DOES_ENTITY_EXIST(me()) && (at.x || at.y), d);
}

// T1: one key press as a player makes it. The run script sees "selftest: press NAME KEYS", sends "key KEYS" through the
// control pipe (ViceHook hands it to plugins as typed keys) and writes shots\NAME.done; the menu runs its own frames
// meanwhile, until its key handler had the key's up and four frames more. False without the run script (no
// shots\.on), with no answer within 10 s, or when the key never came.
int g_pressN;
extern LONG g_keyUps[256];
int pressVk(const char* keys) {  // the key press() names: F1-F24, ENTER, BACK, ESC, UP, DOWN, LEFT, RIGHT
    static const struct { const char* name; int vk; } kNames[] = {{"ENTER", VK_RETURN}, {"BACK", VK_BACK}, {"ESC", VK_ESCAPE},
        {"UP", VK_UP}, {"DOWN", VK_DOWN}, {"LEFT", VK_LEFT}, {"RIGHT", VK_RIGHT}};
    for (const auto& k : kNames)
        if (!strcmp(keys, k.name)) return k.vk;
    return keys[0] == 'F' ? VK_F1 + atoi(keys + 1) - 1 : 0;
}
bool press(const char* keys) {
    char name[32];
    snprintf(name, sizeof(name), "press-%d", ++g_pressN);
    logLine((std::string("selftest: press ") + name + " " + keys).c_str());
    if (GetFileAttributesW(besideMe(L"shots\\.on").c_str()) == INVALID_FILE_ATTRIBUTES) return false;
    const std::wstring done = besideMe(L"shots\\") + std::wstring(name, name + strlen(name)) + L".done";
    // Done when the menu has had the key's up, then a few frames to act on it (not a fixed time: ticks can be slow)
    const int vk = pressVk(keys);
    const LONG upsBefore = vk ? g_keyUps[vk] : 0;
    ULONGLONG end = GetTickCount64() + 10000;
    bool answered = false;
    int framesAfter = -1;
    for (;;) {
        menuFrame(false);
        const ULONGLONG now = GetTickCount64();
        if (!answered && DeleteFileW(done.c_str())) answered = true;
        if (answered && framesAfter < 0 && (!vk || g_keyUps[vk] != upsBefore)) framesAfter = 0;
        if (framesAfter >= 0 && ++framesAfter > 4) return true;
        if (answered && framesAfter < 0 && now >= end) {
            logLine((std::string("selftest: press ") + name + ": the menu never had the key").c_str());
            return false;
        }
        if (!answered && now >= end) {
            logLine((std::string("selftest: press ") + name + ": no answer within 10 s").c_str());
            return false;
        }
    }
}
// What the menu shows now, read back from its own state: "closed" or "PAGE TITLE / ROW".
std::string shownNow() {
    if (!g_open) return "closed";
    const Page& p = g_pages[g_stack.back()];
    const int c = g_cursor[g_stack.back()];
    return p.title + " / " + (c >= 0 && c < static_cast<int>(p.items.size()) ? p.items[c].label : "(no row)");
}

// T1: ViceMenu driven by keys along one path per page of the main page: F4 opens it, Down to each row, Enter shows its
// page, a picture of it, Backspace back to the row; F4 closes it. The page and row are read back after each press.
void selftestKeys() {
    char d[700];
    g_asked = true;  // the update question would come first at the first open
    g_stack = {0};
    g_cursor[0] = 0;
    g_open = false;
    bool ok = press("F4");
    snprintf(d, sizeof(d), "the key went through %d; now %s", ok, shownNow().c_str());
    check("keys: F4 opens ViceMenu on the main page, first row", ok && g_open && g_stack.size() == 1 && g_cursor[0] == 0, d);
    ok = shot("keys-main", "overlay", [] { menuFrame(false); });
    check("keys: a picture of the main page", ok, "keys-main");
    const int rows = static_cast<int>(g_pages[0].items.size());
    for (int i = 0; i < rows && g_open; i++) {
        if (i > 0) ok = press("DOWN");
        const Item it = g_pages[0].items[i];
        const bool on = ok && g_open && g_stack.size() == 1 && g_cursor[0] == i;
        if (it.page < 0) {  // an action or a value on the main page: only the row is checked, nothing is run
            snprintf(d, sizeof(d), "now %s", shownNow().c_str());
            check(("keys: Down reaches row " + std::to_string(i) + " (" + it.label + ")").c_str(), on, d);
            continue;
        }
        const bool entered = press("ENTER") && g_open && g_stack.back() == it.page;
        const std::string there = shownNow();
        char name[40];
        snprintf(name, sizeof(name), "keys-page-%02d", i);
        const bool pic = shot(name, "overlay", [] { menuFrame(false); });
        const bool back = press("BACK") && g_open && g_stack.size() == 1 && g_cursor[0] == i;
        snprintf(d, sizeof(d), "Down to the row %d; Enter showed %s %d; picture %s %d; Backspace back on the row %d (now %s)",
                 on, there.c_str(), entered, name, pic, back, shownNow().c_str());
        check(("keys: row " + std::to_string(i) + " (" + it.label + ") opens its page and Backspace comes back").c_str(),
              on && entered && pic && back, d);
    }
    ok = press("F4");
    snprintf(d, sizeof(d), "the key went through %d; now %s", ok, shownNow().c_str());
    check("keys: F4 closes it", ok && !g_open, d);
}

// D1, D4: another project's plugin under ViceHook's VISE or ScriptHook VI host. ViceMenu.selftest holds "others KEY"
// (the key that opens the plugin's menu; ViceMenu's own open key is moved off it in ViceMenu.ini for the run). Checks
// that ViceHook.log says it loaded on a host, that it runs 20 s with no fault line, and pictures before and after KEY.
// ---- part "helpers": B18, ViceHook's helpers for menus (money, give an item, time-cycle, outfits, a ped in an outfit)
void selftestHelpers() {
    char d[600];
    // Money: each read, the wallet against ViceMenu's own read of it
    const int64_t wallet = moneyGet(VH_MONEY_WALLET), stash = moneyGet(VH_MONEY_STASH), checking = moneyGet(VH_MONEY_CHECKING),
                  savings = moneyGet(VH_MONEY_SAVINGS);
    snprintf(d, sizeof(d), "wallet $%lld (ViceMenu reads $%lld), stash $%lld, checking $%lld, savings $%lld", static_cast<long long>(wallet),
             static_cast<long long>(cashBalance()), static_cast<long long>(stash), static_cast<long long>(checking), static_cast<long long>(savings));
    check("B18: moneyGet reads the wallet, the stash and both bank accounts", wallet >= 0 && wallet == cashBalance() && stash >= 0 &&
              checking >= 0 && savings >= 0, d);
    // Give an item: a weapon the player hasn't got, by its item key, with a count; then currency_cash, to see what a
    // give of cash does
    uint32_t key = 0;
    for (size_t g = 0; g < std::size(kWeapons) && !key; g++)
        for (int i = 0; i < kWeapons[g].count && !key; i++)
            if (!WEAPON::HAS_PED_GOT_WEAPON(me(), kWeapons[g].weapons[i].key, 0, FALSE)) key = kWeapons[g].weapons[i].key;
    const BOOL gave = key ? giveItem(me(), key, 1) : FALSE;
    snprintf(d, sizeof(d), "item 0x%08X: giveItem %d, HAS_PED_GOT_WEAPON %d", key, gave, key ? WEAPON::HAS_PED_GOT_WEAPON(me(), key, 0, FALSE) : 0);
    check("B18: giveItem gives an item by its key", gave && WEAPON::HAS_PED_GOT_WEAPON(me(), key, 0, FALSE), d);
    const int64_t before = moneyGet(VH_MONEY_WALLET);
    const BOOL cash = giveItem(me(), 0x7C407083, 100);
    WAIT(500);
    snprintf(d, sizeof(d), "giveItem(currency_cash, 100) %d: wallet $%lld -> $%lld", cash, static_cast<long long>(before),
             static_cast<long long>(moneyGet(VH_MONEY_WALLET)));
    stInfo("B18: a give of cash", d);
    const int64_t was = moneyGet(VH_MONEY_WALLET);
    const BOOL paid = moneyAdd(VH_MONEY_WALLET, 250);
    int64_t now = was;
    for (int i = 0; i < 40 && now == was; i++) WAIT(50), now = moneyGet(VH_MONEY_WALLET);
    snprintf(d, sizeof(d), "moneyAdd %d: wallet $%lld -> $%lld", paid, static_cast<long long>(was), static_cast<long long>(now));
    check("B18: moneyAdd pays $250 into the wallet", paid && now == was + 250, d);
    const BOOL took = moneyAdd(VH_MONEY_WALLET, -250);
    int64_t after = now;
    for (int i = 0; i < 40 && after == now; i++) WAIT(50), after = moneyGet(VH_MONEY_WALLET);
    snprintf(d, sizeof(d), "moneyAdd -250 %d: wallet $%lld -> $%lld", took, static_cast<long long>(now), static_cast<long long>(after));
    check("B18: moneyAdd takes $250 out of the wallet", took && after == now - 250, d);
    // a deposit into the stash, read back from the stat the game keeps of it
    static const char* const kKind[] = {"", "the stash", "checking", "savings"};
    for (int k = VH_MONEY_STASH; k <= VH_MONEY_STASH; k++) {  // the bank: not done yet (moneyAdd refuses it)
        const int64_t b0 = moneyGet(k);
        const BOOL in = moneyAdd(k, 100);
        int64_t b1 = b0;
        for (int i = 0; i < 60 && b1 == b0; i++) WAIT(50), b1 = moneyGet(k);
        snprintf(d, sizeof(d), "moneyAdd %d: %s $%lld -> $%lld; wallet $%lld", in, kKind[k], static_cast<long long>(b0),
                 static_cast<long long>(b1), static_cast<long long>(moneyGet(VH_MONEY_WALLET)));
        char what[96];
        snprintf(what, sizeof(what), "B18: moneyAdd deposits $100 into %s", kKind[k]);
        check(what, in && b1 == b0 + 100, d);
    }
    // Time-cycle: a modifier on, at half strength, and off
    const bool on = timecycleSet(joaat("EquipmentNightVision"), 0.5f) != FALSE;
    const int idx = GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX();
    WAIT(500);
    timecycleClear();
    snprintf(d, sizeof(d), "set %d, index on %d, off %d", on, idx, GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX());
    check("B18: timecycleSet puts a modifier on, timecycleClear takes it off", on && idx >= 0 && GRAPHICS::GET_TIMECYCLE_MODIFIER_INDEX() == -1, d);
    // Outfits: the player's look saved and put on a ped spawned in front, the ped's look on the player, then the
    // player's own back
    const uint32_t mine = outfitSave(me());
    const SpawnModel* amb = findModel("a_f_m_aa_corporate_formal_mixed_high_00");
    Ped other{};
    if (amb) spawnPed(amb->key, ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me(), vec(0, 3, 0)), ENTITY::GET_ENTITY_HEADING(me()) + 180.f, &other);
    WAIT(1000);
    const uint32_t theirs = other.valid() ? outfitSave(other) : 0;
    const BOOL onOther = other.valid() && mine ? outfitApply(other, mine) : FALSE;
    const BOOL onMe = theirs ? outfitApply(me(), theirs) : FALSE;
    WAIT(1000);
    shot("helpers-outfit", "window", [] { WAIT(0); });
    const BOOL back = mine ? outfitApply(me(), mine) : FALSE;
    snprintf(d, sizeof(d), "saved mine 0x%08X, the ped's 0x%08X; mine on the ped %d, theirs on me %d, mine back %d", mine, theirs, onOther, onMe, back);
    check("B18: outfitSave and outfitApply put one ped's outfit on another and back", mine && theirs && onOther && onMe && back, d);
    // A ped in an outfit
    Ped dressed{};
    const BOOL made = amb ? spawnPedOutfit(amb->key, ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me(), vec(2, 3, 0)),
                                           ENTITY::GET_ENTITY_HEADING(me()) + 180.f, mine, &dressed) : FALSE;
    snprintf(d, sizeof(d), "spawnPedOutfit %d, ped made %d", made, dressed.valid());
    check("B18: spawnPedOutfit makes a ped in a saved outfit", made && dressed.valid(), d);
    WAIT(1000);
    shot("helpers-dressed", "window", [] { WAIT(0); });
    outfitRelease(mine), outfitRelease(theirs);
    for (Ped* p : {&other, &dressed})
        if (p->valid()) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(p));

    // B5: worldGetAll lists the player, and a ped, a vehicle and an object made now; every entry is a live entity of
    // its kind; counts before and after
    static Entity all[70000];
    auto has = [](int kind, Entity e, int* n) {
        *n = worldGetAll(kind, all, static_cast<int>(std::size(all)));
        for (int i = 0; i < *n && i < static_cast<int>(std::size(all)); i++)
            if (all[i] == e) return true;
        return false;
    };
    auto allOfKind = [](int kind, int n) {
        int bad = 0;
        for (int i = 0; i < n && i < static_cast<int>(std::size(all)); i++)
            bad += !ENTITY::DOES_ENTITY_EXIST(all[i]) || !(kind == VH_WORLD_PEDS ? ENTITY::IS_ENTITY_A_PED(all[i])
                                                           : kind == VH_WORLD_VEHICLES ? ENTITY::IS_ENTITY_A_VEHICLE(all[i])
                                                                                       : ENTITY::IS_ENTITY_AN_OBJECT(all[i]));
        return bad;
    };
    int peds0 = 0, veh0 = 0, obj0 = 0;
    const bool playerListed = has(VH_WORLD_PEDS, me(), &peds0);
    veh0 = worldGetAll(VH_WORLD_VEHICLES, nullptr, 0), obj0 = worldGetAll(VH_WORLD_OBJECTS, nullptr, 0);
    Ped wp{};
    Vehicle wv{};
    Object wo{};
    const SpawnModel *car = findModel("banshee"), *barrel = findModel("prop_am_barrel_biohazard_01a");
    if (amb) spawnPed(amb->key, ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me(), vec(-2, 4, 0)), 0.f, &wp);
    if (car) spawnVehicle(car->key, ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me(), vec(0, 9, 0)), 0.f, &wv);
    if (barrel) spawnObject(barrel->key, ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me(), vec(3, 4, 0)), &wo);
    WAIT(500);
    int peds1 = 0, veh1 = 0, obj1 = 0;
    const bool pedListed = wp.valid() && has(VH_WORLD_PEDS, wp, &peds1);
    const int badPeds = allOfKind(VH_WORLD_PEDS, peds1);
    const bool vehListed = wv.valid() && has(VH_WORLD_VEHICLES, wv, &veh1);
    const int badVeh = allOfKind(VH_WORLD_VEHICLES, veh1);
    const bool objListed = wo.valid() && has(VH_WORLD_OBJECTS, wo, &obj1);
    const int badObj = allOfKind(VH_WORLD_OBJECTS, obj1);
    snprintf(d, sizeof(d), "peds %d -> %d (player %d, new %d, not a live ped %d); vehicles %d -> %d (new %d, bad %d); objects %d -> %d (new %d, bad %d); pickups %d",
             peds0, peds1, playerListed, pedListed, badPeds, veh0, veh1, vehListed, badVeh, obj0, obj1, objListed, badObj,
             worldGetAll(VH_WORLD_PICKUPS, nullptr, 0));
    check("B5: worldGetAll lists the player and a ped, a vehicle and an object made now, each a live entity of its kind",
          playerListed && pedListed && vehListed && objListed && !badPeds && !badVeh && !badObj, d);
    // pickups: the ped made above, armed and killed, drops its weapon; the list reads, has more than before, and each
    // entry is one DOES_PICKUP_EXIST knows
    const int pickups0 = worldGetAll(VH_WORLD_PICKUPS, nullptr, 0);
    if (wp.valid()) {
        giveItem(wp, 0x63701876, 1);
        ENTITY::SET_ENTITY_HEALTH(wp, 0, Ped{}, FALSE, FALSE);
        WAIT(3000);
    }
    const int pickups = worldGetAll(VH_WORLD_PICKUPS, all, static_cast<int>(std::size(all)));
    int badPickups = 0;
    for (int i = 0; i < pickups && i < static_cast<int>(std::size(all)); i++) badPickups += !OBJECT::DOES_PICKUP_EXIST(all[i]);
    snprintf(d, sizeof(d), "%d pickups before the armed ped died, %d after, %d not known to DOES_PICKUP_EXIST", pickups0, pickups, badPickups);
    check("B5: worldGetAll lists the pickups, the dropped weapon's too, each one the game knows", pickups > pickups0 && pickups0 >= 0 && !badPickups, d);
    if (wp.valid()) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&wp));
    if (wv.valid()) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&wv));
    if (wo.valid()) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&wo));
}

// ---- part "frame": B10, drawing in the game's own frame. The run sets ViceHook.ini [overlay] in_frame. On: a present
// callback clears the top-left corner cyan and the overlay draws a magenta box, and the frame as presented (frameshot
// through the control pipe: PrintWindow pictures of larp's window come back black) must show both. Off: the swap
// chain isn't hooked, and the frame has no magenta box (the overlay is in its own window).
int g_frameCalls;
void frameCyan(const VhPresent* p, void*) {
    g_frameCalls++;
    const float cyan[4] = {0, 1, 1, 1};
    const D3D12_RECT r{0, 0, p->width / 20, p->height / 20};
    static_cast<ID3D12GraphicsCommandList*>(p->commandList)
        ->ClearRenderTargetView(D3D12_CPU_DESCRIPTOR_HANDLE{static_cast<SIZE_T>(p->rtv)}, cyan, 1, &r);
}
void selftestFrame() {
    const bool on = GetPrivateProfileIntW(L"overlay", L"in_frame", 0, besideMe(L"ViceHook.ini").c_str()) != 0;
    stInfo("ViceHook.ini [overlay] in_frame", on ? "1" : "0");
    const auto magenta = [] {
        drawRect(0.45f, 0.45f, 0.1f, 0.1f, 0xFF00FFFF);
        WAIT(0);
    };
    if (!on) {
        for (ULONGLONG end = GetTickCount64() + 2500; GetTickCount64() < end;) magenta();
        check("with in_frame off nothing changes: the swap chain isn't hooked", !presentSeen(), "presentSeen FALSE");
        shot("frame-off", "frame", magenta);  // frameshot hooks Present now: the box is in the overlay's window, not in the frame
        return;
    }
    for (ULONGLONG end = GetTickCount64() + 2500; GetTickCount64() < end;) magenta();
    check("frames go through the hook", presentSeen() != FALSE, "presentSeen");
    const int id = presentRegister(frameCyan, nullptr);
    g_frameCalls = 0;
    for (ULONGLONG end = GetTickCount64() + 1000; GetTickCount64() < end;) magenta();
    char b[160];
    snprintf(b, sizeof(b), "id %d, %d calls in 1 s", id, g_frameCalls);
    check("presentRegister: its callback runs each frame", id > 0 && g_frameCalls >= 10, b);
    shot("frame-in", "frame", magenta);
    const bool gone = presentUnregister(id) != FALSE;
    WAIT(200);
    const int after = g_frameCalls;
    WAIT(500);
    snprintf(b, sizeof(b), "%d calls in the 0.5 s after", g_frameCalls - after);
    check("presentUnregister: the callback stops", gone && g_frameCalls == after, b);
    const bool wasOpen = g_open;
    const std::vector<int> stack = g_stack;
    shot("frame-closed", "frame");
    g_open = true;
    g_stack = {0};
    for (ULONGLONG end = GetTickCount64() + 600; GetTickCount64() < end; WAIT(0)) menuFrame(false);
    shot("frame-menu", "frame", [] {
        menuFrame(false);
        WAIT(0);
    });
    g_open = wasOpen;
    g_stack = stack;
}

// ---- part "hud": B11, the game's own HUD from plugins (the objective line), read back from the game
void selftestHud() {
    char d[700];
    char was[300] = "";
    hudObjectiveGet(was, sizeof(was));
    const char* words = "ViceHook test: reach the marker";
    const BOOL set = hudObjective(words, 20000);
    char now[300] = "";
    const int n = hudObjectiveGet(now, sizeof(now));
    WAIT(1500);
    const bool pic = shot("hud-objective", "window", [] { WAIT(0); });
    snprintf(d, sizeof(d), "before \"%s\"; hudObjective %d; the line holds \"%s\" (%d bytes); picture %d", was, set, now, n, pic);
    check("B11: hudObjective puts a line in the game's objective, read back from the game", set && !strcmp(now, words), d);
    const BOOL cleared = hudObjectiveClear();
    now[0] = 0;
    hudObjectiveGet(now, sizeof(now));
    snprintf(d, sizeof(d), "hudObjectiveClear %d; the line holds \"%s\"", cleared, now);
    check("B11: hudObjectiveClear takes it away", cleared && !now[0], d);
    // the hint box: shown, what the game says of it (its message status) while up and after hudHintClear
    const int hint = hudHint("ViceHook test", "A hint from a plugin, through the game's own hint box", 20.f);
    WAIT(1500);
    const int up = hint ? hudMessageStatus(hint) : -1;
    const bool hintPic = shot("hud-hint", "window", [] { WAIT(0); });
    if (hint) hudHintClear(hint);
    WAIT(1500);
    const int down = hint ? hudMessageStatus(hint) : -1;
    snprintf(d, sizeof(d), "hudHint id %d; message status 0x%X while up, 0x%X after hudHintClear; picture %d", hint, up, down, hintPic);
    check("B11: hudHint posts a hint the game takes, and its status changes when it is cleared", hint > 0 && up != down, d);
    // a subtitle: the renderer's handle count goes up by one, and a picture
    const int subs0 = hudSubtitleCount();
    const uint32_t sub = hudSubtitle("ViceHook test: a subtitle from a plugin", 6000);
    const int subs1 = hudSubtitleCount();
    WAIT(1500);
    const bool subPic = shot("hud-subtitle", "window", [] { WAIT(0); });
    const BOOL subGone = sub ? hudSubtitleClear(sub) : FALSE;
    snprintf(d, sizeof(d), "hudSubtitle handle %u; the renderer's count %d -> %d; cleared %d; picture %d", sub, subs0, subs1, subGone, subPic);
    check("B11: hudSubtitle shows a subtitle through the game's renderer (its count goes up by one), hudSubtitleClear takes it down",
          sub && subs0 >= 0 && subs1 == subs0 + 1 && subGone, d);
    // a tip and a toast: the game gives each an id, and a picture of each
    const int tip = hudNotice(VH_NOTICE_TIP, "ViceHook test: a tip from a plugin", 10.f);
    WAIT(1500);
    const bool tipPic = shot("hud-tip", "window", [] { WAIT(0); });
    if (tip) hudNoticeClear(VH_NOTICE_TIP, tip);
    const int toast = hudNotice(VH_NOTICE_TOAST, "ViceHook test: a toast from a plugin", 10.f);
    WAIT(1500);
    const bool toastPic = shot("hud-toast", "window", [] { WAIT(0); });
    if (toast) hudNoticeClear(VH_NOTICE_TOAST, toast);
    snprintf(d, sizeof(d), "tip id %d (picture %d), toast id %d (picture %d)", tip, tipPic, toast, toastPic);
    check("B11: hudNotice posts a tip and a toast the game takes (an id each)", tip > 0 && toast > 0, d);
    // a prompt: the game reports it valid while it is up, and not after hudPromptDelete
    const int prompt = hudPrompt("ViceHook test prompt");
    WAIT(1000);
    const BOOL promptUp = prompt ? hudPromptShown(prompt) : FALSE;
    const bool promptPic = shot("hud-prompt", "window", [] { WAIT(0); });
    if (prompt) hudPromptDelete(prompt);
    WAIT(500);
    const BOOL promptGone = prompt ? !hudPromptShown(prompt) : FALSE;
    snprintf(d, sizeof(d), "hudPrompt handle %d; the game has it %d; after hudPromptDelete gone %d; picture %d", prompt, promptUp, promptGone, promptPic);
    check("B11: hudPrompt makes a prompt the game has, and hudPromptDelete removes it", prompt && promptUp && promptGone, d);
}

void selftestOthers() {
    char d[600];
    bool ok = false;
    const std::string word = readFileText(besideMe(L"ViceMenu.selftest"), &ok);
    const size_t at = word.find("others");
    std::string key = at == std::string::npos ? "" : word.substr(at + 6);
    key.erase(0, key.find_first_not_of(" \t\r\n"));
    key = key.substr(0, key.find_first_of(" \t\r\n"));
    char path[MAX_PATH * 3] = "";
    getLogPath(path, sizeof(path));
    auto logText = [&] { bool r = false; return readFileText(std::wstring(path, path + strlen(path)), &r); };
    std::string hosted;
    for (const char* host : {"VISE plugin ", "ScriptHook VI plugin "}) {
        const std::string log = logText();
        for (size_t p = log.find(host); p != std::string::npos; p = log.find(host, p + 1)) {
            const size_t e = log.find('\n', p);
            const std::string line = log.substr(p, e == std::string::npos ? std::string::npos : e - p);
            if (line.find("on ViceHook's") != std::string::npos)
                hosted += line + "; ";
        }
    }
    snprintf(d, sizeof(d), "%s", hosted.empty() ? "no plugin line says it loaded on a host" : hosted.c_str());
    check("others: the plugin loaded on ViceHook's VISE or ScriptHook VI host", !hosted.empty(), d);
    const size_t faultsBefore = [&] { const std::string l = logText(); size_t n = 0; for (size_t p = l.find("faulted"); p != std::string::npos; p = l.find("faulted", p + 1)) n++; return n; }();
    gt::pump(20000);
    const std::string after = logText();
    size_t faults = 0;
    for (size_t p = after.find("faulted"); p != std::string::npos; p = after.find("faulted", p + 1)) faults++;
    snprintf(d, sizeof(d), "%zu fault lines in ViceHook.log during 20 s of play with it", faults - faultsBefore);
    check("others: it runs 20 s with no fault", faults == faultsBefore, d);
    if (key.empty()) return logLine("selftest: others: no open key given (ViceMenu.selftest: others KEY)");
    const bool before = shot("others-before", "overlay", [] { gt::pump(1); });
    const bool pressed = press(key.c_str());
    gt::pump(2000);
    const bool open = shot("others-open", "overlay", [] { gt::pump(1); });
    press(key.c_str());  // closed again
    snprintf(d, sizeof(d), "pictures before %d, after %s %d, the key went through %d", before, key.c_str(), open, pressed);
    check("others: pictures before and after its open key (compared by shotcheck)", before && open && pressed, d);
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
    shot("guard-back");
    ULONGLONG t = GetTickCount64();
    for (; GetTickCount64() < t + 60000 && !g_ownPed.valid(); WAIT(100)) guardSaves(), modelAfterSave();
    snprintf(d, sizeof(d), "after %llu s: model %016llx (want %016llx), own parked %d, autosave %d", (GetTickCount64() - t) / 1000,
             (unsigned long long)modelKey(me()), (unsigned long long)pm->key, sameEntity(g_ownPed, own), autosaveRunning());
    check("guard: the model again once the save is written (#72)", g_ownPed.valid() && modelKey(me()) == pm->key &&
              sameEntity(g_ownPed, own), d);
    backToOwn();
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

// The story flow exports, with a stop and start of the flow. Last in the full run: after the flow restarts, every
// window picture of the T1 runs came out black (change-model, About, #18, #17; vh-improve's retries, 2026-12-17).
void selftestFlow() {
    char d[300];
    if (!gameStoryKnown()) return;
    {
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
    if (selftestOnly("hold")) return logLine("selftest: hold: in the world, no checks (for the console and the pipe)");
    gt::start();
    if (selftestOnly("lua2")) selftestLua2Prepare();  // after gt::start's reload of the Lua mods
    // T1: every run starts the same: noon and sunny weather, whatever the save left
    CLOCK::SET_CLOCK_TIME(12, 0, 0, FALSE);
    setWeather(0);  // sunny
    logLine("selftest: the start: 12:00, weather sunny");
    gt::pump(15000);  // let the world settle after loading (Garage may bring the last car back meanwhile)
    // Garage first: the checks after teleport the player, and the last car comes back while the player is near.
    if (selftestOnly("edge")) {
        selftestEdge();
        return;
    }
    if (selftestOnly("lock")) {
        selftestLock();
        selftestDone("(part)");
        return;
    }
    if (selftestOnly("drill")) {
        selftestDrill();
        selftestDone("(part)");
        return;
    }
    if (selftestOnly("frame")) {
        selftestFrame();
        selftestDone("(part)");
        return;
    }
    if (selftestOnly("hud")) {
        selftestHud();
        selftestDone("(part)");
        return;
    }
    if (selftestOnly("helpers")) {
        selftestHelpers();
        selftestDone("(part)");
        return;
    }
    if (selftestOnly("others")) {
        selftestOthers();
        selftestDone("(part)");
        return;
    }
    if (selftestOnly("keys")) {
        selftestKeys();
        selftestDone("(part)");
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
    if (selftestOnly("lua2")) {
        selftestLua2();
        selftestDone("(part)");
        if (selftestOnly("crash")) {  // B7: last, as it ends the game: vh-crash.asi crashes on a thread of its own
            logLine("selftest: crash: asking vh-crash.asi to crash the game");
            eventEmit("gameplug.crash", "{}");
            WAIT(5000);
        }
        return;
    }
    if (selftestOnly("draw")) {
        selftestDraw();
        selftestDone("(part)");
        return;
    }
    if (selftestOnly("noplay")) {
        selftestNoPlay();
        selftestDone("(noplay)");
        return;
    }
    if (selftestOnly("noworld")) {
        selftestNoWorld();
        selftestDone("(noworld)");
        return;
    }
    if (selftestOnly("r5") || selftestOnly("peds") || selftestOnly("places") || selftestOnly("weather") || selftestOnly("player") ||
        selftestOnly("anims") || selftestOnly("weapons") || selftestOnly("objects") ||
        selftestOnly("squad") || selftestOnly("vehicles") || selftestOnly("previews")) {
        selftestR5();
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
    buildMods();  // the self-test loaded the Lua mods itself: Main > Time is the time mod's page
    int h0 = CLOCK::GET_CLOCK_HOURS();
    if (Item* hour = findItem("Hour +1")) hour->action();  // the built-in time mod's item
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
    stInfo("max wanted level read", d);
    snprintf(d, sizeof(d), "%s", HUD::IS_WAYPOINT_ACTIVE() ? "set" : "not set");
    stInfo("waypoint query", d);
    // The waypoint teleport's ground wait (issue #9), toward a point 300 m away: no native sets a waypoint.
    Vector3 from = ENTITY::GET_ENTITY_COORDS(m, FALSE);
    teleportToward(vec(from.x + 300.f, from.y + 300.f, 0.f));
    for (ULONGLONG end = GetTickCount64() + 10000; g_tp.phase == 1 && GetTickCount64() < end; WAIT(0))
        tickWaypointTeleport();
    Vector3 to = ENTITY::GET_ENTITY_COORDS(m, FALSE);
    float dx = to.x - g_tp.dest.x, dy = to.y - g_tp.dest.y;
    snprintf(d, sizeof(d), "at %.1f %.1f %.1f, toward %.1f %.1f", to.x, to.y, to.z, g_tp.dest.x, g_tp.dest.y);
    check("waypoint teleport", g_tp.phase == 0 && dx * dx + dy * dy < 9.f, d);
    char stand[160] = "";
    const bool stands = g_tp.landed && standsOnGround(stand, sizeof(stand));
    check("waypoint teleport found the ground", stands, stand);
    // back where the step started: the point 300 m off can be a gap against a wall, where the game's camera draws black
    teleport(m, from);
    for (ULONGLONG end = GetTickCount64() + 5000; !ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(m) && GetTickCount64() < end; WAIT(100))
        STREAMING::REQUEST_COLLISION_AT_COORD(from);
    WAIT(1000);
    snprintf(d, sizeof(d), "$%lld", static_cast<long long>(cashBalance()));
    stInfo("cash balance read", d);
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
    // M1: options are found too, on any page, and work from the search page (Speedometer is on a page of its own)
    g_query = "speedometer";
    buildSearch();
    const bool speedWas = S.showSpeed;
    Item* row = nullptr;
    for (auto& it : g_pages[SEARCH_P].items)
        if (it.flag == &S.showSpeed) row = &it;
    if (row) useItem(*row);
    snprintf(d, sizeof(d), "%s; Speedometer %s, then %s", row ? row->label.c_str() : "not found", speedWas ? "on" : "off",
             S.showSpeed ? "on" : "off");
    check("search: an option on another page is found and switched from the search page", row && S.showSpeed != speedWas, d);
    stShowPage("search-page", SEARCH_P);
    if (row) useItem(*row);  // back as it was
    // M2: an option as a favourite, on the Favourites page and in ViceMenu.ini; one whose row is gone is left out
    auto favsWere = g_favItems;
    g_favItems = {"Speedometer", "An option that is gone"};
    buildDynamic();
    bool favRow = false, goneShown = false;
    for (auto& it : g_pages[FAV_P].items) {
        favRow |= it.flag == &S.showSpeed;
        goneShown |= it.label.find("An option that is gone") != std::string::npos;
    }
    const auto backAgain = vm::splitNames(vm::Ini::parse(settingsText()).get("favourites", "items"), 50);
    snprintf(d, sizeof(d), "%zu rows on Favourites; ViceMenu.ini gives back %zu names", g_pages[FAV_P].items.size(), backAgain.size());
    check("favourites: an option is a favourite, kept in ViceMenu.ini; a gone one is left out",
          favRow && !goneShown && backAgain == g_favItems, d);
    stShowPage("favourites-page", FAV_P);
    g_favItems = favsWere;
    buildDynamic();
    {   // M5: a file in ViceMenu-lang adds a language without a rebuild
        const std::wstring dir = besideMe(L"ViceMenu-lang"), file = dir + L"\\xx-test.txt";
        CreateDirectoryW(dir.c_str(), nullptr);
        if (FILE* f = _wfopen(file.c_str(), L"wb")) fputs("# language: Test\n# code: xx-test\n# machine-made: no\nPlayer\tPLAYER XX\n", f), fclose(f);
        const int was = g_langChoice;
        stShowPage("lang-before", MAIN);
        loadLanguages(true);
        int found = -1;
        for (size_t i = 0; i < g_langs.size(); i++)
            if (g_langs[i].code == "xx-test") found = static_cast<int>(i) + 2;
        g_langChoice = found;
        pickLanguage();
        const std::string shown = tr("Player");
        rebuildAll();  // the pages in the test language
        stShowPage("lang-test", MAIN);
        DeleteFileW(file.c_str());
        RemoveDirectoryW(dir.c_str());  // only when it is empty: a folder of your own stays
        loadLanguages(true);
        g_langChoice = was;
        rebuildAll();
        snprintf(d, sizeof(d), "%zu languages; Player shows as \"%s\"", g_langs.size(), shown.c_str());
        check("languages: a file in ViceMenu-lang adds a language without a rebuild", found >= 2 && shown == "PLAYER XX", d);
    }
    {   // Every page's rows to ViceMenu-items.txt (page, title, id, kind, label): the list M9's split must keep
        if (FILE* f = _wfopen(besideMe(L"ViceMenu-items.txt").c_str(), L"wb")) {
            for (size_t pi = 0; pi < g_pages.size(); pi++)
                for (const Item& it : g_pages[pi].items) {
                    const char* kind = it.model ? "model" : it.page >= 0 ? "page" : it.flag ? "toggle" : it.value ? "choice"
                                     : it.onStep ? "stepper" : it.action ? "action" : "info";
                    fprintf(f, "%zu\t%s\t%s\t%s\t%s\n", pi, g_pages[pi].title.c_str(), it.id.c_str(), kind, it.label.c_str());
                }
            fclose(f);
        }
    }
    {   // M10: a Lua mod zip installed, run, switched off and removed, all without leaving the game
        const std::wstring work = besideMe(L"ViceHook-selftest-zip"), zip = besideMe(L"vh-selftest-mod.zip");
        const std::wstring mod = besideMe(L"scripts\\vh-selftest-mod");
        toRecycleBin(work, false), toRecycleBin(mod, false), DeleteFileW(zip.c_str());
        CreateDirectoryW(work.c_str(), nullptr);
        CreateDirectoryW((work + L"\\scripts").c_str(), nullptr);
        CreateDirectoryW((work + L"\\scripts\\vh-selftest-mod").c_str(), nullptr);
        if (FILE* f = _wfopen((work + L"\\scripts\\vh-selftest-mod\\main.lua").c_str(), L"wb"))
            fputs("vh.page('Selftest mod'):action('Hi', function() end)\n", f), fclose(f);
        const bool zipped = runTar(L"-a -cf \"" + zip + L"\" -C \"" + work + L"\" scripts", nullptr);
        const bool installed = zipped && installZip(zip);
        tickModJobs();
        g_lua.loadAll(besideMe(L"scripts"));
        const lh::Mod* sm = g_lua.find("vh-selftest-mod");
        const bool runs = sm && sm->on && sm->pages.size() == 1;
        switchLuaMod("vh-selftest-mod", false);
        g_lua.loadAll(besideMe(L"scripts"));
        sm = g_lua.find("vh-selftest-mod");
        const bool off = sm && !sm->on && sm->switchedOff && settingsText().find("off=vh-selftest-mod") != std::string::npos;
        const bool removed = toRecycleBin(mod);
        switchLuaMod("vh-selftest-mod", true);
        g_lua.loadAll(besideMe(L"scripts"));
        const bool gone = removed && !g_lua.find("vh-selftest-mod");
        g_luaReload = g_keepModsPage = false;
        toRecycleBin(work, false), DeleteFileW(zip.c_str());
        snprintf(d, sizeof(d), "zipped %d, installed %d, runs %d, switched off and kept off %d, removed to the Recycle Bin %d",
                 zipped, installed, runs, off, gone);
        check("mods: a zip installed, switched off and removed without leaving the game", installed && runs && off && gone, d);
    }
    {   // M9: Main > Time is the built-in time mod's page, with the ids the C++ page had (hotkeys and favourites use them)
        buildMods();  // the mods step just above loaded the Lua mods again
        std::string ids;
        for (const Item& it : g_pages[TIME_P].items) ids += (ids.empty() ? "" : "|") + it.id;
        const lh::Mod* tm = g_lua.find("time");
        const bool same = ids == "Hour +1|Hour -1|Morning (07:00)|Noon (12:00)|Evening (19:00)|Midnight (00:00)|Freeze clock|"
                                 "Follow PC clock|Game speed";
        snprintf(d, sizeof(d), "time mod %s; ids %s", tm ? (tm->builtin() ? "built in" : "from scripts\\time") : "not loaded",
                 ids.substr(0, 150).c_str());
        check("time page: the built-in Lua mod, same ids as before", tm && tm->on && same && findItem("Freeze clock"), d);
    }
    {   // M8: a profile saved, everything off, the profile used again, every setting reset; all acted on at once
        const auto was = fieldValues();
        const auto profilesWere = g_profiles;
        S.god = S.superJump = true;
        S.runRate = 0;
        vm::keepProfile(g_profiles, "selftest", fieldValues());
        settingsOff();
        const bool off = !S.god && !S.superJump && S.runRate == 0;
        useProfile("selftest");
        const bool used = S.god && S.superJump && S.runRate == 0;
        settingsReset();
        const bool reset = !S.god && !S.superJump && S.runRate == 2 && S.enterSpawned;
        const bool kept = settingsText().find("[profile: selftest]") != std::string::npos;
        g_profiles = profilesWere;
        setFields(was);
        snprintf(d, sizeof(d), "everything off %d, the profile back %d, reset %d, in ViceMenu.ini %d", off, used, reset, kept);
        check("profiles: switching a profile applies it at once; everything off; reset", off && used && reset && kept, d);
    }
    {   // M6: every help text in help.h reaches a row of a built page (by the row's English name)
        std::set<std::string> ids;
        for (const Page& pg : g_pages)
            for (const Item& it : pg.items)
                if (!helpKey(it).empty()) ids.insert(helpKey(it));
        int reached = 0;
        std::string missing;
        for (auto& h : kHelp) {
            const std::string k = h.first;
            if (ids.count(k) || k == "Forget a saved vehicle" || k == "Forget a saved position") reached++;  // shown once one is saved
            else if (missing.size() < 160) missing += std::string(missing.empty() ? "" : ", ") + h.first;
        }
        snprintf(d, sizeof(d), "%d of %zu reach a row; not found: %s", reached, std::size(kHelp), missing.empty() ? "none" : missing.c_str());
        check("help: every help text reaches its row", reached == static_cast<int>(std::size(kHelp)), d);
    }
    {   // M4: a theme file changes the look while the game runs, and the look comes back without it
        const std::wstring tp = besideMe(L"ViceMenu.theme");
        if (GetFileAttributesW(tp.c_str()) != INVALID_FILE_ATTRIBUTES) {
            stInfo("theme: a theme file changes the look without a restart", "not run: you have a ViceMenu.theme");
        } else {
            stShowPage("theme-before", MAIN);
            if (FILE* f = _wfopen(tp.c_str(), L"wb")) fputs("accent = 0x40C040FF\nlayout = Right\n", f), fclose(f);
            int waited = 0;
            for (; waited < 50 && !(g_theme.accent == 0x40C040FF && X > 0.5f); waited++) WAIT(100), applyTheme();
            const bool changed = g_theme.accent == 0x40C040FF && X > 0.5f;
            stShowPage("theme-file", MAIN);
            DeleteFileW(tp.c_str());
            for (int i = 0; i < 50 && g_themeFile.have; i++) WAIT(100), applyTheme();
            snprintf(d, sizeof(d), "accent %08X and the Right layout after %d ms; back to Misc's look: %s", g_theme.accent,
                     waited * 100, g_themeFile.have ? "no" : "yes");
            check("theme: a theme file changes the look without a restart", changed && !g_themeFile.have, d);
        }
    }
    g_query.clear();
    buildSearch();
    size_t cars = g_garage.size();
    saveVehicle();
    bool saved = g_garage.size() == cars + 1 && g_garage.back().look[0] == 1;
    Entity again = saved ? spawnSaved(g_garage.back()) : Entity{};
    snprintf(d, sizeof(d), "saved %d, spawned %016llx:%016llx", saved, (unsigned long long)again.a, (unsigned long long)again.b);
    check("garage: save the painted vehicle and spawn it again with its looks", saved && again.valid(), d);
    // M17: every part it had is on the copy (read back from the game), and the line in ViceMenu.ini reads back the same
    if (saved && again.valid()) {
        std::vector<uint32_t> back(1024);
        const int n = getVehicleParts(again, back.data(), static_cast<int>(back.size()));
        back.resize(n > 0 && n <= 1024 ? n : 0);
        int have = 0;
        for (uint32_t pt : g_garage.back().parts) have += std::find(back.begin(), back.end(), pt) != back.end();
        char first[16] = "";
        if (!g_garage.back().parts.empty()) snprintf(first, sizeof(first), " | %X", g_garage.back().parts[0]);
        const bool inIni = first[0] && settingsText().find(first) != std::string::npos;
        snprintf(d, sizeof(d), "%zu parts saved, %d of them on the copy (%d parts in all); in ViceMenu.ini %d", g_garage.back().parts.size(),
                 have, n, inIni);
        check("garage: every part of a saved vehicle is on the copy", !g_garage.back().parts.empty() && inIni &&
                  have == static_cast<int>(g_garage.back().parts.size()), d);
    }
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
        auto bar = [&] {
            drawRect(0.3f, 0.3f, wide, 0.09f, 0x0E1118E8);
            drawText(sample, 0.3f, 0.3f, 0.03f, 0xFFFFFFFF, 0);
            drawText(sample, 0.3f + wide, 0.345f, 0.03f, 0x2EE6D6FF, 2);
            WAIT(0);
        };
        for (ULONGLONG until = GetTickCount64() + 1000; GetTickCount64() < until;) bar();
        check("overlay: a picture of the bar and its two texts", shot("text-width", "overlay", bar), "text-width");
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
        stInfo("NumLock as the menu sees it", d);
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
        g_hotPressed.push_back({VK_F13, ""});
        handleInput();
        saveSettings(true);
        disk = iniOnDisk();
        snprintf(d, sizeof(d), "god %d after F13, F13 refused for a second item %d, ini %s F13=God mode", S.god, refused,
                 disk.find("F13=God mode\n") != std::string::npos ? "has" : "lacks");
        check("hotkey: F13 turns God mode on with the menu closed, saved, a taken key refused",
              S.god && refused && disk.find("F13=God mode\n") != std::string::npos, d);
        {   // M7: Ctrl+F14 through the key handler, set to work where the player isn't, then where they are; LB+X
            auto press = [](std::initializer_list<DWORD> keys) {
                for (DWORD k : keys) onKey(k, 1, 0, FALSE, FALSE, FALSE, FALSE);
                for (DWORD k : keys) onKey(k, 1, 0, FALSE, FALSE, TRUE, TRUE);
                handleInput();
            };
            const int now = PED::IS_PED_IN_ANY_VEHICLE(PLAYER::PLAYER_PED_ID(), FALSE, FALSE, FALSE) ? 2 : 1;
            std::string why;
            S.god = false;
            const bool set = g_bind.setHotkey("God mode", VK_F14, &why, CH_CTRL, 0, 3 - now);
            press({VK_CONTROL, VK_F14});
            const bool elsewhere = !S.god;
            g_bind.setWhen("God mode", now, &why);
            press({VK_CONTROL, VK_F14});
            const bool here = S.god;
            press({VK_F14});  // F14 without Ctrl: not this hotkey
            const bool plain = S.god;
            g_bind.setHotkey("God mode", 0, &why, 0, padBit(VK_GAMEPAD_LEFT_SHOULDER) | padBit(VK_GAMEPAD_X));
            press({VK_GAMEPAD_LEFT_SHOULDER, VK_GAMEPAD_X});
            const bool pad = !S.god;
            snprintf(d, sizeof(d), "set %d; %s: not run where it doesn't work %d, run where it does %d, F14 alone left it %d; LB+X %d",
                     set, now == 2 ? "in a vehicle" : "on foot", elsewhere, here, plain, pad);
            check("bindings: Ctrl+F14 runs only where it is set to work; a pad combo runs too", set && elsewhere && here && plain && pad, d);
            S.god = true;  // as the F13 step left it
            g_bind.setHotkey("God mode", VK_F13, &why);
        }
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
                                  joined.find("Patterns: 29 of 29 engine patterns resolved") != std::string::npos,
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
        gt::pictureHere("change-model-own");
        bool changed = pm && changeModel(*pm);
        Ped as = me();
        snprintf(d, sizeof(d), "on foot %d, ped %016llx:%016llx model %016llx (want %016llx), own %016llx parked %d", !car.valid() ||
                 !myVehicle().valid(), (unsigned long long)as.a, (unsigned long long)as.b, (unsigned long long)modelKey(as),
                 (unsigned long long)(pm ? pm->key : 0), (unsigned long long)ownKey, sameEntity(g_ownPed, own));
        check("change model: the player is a new ped of the chosen model", changed && !sameEntity(as, own) && pm &&
                  modelKey(as) == pm->key && sameEntity(g_ownPed, own), d);
        gt::pictureHere("change-model");
        for (ULONGLONG end = GetTickCount64() + 3000; GetTickCount64() < end; WAIT(0)) tickHeld();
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
        {"zh-CN main page", {0}, [] {
            for (size_t i = 0; i < g_langs.size(); i++)
                if (g_langs[i].code == "zh-CN") g_langChoice = static_cast<int>(i) + 2;
            g_rebuildAll = true;
        }},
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
    selftestKeys();  // it leaves the menu as a player would, closed by F4
    selftestFlow();  // last: the game draws black for a while after the flow restarts
    selftestDone();
}

// One frame of the menu: keys, the page, drawing. The self-test's keys part runs it too, between its presses.
void menuFrame(bool restored) {
    readHookKeys();
    handleInput();
    g_lua.frame();
    tickHeld();
    tickUpdate();
    tickModJobs();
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
    modelAfterSave();
    tickMenuEvents();
    WAIT(0);
}

void scriptMain() {
    g_numLock = (GetKeyState(VK_NUMLOCK) & 1) != 0;
    recallPeds();
    loadSettings();
    pickLanguage();
    build();
    char hello[160];
    snprintf(hello, sizeof(hello), "ViceMenu ready on game build %u, %s; ViceMenu.ini: %d values not read", getGameVersion(),
             g_lang ? g_lang->code.c_str() : "English", g_iniBad);
    logLine(hello);
    // Every event on ViceHook's bus goes to the Lua mods (queued: handed to them in their next frame). Before
    // the self-test, whose Lua mods use the bus too.
    if (auto sub = hookProc<decltype(::eventSubscribe)>("eventSubscribe"))
        sub(g_module, "*", [](const char* name, const char* json, void*) { g_lua.event(name, json); }, nullptr);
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
        menuFrame(restored);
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
