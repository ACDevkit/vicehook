// ViceHookTest.asi: ViceHook's in-game self-test, without a menu. Built with the repo (CMakeLists.txt), never in the
// release zip. With ViceHookTest.selftest beside it, once in the world it checks ViceHook's exports in the game and logs
// each check to ViceHook.log as "selftest PASS|FAIL [strict|accepted: WHY]: WHAT (DETAIL)", then
// "selftest: done ...". The run script runs it with -NoMenu. ViceMenu's own checks stay in ViceMenu (menu/menu.cpp).
//
// A word in ViceHookTest.selftest runs one part instead of the default one: "drill" a build ViceHook doesn't know (with
// ViceHook.ini [debug] pretend_build), "lock" a native faulting under the natives' lock, "frame" drawing in the game's
// own frame (ViceHook.ini [overlay] in_frame on or off), "hud" the game's HUD from plugins (B11), "helpers" the helpers
// for menus (B18, B5), "others KEY" another project's plugin on the VISE or ScriptHook VI host, "phone" a phone tile,
// "marker" map markers, "draw" the 0.11.0 drawing calls, "pipe" natives through the control pipe (K1, needs the run
// script), "textlabel" text labels from plugins (W2, needs the run script), "loose" loose files through vicerpf_mods.dll
// (C1, C4, needs the run's loose folder), "stream" loose streamed props (C2, needs the run's loose folder and script),
// "picture" UI pictures of the game by name and key (W3, needs the run script), "debuglink" the debug link over the
// control pipe (W11: lua @MOD, menu, log, a frame picture; needs the run script and the Lua mod "garage"),
// "map" a loose map file moving an object (W10, needs the run's loose folder and script), "picturelua" a UI picture
// from Lua (W3, vh.texture in the garage mod, through the pipe), "lua" Lua
// mods under ViceLua.asi with no ViceMenu (L1, L2; needs the run's files), "luau" VISE's Luau scripts under
// ViceLuau.asi (L3; needs the run's files), "nofilter" the nofilter script under ViceLuau.asi holding its time-cycle
// values (L3 on W6; needs the run's files), "fields" game fields by name (B25; with ViceLua.asi and scripts\vh-fields
// for the Lua checks), "keys" keys in use (B26; with ViceLua.asi and scripts\vh-keys), "crash" vh-crash.asi crashing the game for its crash report,
// "drive" driving styles and a heli mission on a road near the W10 spot (G14), "hold" no checks (for the console and the pipe). With no word: natives, spawning, the overlay, nativeWatch, the
// test plugins (B3, B6, B9) and the story flow.
#include <windows.h>
#include <d3d12.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <iterator>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "../sdk/inc/natives.h"
#include "../menu/weaponlist.h"

namespace {

HMODULE g_module;
const wchar_t* const kWordFile = L"ViceHookTest.selftest";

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
Ped me() { return PLAYER::PLAYER_PED_ID(); }
Vector3 vec(float x, float y, float z) { return Vector3{x, y, z, 0}; }
std::wstring besideMe(const wchar_t* file) {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(g_module, path, MAX_PATH);
    std::wstring p = path;
    return p.substr(0, p.find_last_of(L"\\/")) + L"\\" + file;
}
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
// ViceHook.log since the plugins were last loaded: from the last "plugins unloaded" line (a reload, as in a live game,
// tools/live.py), else all of it (a fresh boot). A check that looks for a line in the log reads only this, so a line an
// earlier run left can't pass it. Read from the end: a live game's log can pass readFileText's 1 MB.
std::string logSinceLoad() {
    char path[MAX_PATH * 3] = "";
    getLogPath(path, sizeof(path));
    std::string text;
    if (FILE* f = fopen(path, "rb")) {
        _fseeki64(f, 0, SEEK_END);
        const long long size = _ftelli64(f), from = size > (8ll << 20) ? size - (8ll << 20) : 0;
        _fseeki64(f, from, SEEK_SET);
        text.resize(static_cast<size_t>(size - from));
        text.resize(fread(text.data(), 1, text.size(), f));
        fclose(f);
    }
    const size_t at = text.rfind("plugins unloaded");
    return at == std::string::npos ? text : text.substr(at);
}
std::string narrow(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
// An export the ViceHook.dll beside the game lacks (an older one): its check fails instead of the plugin's load.
bool lacks(const char* name) {
    HMODULE host = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&scriptRegister), &host);
    return !host || !GetProcAddress(host, name);
}
std::string flowText(const char* line, bool* ok = nullptr) {
    static char out[65536];
    int r = flowRun(line, out, sizeof(out));
    if (ok) *ok = r != 0;
    return out;
}
// The wallet as the game counts it: the cash item (currency_cash) in the player's inventory.
int64_t cashBalance() {
    int inv = INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED(me());
    return INVENTORY::_INVENTORY_GET_INVENTORY_ITEM_COUNT_WITH_ITEMID(inv, 0x7C407083, TRUE);
}
// MS of game frames.
void pump(int ms) {
    for (ULONGLONG end = GetTickCount64() + ms; GetTickCount64() < end;) WAIT(0);
}

// The models the parts spawn, by their 64-bit keys (menu/spawnlist.h has every one).
struct SpawnModel { const char* name; uint64_t key; };
const SpawnModel kModels[] = {{"a_f_m_aa_corporate_formal_mixed_high_00", 0x05FE32FB3876D61Dull},
                              {"banshee", 0x4892BE1F9E76DE37ull},
                              {"brigade", 0x813B4B530E463889ull},  // a police car: it has a siren
                              {"prop_am_gurney_01a", 0x69A90EE1885248A2ull},
                              {"prop_am_barrel_biohazard_01a", 0xA547D832EDF2E103ull}};
const SpawnModel* findModel(const char* name) {
    for (const SpawnModel& m : kModels)
        if (!strcmp(m.name, name)) return &m;
    return nullptr;
}
enum { SPAWN_OBJECT, SPAWN_VEHICLE, SPAWN_PED };
// M, 5 m in front of the player.
Entity spawnModel(int kind, const SpawnModel& m) {
    Ped p = me();
    Vector3 at = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(p, vec(0, 5, 0));
    float h = ENTITY::GET_ENTITY_HEADING(p);
    Entity e{};
    BOOL ok = kind == SPAWN_VEHICLE ? spawnVehicle(m.key, at, h, &e)
              : kind == SPAWN_PED   ? spawnPed(m.key, at, h + 180.f, &e)
                                    : spawnObject(m.key, at, &e);
    return ok ? e : Entity{};
}

// ---- the log lines rt.ps1 reads (the same as ViceMenu's)
bool selftestOnly(const char* word) {  // a whole word of the file: "luau" isn't "lua", "lua2" isn't "lua"
    bool ok = false;
    std::istringstream in(readFileText(besideMe(kWordFile), &ok));
    for (std::string w; in >> w;)
        if (w == word) return true;
    return false;
}
int g_stPass, g_stFail, g_stAccepted;
void stInfo(const char* what, const char* detail) {
    char b[1200];
    snprintf(b, sizeof(b), "selftest INFO: %s (%s)", what, detail);
    logLine(b);
}
void checkAccepted(const char* what, bool ok, const char* detail, const char* why) {
    char b[1400];
    snprintf(b, sizeof(b), "selftest %s [%s%s]: %s (%s)", ok ? "PASS" : "FAIL", why ? "accepted: " : "strict", why ? why : "",
             what, detail);
    logLine(b);
    (ok ? g_stPass : g_stFail)++;
    if (ok && why) g_stAccepted++;
}
void check(const char* what, bool ok, const char* detail) { checkAccepted(what, ok, detail, nullptr); }
// A picture asked of the run script ("selftest: picture NAME KIND"); waits for shots\NAME.done beside the plugin, or
// shots\NAME.none when the script can't take it. Without the script (no shots\.on) it only logs the line. FRAME runs
// each frame meanwhile.
bool shot(const char* name, const char* kind = "window", const std::function<void()>& frame = nullptr) {
    logLine((std::string("selftest: picture ") + name + " " + kind).c_str());
    if (GetFileAttributesW(besideMe(L"shots\\.on").c_str()) == INVALID_FILE_ATTRIBUTES) return true;
    const std::wstring done = besideMe(L"shots\\") + std::wstring(name, name + strlen(name)) + L".done";
    const std::wstring none = besideMe(L"shots\\") + std::wstring(name, name + strlen(name)) + L".none";
    for (ULONGLONG end = GetTickCount64() + 15000; GetTickCount64() < end;) {
        if (DeleteFileW(done.c_str())) return true;
        if (GetFileAttributesW(none.c_str()) != INVALID_FILE_ATTRIBUTES) {
            bool ok = false;
            std::string why = readFileText(none, &ok);
            DeleteFileW(none.c_str());
            logLine((std::string("selftest: picture ") + name + ": not taken: " + why).c_str());
            return false;
        }
        if (frame) frame();
        else WAIT(100);
    }
    logLine((std::string("selftest: picture ") + name + ": none came within 15 s").c_str());
    return false;
}
// One key press through the run script ("selftest: press NAME KEYS": it sends "key KEYS" through the control pipe and
// writes shots\NAME.done), then a few frames for whoever reads the key. False without the script or with no answer.
int g_pressN;
bool press(const char* keys) {
    char name[32];
    snprintf(name, sizeof(name), "press-%d", ++g_pressN);
    logLine((std::string("selftest: press ") + name + " " + keys).c_str());
    if (GetFileAttributesW(besideMe(L"shots\\.on").c_str()) == INVALID_FILE_ATTRIBUTES) return false;
    const std::wstring done = besideMe(L"shots\\") + std::wstring(name, name + strlen(name)) + L".done";
    for (ULONGLONG end = GetTickCount64() + 10000; GetTickCount64() < end; WAIT(0))
        if (DeleteFileW(done.c_str())) {
            for (int i = 0; i < 5; i++) WAIT(0);
            return true;
        }
    logLine((std::string("selftest: press ") + name + ": no answer within 10 s").c_str());
    return false;
}
// A part that reloads the plugins itself calls this just before: the counts so far go to the new copy of this
// plugin, so its done line counts the whole part (any other reload, as for the next part, starts from 0)
bool g_stCarry;
void carryOverReload() { g_stCarry = true; }
void selftestDone(const char* part = "") {
    char layer[512] = "", build[128] = "", hook[128] = "", b[1024];
    getLayerName(layer, sizeof(layer));
    getGameBuildName(build, sizeof(build));
    getHookBuild(hook, sizeof(hook));
    snprintf(b, sizeof(b), "selftest: done%s%s: %d PASS (%d accepted), %d FAIL; ViceHook %s; game build %u (%s); layer %s",
             *part ? " " : "", part, g_stPass, g_stAccepted, g_stFail, hook, getGameVersion(), build[0] ? build : "unknown", layer);
    logLine(b);
}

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
// Set by selftest(): the plugin was loaded into a running world (a reload in a live game, tools/live.py)
bool g_live;

void selftestPhone() {
    const int fpsMs = g_live ? 5000 : 20000;  // the frame rate over 20 s on a fresh start, 5 s in a live game
    const uint32_t id = 0x56485401;  // "VHT" 1
    const uint32_t launch = 0xE15DE0A1;  // the home screen's select parameter, LaunchFocusedApp
    const Hash phone = joaat("INPUT_PHONE");
    char d[400];
    if (lacks("phoneAppAdd") || lacks("phoneAppShown") || lacks("nativeWatch"))
        return check("phone: this ViceHook has phoneAppAdd", false, "an older ViceHook.dll");
    double before = framesPerSecond(fpsMs);
    bool added = phoneAppAdd(id, 0x7F76BAFA77B67264ull), watching = nativeWatch(0x0D8086C86FDC8EFCull, &phonePeek);
    check("phone: phoneAppAdd takes a tile", added && watching && phoneAppShown(id) == 0, added ? "added, shown 0 times" : "FALSE");
    if (!added || !watching) {
        if (added) phoneAppRemove(id);
        return;
    }
    setPerfLog(TRUE);  // the watcher's own cost goes to the log every 10 s while a tile is there (off again at the end)
    double closed = framesPerSecond(fpsMs);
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
    double open = shown >= 1 ? framesPerSecond(fpsMs) : 0;
    snprintf(d, sizeof(d), "selftest: phone: frames a second over %d s: %.1f without a tile, %.1f with one (phone closed), %.1f with the phone open",
             fpsMs / 1000, before, closed, open);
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
        const BOOL sprite = mapMarkerSprite(north, 0x8A7166BC), colour = mapMarkerColour(north, VH_MARKER_COLOUR_PURPLE), scale = mapMarkerScale(north, 1.5f);
        WAIT(200);
        const BOOL infoAfter = mapMarkerInfo(north, &after);
        snprintf(d, sizeof(d), "info %d/%d; style 0x%08X; sprite 0x%08X -> 0x%08X (set %d); colour set %d; size %.2f -> %.2f (set %d); row 0x%08X",
                 infoBefore, infoAfter, after.style, before.sprite, after.sprite, sprite, colour, before.scale, after.scale, scale, after.category);
        check("B15: mapMarkerSprite changes the marker's sprite, read back from the game", infoAfter && sprite && after.sprite == 0x8A7166BCu, d);
        stInfo("B15: colour and size", d);
        char rows[200] = "";
        int read = 0, withRow = 0;
        std::map<uint32_t, uint32_t> rowOf;  // style -> the filter row it shows under
        for (int id : {north, onPed, east, west, south}) {
            VhMarkerInfo i{};
            if (!id || !mapMarkerInfo(id, &i)) continue;
            read++, withRow += i.category != 0, rowOf[i.style] = i.category;
            snprintf(rows + strlen(rows), sizeof(rows) - strlen(rows), "0x%08X:0x%08X ", i.style, i.category);
        }
        std::set<uint32_t> distinct;
        for (auto& [style, row] : rowOf) distinct.insert(row);
        snprintf(rows + strlen(rows), sizeof(rows) - strlen(rows), "(style:row; %d read, %d with a row)", read, withRow);
        check("B15: each style puts its marker under a filter row of its own on the pause map (read back from the game)",
              read == 5 && withRow == 5 && rowOf.size() == 4 && distinct.size() == 4, rows);
    }
    // B15: a colour, seen on the minimap: a pin 5 m ahead of the camera (the minimap turns with it and shows more ahead
    // than behind, so a pin 8 m north could fall off its edge) before and after VH_MARKER_COLOUR_ORANGE (shots
    // marker-colour-*: the frames the game presents, the minimap's corner compared by tools/shotcheck.py)
    {
        const float yaw = CAM::GET_GAMEPLAY_CAM_ROT(2).z * 3.14159265f / 180.f;
        const int pin = mapMarkerAdd(at(-sinf(yaw) * 5.f, cosf(yaw) * 5.f), VH_MARKER_WAYPOINT);
        // The game's idle camera hides the HUD, minimap and all, once the player has stood still a while: a pad press
        // through the run script (selftest: pipeask) ends it
        if (CAM::IS_CINEMATIC_IDLE_CAM_RENDERING()) {
            logLine("selftest: pipeask idle-cam pad LB 100");
            const std::wstring done = besideMe(L"shots\\idle-cam.done");
            for (ULONGLONG end = GetTickCount64() + 10000; GetTickCount64() < end && !DeleteFileW(done.c_str());) WAIT(100);
            WAIT(1500);
        }
        WAIT(500);
        const bool before = shot("marker-colour-before", "frame");
        const BOOL coloured = mapMarkerColour(pin, VH_MARKER_COLOUR_ORANGE);
        WAIT(500);
        const bool after = shot("marker-colour-orange", "frame");
        const BOOL back = mapMarkerColour(pin, 0), unknown = mapMarkerColour(123456789, VH_MARKER_COLOUR_RED);
        snprintf(d, sizeof(d), "pin %d; orange %d, back to its own %d, an id not given %d; pictures %d %d", pin, coloured, back, unknown,
                 before, after);
        check("B15: mapMarkerColour colours a marker (the minimap's pin turns orange) and takes it off again",
              pin && coloured && back && !unknown && before && after, d);
        mapMarkerRemove(pin);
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

// The 0.11.0 drawing calls, bound by name in selftestDraw: an older ViceHook.dll fails the check instead of the load.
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
    HMODULE host = nullptr;  // the ViceHook.dll this plugin is bound to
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
    // drawImageAdd's picture: an 8 x 8 white BMP beside the plugin.
    const std::wstring white = besideMe(L"ViceHookTest.bmp");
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


// The unknown-build drill (docs/NEW-BUILD.md): run with ViceHook.ini [debug] pretend_build set to a build ViceHook
// doesn't know. Every feature tied to 1.0.2.1's layout must be off and say why; natives still work. It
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
    const std::string log = logSinceLoad();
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
    char d[300];
    alignas(16) uint64_t out[4] = {};  // out[2]: the name hash, a real address
    nativeInit(0xC3D4FD797BAE1782ull);  // INTERIOR::GET_INTERIOR_LOCATION_AND_NAMEHASH
    nativePush64(0);
    nativePush64(0x10);  // nothing is mapped there: the lookup's first write faults
    nativePush64(reinterpret_cast<uint64_t>(&out[2]));
    nativeCall();
    const int frame0 = MISC::GET_FRAME_COUNT();
    scriptWait(2000);
    const int frames = MISC::GET_FRAME_COUNT() - frame0;
    const std::string log = logSinceLoad();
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


// ---- part "helpers": B18, ViceHook's helpers for menus (money, give an item, time-cycle, outfits, a ped in an outfit)
void selftestHelpers() {
    char d[600];
    // Money: each read, the wallet against the game's own count of the cash item
    const int64_t wallet = moneyGet(VH_MONEY_WALLET), stash = moneyGet(VH_MONEY_STASH), checking = moneyGet(VH_MONEY_CHECKING),
                  savings = moneyGet(VH_MONEY_SAVINGS);
    snprintf(d, sizeof(d), "wallet $%lld (the cash item $%lld), stash $%lld, checking $%lld, savings $%lld", static_cast<long long>(wallet),
             static_cast<long long>(cashBalance()), static_cast<long long>(stash), static_cast<long long>(checking), static_cast<long long>(savings));
    check("B18: moneyGet reads the wallet, the stash and both bank accounts", wallet >= 0 && wallet == cashBalance() && stash >= 0 &&
              checking >= 0 && savings >= 0, d);
    // The console's `money` line, through the pipe (selftest: pipeask), must say what moneyGet says: checking as
    // "not open" when the save has no account stack, else its dollars
    {
        const int64_t w2 = moneyGet(VH_MONEY_WALLET), s2 = moneyGet(VH_MONEY_STASH), c2 = moneyGet(VH_MONEY_CHECKING), v2 = moneyGet(VH_MONEY_SAVINGS);
        logLine("selftest: pipeask money-1 money");
        const std::wstring dir = besideMe(L"shots\\");
        bool answered = false;
        for (ULONGLONG end = GetTickCount64() + 30000; GetTickCount64() < end && !answered;)
            WAIT(100), answered = DeleteFileW((dir + L"money-1.done").c_str()) != 0;
        bool readOk = false;
        const std::string reply = answered ? readFileText(dir + L"money-1.txt", &readOk) : "";
        char want[200];
        snprintf(want, sizeof(want), "wallet $%lld, stash $%lld, checking ", static_cast<long long>(w2), static_cast<long long>(s2));
        char tail[64];
        snprintf(tail, sizeof(tail), ", savings $%lld", static_cast<long long>(v2));
        const bool has = reply.find(want) != std::string::npos && reply.find(tail) != std::string::npos;
        const bool checkingOk = reply.find(std::string("checking $") + std::to_string(c2)) != std::string::npos || (c2 == 0 && reply.find("checking not open") != std::string::npos);
        snprintf(d, sizeof(d), "the console's money line: %s; moneyGet: wallet %lld, stash %lld, checking %lld, savings %lld", reply.substr(0, 300).c_str(),
                 static_cast<long long>(w2), static_cast<long long>(s2), static_cast<long long>(c2), static_cast<long long>(v2));
        check("B18: the console's money line says what moneyGet does, checking as not open before the account is", answered && has && checkingOk, d);
    }
    // Give an item (B24): one weapon the player hasn't got from each of the first groups that have one, up to three,
    // the Baseball Bat (which the game turned down in the 2026-12-18 runs), then the first one again. giveItem is TRUE exactly when the ped got a weapon it hadn't
    // had, every time, and both answers come up. Then currency_cash, to see what a give of cash does.
    uint32_t keys[5] = {};
    int n = 0;
    for (size_t g = 0; g < std::size(kWeapons) && n < 3; g++)
        for (int i = 0; i < kWeapons[g].count; i++)
            if (kWeapons[g].weapons[i].key != 0x29E48687 && !WEAPON::HAS_PED_GOT_WEAPON(me(), kWeapons[g].weapons[i].key, 0, FALSE)) {
                keys[n++] = kWeapons[g].weapons[i].key;
                break;
            }
    keys[n++] = 0x29E48687;
    keys[n++] = keys[0];
    int yes = 0, no = 0, wrong = 0;
    std::string gives;
    for (int i = 0; i < n; i++) {
        const BOOL had = WEAPON::HAS_PED_GOT_WEAPON(me(), keys[i], 0, FALSE);
        const BOOL gave = giveItem(me(), keys[i], 1);
        const BOOL has = WEAPON::HAS_PED_GOT_WEAPON(me(), keys[i], 0, FALSE);
        (gave ? yes : no)++;
        wrong += (gave != FALSE) != (has && !had);
        char b[64];
        snprintf(b, sizeof(b), "%s0x%08X: had %d, giveItem %d, has %d", i ? "; " : "", keys[i], had, gave, has);
        gives += b;
    }
    snprintf(d, sizeof(d), "%s (%d TRUE, %d FALSE, %d not what happened)", gives.c_str(), yes, no, wrong);
    check("B24: giveItem is TRUE when the game gave the item and FALSE when it didn't", n == 5 && yes && no && !wrong, d);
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
    // A deposit into the stash, read back with moneyGet (the stash's cash, as the game totals it)
    const int64_t s0 = moneyGet(VH_MONEY_STASH);
    const BOOL in = moneyAdd(VH_MONEY_STASH, 100);
    int64_t s1 = s0;
    for (int i = 0; i < 60 && s1 == s0; i++) WAIT(50), s1 = moneyGet(VH_MONEY_STASH);
    snprintf(d, sizeof(d), "moneyAdd %d: the stash $%lld -> $%lld; wallet $%lld", in, static_cast<long long>(s0),
             static_cast<long long>(s1), static_cast<long long>(moneyGet(VH_MONEY_WALLET)));
    check("B18: moneyAdd deposits $100 into the stash", in && s1 == s0 + 100, d);
    // $100 into BuckMe checking by the game's own deposit (the checking award), read back with moneyGet. rt.ps1's save
    // hasn't opened the account yet (no checking stack): then moneyAdd refuses and nothing moves, accepted for that.
    const int64_t c0 = moneyGet(VH_MONEY_CHECKING);
    const BOOL banked = moneyAdd(VH_MONEY_CHECKING, 100);
    int64_t c1 = c0;
    for (int i = 0; banked && i < 100 && c1 == c0; i++) WAIT(50), c1 = moneyGet(VH_MONEY_CHECKING);
    snprintf(d, sizeof(d), "moneyAdd %d: checking $%lld -> $%lld", banked, static_cast<long long>(c0), static_cast<long long>(c1));
    checkAccepted("B18: moneyAdd puts $100 into BuckMe checking", banked ? c1 == c0 + 100 : c1 == c0 && c0 == 0, d,
                  banked ? nullptr : "refused: this save's checking account isn't open yet (ViceHook.log says so), and nothing moved");
    // Taking out of the stash and the bank, and Family Savings, are not done yet: refused, and nothing moves
    const int64_t v0 = moneyGet(VH_MONEY_SAVINGS);
    const BOOL refused = !moneyAdd(VH_MONEY_STASH, -100) && !moneyAdd(VH_MONEY_CHECKING, -100) && !moneyAdd(VH_MONEY_SAVINGS, 100) &&
                         !moneyAdd(VH_MONEY_SAVINGS, -100);
    WAIT(500);
    snprintf(d, sizeof(d), "refused %d: the stash $%lld -> $%lld, checking $%lld -> $%lld, savings $%lld -> $%lld", refused,
             static_cast<long long>(s1), static_cast<long long>(moneyGet(VH_MONEY_STASH)), static_cast<long long>(c1),
             static_cast<long long>(moneyGet(VH_MONEY_CHECKING)), static_cast<long long>(v0), static_cast<long long>(moneyGet(VH_MONEY_SAVINGS)));
    check("B18: moneyAdd refuses savings and taking out of the stash and the bank, and nothing moves",
          refused && moneyGet(VH_MONEY_STASH) == s1 && moneyGet(VH_MONEY_CHECKING) == c1 && moneyGet(VH_MONEY_SAVINGS) == v0, d);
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
    // B20, pickups: one made the way a game script makes its own (program e991e78d calls CREATE_PICKUP with pickup type
    // -762564661 (0xD28C2FCB), flags 35651712 (0x2200080), then -1, TRUE and zeros) is in the list, every entry is one
    // DOES_PICKUP_EXIST knows, and after REMOVE_PICKUP it is gone. B23: the plugin makes it itself. A dropped weapon or a
    // killed armed ped made no pickup in the 2026-12-17 runs.
    const int pickups0 = worldGetAll(VH_WORLD_PICKUPS, nullptr, 0);
    const Vector3 at = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me(), vec(1, 2, 0));
    const Entity pickup = OBJECT::CREATE_PICKUP(0xD28C2FCBu, vec(at.x, at.y, at.z), 0x2200080u, -1, TRUE, 0, 0, 0.f, Entity{}, 0);
    const bool pickupMade = OBJECT::DOES_PICKUP_EXIST(pickup) != FALSE;
    WAIT(0);
    int pickups1 = 0;
    const bool listed = has(VH_WORLD_PICKUPS, pickup, &pickups1) && pickupMade;
    const int listedNow = worldGetAll(VH_WORLD_PICKUPS, all, static_cast<int>(std::size(all)));
    int badPickups = 0;
    for (int i = 0; i < listedNow && i < static_cast<int>(std::size(all)); i++) badPickups += !OBJECT::DOES_PICKUP_EXIST(all[i]);
    if (pickupMade) OBJECT::REMOVE_PICKUP(pickup);
    WAIT(0);
    int pickups2 = 0;
    const bool gone = !has(VH_WORLD_PICKUPS, pickup, &pickups2) && pickupMade;
    snprintf(d, sizeof(d), "the plugin's CREATE_PICKUP made one %d; pickups %d -> %d, it listed %d, %d not known to DOES_PICKUP_EXIST; "
             "after REMOVE_PICKUP %d, it gone %d", pickupMade, pickups0, pickups1, listed, badPickups, pickups2, gone);
    check("B20: worldGetAll lists a pickup the game made, each one DOES_PICKUP_EXIST knows, and not after it's removed",
          pickupMade && listed && pickups1 > pickups0 && !badPickups && gone && pickups2 == pickups0, d);
    check("B23: a plugin's CREATE_PICKUP makes a pickup worldGetAll lists", pickupMade && listed, d);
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
    shot("frame-closed", "frame");  // ViceMenu's own frame picture (frame-menu) stays with ViceMenu
}

// ---- part "pipe": K1, natives through the control pipe. The run script sends GET_ENTITY_COORDS me false through the
// pipe (selftest: pipeask), with the console closed, and writes the JSON answer to shots\NAME.txt; the coordinates in it
// must be where the player is.
void selftestPipe() {
    char d[600];
    const Vector3 here = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    logLine("selftest: pipeask pipeask-1 GET_ENTITY_COORDS me false");
    const std::wstring dir = besideMe(L"shots\\");
    bool answered = false;
    for (ULONGLONG end = GetTickCount64() + 30000; GetTickCount64() < end && !answered;)
        WAIT(100), answered = DeleteFileW((dir + L"pipeask-1.done").c_str()) != 0;
    bool ok = false;
    const std::string reply = answered ? readFileText(dir + L"pipeask-1.txt", &ok) : "";
    float v[3] = {};
    int got = 0;
    const size_t open = reply.find('(', reply.find("lines"));  // the answer is "$1 = (x, y, z)": the numbers after "("
    for (size_t i = open == std::string::npos ? reply.size() : open; i < reply.size() && got < 3;) {
        const size_t at = reply.find_first_of("-0123456789", i);
        if (at == std::string::npos) break;
        char* endp = nullptr;
        v[got++] = strtof(reply.c_str() + at, &endp);
        i = static_cast<size_t>(endp - reply.c_str()) + 1;
    }
    const float dx = v[0] - here.x, dy = v[1] - here.y, dz = v[2] - here.z;
    const bool atPlayer = got == 3 && dx * dx + dy * dy + dz * dz < 4.f;
    snprintf(d, sizeof(d), "the console closed; the pipe answered %d: %s; the player at %.1f %.1f %.1f", answered,
             reply.substr(0, 400).c_str(), here.x, here.y, here.z);
    check("K1: GET_ENTITY_COORDS me false through the pipe returns the player's coordinates", answered &&
          reply.rfind("{\"ok\":true", 0) == 0 && atPlayer, d);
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

// D1, D4: another project's plugin under ViceHook's VISE or ScriptHook VI host. ViceHookTest.selftest holds "others KEY"
// (the key that opens the plugin's menu). Checks
// that ViceHook.log says it loaded on a host, that it runs 20 s with no fault line, and pictures before and after KEY.
void selftestOthers() {
    char d[600];
    bool ok = false;
    const std::string word = readFileText(besideMe(kWordFile), &ok);
    const size_t at = word.find("others");
    std::string key = at == std::string::npos ? "" : word.substr(at + 6);
    key.erase(0, key.find_first_not_of(" \t\r\n"));
    key = key.substr(0, key.find_first_of(" \t\r\n"));
    auto logText = [] { return logSinceLoad(); };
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
    pump(20000);
    const std::string after = logText();
    size_t faults = 0;
    for (size_t p = after.find("faulted"); p != std::string::npos; p = after.find("faulted", p + 1)) faults++;
    snprintf(d, sizeof(d), "%zu fault lines in ViceHook.log during 20 s of play with it", faults - faultsBefore);
    check("others: it runs 20 s with no fault", faults == faultsBefore, d);
    if (key.empty()) return logLine("selftest: others: no open key given (ViceHookTest.selftest: others KEY)");
    const bool before = shot("others-before", "overlay", [] { pump(1); });
    const bool pressed = press(key.c_str());
    pump(2000);
    const bool open = shot("others-open", "overlay", [] { pump(1); });
    press(key.c_str());  // closed again
    snprintf(d, sizeof(d), "pictures before %d, after %s %d, the key went through %d", before, key.c_str(), open, pressed);
    check("others: pictures before and after its open key (compared by shotcheck)", before && open && pressed, d);
}


std::atomic<int> g_timerWatched;
void timerWatcher(uint64_t, const uint64_t*, int, const uint64_t*) { g_timerWatched++; }

// nativeWatch on GET_GAME_TIMER: my own calls must not show; how often the game's scripts call it is only reported.
void selftestWatch() {
    BOOL ok = nativeWatch(0x582C0998B0981713ull, &timerWatcher);
    pump(2000);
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


// ---- the test plugins: B3 a hook by pattern, and the plugins of tests/gameplug.cpp when the run put them beside this
// one (B9 vh-slow.asi timed, B6 vh-fault.asi switched off after three faults)
std::atomic<int> g_hooked;
uint64_t (*g_original)(uint64_t, uint64_t, uint64_t, uint64_t);
uint64_t detour(uint64_t a, uint64_t b, uint64_t c, uint64_t d) {
    g_hooked++;
    return g_original(a, b, c, d);
}
void selftestPlugins() {
    char d[400];
    // B3: a game function found by pattern, hooked, then unhooked: its bytes as they were
    int matches = 0;
    void* pin = patternFind("41 57 41 56 41 54 56 57 53 48 83 EC 38 48 89 D7 8B 05 ? ? ? ?", &matches);
    BYTE before[14] = {}, during[14] = {}, after[14] = {};
    int hid = 0;
    if (pin) {
        memRead(pin, before, sizeof before);
        hid = hookInstall(g_module, pin, reinterpret_cast<void*>(&detour), reinterpret_cast<void**>(&g_original), before, 6);
        memRead(pin, during, sizeof during);
        if (hid) hookRemove(hid);
        memRead(pin, after, sizeof after);
    }
    snprintf(d, sizeof(d), "%d match(es), hook %d, first byte %02X then %02X then %02X, called %d times while hooked", matches, hid,
             before[0], during[0], after[0], g_hooked.load());
    check("B3: a game function found by pattern is hooked and unhooked; its bytes come back",
          pin && hid > 0 && memcmp(before, during, sizeof before) != 0 && memcmp(before, after, sizeof before) == 0, d);
    int fault = -1, slow = -1;
    for (int i = 0, n = getPluginCount(); i < n; i++) {
        char name[MAX_PATH] = {};
        uint32_t err = 0;
        getPluginInfo(i, name, sizeof name, &err);
        if (!_stricmp(name, "vh-fault.asi")) fault = i;
        if (!_stricmp(name, "vh-slow.asi")) slow = i;
    }
    if (slow >= 0) {
        float most = 0, avg = getPluginTime(slow, &most);
        snprintf(d, sizeof(d), "vh-slow.asi %.1f ms a frame on average, %.1f at most", avg, most);
        check("B9: a slow plugin's time per frame is measured (over 5 ms)", avg > 5, d);
    }
    if (fault >= 0) {
        eventEmit("gameplug.fault", "{}"), pump(600);  // its three handlers fault once each
        char name[MAX_PATH] = {};
        uint32_t err = 0;
        getPluginInfo(fault, name, sizeof name, &err);
        snprintf(d, sizeof(d), "after 3 faults: error 0x%X", err);
        check("B6: a plugin that faults three times is switched off; the others run on", err == VH_PLUGIN_SWITCHED_OFF && me().valid(), d);
    }
}

// ---- the default part: natives, spawning by key, the overlay, nativeWatch, the test plugins, then the story flow
void selftestCore() {
    char d[300];
    Ped p = me();
    Vector3 pos = ENTITY::GET_ENTITY_COORDS(p, FALSE);
    snprintf(d, sizeof(d), "ped %016llx:%016llx at %.1f %.1f %.1f", (unsigned long long)p.a, (unsigned long long)p.b, pos.x, pos.y, pos.z);
    check("player ped and position", p.valid() && (pos.x != 0 || pos.y != 0), d);
    int hp = ENTITY::GET_ENTITY_HEALTH(p), max = ENTITY::GET_ENTITY_MAX_HEALTH(p, FALSE);
    snprintf(d, sizeof(d), "health %d / %d", hp, max);
    check("health", max > 0, d);
    for (const char* n : {"prop_am_gurney_01a", "a_f_m_aa_corporate_formal_mixed_high_00", "banshee"}) {
        const SpawnModel* sm = findModel(n);
        const int kind = n[0] == 'p' ? SPAWN_OBJECT : n[0] == 'a' ? SPAWN_PED : SPAWN_VEHICLE;
        Entity e = spawnModel(kind, *sm);
        // a vehicle reads not visible the moment it is made and visible seconds later (not yet after 1 s in a K2 run)
        BOOL seen = FALSE;
        for (ULONGLONG end = GetTickCount64() + 5000; e.valid() && !(seen = ENTITY::IS_ENTITY_VISIBLE(e)) && GetTickCount64() < end;) WAIT(100);
        snprintf(d, sizeof(d), "%s %016llx:%016llx visible %d", n, (unsigned long long)e.a, (unsigned long long)e.b, seen);
        check(kind == SPAWN_OBJECT ? "spawnObject: a prop" : kind == SPAWN_PED ? "spawnPed: a person" : "spawnVehicle: a car",
              e.valid() && seen, d);
        if (e.valid()) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&e));
    }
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
    selftestWatch();
    selftestPlugins();
    selftestFlow();  // last: the game draws black for a while after the flow restarts
}

void selftestTextLabel();
void selftestPauseMap();
void selftestLoose();
void selftestDebugLink();
void selftestPictureLua();
void selftestScripts();
void selftestCube();
void selftestTcVar();
void selftestMap();
void selftestWardrobe();
void selftestShop();
void selftestStreamList();
void selftestStreamGone();
void selftestShopKeep();
void selftestShopReload();
void selftestWardrobeSave();
void selftestWardrobeAfter();
void selftestSprite();
void selftestAtlas();
void selftestAtlasSize();
void selftestSdf();
void selftestBone();
void selftestDrive();
void selftestBoneGone();
void selftestFields();
void selftestKeys();
void selftestStream();
void selftestAnim();
void selftestPicture();

// L1 and L2: Lua mods under ViceLua.asi, with no ViceMenu. Run with -NoMenu, ViceLua.asi beside (-Asi), and in the
// mods folder (-Extra) scripts\vh-luatest (tests/luamods), scripts\clock-hud and Kerosene's Kerosene folder and
// Kerosene.asi, plus W15's loose clip dictionary in loose\w7\stream\vh_w7_dance.zcd and a mod loader with its list
// (-ModLoader, vicerpf_mods.dll 0.2.2 or newer), and vicerpf.exe with the game folder for the game atlas (W13).
// The mod reports each check as a "vhlua.check" event, and draws for one
// overlay picture.
std::vector<std::pair<std::string, std::string>> g_luaEvents;  // name, the payload as text
std::string jsonText(const char* json) {  // a JSON string's text ("\"a\\tb\"" -> "a<tab>b"); else as it is
    std::string s = json ? json : "";
    if (s.size() < 2 || s.front() != '"') return s;
    std::string out;
    for (size_t i = 1; i + 1 < s.size(); i++) {
        if (s[i] != '\\') { out += s[i]; continue; }
        const char e = s[++i];
        out += e == 't' ? '\t' : e == 'n' ? '\n' : e == 'r' ? '\r' : e == 'u' ? '?' : e;
        if (e == 'u') i += 4;
    }
    return out;
}
// Waits up to MS for event NAME (from the ones not seen yet, after FROM); its payload, or false.
bool luaEvent(const char* name, size_t* from, int ms, std::string* payload = nullptr) {
    for (ULONGLONG end = GetTickCount64() + ms;; WAIT(0)) {
        for (; *from < g_luaEvents.size(); ++*from)
            if (g_luaEvents[*from].first == name) {
                if (payload) *payload = g_luaEvents[*from].second;
                ++*from;
                return true;
            }
        if (GetTickCount64() >= end) return false;
    }
}
void selftestLua() {
    const bool vl = GetModuleHandleW(L"ViceLua.asi") != nullptr, vm = GetModuleHandleW(L"ViceMenu.asi") != nullptr;
    check("lua: ViceLua.asi is loaded and ViceMenu.asi is not", vl && !vm, vl ? (vm ? "ViceMenu loaded too" : "yes") : "no ViceLua.asi");
    const bool kero = GetModuleHandleW(L"Kerosene.asi") != nullptr;
    check("lua: Kerosene.asi is loaded beside them", kero, kero ? "loaded" : "not loaded");
    for (const char* n : {"vhlua.check", "vhlua.ready", "vhlua.hello", "vhlua.unloaded"})
        eventSubscribe(g_module, n, [](const char* name, const char* json, void*) { g_luaEvents.push_back({name, jsonText(json)}); },
                       nullptr);
    size_t at = 0;
    eventEmit("vhlua.start", "{}");
    const bool ready = luaEvent("vhlua.ready", &at, 30000);
    int checks = 0;
    for (auto& [name, text] : g_luaEvents) {
        if (name != "vhlua.check") continue;
        const size_t a = text.find('\t'), b = text.find('\t', a == std::string::npos ? 0 : a + 1);
        if (a == std::string::npos || b == std::string::npos) continue;
        checks++;
        check(text.substr(a + 1, b - a - 1).c_str(), text.substr(0, a) == "1", text.substr(b + 1).c_str());
    }
    char d[96];
    snprintf(d, sizeof(d), "%d checks reported", checks);
    check("lua: the test mod answered under ViceLua (scripts\\vh-luatest)", ready && checks >= 10, d);
    eventEmit("vhlua.draw", "{}");
    pump(1500);
    shot("lua-draw", "overlay", [] { WAIT(0); });
    eventEmit("vhlua.nodraw", "{}");
    pump(500);
    // A change to one of its .lua files reloads it: vh.on_unload("reload") first, then it loads again (vh.kept)
    at = g_luaEvents.size();
    eventEmit("vhlua.reload", "{}");
    std::string why, hello;
    const bool unloaded = luaEvent("vhlua.unloaded", &at, 5000, &why);
    const bool again = luaEvent("vhlua.hello", &at, 5000, &hello);
    snprintf(d, sizeof(d), "on_unload %s, then %s", unloaded ? why.c_str() : "none", again ? hello.c_str() : "no load");
    check("lua: an edited mod reloads under ViceLua, vh.on_unload first", unloaded && why == "reload" && again && hello == "loads 2", d);
}

// L3: VISE's Luau scripts under ViceLuau.asi. Run with ViceLuau.asi beside (-Asi) and, in the mods folder (-Extra),
// scripts\vh-luautest.luau (tests/luaumods). The script reports each check as a "vhluau.check" event, and draws for
// one overlay picture.
void selftestLuau() {
    const bool vu = GetModuleHandleW(L"ViceLuau.asi") != nullptr;
    check("luau: ViceLuau.asi is loaded", vu, vu ? "yes" : "no ViceLuau.asi");
    for (const char* n : {"vhluau.check", "vhluau.ready"})
        eventSubscribe(g_module, n, [](const char* name, const char* json, void*) { g_luaEvents.push_back({name, jsonText(json)}); },
                       nullptr);
    size_t at = 0;
    eventEmit("vhluau.start", "{}");
    const bool ready = luaEvent("vhluau.ready", &at, 30000);
    int checks = 0;
    for (auto& [name, text] : g_luaEvents) {
        if (name != "vhluau.check") continue;
        const size_t a = text.find('\t'), b = text.find('\t', a == std::string::npos ? 0 : a + 1);
        if (a == std::string::npos || b == std::string::npos) continue;
        checks++;
        check(text.substr(a + 1, b - a - 1).c_str(), text.substr(0, a) == "1", text.substr(b + 1).c_str());
    }
    char d[96];
    snprintf(d, sizeof(d), "%d checks reported", checks);
    check("luau: the test script answered under ViceLuau (scripts\\vh-luautest.luau)", ready && checks == 9, d);
    eventEmit("vhluau.draw", "{}");
    pump(1500);
    shot("luau-draw", "overlay", [] { WAIT(0); });
    eventEmit("vhluau.nodraw", "{}");
    pump(500);
}

// The player's nofilter.luau (keiranross/nofilter, not in this repo) in ViceLuau's scripts\, as the run puts it there:
// by default it holds the vignette's 11 time-cycle values and the colour filter's 2 at their neutral values, through
// VISE::_SET_TIMECYCLE_VAR_OVERRIDE on timecycleVarSet. Read back from the game with timecycleVarGet: no picture.
void selftestNofilter() {
    const bool vu = GetModuleHandleW(L"ViceLuau.asi") != nullptr;
    check("nofilter: ViceLuau.asi is loaded", vu, vu ? "yes" : "no ViceLuau.asi");
    if (lacks("timecycleVarGet")) return check("nofilter: this ViceHook has timecycleVarGet", false, "an older ViceHook.dll");
    const char* kSaid[] = {"Luau nofilter: nofilter: vignette off: 11 of 11 values held",
                           "Luau nofilter: nofilter: colour_filter off: 2 of 2 values held"};
    std::string log;
    for (int i = 0; i < 40; i++, pump(500)) {
        log = logSinceLoad();
        if (log.find(kSaid[0]) != std::string::npos && log.find(kSaid[1]) != std::string::npos) break;
    }
    const bool said = log.find(kSaid[0]) != std::string::npos && log.find(kSaid[1]) != std::string::npos;
    const size_t at = log.find("Luau nofilter:");
    check("nofilter: it runs and says it holds the vignette's 11 values and the colour filter's 2", said,
          at == std::string::npos ? "no line from nofilter" : log.substr(at, log.find('\n', at) - at).c_str());
    static const struct { const char* name; float value; } kHeld[] = {
        {"postfx_vignette_intensity", 0},       {"postfx_grad_top_col_mult", 1},        {"postfx_grad_middle_col_mult", 1},
        {"postfx_grad_bottom_col_mult", 1},     {"postfx_grad_top_dynamic_mult", 0},    {"postfx_grad_middle_dynamic_mult", 0},
        {"postfx_grad_bot_dynamic_mult", 0},    {"postfx_grad_left_dynamic_mult", 0},   {"postfx_grad_center_dynamic_mult", 0},
        {"postfx_grad_right_dynamic_mult", 0},  {"postfx_grad_dynamic_contrast_heuristic_enable", 0},
        {"color_temperature_target", 0},        {"color_temperature_tint", 0}};
    pump(1000);  // a frame with the values held
    int same = 0;
    std::string d;
    for (auto& h : kHeld) {
        float v = NAN;
        const BOOL ok = timecycleVarGet(joaat(h.name), &v);
        if (ok && fabsf(v - h.value) < 0.001f) {
            same++;
            continue;
        }
        char b[96];
        snprintf(b, sizeof(b), "%s%s %s", d.empty() ? "" : ", ", h.name, ok ? std::to_string(v).c_str() : "unread");
        d += b;
    }
    char sum[64];
    snprintf(sum, sizeof(sum), "%d of 13 at the neutral value", same);
    check("nofilter: each value it holds reads back from the game at its neutral value", same == 13, d.empty() ? sum : d.c_str());
    log = logSinceLoad();  // its report comes 2 s after it starts
    const size_t had = log.find("Luau nofilter: nofilter: the game had: ");
    if (had != std::string::npos) stInfo("nofilter: its report", log.substr(had, log.find('\n', had) - had).c_str());
}

void selftest() {
    // Checked when the plugins are reloaded (Insert) after the self-test: natives work in an unload handler.
    unloadHandlerRegister(g_module, [] {
        char d[96];
        Vector3 at = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
        snprintf(d, sizeof(d), "player ped valid %d at %.1f %.1f %.1f", me().valid(), at.x, at.y, at.z);
        check("unload handler: natives work before the reload unloads ViceHookTest", me().valid() && (at.x != 0 || at.y != 0), d);
        if (g_stCarry)
            if (FILE* f = _wfopen(besideMe(L"ViceHookTest.carry").c_str(), L"wb")) {
                bool ok = false;
                fprintf(f, "%d %d %d\n%s", g_stPass, g_stAccepted, g_stFail, readFileText(besideMe(kWordFile), &ok).c_str());
                fclose(f);
            }
    });
    {   // the counts of this part before its own reload, when the word file still names the same part
        bool ok = false;
        const std::string carry = readFileText(besideMe(L"ViceHookTest.carry"), &ok);
        DeleteFileW(besideMe(L"ViceHookTest.carry").c_str());
        int p = 0, a = 0, f = 0;
        const size_t nl = carry.find('\n');
        if (ok && nl != std::string::npos && sscanf(carry.c_str(), "%d %d %d", &p, &a, &f) == 3 &&
            carry.substr(nl + 1) == readFileText(besideMe(kWordFile), &ok)) {
            g_stPass += p, g_stAccepted += a, g_stFail += f;
            char b[160];
            snprintf(b, sizeof(b), "selftest: the part's counts before its reload carried over: %d PASS (%d accepted), %d FAIL", p, a, f);
            logLine(b);
        }
    }
    logLine("selftest: waiting for the player ped");
    // The world settles 15 s after loading. A reload into a running world (tools/live.py) needs 1 s, but hud's toast and
    // phone's open failed after 1 s in a game that had run other parts, so those two keep 15 s. "settle N" in the word
    // file asks for N seconds.
    const bool reload = me().valid();
    g_live = reload;
    for (int i = 0; !me().valid(); i++) {
        if (i % 20 == 0) logLine("selftest: no player ped yet");
        WAIT(500);
    }
    int settle = reload && !selftestOnly("hud") && !selftestOnly("phone") ? 1 : 15;
    {
        bool ok = false;
        const std::string word = readFileText(besideMe(kWordFile), &ok);
        const size_t at = word.find("settle ");
        if (at != std::string::npos) settle = std::clamp(atoi(word.c_str() + at + 7), 0, 120);
    }
    char said[160];
    snprintf(said, sizeof(said), "selftest: player ped found, checking in %d s (%s)", settle,
             reload ? "loaded into a running world" : "a fresh start");
    logLine(said);
    if (selftestOnly("hold")) return logLine("selftest: hold: in the world, no checks (for the console and the pipe)");
    // T1: every run starts the same: noon and sunny weather, whatever the save left
    CLOCK::SET_CLOCK_TIME(12, 0, 0, FALSE);
    MISC::SET_WEATHER_TYPE(joaat("sunny"), TRUE, TRUE, TRUE, 0.0f, TRUE, FALSE);
    logLine("selftest: the start: 12:00, weather sunny");
    pump(settle * 1000);
    struct Part { const char* word; void (*run)(); };
    static const Part kParts[] = {{"drill", selftestDrill}, {"lock", selftestLock},       {"frame", selftestFrame},
                                  {"hud", selftestHud},     {"helpers", selftestHelpers}, {"others", selftestOthers},
                                  {"phone", selftestPhone}, {"marker", selftestMarker},   {"draw", selftestDraw},
                                  {"pipe", selftestPipe},   {"textlabel", selftestTextLabel}, {"pausemap", selftestPauseMap},
                                  {"loose", selftestLoose},   {"lua", selftestLua},
                                  {"luau", selftestLuau},   {"picture", selftestPicture}, {"stream", selftestStream},
                                  {"debuglink", selftestDebugLink}, {"picturelua", selftestPictureLua},
                                  {"anim", selftestAnim}, {"cube", selftestCube},
                                  {"tcvar", selftestTcVar}, {"map", selftestMap},
                                  {"nofilter", selftestNofilter}, {"wardrobe", selftestWardrobe}, {"shop", selftestShop},
                                  {"shopkeep", selftestShopKeep}, {"shopreload", selftestShopReload}, {"scripts", selftestScripts},
                                  {"streamlist", selftestStreamList}, {"streamgone", selftestStreamGone},
                                  {"wardrobesave", selftestWardrobeSave}, {"wardrobeafter", selftestWardrobeAfter},
                                  {"atlas", selftestAtlas}, {"atlassize", selftestAtlasSize}, {"sdf", selftestSdf},
                                  {"bone", selftestBone}, {"bonegone", selftestBoneGone}, {"sprite", selftestSprite},
                                  {"fields", selftestFields}, {"drive", selftestDrive},
                                  {"keys", selftestKeys}};
    for (const Part& part : kParts)
        if (selftestOnly(part.word)) {
            part.run();
            selftestDone("(part)");
            return;
        }
    if (selftestOnly("crash")) {  // B7: it ends the game: vh-crash.asi crashes on a thread of its own
        logLine("selftest: crash: asking vh-crash.asi to crash the game");
        eventEmit("gameplug.crash", "{}");
        WAIT(5000);
        return;
    }
    selftestCore();
    selftestDone();
}

// ---- part "drive": G14, driving styles and pilot task arguments (docs/DRIVING.md). A car with a driver on a road near
// the W10 spot, one driving style per step, each read back from the game: wander with the scripts' most common style,
// reverse (0x400) against forward, top speed with and without 0x4000, distance with and without 0x100000, then a heli
// given mission 4 to a point at a height. The numbers go to the log as INFO lines for the docs table.
namespace drive {
constexpr uint64_t kCar = 0x4892BE1F9E76DE37ull, kHeli = 0x7261F9EAA39B720Eull;  // banshee, maverick
constexpr uint64_t kDriver = 0x05FE32FB3876D61Dull;
Vector3 g_node;
float g_heading;
float flat(Vector3 a, Vector3 b) { return sqrtf((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y)); }
Vector3 ahead(float m) {
    const float r = g_heading * 3.14159265f / 180.f;  // heading 0 is north (+y), turning left
    return vec(g_node.x - sinf(r) * m, g_node.y + cosf(r) * m, g_node.z);
}
// The car back on the node, still, facing the road.
void place(Entity car) {
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(car, vec(g_node.x, g_node.y, g_node.z + 0.5f), FALSE, FALSE, FALSE, 0.f);
    ENTITY::SET_ENTITY_HEADING(car, g_heading);
    VEHICLE::SET_VEHICLE_ON_GROUND_PROPERLY(car, FALSE, 0, FALSE);
    VEHICLE::SET_VEHICLE_FORWARD_SPEED(car, 0.f, FALSE);
    pump(1000);
}
// The car's velocity in its own frame: y forward, negative when it goes backwards.
Vector3 localVelocity(Entity car) { return vh::invoke<Vector3>(0x95BE623A0D24F67Eull, car, TRUE); }
struct Run { float moved, top, backMin, fwdMax; };
// Watch the car for ms milliseconds after its task was given.
Run watch(Entity car, int ms) {
    const Vector3 from = ENTITY::GET_ENTITY_COORDS(car, FALSE);
    Run r{0, 0, 0, 0};
    for (int t = 0; t < ms; t += 250) {
        pump(250);
        r.top = std::max(r.top, ENTITY::GET_ENTITY_SPEED(car));
        const Vector3 v = localVelocity(car);
        r.backMin = std::min(r.backMin, v.y), r.fwdMax = std::max(r.fwdMax, v.y);
    }
    r.moved = flat(from, ENTITY::GET_ENTITY_COORDS(car, FALSE));
    return r;
}
}  // namespace drive

void selftestDrive() {
    using namespace drive;
    char d[400];
    Ped p = me();
    const Vector3 spot = vec(-2328.3533f, -5819.5137f, 1.24108f);  // W10's spot: its collision is known to load
    // The save sits the player on the penthouse stool, and a move made too soon after loading can leave it there,
    // so the player is let go and moved again until it is really at the spot.
    pump(5000);
    int tries = 0;
    for (; tries < 5 && flat(ENTITY::GET_ENTITY_COORDS(p, FALSE), spot) > 50.f; tries++) {
        TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE);
        if (ENTITY::IS_ENTITY_ATTACHED(p)) ENTITY::DETACH_ENTITY(p, TRUE, TRUE);
        STREAMING::NEW_LOAD_SCENE_STOP();
        STREAMING::CLEAR_FOCUS();
        INTERIOR::CLEAR_ROOM_FOR_ENTITY(p);
        ENTITY::FREEZE_ENTITY_POSITION(p, FALSE);
        pump(500);
        ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, vec(spot.x, spot.y, spot.z + 1.5f), FALSE, FALSE, FALSE, 0.f);
        STREAMING::REQUEST_COLLISION_AT_COORD(spot);
        pump(2000);
    }
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(p, FALSE);
    snprintf(d, sizeof(d), "at %.1f %.1f %.1f after %d moves, %.1f m from the spot", at.x, at.y, at.z, tries, flat(at, spot));
    check("drive: the player is at the road spot", flat(at, spot) < 50.f, d);
    if (flat(at, spot) >= 50.f) return;
    for (int i = 0; i < 200 && !ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(p); i++) pump(100), STREAMING::REQUEST_COLLISION_AT_COORD(spot);
    pump(3000);  // settled on the ground
    // The nearest road node and its heading. Out values as the game writes them: a vector of two cells, then a float.
    alignas(16) Vector3 node{};
    alignas(16) float heading[4] = {};
    const BOOL found = vh::invoke<BOOL>(0x34DBCCABDC3002B3ull, ENTITY::GET_ENTITY_COORDS(p, FALSE),
                                        reinterpret_cast<Any>(&node), reinterpret_cast<Any>(heading), 1, 3.0f, FALSE);
    g_node = node, g_heading = heading[0];
    snprintf(d, sizeof(d), "found %d at %.1f %.1f %.1f heading %.1f, %.1f m from the player", found, node.x, node.y, node.z,
             heading[0], flat(node, ENTITY::GET_ENTITY_COORDS(p, FALSE)));
    check("drive: a road node near the player", found && flat(node, ENTITY::GET_ENTITY_COORDS(p, FALSE)) < 200.f, d);
    if (!found) return;
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, vec(node.x + 6.f, node.y + 6.f, node.z + 1.f), FALSE, FALSE, FALSE, 0.f);
    pump(1500);
    Entity car{}, driver{};
    spawnVehicle(kCar, vec(node.x, node.y, node.z + 0.5f), g_heading, &car);
    spawnPed(kDriver, vec(node.x + 3.f, node.y, node.z + 0.5f), 0.f, &driver);
    if (driver.valid() && car.valid()) {
        PED::SET_PED_INTO_VEHICLE(driver, car, -1);
        PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(driver, TRUE);
        VEHICLE::SET_VEHICLE_ENGINE_ON(car, TRUE, TRUE, FALSE);
    }
    pump(1000);
    const bool seated = car.valid() && driver.valid() && VEHICLE::GET_PED_IN_VEHICLE_SEAT(car, -1) == driver;
    snprintf(d, sizeof(d), "car %d, driver %d, in seat -1 %d", car.valid(), driver.valid(), seated);
    check("drive: a car and a driver in its seat -1", seated, d);
    if (!seated) return;

    // The scripts' most common wander style (0x104087, 73 calls): the car drives off.
    place(car);
    TASK::TASK_VEHICLE_DRIVE_WANDER(driver, car, 15.f, 0x104087, FALSE);
    Run base = watch(car, 8000);
    snprintf(d, sizeof(d), "moved %.1f m, top %.1f m/s", base.moved, base.top);
    check("drive: wander with 0x104087 drives", base.moved > 15.f && base.top > 3.f, d);

    // 0x400: to a point 40 m ahead, with and without it. Backwards shows as a negative forward speed.
    place(car);
    TASK::TASK_VEHICLE_DRIVE_TO_COORD(driver, car, ahead(40.f), 6.f, 0, 0, 0x400, 4.f, -1.f);
    Run rev = watch(car, 6000);
    place(car);
    TASK::TASK_VEHICLE_DRIVE_TO_COORD(driver, car, ahead(40.f), 6.f, 0, 0, 0, 4.f, -1.f);
    Run fwd = watch(car, 6000);
    snprintf(d, sizeof(d), "with 0x400: forward speed from %.1f to %.1f m/s, moved %.1f m; without: %.1f to %.1f, moved %.1f m",
             rev.backMin, rev.fwdMax, rev.moved, fwd.backMin, fwd.fwdMax, fwd.moved);
    stInfo("drive: 0x400", d);
    check("drive: 0x400 drives backwards (and without it, forwards)", rev.backMin < -1.f && fwd.fwdMax > 1.f, d);

    // 0x4000: wander at 40 m/s, with and without it.
    place(car);
    TASK::TASK_VEHICLE_DRIVE_WANDER(driver, car, 40.f, 0x104083, FALSE);
    Run with14 = watch(car, 10000);
    place(car);
    TASK::TASK_VEHICLE_DRIVE_WANDER(driver, car, 40.f, 0x100083, FALSE);
    Run without14 = watch(car, 10000);
    snprintf(d, sizeof(d), "top speed with 0x4000 %.1f m/s (moved %.1f m), without %.1f m/s (moved %.1f m)", with14.top,
             with14.moved, without14.top, without14.moved);
    stInfo("drive: 0x4000", d);

    // 0x100000: in 280 of 400 script styles. Wander with and without it.
    place(car);
    TASK::TASK_VEHICLE_DRIVE_WANDER(driver, car, 15.f, 0x4083, FALSE);
    Run no20 = watch(car, 8000);
    snprintf(d, sizeof(d), "wander 0x104083: moved %.1f m, top %.1f m/s; 0x4083: moved %.1f m, top %.1f m/s", with14.moved,
             with14.top, no20.moved, no20.top);
    stInfo("drive: 0x100000", d);

    // A heli: mission 4 to a point 200 m ahead at height 40; the two vectors GTA V doesn't have are left at 0.
    Entity heli{}, pilot{};
    const Vector3 up = vec(node.x, node.y, node.z + 50.f), target = ahead(200.f);
    spawnVehicle(kHeli, up, g_heading, &heli);
    spawnPed(kDriver, vec(node.x + 4.f, node.y, node.z + 0.5f), 0.f, &pilot);
    if (heli.valid() && pilot.valid()) {
        PED::SET_PED_INTO_VEHICLE(pilot, heli, -1);
        PED::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS(pilot, TRUE);
        VEHICLE::SET_VEHICLE_ENGINE_ON(heli, TRUE, TRUE, FALSE);
        TASK::TASK_HELI_MISSION(pilot, heli, Entity{}, Entity{}, vec(target.x, target.y, target.z + 40.f), 4, 15.f, 5.f, -1.f,
                                40, -1.f, 0, vec(0, 0, 0), vec(0, 0, 0));
        const float start = flat(up, target);
        pump(20000);
        const Vector3 at = ENTITY::GET_ENTITY_COORDS(heli, FALSE);
        const float high = ENTITY::GET_ENTITY_HEIGHT_ABOVE_GROUND(heli, TRUE), left = flat(at, target);
        snprintf(d, sizeof(d), "after 20 s: %.1f m above the ground, %.1f of %.1f m left to the target", high, left, start);
        stInfo("drive: heli mission 4", d);
        check("drive: a heli given mission 4 flies toward its target and stays up", high > 10.f && left < start * 0.6f, d);
    } else {
        snprintf(d, sizeof(d), "heli %d, pilot %d", heli.valid(), pilot.valid());
        check("drive: a heli and a pilot", false, d);
    }
    for (Entity e : {driver, car, pilot, heli})
        if (e.valid()) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&e));
}

// ---- part "textlabel": W2, text labels from plugins (textLabelSet, textLabelGet, textLabelClear). The pause list's
// Settings row gets a long label of ours: the game's own reader gives it back, ViceHook.log says the game looked it up,
// and a picture of the pause menu shows it (tests/shots/label-set.json). Then the plugins are reloaded, which clears a
// plugin's labels: the new instance of this plugin (shots\label-reloaded beside it) reads the game's own "Settings"
// back and pictures the menu again (label-stock.json: no text where ours was). The pause menu holds the scripts, so
// the run script opens it, takes the picture and closes it ("selftest: pausepic NAME", tools/live.py).
constexpr uint32_t kSettingsLabel = 0x2226FB22;
const char kLongLabel[] = "VICEHOOK LABEL TEST VICEHOOK LABEL TEST";
bool pausePicture(const char* name) {
    logLine((std::string("selftest: pausepic ") + name).c_str());
    const std::wstring done = besideMe(L"shots\\") + std::wstring(name, name + strlen(name)) + L".done";
    for (ULONGLONG end = GetTickCount64() + 120000; GetTickCount64() < end; WAIT(250))
        if (DeleteFileW(done.c_str())) {
            pump(2000);  // back in the world
            return true;
        }
    return false;
}
// The map's index (its filter list): the run script opens it with the pad, pictures the map and each tab, and goes
// back to the game ("selftest: pausemappic NAME", tools/live.py), as the pause menu holds this script meanwhile.
// Pictures pausemap-map and pausemap-01 on (tests/shots/pausemap-map.json, pausemap.json).
void selftestPauseMap() {
    logLine("selftest: pausemappic pausemap");
    const std::wstring done = besideMe(L"shots\\pausemap.done"), none = besideMe(L"shots\\pausemap.none");
    std::string why = "no answer within 120 s";
    bool ok = false;
    for (ULONGLONG end = GetTickCount64() + 120000; GetTickCount64() < end; WAIT(250)) {
        if (DeleteFileW(done.c_str())) {
            ok = true, why = "pictured";
            break;
        }
        if (GetFileAttributesW(none.c_str()) != INVALID_FILE_ATTRIBUTES) {
            bool read = false;
            why = readFileText(none, &read);
            DeleteFileW(none.c_str());
            break;
        }
    }
    pump(2000);  // back in the world
    check("pausemap: the run script opened the map's index by pad and pictured it (pictures pausemap-map, pausemap-01 on)",
          ok, why.c_str());
}
void selftestTextLabel() {
    if (lacks("textLabelSet")) return check("W2: text labels", false, "this ViceHook.dll has no textLabelSet");
    char text[600], d[800];
    const std::wstring marker = besideMe(L"shots\\label-reloaded");
    if (GetFileAttributesW(marker.c_str()) == INVALID_FILE_ATTRIBUTES) {
        int n = textLabelGet(kSettingsLabel, text, sizeof(text));
        const std::string stock(text);
        const bool set = textLabelSet(kSettingsLabel, kLongLabel);
        textLabelGet(kSettingsLabel, text, sizeof(text));
        snprintf(d, sizeof(d), "before: '%s' (%d), set %d, the game's reader now: '%s'", stock.c_str(), n, set, text);
        check("W2: textLabelSet, and the game's own reader gives our text", set && !strcmp(text, kLongLabel), d);
        const bool shot = pausePicture("label-set");
        bool ok = false;
        const std::string log = readFileText(besideMe(L"ViceHook.log"), &ok);
        const bool asked = log.find("text labels: the game asked for label 2226FB22") != std::string::npos;
        check("W2: the pause menu showed, and the game asked for our label (picture label-set)", shot && asked,
              asked ? "ViceHook.log: the game asked for label 2226FB22" : "the game never asked for it");
        textLabelSet(kSettingsLabel, "VICEHOOK CHANGED");
        textLabelGet(kSettingsLabel, text, sizeof(text));
        check("W2: a set label changed again", !strcmp(text, "VICEHOOK CHANGED"), text);
        textLabelClear(kSettingsLabel);
        textLabelGet(kSettingsLabel, text, sizeof(text));
        check("W2: textLabelClear gives the game's text back", !stock.empty() && stock == text, text);
        textLabelSet(kSettingsLabel, kLongLabel);
        CloseHandle(CreateFileW(marker.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr));
        logLine("selftest: textlabel: the label set again, reloading the plugins");
        carryOverReload();
        logLine("selftest: pipeask label-reload reload");  // this instance goes; the next one goes on below
        for (;;) WAIT(1000);
    }
    DeleteFileW(marker.c_str());
    textLabelGet(kSettingsLabel, text, sizeof(text));
    check("W2: a plugin reload clears its labels (the game's own text is back)", !strcmp(text, "Settings"), text);
    const bool shot = pausePicture("label-stock");
    check("W2: the pause menu again (picture label-stock)", shot, shot ? "taken" : "not taken");
}

// ---- part "loose": C1 and C4, loose files through vicerpf_mods.dll (loose\<mod>\<mount>\<path> in the mods folder).
// The run puts loose\c1\common\data\version.txt there with the version 930.048.020-LOOSE-C1; the game reads it at boot
// in place of the one in common.rpf. Checked in the loader's log (GetDevice gave the loose device) and in the game's
// memory (the version text is there). The needle is kept one byte up, so this plugin's own copy is never what's found.
const char kLooseNeedle[] = ":41/159/131.MPPTF.D2";  // "930.048.020-LOOSE-C1", each byte + 1
bool needleAtBody(const uint8_t* p) {
    for (size_t i = 0; i + 1 < sizeof(kLooseNeedle); i++)
        if (p[i] != static_cast<uint8_t>(kLooseNeedle[i] - 1)) return false;
    return true;
}
// How many times the needle is in [P, P + N), guarded: a region can go while it's read.
int needleCount(const uint8_t* p, size_t n) {
    int found = 0;
    const size_t len = sizeof(kLooseNeedle) - 1;
    const uint8_t first = static_cast<uint8_t>(kLooseNeedle[0] - 1);
    __try {
        for (const uint8_t* end = p + n - len; p < end;) {
            p = static_cast<const uint8_t*>(memchr(p, first, end - p));
            if (!p) break;
            if (needleAtBody(p)) found++;
            p++;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
    return found;
}
std::atomic<int> g_looseFound{-1};  // -1 while the scan runs
std::atomic<unsigned long long> g_looseScanned{0};
void scanForNeedle() {
    int found = 0;
    MEMORY_BASIC_INFORMATION mi;
    const DWORD readable = PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE;
    for (uint8_t* at = reinterpret_cast<uint8_t*>(0x10000); VirtualQuery(at, &mi, sizeof(mi)) == sizeof(mi);
         at = static_cast<uint8_t*>(mi.BaseAddress) + mi.RegionSize) {
        if (mi.State == MEM_COMMIT && (mi.Protect & readable) && !(mi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) &&
            mi.RegionSize > sizeof(kLooseNeedle)) {
            found += needleCount(static_cast<const uint8_t*>(mi.BaseAddress), mi.RegionSize);
            g_looseScanned += mi.RegionSize;
        }
        if (static_cast<uint8_t*>(mi.BaseAddress) + mi.RegionSize < at) break;
    }
    g_looseFound = found;
}
void selftestLoose() {
    bool ok = false;
    std::string log = readFileText(besideMe(L"vicerpf_mods.log"), &ok);
    check("C1: vicerpf_mods.dll found the game's device functions", ok && log.find("loose files: GetDevice 1 found") != std::string::npos &&
          log.find("fiDeviceRelative vtable: 0000000000000000") == std::string::npos && log.find("GetDevice at ") != std::string::npos,
          ok ? "vicerpf_mods.log" : "no vicerpf_mods.log beside the plugin");
    size_t at = log.find("loose common:/data/version.txt -> ");
    std::string redirect = at == std::string::npos ? "not in vicerpf_mods.log" : log.substr(at, log.find('\n', at) - at);
    check("C1: the game asked for common:/data/version.txt and got the loose file's device", at != std::string::npos, redirect.c_str());
    std::thread(scanForNeedle).detach();
    ULONGLONG start = GetTickCount64();
    while (g_looseFound < 0 && GetTickCount64() - start < 180000) WAIT(250);
    char d[256];
    snprintf(d, sizeof(d), "930.048.020-LOOSE-C1 found %d times in %.1f GB of the game's memory, %.1f s", g_looseFound.load(),
             g_looseScanned / 1e9, (GetTickCount64() - start) / 1000.0);
    check("C1: the game read the loose version.txt (its version text is in memory)", g_looseFound > 0, d);
    // C4: with nothing but loose files and stores, the loader leaves the archive signature check on
    bool on = log.find("signature check left on") != std::string::npos && log.find("archive signature check off") == std::string::npos;
    check("C4: loose files load with the archive signature check left on", on && g_looseFound > 0,
          on ? "vicerpf_mods.log: signature check left on" : "vicerpf_mods.log: the check was turned off");
}

// ---- part "picture": W3, single UI pictures. A vehicle picture by its name (GRID_SML_L_VEH_FLAMINGO) and a 512x1024
// phone picture by its key, from the game's UI store, drawn on the overlay for an overlay picture
// (tests/shots/picture.json), then released.
void selftestPicture() {
    int byName = -2, byKey = -2;
    for (ULONGLONG end = GetTickCount64() + 15000; (byName == -2 || byKey == -2) && GetTickCount64() < end; WAIT(100)) {
        if (byName == -2) byName = createTexture("game-picture:GRID_SML_L_VEH_FLAMINGO");
        if (byKey == -2) byKey = createTexture("game-picture:#0132d0f02d2ee1ee");
    }
    char d[96];
    snprintf(d, sizeof(d), "createTexture gave %d", byName);
    check("W3: a UI picture loads by its name (game-picture:GRID_SML_L_VEH_FLAMINGO)", byName >= 0, d);
    snprintf(d, sizeof(d), "createTexture gave %d", byKey);
    check("W3: a UI picture loads by its key (game-picture:#0132d0f02d2ee1ee, 512x1024)", byKey >= 0, d);
    int w = 0, h = 0, frames = 0, ms = 0;
    for (ULONGLONG end = GetTickCount64() + 5000; byKey >= 0 && !getImageInfo(byKey, &w, &h, &frames, &ms) && GetTickCount64() < end;) {
        drawImage(byKey, 0.6f, 0.1f, 0.15f, 0, 1.f);  // drawn once, it is decoded
        WAIT(0);
    }
    snprintf(d, sizeof(d), "getImageInfo: %d x %d", w, h);
    check("W3: the picture keeps its own size", w == 512 && h == 1024, d);
    shot("picture", "overlay", [&] {
        drawImage(byName, 0.05f, 0.1f, 0.3f, 0, 1.f);
        drawImage(byKey, 0.6f, 0.1f, 0.15f, 0, 1.f);
        WAIT(0);
    });
    if (byName >= 0) releaseTexture(byName);
    if (byKey >= 0) releaseTexture(byKey);
}

// ---- part "stream": C2, loose streamed files through vicerpf_mods.dll (loose\<mod>\stream\<file> in the mods folder).
// The run puts three files there, made with vicerpf (mod pack --loose, cat --loose): mint_sign_biohazard_01a.zdr, the
// biohazard sign made three times its size (its .glb with every vertex scaled), vh_c2_sign.zdr (a new model: the
// stock biohazard sign under a new name) and am_ld_icons.ztyp with one more archetype, vh_c2_sign. Each is spawned
// alone at one spot in the air before a scripted camera and pictured: tests/shots/stream-*.json says the replaced sign
// is drawn and isn't the stock one (the added sign, the same model at its own size), and the added sign is drawn.
void selftestStream() {
    bool ok = false;
    std::string log = readFileText(besideMe(L"vicerpf_mods.log"), &ok);
    auto line = [&](const char* what) {
        size_t at = log.find(what);
        return at == std::string::npos ? std::string("not in vicerpf_mods.log") : log.substr(at, log.find('\n', at) - at);
    };
    // the log names each file by its full path: "stream <path>\<file>: replaces the game's ..." or ": added ..."
    for (const char* f : {"mint_sign_biohazard_01a.zdr: replaces", "am_ld_icons.ztyp: replaces", "vh_c2_sign.zdr: added"}) {
        std::string l = line((std::string("\\") + f).c_str());
        check((std::string("C2: the loader took stream\\") + std::string(f, strchr(f, ':'))).c_str(), l.find("not in") != 0, l.c_str());
    }
    Ped p = me();
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(p, FALSE), fw = ENTITY::GET_ENTITY_FORWARD_VECTOR(p);
    const float h = ENTITY::GET_ENTITY_HEADING(p);
    const Vector3 spot = vec(at.x + fw.x * 3.f, at.y + fw.y * 3.f, at.z + 1.5f);
    int cam = CAM::CREATE_CAMERA_WITH_PARAMS(joaat("DEFAULT_SCRIPTED_CAMERA"), vec(spot.x - fw.x, spot.y - fw.y, spot.z), vec(0, 0, 0), 50.f, TRUE, 2);
    CAM::POINT_CAM_AT_COORD(cam, spot);
    CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
    pump(4000);  // the first scripted camera of a session shows black for a while (T1)
    shot("stream-none");
    struct Sign { const char* name; uint64_t key; const char* what; };
    const Sign signs[] = {{"stream-replaced", 0x78B7CB18F990D331ull, "the replaced prop (mint_sign_biohazard_01a)"},
                          };
    for (const Sign& s : signs) {
        Object o{};
        const bool spawned = spawnObject(s.key, spot, &o) && ENTITY::DOES_ENTITY_EXIST(o);
        if (spawned) {
            ENTITY::FREEZE_ENTITY_POSITION(o, TRUE);
            ENTITY::SET_ENTITY_COORDS(o, spot, FALSE, FALSE, FALSE, FALSE, 0.f);
            ENTITY::SET_ENTITY_HEADING(o, h + 180.f);
            pump(2000);
            shot(s.name);
        }
        char d[160];
        snprintf(d, sizeof(d), "spawnObject %016llX: %s", static_cast<unsigned long long>(s.key), spawned ? "spawned" : "not spawned");
        check((std::string("C2: ") + s.what + " spawns").c_str(), spawned, d);
        if (o.valid()) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&o));
        pump(500);
    }
    // the added prop: a model the game doesn't have, vh_c2_sign (the biohazard sign's), its archetype in the loose
    // am_ld_icons.ztyp
    Object o{};
    const bool spawned = spawnObject(0xE8C26CC8D1EA0BE2ull, spot, &o) && ENTITY::DOES_ENTITY_EXIST(o);
    if (spawned) {
        ENTITY::FREEZE_ENTITY_POSITION(o, TRUE);
        ENTITY::SET_ENTITY_COORDS(o, spot, FALSE, FALSE, FALSE, FALSE, 0.f);
        ENTITY::SET_ENTITY_HEADING(o, h + 180.f);
        pump(2000);
        shot("stream-added");
    }
    check("C2: the added prop (vh_c2_sign) spawns", spawned, spawned ? "spawnObject E8C26CC8D1EA0BE2: spawned" : "spawnObject E8C26CC8D1EA0BE2: not spawned");
    if (o.valid()) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&o));
    CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
    CAM::DESTROY_CAM(cam, FALSE);
}

// ---- part "anim": W7, a clip made by vicerpf's clip import (V12: the female high-heel walk's move clip with the left
// upper arm turned 1.2 rad, from its glTF animation), loose as stream\<its dictionary>.zcd, which replaces the game's
// dictionary of that name. It is played on the player. Tries 1 to 3 added a dictionary under a new name: the game
// loaded it but never played its clip. The settings block is the one ViceMenu's playClip fills (menu/pages/animations.cpp).
bool playAnim(Ped p, int dict, int clip, char* d, size_t n) {
    STREAMING::REQUEST_ANIM_DICT(dict);
    int waited = 0;
    for (; waited < 100 && !STREAMING::HAS_ANIM_DICT_LOADED(dict); waited++) pump(100);
    const bool loaded = STREAMING::HAS_ANIM_DICT_LOADED(dict);
    bool playing = false;
    if (loaded) {
        alignas(16) uint8_t b[0x100] = {};
        auto put = [&](int at, const void* v, size_t len) { memcpy(b + 8 + at, v, len); };
        const uint32_t ids[] = {static_cast<uint32_t>(dict), static_cast<uint32_t>(clip)};
        const float one = 1.f, blend = 0.125f, minusOne = -1.f;
        const int32_t forever = -1;
        const uint64_t flags[] = {1, 1, 0x8000};
        put(0, ids, 8), put(12, &one, 4), put(16, &one, 4), put(24, &blend, 4), put(28, &blend, 4), put(32, &forever, 4);
        put(48, flags, 24), put(72, &minusOne, 4);
        TASK::CLEAR_PED_TASKS(p, TRUE, FALSE);
        TASK::PLAY_ENTITY_SCRIPTED_ANIM(p, reinterpret_cast<Any>(b));
        for (int k = 0; k < 30 && !playing; k++) pump(100), playing = ENTITY::IS_ENTITY_PLAYING_ANIM(p, dict, clip, 3);
    }
    snprintf(d, n, "dictionary %08X: %s after %d ms, clip %08X %s", static_cast<unsigned>(dict), loaded ? "loaded" : "not loaded",
             waited * 100, static_cast<unsigned>(clip), playing ? "playing" : "not playing");
    return playing;
}
void selftestAnim() {
    const char* dict = "gameplay@locomotion@female_generic@normal@standing@high_heel@var_01@walk@stance_neutral";
    bool ok = false;
    std::string log = readFileText(besideMe(L"vicerpf_mods.log"), &ok);
    size_t at = log.find(std::string("\\") + dict + ".zcd: replaces");
    std::string l = at == std::string::npos ? std::string("not in vicerpf_mods.log") : log.substr(at, log.find('\n', at) - at);
    check("W7: the loader took the loose clip dictionary in place of the game's", at != std::string::npos, l.c_str());
    Ped p = me();
    const Vector3 me3 = ENTITY::GET_ENTITY_COORDS(p, FALSE), fw = ENTITY::GET_ENTITY_FORWARD_VECTOR(p);
    int cam = CAM::CREATE_CAMERA_WITH_PARAMS(joaat("DEFAULT_SCRIPTED_CAMERA"), vec(me3.x + fw.x * 3.f, me3.y + fw.y * 3.f, me3.z + 0.5f),
                                             vec(0, 0, 0), 50.f, TRUE, 2);
    CAM::POINT_CAM_AT_COORD(cam, me3);
    CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
    pump(4000);  // the first scripted camera of a session shows black for a while (T1)
    shot("w7-before");
    char d[200];
    const bool played = playAnim(p, static_cast<int>(joaat(dict)), static_cast<int>(joaat("move")), d, sizeof(d));
    check("W7: the clip made by vicerpf (the walk with its left arm turned) plays on the player", played, d);
    pump(3000);
    shot("w7-walk");
    TASK::CLEAR_PED_TASKS(p, TRUE, FALSE);
    CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
    CAM::DESTROY_CAM(cam, FALSE);
}

// ---- part "cube": C5, a new prop made from a cube with vicerpf fit (a donor prop's .glb with its vertices moved to
// draw the cube), loose as stream\vh_c5_cube.zdr with its archetype in a loose am_ld_icons.ztyp. It is spawned 3 m in
// front of the player, standing on the floor, with pictures before and after.
void selftestCube() {
    bool ok = false;
    std::string log = readFileText(besideMe(L"vicerpf_mods.log"), &ok);
    for (const char* f : {"vh_c5_cube.zdr: added", "am_ld_icons.ztyp: replaces"}) {
        size_t at = log.find(std::string("\\") + f);
        std::string l = at == std::string::npos ? std::string("not in vicerpf_mods.log") : log.substr(at, log.find('\n', at) - at);
        check((std::string("C5: the loader took stream\\") + std::string(f, strchr(f, ':'))).c_str(), at != std::string::npos, l.c_str());
    }
    Ped p = me();
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(p, FALSE), fw = ENTITY::GET_ENTITY_FORWARD_VECTOR(p);
    const Vector3 spot = vec(at.x + fw.x * 3.f, at.y + fw.y * 3.f, at.z - 0.95f);
    int cam = CAM::CREATE_CAMERA_WITH_PARAMS(joaat("DEFAULT_SCRIPTED_CAMERA"), vec(at.x + fw.x * 1.2f, at.y + fw.y * 1.2f, at.z + 0.6f), vec(0, 0, 0), 50.f,
                                             TRUE, 2);
    CAM::POINT_CAM_AT_COORD(cam, vec(spot.x, spot.y, spot.z + 0.3f));
    CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
    pump(4000);  // the first scripted camera of a session shows black for a while (T1)
    shot("cube-none");
    Object o{};
    const bool spawned = spawnObject(0xA33107EE3BBFB912ull, spot, &o) && ENTITY::DOES_ENTITY_EXIST(o);
    if (spawned) {
        ENTITY::FREEZE_ENTITY_POSITION(o, TRUE);
        ENTITY::SET_ENTITY_COORDS(o, spot, FALSE, FALSE, FALSE, FALSE, 0.f);
        pump(2000);
        shot("cube-added");
    }
    char d[160];
    snprintf(d, sizeof(d), "spawnObject A33107EE3BBFB912 at %.2f %.2f %.2f: %s", spot.x, spot.y, spot.z, spawned ? "spawned" : "not spawned");
    check("C5: the new prop vh_c5_cube spawns", spawned, d);
    if (o.valid()) ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&o));
    CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
    CAM::DESTROY_CAM(cam, FALSE);
}

// ---- part "tcvar": W6, single time-cycle variables through ViceHook's exports. postfx_exposure is read, held at -3
// with timecycleVarSet, read back, then cleared and read again; three pictures from one camera on the player (before,
// set, cleared: tests/shots/tcvar-*.json compare them).
void selftestTcVar() {
    const uint32_t exposure = joaat("postfx_exposure");
    char d[300];
    check("W6: getHookFeature has timecycleVarGet and timecycleVarSet", getHookFeature("timecycleVarGet") == 1 && getHookFeature("timecycleVarSet") == 1,
          "getHookFeature");
    Ped p = me();
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(p, FALSE), fw = ENTITY::GET_ENTITY_FORWARD_VECTOR(p);
    int cam = CAM::CREATE_CAMERA_WITH_PARAMS(joaat("DEFAULT_SCRIPTED_CAMERA"), vec(at.x + fw.x * 3.f, at.y + fw.y * 3.f, at.z + 0.5f), vec(0, 0, 0),
                                             50.f, TRUE, 2);
    CAM::POINT_CAM_AT_COORD(cam, at);
    CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
    pump(4000);  // the first scripted camera of a session shows black for a while (T1)
    float before = -99, set = -99, cleared = -99, light = -99;
    const bool read = timecycleVarGet(exposure, &before) && timecycleVarGet(joaat("light_dir_mult"), &light);
    snprintf(d, sizeof(d), "postfx_exposure %.3f, light_dir_mult %.3f; no_such_var %s", before, light,
             timecycleVarGet(joaat("no_such_var"), &set) ? "read" : "refused");
    check("W6: timecycleVarGet reads two variables and refuses a name the game hasn't", read && strstr(d, "refused"), d);
    shot("tcvar-before");
    const bool ok = timecycleVarSet(exposure, -3.f);
    pump(3000);  // the game eases the exposure toward its target over a second or two (try 2's picture at 0.5 s was barely darker)
    timecycleVarGet(exposure, &set);
    shot("tcvar-set");
    timecycleVarClear(exposure);
    pump(3000);
    timecycleVarGet(exposure, &cleared);
    shot("tcvar-cleared");
    snprintf(d, sizeof(d), "before %.3f, set to -3: %s, read %.3f; cleared, read %.3f", before, ok ? "TRUE" : "FALSE", set, cleared);
    check("W6: a set variable reads back while set, and the game's value comes back once cleared",
          ok && fabsf(set + 3.f) < 0.001f && fabsf(cleared - before) < 0.05f, d);
    CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
    CAM::DESTROY_CAM(cam, FALSE);
}

// ---- part "wardrobe": W5, clothing that stays with the save. The locked piece 0xE3C07CEB is read (not owned, locked),
// award 0xA7328FCC (the smallest of the game's awards that gives it, vh-reach) is granted with itemAwardGrant, and the
// piece is read again: in the wardrobe (count 1) and unlocked. The owned starting piece 0x28B9713F is the control.
void selftestWardrobe() {
    const uint32_t kPiece = 0xE3C07CEB, kOwned = 0x28B9713F, kAward = 0xA7328FCC;
    const uint64_t kUnlocked = 0x49FBF18A3B499F38ull;
    auto state = [&](uint32_t item) {
        char f[96];
        snprintf(f, sizeof(f), "count %d, unlocked %d", itemCount(me(), item), vh::invoke<int>(kUnlocked, item, 0u) & 0xFF);
        return std::string(f);
    };
    char d[400];
    const int before = itemCount(me(), kPiece);
    snprintf(d, sizeof(d), "%08X %s; the owned %08X %s", kPiece, state(kPiece).c_str(), kOwned, state(kOwned).c_str());
    check("W5: itemCount reads the owned piece (1 or more) and the locked one (0)", itemCount(me(), kOwned) >= 1 && before == 0, d);
    const uint32_t tx = itemAwardGrant(kAward);
    pump(3000);
    snprintf(d, sizeof(d), "award %08X: transaction %08X; %08X after 3 s: %s", kAward, tx, kPiece, state(kPiece).c_str());
    check("W5: itemAwardGrant puts the locked piece in the wardrobe (count 0 to 1, unlocked)",
          tx != 0 && before == 0 && itemCount(me(), kPiece) >= 1 && (vh::invoke<int>(kUnlocked, kPiece, 0u) & 0xFF), d);
}

// ---- part "shop": W4, a shop's item list through shopItems, shopItemAdd and shopItemRemove, checked with the game's own
// answer to whether a shop offers an item (_0xD790C2F4B1F419C5: item, shop, 0, category, 0). The gun counter 0x15812A9B
// gets 0xF591E1D5 (sold by the second gun list 0xE7D23526, not by the counter) in its category 0x11A918CA, and loses
// 0x01B42DD9 (category 0x5E35092A); both are undone after.
void selftestShop() {
    constexpr uint32_t kCounter = 0x15812A9B, kNew = 0xF591E1D5, kNewCat = 0x11A918CA, kOld = 0x01B42DD9, kOldCat = 0x5E35092A;
    auto offered = [&](uint32_t item, uint32_t cat) { return vh::invoke<int>(0xD790C2F4B1F419C5ull, item, kCounter, 0u, cat, 0u) & 0xFF; };
    char d[300];
    const int n = shopItems(kCounter, nullptr, 0);
    snprintf(d, sizeof(d), "the gun counter's list: %d pairs; getHookFeature %d", n, getHookFeature("shopItemAdd"));
    check("W4: shopItems reads the gun counter's list", n > 0 && getHookFeature("shopItemAdd") == 1, d);
    const int newBefore = offered(kNew, kNewCat), oldBefore = offered(kOld, kOldCat);
    const BOOL add = shopItemAdd(kCounter, kNew, kNewCat), remove = shopItemRemove(kCounter, kOld, kOldCat);
    WAIT(0);
    const int newAfter = offered(kNew, kNewCat), oldAfter = offered(kOld, kOldCat), nAfter = shopItems(kCounter, nullptr, 0);
    snprintf(d, sizeof(d), "before: F591E1D5 %d, 01B42DD9 %d; add %d, remove %d; after: F591E1D5 %d, 01B42DD9 %d, %d pairs", newBefore, oldBefore,
             add, remove, newAfter, oldAfter, nAfter);
    check("W4: an added item is offered at the gun counter and a removed one is not", newBefore == 0 && oldBefore == 1 && add && remove &&
          newAfter == 1 && oldAfter == 0 && nAfter == n, d);
    shopItemRemove(kCounter, kNew, kNewCat), shopItemAdd(kCounter, kOld, kOldCat);
    WAIT(0);
    snprintf(d, sizeof(d), "undone: F591E1D5 %d, 01B42DD9 %d, %d pairs", offered(kNew, kNewCat), offered(kOld, kOldCat), shopItems(kCounter, nullptr, 0));
    check("W4: undone, the counter offers what it did before", offered(kNew, kNewCat) == 0 && offered(kOld, kOldCat) == 1, d);
}

// ---- parts "shopkeep" and "shopreload": W4's "gone after a reload", in game. shopkeep adds 0xF591E1D5 to the gun counter
// and leaves it; the run script reloads the plugins before the next part, and shopreload checks the counter no longer
// offers it (ViceHook gave the game's list back on the reload).
int counterOffers(uint32_t item, uint32_t cat) { return vh::invoke<int>(0xD790C2F4B1F419C5ull, item, 0x15812A9Bu, 0u, cat, 0u) & 0xFF; }
void selftestShopKeep() {
    char d[200];
    const BOOL add = shopItemAdd(0x15812A9B, 0xF591E1D5, 0x11A918CA);
    WAIT(0);
    snprintf(d, sizeof(d), "add %d; offered %d; %d pairs", add, counterOffers(0xF591E1D5, 0x11A918CA), shopItems(0x15812A9B, nullptr, 0));
    check("W4: the added item is offered at the gun counter (left there for the reload)", add && counterOffers(0xF591E1D5, 0x11A918CA) == 1, d);
}
void selftestShopReload() {
    char d[200];
    snprintf(d, sizeof(d), "after the reload: F591E1D5 offered %d, 01B42DD9 %d; %d pairs", counterOffers(0xF591E1D5, 0x11A918CA),
             counterOffers(0x01B42DD9, 0x5E35092A), shopItems(0x15812A9B, nullptr, 0));
    check("W4: after a reload the added item is gone from the gun counter, and its own items are there",
          counterOffers(0xF591E1D5, 0x11A918CA) == 0 && counterOffers(0x01B42DD9, 0x5E35092A) == 1, d);
}

// ---- parts "streamlist" and "streamgone": W15, the custom clip dictionaries the loose-file loader registered, through
// streamFiles. Boot 1 has stream\vh_w7_dance.zcd loose (a clip dictionary the game doesn't ship, added): it must be in
// the list as a clip dictionary added. Boot 2 has no loose files: it must be gone, with the loader still answering.
std::string streamListText(int* n, bool* found) {
    VhStreamFile files[64];
    *n = streamFiles(VH_STREAM_CLIP_DICTIONARY, files, 64);
    *found = false;
    std::string t;
    char d[300];
    for (int i = 0; i < *n && i < 64; i++) {
        snprintf(d, sizeof(d), "%s%s type %u hash %08X index %08X flags %u", i ? "; " : "", files[i].name, files[i].type, files[i].hash, files[i].index,
                 files[i].flags);
        t += d;
        *found |= !strcmp(files[i].name, "vh_w7_dance") && files[i].type == VH_STREAM_CLIP_DICTIONARY && files[i].hash == 0x101ED28F && (files[i].flags & 2);
    }
    VhStreamFile all[64];
    snprintf(d, sizeof(d), "; every type: %d", streamFiles(0, all, 64));
    return t + d;
}
void selftestStreamList() {
    int n = 0;
    bool found = false;
    const std::string t = streamListText(&n, &found);
    check("W15: the loose clip dictionary vh_w7_dance is listed as one the loader added", n >= 1 && found, (std::to_string(n) + ": " + t).c_str());
}
void selftestStreamGone() {
    int n = 0;
    bool found = false;
    const std::string t = streamListText(&n, &found);
    check("W15: with the file removed and the game restarted, vh_w7_dance is gone from the list", n >= 0 && !found, (std::to_string(n) + ": " + t).c_str());
}

// ---- parts "wardrobesave" and "wardrobeafter": W5's done test over two boots. Boot 1 runs part wardrobe (the grant),
// then makes the game write its story save (the free-roam autosave, _0xC558FB942845F764) and waits until it is written;
// boot 2, started from that save, reads the piece.
void selftestWardrobeSave() {
    selftestWardrobe();
    // try 7: the free-roam autosave _0xC558FB942845F764, which writes the story save SARC0015 "(Autosave)" to disk. Try 6
    // queued _QUEUE_SAVEGAME_OPERATION, whose ops 0 and 1 are in-memory story saves (main.h, holdGameSaves): it reported
    // done and wrote no file.
    char d[400];
    std::string seen;
    vh::invoke<int>(0xC558FB942845F764ull);
    int last = -2;
    bool ran = false, done = false;
    for (ULONGLONG end = GetTickCount64() + 60000; GetTickCount64() < end; WAIT(100)) {
        const int now = autosaveRunning();
        if (now != last) seen += (seen.empty() ? "" : " ") + std::to_string(now), last = now;
        if (now == 1) ran = true;
        if (ran && now == 0) { done = true; break; }
    }
    pump(3000);  // the file is written after the job reads the player
    snprintf(d, sizeof(d), "autosaveRunning as it went: %s", seen.c_str());
    check("W5: the game's free-roam autosave ran after the grant", ran && done, d);
}

void selftestWardrobeAfter() {
    constexpr uint32_t kPiece = 0xE3C07CEB;
    char d[200];
    const int count = itemCount(me(), kPiece), unlocked = vh::invoke<int>(0x49FBF18A3B499F38ull, kPiece, 0u) & 0xFF;
    snprintf(d, sizeof(d), "%08X after a fresh boot from the saved game: count %d, unlocked %d", kPiece, count, unlocked);
    check("W5: the granted piece is still in the wardrobe after a save and a fresh boot", count >= 1 && unlocked, d);
}

// ---- part "debuglink": W11, the debug link over the control pipe, as a program uses it: Lua run inside a running mod
// (the live game's garage mod), the menu tree with ViceMenu's own pages, the log's tail and a picture of the game's
// frame. Each line goes out through the run script's pipe (selftest: pipeask) and its JSON answer comes back in a file.
std::string pipeAsk(const char* name, const char* line) {
    logLine((std::string("selftest: pipeask ") + name + " " + line).c_str());
    const std::wstring dir = besideMe(L"shots\\"), base(name, name + strlen(name));
    bool answered = false;
    for (ULONGLONG end = GetTickCount64() + 30000; GetTickCount64() < end && !answered;)
        WAIT(100), answered = DeleteFileW((dir + base + L".done").c_str()) != 0;
    bool ok = false;
    return answered ? readFileText(dir + base + L".txt", &ok) : std::string("no answer within 30 s");
}
void selftestDebugLink() {
    std::string r = pipeAsk("w11-lua", "lua @garage return 40 + 2");
    check("W11: lua @garage runs in the running mod and its result comes back", r.rfind("{\"ok\":true", 0) == 0 &&
          r.find("\"42\"") != std::string::npos, r.substr(0, 300).c_str());
    r = pipeAsk("w11-lua-none", "lua @no_such_mod return 1");
    check("W11: lua @MOD for a mod that isn't running says so", r.find("\"ok\":false") != std::string::npos &&
          r.find("no Lua mod no_such_mod is running") != std::string::npos, r.substr(0, 300).c_str());
    r = pipeAsk("w11-menu", "menu");
    char d[400];
    snprintf(d, sizeof(d), "%zu bytes: %s", r.size(), r.substr(0, 300).c_str());
    check("W11: menu gives the menu tree, ViceMenu's pages included", r.rfind("{\"ok\":true", 0) == 0 &&
          r.find("\\\"pages\\\"") != std::string::npos, d);
    r = pipeAsk("w11-log", "log 5 selftest");
    check("W11: log gives the log's tail", r.rfind("{\"ok\":true", 0) == 0 && r.find("selftest") != std::string::npos,
          r.substr(0, 300).c_str());
    shot("w11-frame", "frame");
}

// ---- part "picturelua": W3 from Lua. vh.texture("game-picture:...") run inside the live game's garage mod through
// the pipe (lua @garage), asked again while the store is still opening.
void selftestPictureLua() {
    std::string r;
    for (int i = 0; i < 10; i++) {
        r = pipeAsk(("w3-lua-" + std::to_string(i)).c_str(),
                    "lua @garage local id, why = vh.texture('game-picture:GRID_SML_L_VEH_FLAMINGO') return tostring(id) .. ' ' .. tostring(why)");
        if (r.find("pending") == std::string::npos) break;
        WAIT(500);
    }
    // the answer's line is "<id> nil": a number, then nil for the reason
    const size_t at = r.find("\"lines\":[\"");
    const bool number = at != std::string::npos && isdigit(static_cast<unsigned char>(r[at + 10])) && r.find(" nil\"", at) != std::string::npos;
    check("W3: vh.texture loads a game picture by name in a Lua mod", r.rfind("{\"ok\":true", 0) == 0 && number, r.substr(0, 300).c_str());
    r = pipeAsk("w3-lua-none", "lua @garage local id, why = vh.texture('game-picture:NO_SUCH_UI_PICTURE') return tostring(id) .. ' ' .. tostring(why)");
    check("W3: vh.texture says no such picture for a name the store hasn't", r.find("nil no such picture") != std::string::npos,
          r.substr(0, 300).c_str());
}

// ---- part "map": W10, a map file through vicerpf_mods.dll (loose\<mod>\stream\<file>). Try 5: the change vicerpf's
// V11 saw take in the game through a rebuilt levels.rpf, here loose: ky_40_hd_8_60_90.zmap with billboard
// prefab_am_billboard_l_10a (at -2328.35 -5819.51 1.24, in the Keys) raised 30 m. Tries 1 to 4 changed the penthouse
// the save starts in, and its props stayed where they were. The player is taken to the billboard; a line probe down
// through its old and its new place (raw results logged), checked: it stops high at the new place and low at the old
// one; pictures of both.
uint64_t modelOf(Entity e) { return vh::invoke<uint64_t>(0x6DEF2C9A2589560Cull, e); }  // GET_ENTITY_MODEL: a 64-bit key here
std::string probeDown(Vector3 top, float down, float* endZ, bool* hit) {
    alignas(16) uint64_t h8[4] = {}, end[4] = {}, normal[4] = {}, ent[4] = {};
    const int h = SHAPETEST::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE(top, vec(top.x, top.y, top.z - down), -1, Entity{}, 7);
    const uint32_t r = SHAPETEST::GET_SHAPE_TEST_RESULT(h, reinterpret_cast<Any>(h8), reinterpret_cast<Any>(end), reinterpret_cast<Any>(normal),
                                             reinterpret_cast<Any>(ent), FALSE);
    const float* e = reinterpret_cast<const float*>(end);
    *endZ = e[2], *hit = (h8[0] & 0xFF) != 0;
    char b[200];
    snprintf(b, sizeof(b), "handle %d, result %u, hit %llu, end %.2f %.2f %.2f", h, r, static_cast<unsigned long long>(h8[0] & 0xFF), e[0], e[1], e[2]);
    return b;
}
void selftestMap() {
    bool ok = false;
    std::string log = readFileText(besideMe(L"vicerpf_mods.log"), &ok);
    size_t at = log.find("\\ky_40_hd_8_60_90.zmap: replaces");  // after the file's full path
    std::string l = at == std::string::npos ? "not in vicerpf_mods.log" : log.substr(at, log.find('\n', at) - at);
    check("W10: the loader took the loose map file", at != std::string::npos, l.c_str());
    const Vector3 was = vec(-2328.3533f, -5819.5137f, 1.24108f), now = vec(was.x, was.y, was.z + 30.f);
    Ped p = me();
    const Vector3 back = ENTITY::GET_ENTITY_COORDS(p, FALSE);
    // On the ground at the billboard's old place, so the area's collision loads around the player. Try 6's plain
    // SET_ENTITY_COORDS left the player on the penthouse stool, so first whatever holds it is let go, as ViceMenu's
    // teleport does (tasks cleared at once, detached, load scene and focus stopped, the room cleared).
    TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE);
    if (ENTITY::IS_ENTITY_ATTACHED(p)) ENTITY::DETACH_ENTITY(p, TRUE, TRUE);
    STREAMING::NEW_LOAD_SCENE_STOP();
    STREAMING::CLEAR_FOCUS();
    INTERIOR::CLEAR_ROOM_FOR_ENTITY(p);
    ENTITY::FREEZE_ENTITY_POSITION(p, FALSE);
    ENTITY::SET_ENTITY_COORDS_NO_OFFSET(p, vec(was.x, was.y, was.z + 1.5f), FALSE, FALSE, FALSE, 0.f);
    STREAMING::REQUEST_COLLISION_AT_COORD(was);
    int waited = 0;
    for (; waited < 200 && !ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(p); waited++) pump(100), STREAMING::REQUEST_COLLISION_AT_COORD(was);
    pump(3000);  // settled on the ground
    const Vector3 stood = ENTITY::GET_ENTITY_COORDS(p, FALSE);
    char moved[200];
    snprintf(moved, sizeof(moved), "at %.2f %.2f %.2f, collision loaded %s after %d ms", stood.x, stood.y, stood.z,
             ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY(p) ? "yes" : "no", waited * 100);
    check("W10: the player is at the billboard's old place", fabsf(stood.x - was.x) < 5.f && fabsf(stood.y - was.y) < 5.f, moved);
    char d[600];
    float zNew = 0, zOld = 0;
    bool hNew = false, hOld = false;
    const std::string pNew = probeDown(vec(now.x, now.y, now.z + 20.f), 25.f, &zNew, &hNew);
    const std::string pOld = probeDown(vec(was.x, was.y, was.z + 25.f), 28.f, &zOld, &hOld);
    snprintf(d, sizeof(d), "the player settled at %.2f %.2f %.2f; new place (z %.2f, probe from +20 m): %s; old place (z %.2f, probe from +25 m): %s",
             stood.x, stood.y, stood.z, now.z, pNew.c_str(), was.z, pOld.c_str());
    stInfo("W10: a line probe down through each place", d);
    for (const auto& [name, spot] : {std::pair<const char*, Vector3>{"map-moved", now}, std::pair<const char*, Vector3>{"map-old", was}}) {
        int cam = CAM::CREATE_CAMERA_WITH_PARAMS(joaat("DEFAULT_SCRIPTED_CAMERA"), vec(was.x + 30.f, was.y + 30.f, was.z + 14.f), vec(0, 0, 0), 60.f, TRUE, 2);
        CAM::POINT_CAM_AT_COORD(cam, vec(spot.x, spot.y, spot.z + 4.f));
        CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
        pump(4000);  // the first scripted camera of a session shows black for a while (T1)
        shot(name);
        CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
        CAM::DESTROY_CAM(cam, FALSE);
    }
    ENTITY::SET_ENTITY_COORDS(p, back, FALSE, FALSE, FALSE, FALSE, 0.f);
    snprintf(d, sizeof(d), "new place: %s at %.2f; old place: %s at %.2f (the billboard's base at %.2f)", hNew ? "hit" : "no hit", zNew,
             hOld ? "hit" : "no hit", zOld, was.z);
    check("W10: the moved billboard's collision is at its new place (a probe stops on it there, near the ground at the old place)",
          hNew && zNew > now.z - 1.f && hOld && zOld < was.z + 3.f, d);
}

// ---- part "scripts": B19, the game's running scripts (scriptList, scriptStatics, scriptNativeAs, scriptFunctionCall).
// ViceHook's fiber runs inside a game script (story000): it is in the list with the game's own id and hash for it;
// every running script has its statics; a native run as another script answers for that one; a program the fiber's
// script doesn't import is refused. The flow part calls script functions through scriptFunctionCall for real.
void selftestScripts() {
    char d[600];
    if (lacks("scriptList") || lacks("scriptStatics") || lacks("scriptNativeAs") || lacks("scriptFunctionCall"))
        return check("B19: this ViceHook has the script access exports", false, "an older ViceHook.dll");
    uint32_t ids[64] = {}, hashes[64] = {};
    const int n = scriptList(ids, hashes, 64);
    const uint32_t me = vh::invoke<uint32_t>(0x9410969FAAADA3CBull), myHash = vh::invoke<uint32_t>(0xA3D9B69F43D36D80ull);
    std::string list;
    bool found = false;
    for (int i = 0; i < n && i < 64; i++) {
        found |= ids[i] == me && hashes[i] == myHash;
        char b[32];
        snprintf(b, sizeof(b), " %u:%08x", ids[i], hashes[i]);
        list += b;
    }
    snprintf(d, sizeof(d), "%d running:%s; this one %u (%08x)", n, list.c_str(), me, myHash);
    check("B19: scriptList lists the running scripts, this one among them with the game's own id and hash", n > 0 && found, d);
    int with = 0;
    for (int i = 0; i < n && i < 64; i++) with += scriptStatics(ids[i], 0) != nullptr;
    const void* none = scriptStatics(0x7FFFFFF0u, 0);
    snprintf(d, sizeof(d), "%d of %d with statics (this one's at %p); a thread id not running: %p", with, n, scriptStatics(me, 0), none);
    check("B19: scriptStatics finds each running script's statics, and none for a thread that isn't running", n > 0 && with == std::min(n, 64) && !none, d);
    int other = -1;
    for (int i = 0; i < n && i < 64 && other < 0; i++)
        if (ids[i] != me && hashes[i] != myHash) other = i;
    uint64_t r = 0;
    const BOOL ran = other >= 0 && scriptNativeAs(ids[other], 0xA3D9B69F43D36D80ull, nullptr, 0, &r, 1);
    const uint32_t after = vh::invoke<uint32_t>(0xA3D9B69F43D36D80ull);
    snprintf(d, sizeof(d), "as thread %u (%08x): ran %d, GET_HASH_OF_THIS_SCRIPT_NAME %08x; then for this one %08x", other >= 0 ? ids[other] : 0,
             other >= 0 ? hashes[other] : 0, ran, static_cast<uint32_t>(r), after);
    check("B19: scriptNativeAs runs a native as another script, and this one is itself again after",
          ran && static_cast<uint32_t>(r) == hashes[other] && after == myHash, d);
    const BOOL refused = !scriptFunctionCall(0x12345678u, 0, nullptr, 0, nullptr, 0);
    check("B19: scriptFunctionCall refuses a program the script ViceHook runs in doesn't import", refused != FALSE, "");
}

void scriptMain() {
    if (GetFileAttributesW(besideMe(kWordFile).c_str()) != INVALID_FILE_ATTRIBUTES) selftest();
    for (;;) WAIT(1000);
}


// ---- part "atlas": W13, the game's glyphs and button icons as one picture. gameAtlas is waited for (vicerpf copies the
// two movies out, a few seconds), the places of a glyph and an icon are read, and then the overlay draws the word
// VICEHOOK in pricedown and the icon Main_Button_23 from the picture with drawImagePart (tests/shots/atlas-*.json).
void selftestAtlas() {
    int tex = -1, w = 0, h = 0, state = 0;
    float em = 0;
    for (ULONGLONG end = GetTickCount64() + 60000; GetTickCount64() < end && (state = gameAtlas(&tex, &w, &h, &em)) == 0;) WAIT(100);
    char d[400];
    if (state != 1) {
        char why[300] = "";
        gameAtlasError(why, sizeof(why));
        snprintf(d, sizeof(d), "state %d: %s", state, why);
        return check("W13: gameAtlas makes the picture", false, d);
    }
    int fonts = 0, icons = 0;
    char name[64];
    while (gameAtlasFont(fonts, name, sizeof(name), nullptr, nullptr)) fonts++;
    while (gameAtlasIconName(icons, name, sizeof(name))) icons++;
    snprintf(d, sizeof(d), "texture %d, %d x %d, em %.0f px, %d fonts, %d icons", tex, w, h, em, fonts, icons);
    check("W13: gameAtlas makes the picture, with the game's fonts and button icons", tex >= 0 && fonts >= 10 && icons >= 30, d);
    VhAtlasPlace a{}, icon{};
    const bool glyph = gameAtlasGlyph("pricedown", 'A', &a), hasIcon = gameAtlasIcon("Main_Button_23", &icon);
    snprintf(d, sizeof(d), "pricedown A: %d,%d %dx%d origin %.1f,%.1f advance %.1f; Main_Button_23: %d,%d %dx%d; no_font: %s",
             a.x, a.y, a.w, a.h, a.originX, a.originY, a.advance, icon.x, icon.y, icon.w, icon.h,
             gameAtlasGlyph("no_font", 'A', &a) ? "found" : "none");
    check("W13: a glyph's and an icon's places, and none for a font the game hasn't", glyph && hasIcon && a.w > 0 && icon.w > 0 && strstr(d, "none"), d);
    shot("atlas-before", "overlay", [] { pump(1); });
    const float W = 1280.f, H = 720.f, size = 48.f, k = size / em;  // the larp window
    auto draw = [=]() {
        float pen = 0.1f * W;
        const float base = 0.3f * H;
        for (const char* c = "VICEHOOK"; *c; c++) {
            VhAtlasPlace g{};
            if (!gameAtlasGlyph("pricedown", static_cast<unsigned char>(*c), &g)) continue;
            drawImagePart(tex, float(g.x), float(g.y), float(g.w), float(g.h), (pen - g.originX * k) / W, (base - g.originY * k) / H,
                          g.w * k / W, g.h * k / H, 1.f);
            pen += g.advance * k;
        }
        VhAtlasPlace i{};
        if (gameAtlasIcon("Main_Button_23", &i))
            drawImagePart(tex, float(i.x), float(i.y), float(i.w), float(i.h), 0.1f, 0.4f, i.w / W, i.h / H, 1.f);
        pump(1);
    };
    for (int i = 0; i < 10; i++) draw();
    shot("atlas-drawn", "overlay", draw);
}

// ---- parts "bone" and "bonegone": W9, a ped's bone turned on top of its animation. The player's LEFT forearm
// (SKEL_L_FOREARM 0xD1AB; scenarios such as a phone call drive the right arm) is turned 80 degrees about its Z axis
// with pedBoneRotationSet, whichever way (+80 or -80, both tried first) moves the elbow more from where it is. The check is the
// left elbow's angle (between shoulder-to-elbow and elbow-to-wrist, from the upper arm, forearm and hand bones'
// places), each time a turned reading against a given-back one (pedBoneRotationClear) three frames apart, eight times
// over: the player's own animation hardly moves in three frames, the turn moves the elbow by tens of degrees. The
// middle of the eight differences must be over 30 degrees. Pictures given back, turned and given back again, each a
// second after the change, from one camera at the player's left with the other peds near him hidden
// (tests/shots/bone-*.json). The turn is then set again and left for the reload. After the reload (part
// bonegone) a reading untouched, then the same pairs: turning must change it by over 30 degrees again, and the
// untouched reading must match the first given-back one three frames later, so the reload had given the forearm back.
constexpr int kUpperArm = 0x93F1, kForearm = 0xD1AB, kHand = 0x872E;
Vector3 boneAt(int tag) { return ENTITY::GET_WORLD_POSITION_OF_ENTITY_BONE(me(), PED::GET_PED_BONE_INDEX(me(), tag)); }
float elbowAngle() {
    const Vector3 s = boneAt(kUpperArm), e = boneAt(kForearm), w = boneAt(kHand);
    const float ux = e.x - s.x, uy = e.y - s.y, uz = e.z - s.z, vx = w.x - e.x, vy = w.y - e.y, vz = w.z - e.z;
    const float n = sqrtf((ux * ux + uy * uy + uz * uz) * (vx * vx + vy * vy + vz * vz));
    return n > 0 ? acosf(std::clamp((ux * vx + uy * vy + uz * vz) / n, -1.f, 1.f)) * 57.29578f : -1.f;
}
// Eight pairs: given back then turned (Z degrees), three frames apart each; the middle difference, and the readings.
float turnPairs(float z, std::string* said) {
    Ped p = me();
    std::vector<float> diffs;
    char b[64];
    for (int i = 0; i < 8; i++) {
        pedBoneRotationClear(p, kForearm);
        for (int f = 0; f < 3; f++) WAIT(0);
        const float back = elbowAngle();
        pedBoneRotationSet(p, kForearm, 0.f, 0.f, z);
        for (int f = 0; f < 3; f++) WAIT(0);
        const float turned = elbowAngle();
        diffs.push_back(fabsf(turned - back));
        snprintf(b, sizeof(b), "%s%.0f>%.0f", i ? " " : "", back, turned);
        *said += b;
    }
    std::sort(diffs.begin(), diffs.end());
    return (diffs[3] + diffs[4]) / 2;
}
// The other peds within 6 m hidden while the pictures are taken (one stood in front of the camera in tries 1 to 5).
std::vector<Entity> g_boneHidden;
void boneHideOthers(bool hide) {
    if (!hide) {
        for (const Entity& e : g_boneHidden) ENTITY::SET_ENTITY_VISIBLE(e, TRUE);
        g_boneHidden.clear();
        return;
    }
    Entity peds[256];
    const int n = std::min(worldGetAll(VH_WORLD_PEDS, peds, 256), 256);
    const Vector3 at = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    for (int i = 0; i < n; i++) {
        if (peds[i] == me()) continue;
        const Vector3 q = ENTITY::GET_ENTITY_COORDS(peds[i], FALSE);
        if ((q.x - at.x) * (q.x - at.x) + (q.y - at.y) * (q.y - at.y) + (q.z - at.z) * (q.z - at.z) > 36.f) continue;
        ENTITY::SET_ENTITY_VISIBLE(peds[i], FALSE);
        g_boneHidden.push_back(peds[i]);
    }
}
int boneCamera() {  // 1.6 m to the player's left of the left forearm, a little above it, looking at it
    Ped p = me();
    const Vector3 arm = boneAt(kForearm), fw = ENTITY::GET_ENTITY_FORWARD_VECTOR(p);
    const float lx = -fw.y, ly = fw.x;  // the player's left
    int cam = CAM::CREATE_CAMERA_WITH_PARAMS(joaat("DEFAULT_SCRIPTED_CAMERA"), vec(arm.x + lx * 1.6f, arm.y + ly * 1.6f, arm.z + 0.3f),
                                             vec(0, 0, 0), 50.f, TRUE, 2);
    CAM::POINT_CAM_AT_COORD(cam, arm);
    CAM::RENDER_SCRIPT_CAMS(TRUE, FALSE, 0, TRUE, FALSE, 0);
    boneHideOthers(true);
    pump(4000);  // the first scripted camera of a session shows black for a while (T1)
    return cam;
}
void boneCameraOff(int cam) {
    boneHideOthers(false);
    CAM::RENDER_SCRIPT_CAMS(FALSE, FALSE, 0, TRUE, FALSE, 0);
    CAM::DESTROY_CAM(cam, FALSE);
}
void selftestBone() {
    char d[600];
    check("W9: getHookFeature has pedBoneRotationSet", getHookFeature("pedBoneRotationSet") == 1, "getHookFeature");
    Ped p = me();
    TASK::CLEAR_PED_TASKS_IMMEDIATELY(p, FALSE, FALSE);
    pump(1000);
    const int cam = boneCamera();
    const float first = elbowAngle();
    // which way bends it most from where it is now: the bone's axes aren't known, so both are tried, 3 frames each
    auto tryTurn = [&](float deg) {
        pedBoneRotationSet(p, kForearm, 0.f, 0.f, deg);
        for (int f = 0; f < 3; f++) WAIT(0);
        const float a = elbowAngle();
        pedBoneRotationClear(p, kForearm);
        for (int f = 0; f < 3; f++) WAIT(0);
        return fabsf(a - elbowAngle());
    };
    const float plus = tryTurn(80.f), minus = tryTurn(-80.f);
    const float z = plus >= minus ? 80.f : -80.f;
    const BOOL set = pedBoneRotationSet(p, kForearm, 0.f, 0.f, z);
    const BOOL noBone = pedBoneRotationSet(p, 0x1234, 0.f, 0.f, z);
    std::string pairs;
    const float mid = turnPairs(z, &pairs);
    snprintf(d, sizeof(d), "set %d (a bone the ped hasn't: %d); the left elbow %.1f degrees; +80 moved it %.0f, -80 %.0f, so %.0f about Z; given back>turned, 3 frames apart: %s; middle difference %.1f",
             set, noBone, first, plus, minus, z, pairs.c_str(), mid);
    check("W9: the turned forearm moves the elbow (over 30 degrees against it given back, 3 frames apart), and a bone the ped hasn't is refused",
          set && !noBone && first >= 0 && mid > 30.f, d);
    // pictures from the one camera: given back, turned, given back again, each a second after the change
    pedBoneRotationClear(p, kForearm);
    pump(1000);
    const float picBefore = elbowAngle();
    shot("bone-before");
    pedBoneRotationSet(p, kForearm, 0.f, 0.f, z);
    pump(1000);
    const float picBent = elbowAngle();
    shot("bone-bent");
    pedBoneRotationClear(p, kForearm);
    pump(1000);
    const float picBack = elbowAngle();
    shot("bone-back");
    snprintf(d, sizeof(d), "the left elbow at each picture: before %.1f, bent %.1f, back %.1f degrees", picBefore, picBent, picBack);
    stInfo("W9: the pictures", d);
    const BOOL again = pedBoneRotationSet(p, kForearm, 0.f, 0.f, z);  // left so for the reload
    FILE* f = nullptr;
    if (!_wfopen_s(&f, besideMe(L"bone-before.txt").c_str(), L"w") && f) fprintf(f, "%f\n", z), fclose(f);
    snprintf(d, sizeof(d), "set again %d", again);
    check("W9: the turn is set again for the reload", again, d);
    boneCameraOff(cam);
}
void selftestBoneGone() {
    char d[600];
    float z = 80.f;
    FILE* f = nullptr;
    if (!_wfopen_s(&f, besideMe(L"bone-before.txt").c_str(), L"r") && f) fscanf_s(f, "%f", &z), fclose(f);
    // untouched first: three frames, then a reading; then the pairs (each starts given back, as the reload left it)
    for (int i = 0; i < 3; i++) WAIT(0);
    const float untouched = elbowAngle();
    std::string pairs;
    const float mid = turnPairs(z, &pairs);
    pedBoneRotationClear(me(), kForearm);
    const float firstBack = strtof(pairs.c_str(), nullptr);  // the first given-back reading, three frames after the untouched one
    snprintf(d, sizeof(d), "after the reload: untouched %.1f degrees, given back three frames later %.1f; given back>turned: %s; middle difference %.1f", untouched,
             firstBack, pairs.c_str(), mid);
    check("W9: after a reload the forearm follows its animation again (untouched within 15 degrees of given back three frames later, and turning it moves it over 30)",
          mid > 30.f && fabsf(untouched - firstBack) < 15.f, d);
}

// ---- part "atlassize": W16, atlases of other sizes. gameAtlasAt makes pricedown alone at 180 px to the em and every
// font at 64; their places must scale with the size (pricedown's A against the 32 px atlas). The overlay then draws
// VICEHOOK about 120 px tall twice on a dark box: on the left from the 180 px atlas, on the right the same glyphs from
// the 32 px atlas stretched to the same size, so a picture shows the sharp one beside the soft one
// (tests/shots/atlassize-*.json).
void selftestAtlasSize() {
    char d[400];
    int big = -1, all = -1, def = -1, bw = 0, bh = 0, aw = 0, ah = 0, state[3] = {0, 0, 0};
    float em = 0;
    for (ULONGLONG end = GetTickCount64() + 90000; GetTickCount64() < end; WAIT(100)) {
        state[0] = gameAtlasAt("Pricedown", 180.f, &big, &bw, &bh);
        state[1] = gameAtlasAt(nullptr, 64.f, &all, &aw, &ah);
        state[2] = gameAtlas(&def, nullptr, nullptr, &em);
        if (state[0] && state[1] && state[2]) break;
    }
    char why[200] = "";
    if (state[0] != 1) gameAtlasAtError("pricedown", 180.f, why, sizeof(why));
    snprintf(d, sizeof(d), "pricedown at 180: %d (texture %d, %d x %d) %s; every font at 64: %d (%d x %d); the default: %d; an em of 4: %d", state[0], big,
             bw, bh, why, state[1], aw, ah, state[2], gameAtlasAt(nullptr, 4.f, nullptr, nullptr, nullptr));
    check("W16: pricedown alone at 180 px and every font at 64 px are made, and a size out of range is refused",
          state[0] == 1 && state[1] == 1 && state[2] == 1 && strstr(d, "an em of 4: -1"), d);
    VhAtlasPlace a32{}, a180{}, a64{}, icon64{}, icon32{};
    gameAtlasGlyph("pricedown", 'A', &a32), gameAtlasAtGlyph("pricedown", 180.f, "pricedown", 'A', &a180), gameAtlasAtGlyph(nullptr, 64.f, "pricedown", 'A', &a64);
    gameAtlasIcon("Main_Button_23", &icon32), gameAtlasAtIcon(64.f, "Main_Button_23", &icon64);
    const bool other = !gameAtlasAtGlyph("pricedown", 180.f, "futura_book", 'A', nullptr);  // not in the pricedown-only atlas
    snprintf(d, sizeof(d), "pricedown A: %dx%d advance %.1f at 32, %dx%d advance %.1f at 180, %dx%d at 64; icon %dx%d at 32, %dx%d at 64; futura in the pricedown atlas: %s",
             a32.w, a32.h, a32.advance, a180.w, a180.h, a180.advance, a64.w, a64.h, icon32.w, icon32.h, icon64.w, icon64.h, other ? "none" : "found");
    const float k = a32.advance > 0 ? a180.advance / a32.advance : 0;
    check("W16: the places scale with the size (180/32 and 64/32), and a one-font atlas has only that font",
          fabsf(k - 5.625f) < 0.1f && abs(a64.h - a32.h * 2) <= 2 && abs(icon64.w - icon32.w * 2) <= 2 && other, d);
    shot("atlassize-before", "overlay", [] { pump(1); });
    const float W = 1280.f, H = 720.f, size = 120.f;
    auto word = [&](int tex, float atlasEm, const char* font, float atlasSize, float x0) {
        float pen = x0;
        const float base = 0.45f * H, kk = size / atlasEm;
        for (const char* c = "VICEHOOK"; *c; c++) {
            VhAtlasPlace g{};
            const bool got = atlasSize > 0 ? gameAtlasAtGlyph(font, atlasSize, font, static_cast<unsigned char>(*c), &g)
                                           : gameAtlasGlyph(font, static_cast<unsigned char>(*c), &g);
            if (!got) continue;
            drawImagePart(tex, float(g.x), float(g.y), float(g.w), float(g.h), (pen - g.originX * kk) / W, (base - g.originY * kk) / H,
                          g.w * kk / W, g.h * kk / H, 1.f);
            pen += g.advance * kk;
        }
    };
    auto draw = [&]() {
        drawRect(0.0f, 0.2f, 1.0f, 0.35f, 0x101828FF);
        word(big, 180.f, "pricedown", 180.f, 0.03f * W);
        word(def, em, "pricedown", 0.f, 0.52f * W);
        pump(1);
    };
    for (int i = 0; i < 10; i++) draw();
    shot("atlassize-drawn", "overlay", draw);
}


// ---- part "sdf": W17, the game's fonts as a signed distance field. gameAtlasSdf("pricedown") is waited for, and the
// overlay draws VICEHOOK from it with drawImagePartSdf at 32, 96 and 200 px to the em on a dark box, three rows, from
// the one picture (tests/shots/sdf-*.json; sharpness by eye).
void selftestSdf() {
    char d[400];
    int tex = -1, w = 0, h = 0, state = 0;
    float em = 0, spread = 0;
    for (ULONGLONG end = GetTickCount64() + 60000; GetTickCount64() < end && (state = gameAtlasSdf("pricedown", &tex, &w, &h, &em, &spread)) == 0;) WAIT(100);
    char why[200] = "";
    if (state != 1) gameAtlasSdfError("pricedown", why, sizeof(why));
    VhAtlasPlace a{};
    const bool glyph = gameAtlasSdfGlyph("pricedown", "pricedown", 'A', &a);
    snprintf(d, sizeof(d), "state %d %s: texture %d, %d x %d, em %.0f, reach %.0f; A %dx%d origin %.0f,%.0f advance %.1f", state, why, tex, w, h, em, spread,
             a.w, a.h, a.originX, a.originY, a.advance);
    check("W17: pricedown as a distance field: a picture, its reach and the glyphs' places", state == 1 && spread > 0 && glyph && a.w > 0, d);
    shot("sdf-before", "overlay", [] { pump(1); });
    const float W = 1280.f, H = 720.f;
    auto row = [&](float size, float base) {
        float pen = 0.03f * W;
        const float k = size / em;
        for (const char* c = "VICEHOOK"; *c; c++) {
            VhAtlasPlace g{};
            if (!gameAtlasSdfGlyph("pricedown", "pricedown", static_cast<unsigned char>(*c), &g)) continue;
            drawImagePartSdf(tex, float(g.x), float(g.y), float(g.w), float(g.h), (pen - g.originX * k) / W, (base - g.originY * k) / H, g.w * k / W,
                             g.h * k / H, 0xFFFFFFFFu, spread);
            pen += g.advance * k;
        }
    };
    auto draw = [&]() {
        drawRect(0.f, 0.03f, 1.f, 0.94f, 0x101828FF);
        row(32.f, 0.12f * H);
        row(96.f, 0.33f * H);
        row(200.f, 0.80f * H);
        pump(1);
    };
    for (int i = 0; i < 10; i++) draw();
    shot("sdf-drawn", "overlay", draw);
}

// ---- part "sprite": W12, a mod's pictures where the game shows its own. Run with loose\w12\stream\vh_w12.ztd in the mods
// folder (hud_textures' layout with two of our own 64x64 pictures: player_status_cash_bag a plain white square for the
// map, player_status_danger a magenta disc with a green square for the phone; the C2 kit's -Loose) and vicerpf's mod
// loader. The dictionary is loaded; a safehouse marker 8 m from the player gets a sprite of the mod's own (mapSpriteAdd), and
// the stock phone icon app_icon_default is answered with the same picture (uiPictureSwap) on a phone tile that shows
// it. Pictures: the minimap with the marker, the phone open (tests/shots/sprite-*.json look for the magenta). Then the
// part reloads the plugins itself and, run again (sprite-reloaded.txt beside the plugin says so), makes the same
// marker sprite and tile again: both must show the game's own now, not the magenta.
constexpr uint64_t kAppIconDefault = 0x7F76BAFA77B67264ull;
bool spritePhoneOpen(uint32_t id) {
    auto press = [](int pad, const char* control) {
        for (int f = 0; f < 3; f++, WAIT(0)) PAD::SET_CONTROL_VALUE_NEXT_FRAME(pad, joaat(control), 1.0f);
        pump(500);
    };
    for (int tries = 0; phoneAppShown(id) < 1 && tries < 6; tries++) {
        press(tries % 3, "INPUT_PHONE");
        for (ULONGLONG t = GetTickCount64(); phoneAppShown(id) < 1 && GetTickCount64() < t + 5000;) WAIT(100);
    }
    pump(1500);  // the icons come in after the list
    return phoneAppShown(id) >= 1;
}
void spritePhoneClose() {
    for (int pad = 0; pad < 3; pad++)
        for (int f = 0; f < 3; f++, WAIT(0)) PAD::SET_CONTROL_VALUE_NEXT_FRAME(pad, joaat("INPUT_GAME_MENU_CANCEL"), 1.0f);
    pump(1500);
}
void selftestSprite() {
    char d[300];
    const std::wstring flag = besideMe(L"sprite-reloaded.txt");
    const bool after = GetFileAttributesW(flag.c_str()) != INVALID_FILE_ATTRIBUTES;
    const Vector3 p = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    const uint32_t tile = 0x56485402;  // "VHT" 2
    if (!after) {
        check("W12: getHookFeature has mapSpriteAdd and uiPictureSwap", getHookFeature("mapSpriteAdd") == 1 && getHookFeature("uiPictureSwap") == 1,
              "getHookFeature");
        int state = 0;
        for (ULONGLONG end = GetTickCount64() + 20000; GetTickCount64() < end && (state = pictureDictionaryLoad("vh_w12")) == 0;) WAIT(200);
        snprintf(d, sizeof(d), "pictureDictionaryLoad(vh_w12) %d; a dictionary the game hasn't: %d", state, pictureDictionaryLoad("vh_w12_none"));
        check("W12: the loose dictionary loads, and one the game hasn't is refused", state == 1 && strstr(d, "hasn't: -1"), d);
        // map sprites are white shapes the map tints with the marker's colour (the game's blip_*): a plain white square;
        // the phone icon is a picture in its own colours (the magenta disc with a green square)
        const uint32_t sprite = mapSpriteAdd("vh_w12", "player_status_cash_bag");
        // the safehouse style draws its sprite on the minimap (a friendly marker is only a dot there); 8 m off, in view
        const int marker = mapMarkerAdd(vec(p.x + 8.f, p.y, p.z), VH_MARKER_SAFEHOUSE);
        mapMarkerColour(marker, VH_MARKER_COLOUR_PURPLE);  // a colour little else on the minimap has
        pump(2000);
        shot("sprite-marker-stock");  // the safehouse icon in purple, before the mod's sprite
        const BOOL on = sprite && marker && mapMarkerSprite(marker, sprite);
        pump(2000);  // the game applies a new sprite later in the frame, or a frame after (SET_BLIP_SPRITE queues it)
        VhMarkerInfo info{};
        mapMarkerInfo(marker, &info);
        snprintf(d, sizeof(d), "sprite %08X, marker %d, mapMarkerSprite %d, the game holds sprite %08X", sprite, marker, on, info.sprite);
        check("W12: a marker takes the mod's sprite", on && info.sprite == sprite, d);
        FILE* f = nullptr;
        if (!_wfopen_s(&f, flag.c_str(), L"w") && f) fprintf(f, "%u\n", sprite), fclose(f);
        shot("sprite-marker");
        mapMarkerRemove(marker);
        const BOOL swapped = uiPictureSwap(kAppIconDefault, "vh_w12", "player_status_danger");
        const bool added = phoneAppAdd(tile, kAppIconDefault);
        const bool open = added && spritePhoneOpen(tile);
        snprintf(d, sizeof(d), "uiPictureSwap %d, tile added %d, phone open (the tile shown) %d", swapped, added, open);
        check("W12: the stock phone icon is answered with the mod's picture, on a tile in the open phone", swapped && open, d);
        shot("sprite-phone");
        spritePhoneClose();
        logLine("selftest: sprite: reloading the plugins (the part goes on after the reload)");
        pluginsReload();
        for (;;) WAIT(1000);
    }
    // after the reload: the same sprite and icon, now with nothing answering them
    uint32_t sprite = 0;
    FILE* f = nullptr;
    if (!_wfopen_s(&f, flag.c_str(), L"r") && f) fscanf_s(f, "%u", &sprite), fclose(f);
    DeleteFileW(flag.c_str());
    const int marker = mapMarkerAdd(vec(p.x + 8.f, p.y, p.z), VH_MARKER_SAFEHOUSE);
    mapMarkerColour(marker, VH_MARKER_COLOUR_PURPLE);
    if (marker && sprite) mapMarkerSprite(marker, sprite);
    pump(2000);
    shot("sprite-marker-gone");
    mapMarkerRemove(marker);
    const bool added = phoneAppAdd(tile, kAppIconDefault), open = added && spritePhoneOpen(tile);
    snprintf(d, sizeof(d), "after the reload: sprite %08X on a new marker %d; tile added %d, phone open %d", sprite, marker, added, open);
    check("W12: after the reload the same sprite is on a new marker and the tile is shown again (the pictures must show the game's own, not the mod's)",
          sprite && marker && open, d);
    shot("sprite-phone-gone");
    spritePhoneClose();
    phoneAppRemove(tile);
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        scriptRegister(module, scriptMain);
    } else if (reason == DLL_PROCESS_DETACH) {
        scriptUnregister(module);
    }
    return TRUE;
}

namespace {
// ---- part "fields": B25, game fields by name. Each field is read out of this build's code (gameFieldInfo 1), then
// checked against the game's own natives: the top speed modifier reads what MODIFY_VEHICLE_TOP_SPEED set and takes a
// write; writing the siren's state bits turns IS_VEHICLE_SIREN_ON on and off (a police car); the knock-off setting
// follows SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE, and the player's own is put back. A ped's field on a car is refused.
// With ViceLua.asi and scripts\vh-fields (tests/luamods) beside it, the same from Lua.
void selftestFields() {
    char d[400], info[3][200] = {};
    const char* names[3] = {"vehicle.top_speed_modifier", "vehicle.siren.state", "ped.knock_off_vehicle"};
    int confirmed = 0;
    for (int i = 0; i < 3; i++) confirmed += gameFieldInfo(names[i], info[i], sizeof(info[i])) == 1;
    snprintf(d, sizeof(d), "%s | %s | %s", info[0], info[1], info[2]);
    check("B25: each game field is confirmed for this build", confirmed == 3, d);
    check("B25: gameFn finds the objective and the vehicle pool by name, and not a name it lacks",
          gameFn("uilog.objective.set") && gameFn("world.pool.vehicles") && !gameFn("uilog.nothing"), "gameFn");

    const SpawnModel *banshee = findModel("banshee"), *brigade = findModel("brigade");
    const Entity car = banshee ? spawnModel(SPAWN_VEHICLE, *banshee) : Entity{};
    double a = -1, b = -1, n = -1;
    VEHICLE::MODIFY_VEHICLE_TOP_SPEED(car, 25.f);
    const BOOL ra = gameFieldGet(car, names[0], &a);
    const BOOL w = gameFieldSet(car, names[0], 40.5);
    const BOOL rb = gameFieldGet(car, names[0], &b);
    const BOOL wrong = gameFieldGet(car, names[2], &n);
    snprintf(d, sizeof(d), "car %d; after the native's 25: %d %.2f; set 40.5 %d, read %d %.2f; a ped's field on it %d", car.valid(), ra, a, w, rb, b, wrong);
    check("B25: the top speed modifier reads what MODIFY_VEHICLE_TOP_SPEED set and takes a write; a ped's field on a car is refused",
          car.valid() && ra && a == 25.0 && w && rb && b == 40.5 && !wrong, d);

    const Entity cop = brigade ? spawnModel(SPAWN_VEHICLE, *brigade) : Entity{};
    double st = -1;
    const BOOL rs = gameFieldGet(cop, names[1], &st);
    const BOOL before = VEHICLE::IS_VEHICLE_SIREN_ON(cop);
    const int base = static_cast<int>(st) & ~0x38;
    gameFieldSet(cop, names[1], base | 0x08);
    const BOOL on = VEHICLE::IS_VEHICLE_SIREN_ON(cop);
    gameFieldSet(cop, names[1], base);
    const BOOL off = VEHICLE::IS_VEHICLE_SIREN_ON(cop);
    snprintf(d, sizeof(d), "police car %d; state read %d (0x%X), siren on before %d; with 0x08 set %d; with it cleared %d", cop.valid(), rs,
             static_cast<int>(st), before, on, off);
    check("B25: writing the siren state turns IS_VEHICLE_SIREN_ON on and off", cop.valid() && rs && on && !off, d);

    const Ped p = me();
    double was = -1, one = -1, three = -1, zero = -1;
    gameFieldGet(p, names[2], &was);
    PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(p, 1);
    gameFieldGet(p, names[2], &one);
    gameFieldSet(p, names[2], 3);
    gameFieldGet(p, names[2], &three);
    PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(p, 0);
    gameFieldGet(p, names[2], &zero);
    PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(p, was >= 0 && was <= 3 ? static_cast<int>(was) : 0);
    snprintf(d, sizeof(d), "was %.0f; after the native's 1: %.0f; set 3: %.0f; after the native's 0: %.0f", was, one, three, zero);
    check("B25: the knock-off setting follows SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE and takes a write", one == 1 && three == 3 && zero == 0, d);

    if (!GetModuleHandleW(L"ViceLua.asi")) return stInfo("B25 lua", "no ViceLua.asi: the Lua checks were not run");
    for (const char* ev : {"vhfields.check", "vhfields.ready"})
        eventSubscribe(g_module, ev, [](const char* name, const char* json, void*) { g_luaEvents.push_back({name, jsonText(json)}); },
                       nullptr);
    size_t at = g_luaEvents.size(), from = at;
    eventEmit("vhfields.start", "{}");
    const bool ready = luaEvent("vhfields.ready", &at, 30000);
    int checks = 0;
    for (size_t i = from; i < g_luaEvents.size(); i++) {
        const auto& [name, text] = g_luaEvents[i];
        if (name != "vhfields.check") continue;
        const size_t x = text.find('\t'), y = text.find('\t', x == std::string::npos ? 0 : x + 1);
        if (x == std::string::npos || y == std::string::npos) continue;
        checks++;
        check(text.substr(x + 1, y - x - 1).c_str(), text.substr(0, x) == "1", text.substr(y + 1).c_str());
    }
    snprintf(d, sizeof(d), "%d checks reported", checks);
    check("B25: the Lua mod read and wrote game fields under ViceLua (scripts\\vh-fields)", ready && checks == 3, d);
}
}  // namespace

namespace {
// ---- part "keys": B26, keys in use. ViceHookTest claims F7 and F10 (larp's menu key), then the Lua mod scripts\vh-keys
// claims F7 too: each side is told about the other, ViceHook.log has the conflicts, and the list the Keys in use page
// shows has both claims of F7 and larp's own keys.
void selftestKeys() {
    char d[700], with[400] = "";
    const int f7[] = {VK_F7}, f10[] = {VK_F10};
    const int mine = inputClaim(g_module, nullptr, f7, 1, "test: spawn a car");
    const int menu = inputClaim(g_module, nullptr, f10, 1, "test: a menu");
    const int nm = inputConflicts(menu, with, sizeof(with));
    snprintf(d, sizeof(d), "claims %d and %d; F10 conflicts %d: %s", mine, menu, nm, with);
    check("B26: a plugin's claim of F10 under larp names larp's menu key", mine > 0 && menu > 0 && nm == 1 && strstr(with, "larp: its menu"), d);
    if (!GetModuleHandleW(L"ViceLua.asi")) return stInfo("B26 lua", "no ViceLua.asi: the second owner of F7 was not run");
    for (const char* ev : {"vhkeys.check", "vhkeys.ready"})
        eventSubscribe(g_module, ev, [](const char* name, const char* json, void*) { g_luaEvents.push_back({name, jsonText(json)}); },
                       nullptr);
    size_t at = g_luaEvents.size(), from = at;
    eventEmit("vhkeys.start", "{}");
    const bool ready = luaEvent("vhkeys.ready", &at, 30000);
    int checks = 0;
    for (size_t i = from; i < g_luaEvents.size(); i++) {
        const auto& [name, text] = g_luaEvents[i];
        if (name != "vhkeys.check") continue;
        const size_t x = text.find('\t'), y = text.find('\t', x == std::string::npos ? 0 : x + 1);
        if (x == std::string::npos || y == std::string::npos) continue;
        checks++;
        check(text.substr(x + 1, y - x - 1).c_str(), text.substr(0, x) == "1", text.substr(y + 1).c_str());
    }
    const int n7 = inputConflicts(mine, with, sizeof(with));
    snprintf(d, sizeof(d), "Lua checks %d (ready %d); F7 conflicts %d: %s", checks, ready, n7, with);
    check("B26: after the Lua mod claims F7, the plugin's claim names it as a conflict", ready && checks == 2 && n7 == 1 &&
          strstr(with, "ViceHookTest key checks: lua: spawn a car"), d);
    static char list[8192];
    inputClaimsText(list, sizeof(list));
    stInfo("B26: the Keys in use list", list);
    check("B26: the Keys in use list has both claims of F7, each naming the other, and larp's own keys as this runner's",
          strstr(list, "F7: test: spawn a car (ViceHookTest.asi), also ViceHookTest key checks: lua: spawn a car\n") &&
              strstr(list, "F7: lua: spawn a car (ViceHookTest key checks), also ViceHookTest.asi: test: spawn a car\n") &&
              strstr(list, "F10: its menu (larp, this runner)\n"),
          "the list's lines");
}
}  // namespace

