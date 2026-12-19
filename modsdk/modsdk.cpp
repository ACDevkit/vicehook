// ViceModSdk.asi: a host for mods built on gta6-mod-sdk's C ABI v1 (github.com/KillianG/gta6-mod-sdk, MIT; its header is
// sdk/compat/victory/victory_mod_sdk.h). It loads every DLL in mods\gta6-mod-sdk\ that exports victory_mod_query, the
// same folder that SDK's own host uses, and gives each one that ABI on top of ViceHook's exports: the frame (drawing
// and keys), the host (log, the game image, pattern scan, hooks, memory), the game API and the F5 menu.
// With gta6-mod-sdk.dll loaded it stands aside, so no mod runs twice.
// Not done here (they answer VICTORY_GAME_UNAVAILABLE, 0 or -1): the weapon list (weapon_count is 0), weapon_equipped,
// vehicles, jam guns and the wanted mode that hides the player's identity. The switches' counters stay at 0, and
// give_weapon gives at once (its rounds are not used) instead of on the next update.
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <string>
#include <vector>

#include "../sdk/inc/main.h"
#include "../sdk/inc/natives.h"
#include "../sdk/compat/victory/victory_mod_sdk.h"

namespace {

HMODULE g_module;

struct Mod {
    HMODULE dll = nullptr;
    const victory_mod_descriptor* d = nullptr;
    std::string name;
    bool live = false;
};
std::vector<Mod> g_mods;
Mod* g_current;  // the mod whose code is running, for the log and the rows it adds
std::vector<int> g_hooks;

void logf(const char* fmt, ...) {
    char b[1024];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof(b), fmt, a);
    va_end(a);
    logLine(b);
}

// ---- keys: what the keyboard handler saw, read in the frame ----------------------------------------------------
volatile bool g_down[256], g_pressed[256];
void onKey(DWORD vk, WORD, BYTE, BOOL, BOOL, BOOL wasDown, BOOL up) {
    if (vk > 255) return;
    if (!up && !wasDown) g_pressed[vk] = true;
    g_down[vk] = !up;
}

// ---- the frame -------------------------------------------------------------------------------------------------
uint32_t g_w = 1280, g_h = 720;
HWND g_window;
BOOL CALLBACK pick(HWND w, LPARAM) {
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    if (pid != GetCurrentProcessId() || !IsWindowVisible(w) || GetWindow(w, GW_OWNER)) return TRUE;
    g_window = w;
    return FALSE;
}
void windowSize() {
    if (!g_window || !IsWindow(g_window)) EnumWindows(pick, 0);
    RECT r{};
    if (g_window && GetClientRect(g_window, &r) && r.right > 0 && r.bottom > 0)
        g_w = static_cast<uint32_t>(r.right), g_h = static_cast<uint32_t>(r.bottom);
}

// The SDK draws in pixels from the top left with a text size in pixels; ViceHook in 0..1 of the window.
void VICTORY_MOD_CALL fText(float x, float y, float size, uint32_t color, const char* text) {
    if (text) drawText(text, x / g_w, y / g_h, size / g_h, color, 0);
}
void VICTORY_MOD_CALL fMeasure(float size, const char* text, float* w, float* h) {
    if (w) *w = text ? getTextWidth(text, size / g_h) * g_w : 0.f;
    if (h) *h = size;
}
int VICTORY_MOD_CALL fKeyDown(uint32_t vk) { return vk < 256 && g_down[vk]; }
int VICTORY_MOD_CALL fKeyPressed(uint32_t vk) { return vk < 256 && g_pressed[vk]; }
void VICTORY_MOD_CALL fRect(float x, float y, float w, float h, uint32_t color) {
    if (w > 0 && h > 0) drawRect(x / g_w, y / g_h, w / g_w, h / g_h, color);
}

// ---- the host --------------------------------------------------------------------------------------------------
void VICTORY_MOD_CALL hLog(victory_mod_log_level level, const char* message) {
    static const char* const kLevel[] = {"", "warning: ", "error: "};
    logf("[gta6-mod-sdk] %s: %s%s", g_current ? g_current->name.c_str() : "host",
         level >= 0 && level <= 2 ? kLevel[level] : "", message ? message : "");
}
uintptr_t VICTORY_MOD_CALL hBase() { return reinterpret_cast<uintptr_t>(getGameImage(nullptr)); }
size_t VICTORY_MOD_CALL hSize() {
    size_t n = 0;
    getGameImage(&n);
    return n;
}
// shortcut: patternFind wants 4 to 256 fixed bytes and looks in the code only; a pattern outside that gets 0.
uintptr_t VICTORY_MOD_CALL hScan(const uint8_t* pattern, const char* mask) {
    if (!pattern || !mask || !*mask) return 0;
    std::string p;
    for (size_t i = 0; mask[i]; i++) {
        char b[4];
        snprintf(b, sizeof(b), "%02X ", pattern[i]);
        p += mask[i] == 'x' ? b : "? ";
    }
    p.pop_back();
    return reinterpret_cast<uintptr_t>(patternFind(p.c_str(), nullptr));
}
int VICTORY_MOD_CALL hHook(void* target, void* detour, void** original) {
    if (!target || !detour || !original) return 0;
    const int id = hookInstall(g_module, target, detour, original, nullptr, 0);
    if (id) g_hooks.push_back(id);
    return id != 0;
}
int VICTORY_MOD_CALL hRead(uintptr_t at, void* out, size_t n) { return out && memRead(reinterpret_cast<void*>(at), out, n); }
int VICTORY_MOD_CALL hWrite(uintptr_t at, const void* in, size_t n) { return in && memWrite(reinterpret_cast<void*>(at), in, n); }

// ---- the game API (called from on_frame, on ViceHook's script thread) -------------------------------------------
bool g_god, g_ammo;
victory_wanted_mode g_wanted = VICTORY_WANTED_NORMAL;
int g_maxWanted = -1;  // the max before VICTORY_WANTED_NEVER, put back after it
uint32_t g_gave;
victory_game_result g_gaveResult = VICTORY_GAME_IDLE;

Ped me() { return PLAYER::PLAYER_PED_ID(); }
bool hasPlayer() { return me().valid(); }

int VICTORY_MOD_CALL gAvailable(victory_game_feature f) {
    return f >= VICTORY_GAME_FEATURE_PLAYER && f <= VICTORY_GAME_FEATURE_WEAPONS &&
           (f != VICTORY_GAME_FEATURE_WALLET || moneyGet(VH_MONEY_WALLET) >= 0);
}
victory_game_result VICTORY_MOD_CALL gPosition(victory_vec3* out) {
    if (!out) return VICTORY_GAME_INVALID_ARGUMENT;
    if (!hasPlayer()) return VICTORY_GAME_NO_PLAYER;
    const Vector3 p = ENTITY::GET_ENTITY_COORDS(me(), FALSE);
    *out = {p.x, p.y, p.z};
    return VICTORY_GAME_OK;
}
victory_game_result VICTORY_MOD_CALL gWaypoint(victory_vec3* out) {
    if (!out) return VICTORY_GAME_INVALID_ARGUMENT;
    if (!HUD::IS_WAYPOINT_ACTIVE()) return VICTORY_GAME_NO_WAYPOINT;
    Vector3 p = MAP::_GET_WAYPOINT_COORDS();
    // The ground under it, as ViceMenu asks for it (16-byte aligned: the game writes with aligned stores).
    alignas(16) float normal[4] = {};
    alignas(16) float z = NAN;
    if (MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD(Vector3{p.x, p.y, 1000.f}, reinterpret_cast<Any>(&z),
                                                   reinterpret_cast<Any>(normal)) && !std::isnan(z))
        p.z = z;
    *out = {p.x, p.y, p.z};
    return VICTORY_GAME_OK;
}
victory_game_result VICTORY_MOD_CALL gTeleport(const victory_vec3* at) {
    if (!at || !std::isfinite(at->x) || !std::isfinite(at->y) || !std::isfinite(at->z)) return VICTORY_GAME_INVALID_ARGUMENT;
    if (!hasPlayer()) return VICTORY_GAME_NO_PLAYER;
    if (PED::IS_PED_IN_ANY_VEHICLE(me(), FALSE, FALSE, FALSE)) return VICTORY_GAME_NOT_ON_FOOT;
    const Vector3 p{at->x, at->y, at->z};
    STREAMING::REQUEST_COLLISION_AT_COORD(p);
    ENTITY::SET_ENTITY_COORDS(me(), p, FALSE, FALSE, FALSE, FALSE, -1.0f);
    return VICTORY_GAME_OK;
}
victory_game_result VICTORY_MOD_CALL gTime(uint32_t* h, uint32_t* m) {
    if (!h || !m) return VICTORY_GAME_INVALID_ARGUMENT;
    *h = static_cast<uint32_t>(CLOCK::GET_CLOCK_HOURS());
    *m = static_cast<uint32_t>(CLOCK::GET_CLOCK_MINUTES());
    return VICTORY_GAME_OK;
}
victory_game_result VICTORY_MOD_CALL gSetTime(uint32_t h, uint32_t m) {
    if (h > 23 || m > 59) return VICTORY_GAME_INVALID_ARGUMENT;
    CLOCK::SET_CLOCK_TIME(static_cast<int>(h), static_cast<int>(m), 0, FALSE);
    return VICTORY_GAME_OK;
}
victory_game_result VICTORY_MOD_CALL gWallet(victory_wallet* out) {
    if (!out) return VICTORY_GAME_INVALID_ARGUMENT;
    const int64_t cash = moneyGet(VH_MONEY_WALLET), checking = moneyGet(VH_MONEY_CHECKING), savings = moneyGet(VH_MONEY_SAVINGS);
    if (cash < 0) return VICTORY_GAME_UNAVAILABLE;
    *out = {cash, std::max<int64_t>(checking, 0) + std::max<int64_t>(savings, 0), 0};
    return VICTORY_GAME_OK;
}
victory_game_result VICTORY_MOD_CALL gAddCash(int64_t amount, int64_t* before, int64_t* after) {
    const int64_t was = moneyGet(VH_MONEY_WALLET);
    if (was < 0) return VICTORY_GAME_UNAVAILABLE;
    if (before) *before = was;
    if (amount == 0 || amount > 999999999 || amount < -999999999) return VICTORY_GAME_INVALID_ARGUMENT;
    if (!moneyAdd(VH_MONEY_WALLET, amount)) return amount < 0 && was < -amount ? VICTORY_GAME_AT_LIMIT : VICTORY_GAME_FAILED;
    // The game applies its transaction a moment later, so a read now would still show the old amount.
    if (after) *after = was + amount;
    return VICTORY_GAME_OK;
}
victory_game_result VICTORY_MOD_CALL gSetGod(int on) {
    if (!hasPlayer()) return VICTORY_GAME_NO_PLAYER;
    if (g_god && !on) ENTITY::SET_ENTITY_INVINCIBLE(me(), FALSE);
    g_god = on != 0;
    return VICTORY_GAME_OK;
}
int VICTORY_MOD_CALL gGod() { return g_god; }
void VICTORY_MOD_CALL gNoCounters(victory_counters* out) {
    if (out) *out = {};
}
victory_game_result VICTORY_MOD_CALL gSetAmmo(int on) {
    if (!hasPlayer()) return VICTORY_GAME_NO_PLAYER;
    if (g_ammo && !on) WEAPON::SET_PED_INFINITE_AMMO_CLIP(me(), FALSE);
    g_ammo = on != 0;
    return VICTORY_GAME_OK;
}
int VICTORY_MOD_CALL gAmmo() { return g_ammo; }
victory_game_result VICTORY_MOD_CALL gSetWanted(victory_wanted_mode mode) {
    if (mode == VICTORY_WANTED_HIDE_IDENTITY) return VICTORY_GAME_UNAVAILABLE;
    if (mode != VICTORY_WANTED_NORMAL && mode != VICTORY_WANTED_NEVER) return VICTORY_GAME_INVALID_ARGUMENT;
    if (mode == VICTORY_WANTED_NEVER && g_wanted != VICTORY_WANTED_NEVER) g_maxWanted = PLAYER::GET_MAX_WANTED_LEVEL();
    if (mode == VICTORY_WANTED_NORMAL && g_wanted == VICTORY_WANTED_NEVER && g_maxWanted > 0)
        PLAYER::SET_MAX_WANTED_LEVEL(g_maxWanted);
    g_wanted = mode;
    return VICTORY_GAME_OK;
}
victory_wanted_mode VICTORY_MOD_CALL gWanted() { return g_wanted; }
victory_game_result VICTORY_MOD_CALL gWantedStatus(victory_wanted_status* out) {
    if (!out) return VICTORY_GAME_INVALID_ARGUMENT;
    if (!hasPlayer()) return VICTORY_GAME_NO_PLAYER;
    *out = {};
    out->level = PLAYER::GET_PLAYER_WANTED_LEVEL(me());
    out->score = LAW::GET_WANTED_SCORE(me());
    out->police_engaged = out->level > 0;
    return VICTORY_GAME_OK;
}
uint32_t VICTORY_MOD_CALL gWeaponCount() { return 0; }
victory_game_result VICTORY_MOD_CALL gWeaponInfo(uint32_t, victory_weapon_info*) { return VICTORY_GAME_INVALID_ARGUMENT; }
victory_game_result VICTORY_MOD_CALL gGiveWeapon(uint32_t type, uint32_t) {
    if (!type) return VICTORY_GAME_INVALID_ARGUMENT;
    if (!hasPlayer()) return VICTORY_GAME_NO_PLAYER;
    g_gave = type;
    g_gaveResult = giveWeapon(me(), type) ? VICTORY_GAME_OK : VICTORY_GAME_REFUSED;
    return g_gaveResult;
}
victory_game_result VICTORY_MOD_CALL gGiveResult(uint32_t* type) {
    if (type) *type = g_gave;
    return g_gaveResult;
}
int VICTORY_MOD_CALL gEquipped(uint32_t) { return -1; }
uint32_t VICTORY_MOD_CALL gZero() { return 0; }
victory_game_result VICTORY_MOD_CALL gModelInfo(uint32_t, victory_vehicle_model*) { return VICTORY_GAME_UNAVAILABLE; }
victory_game_result VICTORY_MOD_CALL gSpawn(uint32_t) { return VICTORY_GAME_UNAVAILABLE; }
victory_game_result VICTORY_MOD_CALL gSpawnResult(uint32_t*) { return VICTORY_GAME_UNAVAILABLE; }
victory_game_result VICTORY_MOD_CALL gSetJam(int) { return VICTORY_GAME_UNAVAILABLE; }
int VICTORY_MOD_CALL gJam() { return 0; }

const victory_game_api kGame = {sizeof(victory_game_api), gAvailable, gPosition, gWaypoint, gTeleport, gTime, gSetTime,
                                gWallet, gAddCash, gSetGod, gGod, gNoCounters, gSetAmmo, gAmmo, gNoCounters,
                                gSetWanted, gWanted, gWantedStatus, gWeaponCount, gWeaponInfo, gGiveWeapon, gGiveResult,
                                gEquipped, gZero, gModelInfo, gSpawn, gSpawnResult, gSetJam, gJam, gNoCounters};

// The switches hold every frame, as ViceMenu's do.
void holdSwitches() {
    if (!hasPlayer()) return;
    if (g_god) ENTITY::SET_ENTITY_INVINCIBLE(me(), TRUE);
    if (g_ammo) WEAPON::SET_PED_INFINITE_AMMO_CLIP(me(), TRUE);
    if (g_wanted == VICTORY_WANTED_NEVER) {
        if (PLAYER::GET_PLAYER_WANTED_LEVEL(me()) > 0) PLAYER::CLEAR_PLAYER_WANTED_LEVEL(me());
        PLAYER::SET_MAX_WANTED_LEVEL(0);
    }
}

// ---- the menu: the SDK's own panel on F5 -------------------------------------------------------------------------
struct Row {
    Mod* mod;
    victory_menu_item item;
    std::string label, description;
};
struct Info {
    Mod* mod;
    void(VICTORY_MOD_CALL* text)(void*, char*, size_t);
    void* user;
};
std::vector<Row> g_rows;
std::vector<Info> g_infos;
bool g_open;
size_t g_sel;
std::string g_status;
victory_menu_tone g_tone;

int VICTORY_MOD_CALL mAdd(const victory_menu_item* it) {
    if (!it || it->struct_size < offsetof(victory_menu_item, on_activate) || !it->label || !*it->label) return 0;
    Row r{g_current, {}, it->label, it->description ? it->description : ""};
    memcpy(&r.item, it, std::min<size_t>(it->struct_size, sizeof(victory_menu_item)));
    r.item.struct_size = sizeof(victory_menu_item);
    g_rows.push_back(r);
    return 1;
}
int VICTORY_MOD_CALL mInfo(void(VICTORY_MOD_CALL* text)(void*, char*, size_t), void* user) {
    if (!text) return 0;
    g_infos.push_back({g_current, text, user});
    return 1;
}
void VICTORY_MOD_CALL mStatus(victory_menu_tone tone, const char* text) {
    g_tone = tone;
    g_status = text ? text : "";
    hLog(tone == VICTORY_MENU_BAD ? VICTORY_MOD_LOG_WARNING : VICTORY_MOD_LOG_INFO, g_status.c_str());
}
void VICTORY_MOD_CALL mNotify(victory_menu_tone, const char* text) {
    if (text && *text) showNotification(text);
}
int VICTORY_MOD_CALL mIsOpen() { return g_open; }
const victory_menu_api kMenu = {sizeof(victory_menu_api), mAdd, mInfo, mStatus, mNotify, mIsOpen};

const victory_game_api* VICTORY_MOD_CALL hGame() { return &kGame; }
const victory_menu_api* VICTORY_MOD_CALL hMenu() { return &kMenu; }
const victory_mod_host_api kHost = {sizeof(victory_mod_host_api), VICTORY_MOD_SDK_ABI_VERSION, hLog, hBase, hSize, hScan,
                                    hHook, hRead, hWrite, hGame, hMenu};

// ---- calling into mods: a fault turns the mod off --------------------------------------------------------------
template <class F> DWORD guarded(F&& f) {
    __try {
        f();
        return 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return GetExceptionCode();
    }
}
void drop(Mod& m, const char* where, DWORD code) {
    logf("[gta6-mod-sdk] %s: its %s faulted (0x%08lX): turned off", m.name.c_str(), where, code);
    m.live = false;
    g_rows.erase(std::remove_if(g_rows.begin(), g_rows.end(), [&](const Row& r) { return r.mod == &m; }), g_rows.end());
    g_infos.erase(std::remove_if(g_infos.begin(), g_infos.end(), [&](const Info& i) { return i.mod == &m; }), g_infos.end());
}
template <class F> void call(Mod& m, const char* where, F&& f) {
    if (!m.live) return;
    Mod* was = g_current;
    g_current = &m;
    const DWORD code = guarded(f);
    g_current = was;
    if (code) drop(m, where, code);
}

bool rowVisible(Row& r) {
    bool v = true;
    if (r.item.visible) call(*r.mod, "row visible", [&] { v = r.item.visible(r.item.user) != 0; });
    return v && r.mod->live;
}

void menuFrame() {
    if (g_pressed[VK_F5]) g_open = !g_open;
    if (!g_open) return;
    for (int vk : {VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT, VK_RETURN, VK_F5}) blockGameKey(vk);
    std::vector<size_t> shown;
    for (size_t i = 0; i < g_rows.size(); i++)
        if (rowVisible(g_rows[i])) shown.push_back(i);
    if (g_sel >= shown.size()) g_sel = shown.empty() ? 0 : shown.size() - 1;
    if (!shown.empty()) {
        if (g_pressed[VK_DOWN]) g_sel = (g_sel + 1) % shown.size();
        if (g_pressed[VK_UP]) g_sel = (g_sel + shown.size() - 1) % shown.size();
        Row& r = g_rows[shown[g_sel]];
        const int large = g_down[VK_SHIFT];
        if (g_pressed[VK_RETURN] && r.item.on_activate) call(*r.mod, "row activate", [&] { r.item.on_activate(r.item.user); });
        for (int dir : {-1, 1})
            if (g_pressed[dir < 0 ? VK_LEFT : VK_RIGHT] && r.item.on_adjust && r.mod->live)
                call(*r.mod, "row adjust", [&] { r.item.on_adjust(r.item.user, dir, large, 0); });
    }
    // Drawn in 0..1 of the window: a panel at the top left.
    const float x = 0.03f, w = 0.30f, line = 0.032f, text = 0.022f;
    float y = 0.12f;
    drawRect(x, y, w, line * 1.3f, 0x1E1E28F0);
    drawText("gta6-mod-sdk mods (ViceHook)", x + 0.01f, y + 0.008f, text * 1.1f, 0xFFFFFFFF, 0);
    y += line * 1.3f;
    for (Info& in : g_infos) {
        char b[256] = "";
        call(*in.mod, "info line", [&] { in.text(in.user, b, sizeof(b)); });
        if (!*b) continue;
        drawRect(x, y, w, line, 0x101018E0);
        drawText(b, x + 0.01f, y + 0.006f, text, 0xC8C8D2FF, 0);
        y += line;
    }
    if (shown.empty()) {
        drawRect(x, y, w, line, 0x101018E0);
        drawText(g_mods.empty() ? "No mods in mods\\gta6-mod-sdk" : "No rows", x + 0.01f, y + 0.006f, text, 0xC8C8D2FF, 0);
        y += line;
    }
    std::string desc;
    for (size_t i = 0; i < shown.size(); i++) {
        Row& r = g_rows[shown[i]];
        const bool sel = i == g_sel;
        drawRect(x, y, w, line, sel ? 0xE6E6EBF0 : 0x101018E0);
        const uint32_t ink = sel ? 0x101018FF : 0xFFFFFFFF;
        drawText(r.label.c_str(), x + 0.01f, y + 0.006f, text, ink, 0);
        char v[128] = "";
        if (r.item.value) call(*r.mod, "row value", [&] { r.item.value(r.item.user, v, sizeof(v)); });
        if (*v) drawText(v, x + w - 0.01f, y + 0.006f, text, ink, 2);
        if (sel) {
            const char* d = nullptr;
            if (r.item.describe) call(*r.mod, "row describe", [&] { d = r.item.describe(r.item.user); });
            desc = d && *d ? d : r.description;
        }
        y += line;
    }
    if (!desc.empty()) {
        drawRect(x, y, w, line, 0x101018E0);
        drawText(desc.c_str(), x + 0.01f, y + 0.006f, text * 0.9f, 0xC8C8D2FF, 0);
        y += line;
    }
    if (!g_status.empty()) {
        static const uint32_t kInk[] = {0xC8C8D2FF, 0x6EE08CFF, 0xFF6E6EFF};
        drawRect(x, y, w, line, 0x101018E0);
        drawText(g_status.c_str(), x + 0.01f, y + 0.006f, text * 0.9f, kInk[g_tone >= 0 && g_tone <= 2 ? g_tone : 0], 0);
    }
}

// ---- loading -----------------------------------------------------------------------------------------------------
std::wstring folder() {
    wchar_t p[MAX_PATH];
    std::wstring s(p, GetModuleFileNameW(g_module, p, MAX_PATH));
    return s.substr(0, s.find_last_of(L"\\/") + 1) + L"gta6-mod-sdk";
}

std::string utf8(const std::wstring& w) {
    char b[MAX_PATH * 3];
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, b, sizeof(b), nullptr, nullptr);
    return n > 0 ? std::string(b) : std::string();
}

void loadMods() {
    const std::wstring dir = folder();
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*.dll").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return logf("[gta6-mod-sdk] no mods in %s", utf8(dir).c_str());
    g_mods.reserve(64);  // rows point at mods: never moved
    do {
        if (g_mods.size() == 64) break;
        const std::string file = utf8(fd.cFileName);
        HMODULE dll = LoadLibraryExW((dir + L"\\" + fd.cFileName).c_str(), nullptr,
                                     LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!dll) {
            logf("[gta6-mod-sdk] %s did not load (Windows error %lu)", file.c_str(), GetLastError());
            continue;
        }
        auto query = reinterpret_cast<victory_mod_query_fn>(GetProcAddress(dll, "victory_mod_query"));
        const victory_mod_descriptor* d = nullptr;
        const DWORD code = query ? guarded([&] { d = query(); }) : 0;
        if (!d || code || d->struct_size < sizeof(victory_mod_descriptor) || d->abi_version != VICTORY_MOD_SDK_ABI_VERSION) {
            logf("[gta6-mod-sdk] %s: %s: not loaded", file.c_str(),
                 !query ? "no victory_mod_query" : code ? "victory_mod_query faulted" : "not a mod of ABI 1");
            FreeLibrary(dll);
            continue;
        }
        Mod& m = g_mods.emplace_back();
        m.dll = dll;
        m.d = d;
        m.name = d->name && *d->name ? d->name : file;
        m.live = true;
        if (d->on_load) call(m, "on_load", [&] { d->on_load(&kHost); });
        if (m.live) logf("[gta6-mod-sdk] %s %s (%s): loaded on ViceHook's gta6-mod-sdk host", m.name.c_str(),
                         d->version ? d->version : "", file.c_str());
    } while (FindNextFileW(h, &fd));
    FindClose(h);
}

// Before ViceHook unloads this plugin (a reload): the mods' hooks first, then their on_unload, then their DLLs.
void onUnload() {
    for (int id : g_hooks) hookRemove(id);
    g_hooks.clear();
    for (Mod& m : g_mods)
        if (m.d->on_unload) call(m, "on_unload", [&] { m.d->on_unload(); });
    if (g_god && hasPlayer()) ENTITY::SET_ENTITY_INVINCIBLE(me(), FALSE);
    if (g_wanted == VICTORY_WANTED_NEVER && g_maxWanted > 0) PLAYER::SET_MAX_WANTED_LEVEL(g_maxWanted);
    g_rows.clear();
    g_infos.clear();
    for (Mod& m : g_mods) FreeLibrary(m.dll);
    g_mods.clear();
}

void scriptMain() {
    if (GetModuleHandleW(L"gta6-mod-sdk.dll")) {
        logLine("[gta6-mod-sdk] gta6-mod-sdk.dll is loaded: its own host runs the mods, ViceModSdk.asi stands aside");
        for (;;) WAIT(1000);
    }
    loadMods();
    ULONGLONG last = GetTickCount64(), sized = 0;
    for (;; WAIT(0)) {
        const ULONGLONG now = GetTickCount64();
        if (now - sized > 1000) windowSize(), sized = now;
        const victory_mod_frame frame = {sizeof(victory_mod_frame), g_w, g_h, (now - last) / 1000.f, fText, fMeasure,
                                         fKeyDown, fKeyPressed, fRect};
        last = now;
        holdSwitches();
        for (Mod& m : g_mods)
            if (m.d->on_frame) call(m, "on_frame", [&] { m.d->on_frame(&frame); });
        menuFrame();
        for (auto& p : g_pressed) p = false;
    }
}

}  // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        scriptRegister(module, scriptMain);
        keyboardHandlerRegister(onKey);
        unloadHandlerRegister(module, onUnload);
    } else if (reason == DLL_PROCESS_DETACH) {
        keyboardHandlerUnregister(onKey);
        scriptUnregister(module);
    }
    return TRUE;
}
