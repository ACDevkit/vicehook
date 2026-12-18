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
// script), "crash" vh-crash.asi crashing the game for its crash report,
// "hold" no checks (for the console and the pipe). With no word: natives, spawning, the overlay, nativeWatch, the
// test plugins (B3, B6, B9) and the story flow.
#include <windows.h>
#include <d3d12.h>

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <iterator>
#include <string>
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
bool selftestOnly(const char* word) {
    bool ok = false;
    return readFileText(besideMe(kWordFile), &ok).find(word) != std::string::npos;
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
    // pickups: the ped made above, armed, drops its weapon (MAKE_PED_DROP_WEAPON, drops allowed), then is killed; the
    // list reads, has more than before, and each entry is one DOES_PICKUP_EXIST knows. A ped only killed dropped
    // nothing in the 2026-12-17 runs (0 pickups before and after), so what each step made is logged too.
    const int pickups0 = worldGetAll(VH_WORLD_PICKUPS, nullptr, 0);
    int afterDrop = -1;
    if (wp.valid()) {
        giveItem(wp, 0x63701876, 1);
        WEAPON::SET_ALLOW_ANY_WEAPON_DROP(wp, TRUE);
        WEAPON::SET_PED_DROPS_WEAPONS_WHEN_DEAD(wp, 1, TRUE);
        WAIT(200);
        // its third argument is a weapon slot, 0 to 17 (the game refuses an empty one): the first that drops
        Entity dropped{};
        int slot = -1;
        for (int i = 0; i <= 17 && slot < 0; i++) {
            dropped = WEAPON::MAKE_PED_DROP_WEAPON(wp, TRUE, i, FALSE, FALSE);
            if (ENTITY::DOES_ENTITY_EXIST(dropped) || OBJECT::DOES_PICKUP_EXIST(dropped)) slot = i;
        }
        WAIT(1500);
        afterDrop = worldGetAll(VH_WORLD_PICKUPS, nullptr, 0);
        int objNow = 0;
        const bool exists = ENTITY::DOES_ENTITY_EXIST(dropped) != FALSE;
        snprintf(d, sizeof(d), "MAKE_PED_DROP_WEAPON dropped from slot %d an entity that exists %d, an object %d, a pickup "
                 "object %d, a pickup %d, in worldGetAll's objects %d, in its pickups %d; pickups %d -> %d", slot, exists,
                 exists && ENTITY::IS_ENTITY_AN_OBJECT(dropped), exists && OBJECT::DOES_PICKUP_OBJECT_EXIST(dropped),
                 OBJECT::DOES_PICKUP_EXIST(dropped), exists && has(VH_WORLD_OBJECTS, dropped, &objNow),
                 slot >= 0 && has(VH_WORLD_PICKUPS, dropped, &objNow), pickups0, afterDrop);
        stInfo("B5: the dropped weapon", d);
        ENTITY::SET_ENTITY_HEALTH(wp, 0, Ped{}, FALSE, FALSE);
        WAIT(3000);
    }
    const int pickups = worldGetAll(VH_WORLD_PICKUPS, all, static_cast<int>(std::size(all)));
    int badPickups = 0;
    for (int i = 0; i < pickups && i < static_cast<int>(std::size(all)); i++) badPickups += !OBJECT::DOES_PICKUP_EXIST(all[i]);
    snprintf(d, sizeof(d), "%d pickups before, %d after the drop, %d after the ped died, %d not known to DOES_PICKUP_EXIST",
             pickups0, afterDrop, pickups, badPickups);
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

void selftest() {
    // Checked when the plugins are reloaded (Insert) after the self-test: natives work in an unload handler.
    unloadHandlerRegister(g_module, [] {
        char d[96];
        Vector3 at = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
        snprintf(d, sizeof(d), "player ped valid %d at %.1f %.1f %.1f", me().valid(), at.x, at.y, at.z);
        check("unload handler: natives work before the reload unloads ViceHookTest", me().valid() && (at.x != 0 || at.y != 0), d);
    });
    logLine("selftest: waiting for the player ped");
    for (int i = 0; !me().valid(); i++) {
        if (i % 20 == 0) logLine("selftest: no player ped yet");
        WAIT(500);
    }
    logLine("selftest: player ped found, checking in 15 s");
    if (selftestOnly("hold")) return logLine("selftest: hold: in the world, no checks (for the console and the pipe)");
    // T1: every run starts the same: noon and sunny weather, whatever the save left
    CLOCK::SET_CLOCK_TIME(12, 0, 0, FALSE);
    MISC::SET_WEATHER_TYPE(joaat("sunny"), TRUE, TRUE, TRUE, 0.0f, TRUE, FALSE);
    logLine("selftest: the start: 12:00, weather sunny");
    pump(15000);
    struct Part { const char* word; void (*run)(); };
    static const Part kParts[] = {{"drill", selftestDrill}, {"lock", selftestLock},       {"frame", selftestFrame},
                                  {"hud", selftestHud},     {"helpers", selftestHelpers}, {"others", selftestOthers},
                                  {"phone", selftestPhone}, {"marker", selftestMarker},   {"draw", selftestDraw},
                                  {"pipe", selftestPipe}};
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

void scriptMain() {
    if (GetFileAttributesW(besideMe(kWordFile).c_str()) != INVALID_FILE_ATTRIBUTES) selftest();
    for (;;) WAIT(1000);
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
