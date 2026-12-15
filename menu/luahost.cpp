// Lua mods: the host (luahost.h) and every function a mod can call (docs/lua-api.md).
#include "luahost.h"

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>

#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
#include "luanatives.h"
#include "settings.h"

namespace lh {
namespace {

constexpr size_t kMaxMem = 64u << 20;       // per mod
constexpr int64_t kBudget = 50'000'000;      // Lua instructions per call into a mod (load, a frame, a callback)
constexpr int kHookEvery = 10'000;
constexpr size_t kMaxPages = 100, kMaxItems = 2000;
constexpr size_t kMaxFile = 4u << 20;

Mod& modOf(lua_State* L) { return **static_cast<Mod**>(lua_getextraspace(L)); }

// The game is only reached while the mod is on: not from a __gc while its state closes (a DLL unload is off the script
// thread), nor after it failed.
Game& gameOf(lua_State* L) {
    Mod& m = modOf(L);
    if (!m.on) luaL_error(L, "this mod is off");
    return m.host->game();
}

std::wstring wide(const std::string& s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
    return w;
}
std::string narrow(const std::wstring& w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}

bool readAll(const std::wstring& path, std::string* out) {
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return false;
    out->clear();
    char b[16384];
    size_t n;
    while ((n = fread(b, 1, sizeof(b), f)) > 0 && out->size() <= kMaxFile) out->append(b, n);
    fclose(f);
    return out->size() <= kMaxFile;
}

// The temp file, then renamed over the old one: a crash midway leaves the old file.
bool writeAll(const std::wstring& path, const std::string& text) {
    std::wstring tmp = path + L".tmp";
    FILE* f = _wfopen(tmp.c_str(), L"wb");
    if (!f) return false;
    bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    ok = fclose(f) == 0 && ok;
    return ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

// A plain file name in the mod's folder: letters, digits, - _ . (not first), no folders, no device names.
bool safeName(const std::string& n) {
    if (n.empty() || n.size() > 64 || n[0] == '.' || n.back() == '.') return false;
    for (char c : n)
        if (!isalnum(static_cast<unsigned char>(c)) && c != '-' && c != '_' && c != '.') return false;
    std::string stem = n.substr(0, n.find('.'));
    for (char& c : stem) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    static const char* kDevices[] = {"con", "prn", "aux", "nul", "com1", "com2", "com3", "com4", "com5", "com6",
                                     "com7", "com8", "com9", "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7",
                                     "lpt8", "lpt9", "conin$", "conout$"};
    for (auto d : kDevices)
        if (stem == d) return false;
    return n.find("..") == std::string::npos;
}

std::wstring fileIn(lua_State* L, int arg) {
    const char* n = luaL_checkstring(L, arg);
    if (!safeName(n))
        luaL_error(L, "\"%s\" is not a file name in the mod's folder (letters, digits, - _ . only; no folders)", n);
    return modOf(L).dir + L"\\" + wide(n);
}

// ---- values ---------------------------------------------------------------------------------------------------

const char* kEntity = "vh.entity";
const char* kPage = "vh.page";

void pushEntity(lua_State* L, Entity e) {
    if (!e.valid()) return lua_pushnil(L);
    *static_cast<Entity*>(lua_newuserdatauv(L, sizeof(Entity), 0)) = e;
    luaL_setmetatable(L, kEntity);
}
Entity checkEntity(lua_State* L, int i) {
    if (lua_isnoneornil(L, i)) return Entity{};
    return *static_cast<Entity*>(luaL_checkudata(L, i, kEntity));
}

float field(lua_State* L, int t, const char* k) {
    lua_getfield(L, t, k);
    int ok = 0;
    lua_Number n = lua_tonumberx(L, -1, &ok);
    lua_pop(L, 1);
    if (!ok) luaL_error(L, "a vector needs a number in .%s", k);
    return static_cast<float>(n);
}
Vector3 checkVector(lua_State* L, int i) {
    luaL_checktype(L, i, LUA_TTABLE);
    Vector3 v;
    v.x = field(L, i, "x"), v.y = field(L, i, "y"), v.z = field(L, i, "z");
    return v;
}
void pushVector(lua_State* L, const Vector3& v) {
    lua_createtable(L, 0, 3);
    lua_pushnumber(L, v.x), lua_setfield(L, -2, "x");
    lua_pushnumber(L, v.y), lua_setfield(L, -2, "y");
    lua_pushnumber(L, v.z), lua_setfield(L, -2, "z");
}

int ref(lua_State* L, int i) {
    luaL_checktype(L, i, LUA_TFUNCTION);
    lua_pushvalue(L, i);
    return luaL_ref(L, LUA_REGISTRYINDEX);
}

const char* kindName(ModelKind k) { return k == VEHICLE ? "vehicle" : k == PED ? "ped" : "object"; }

// ---- vh.native ------------------------------------------------------------------------------------------------

const LuaNative* findNative(const char* name) {
    auto end = std::end(kLuaNatives);
    auto it = std::lower_bound(std::begin(kLuaNatives), end, name,
                               [](const LuaNative& n, const char* s) { return strcmp(n.name, s) < 0; });
    return it != end && !strcmp(it->name, name) ? it : nullptr;
}

template <typename T> void cell(uint64_t* c, int* k, const T& v) {
    uint64_t x = 0;
    memcpy(&x, &v, sizeof(T));
    c[(*k)++] = x;
}

int vhNative(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    const LuaNative* n = findNative(name);
    if (!n) return luaL_error(L, "no native %s in natives.h (names are NAMESPACE::NAME)", name);
    int want = static_cast<int>(strlen(n->sig)) - 1, got = lua_gettop(L) - 1;
    if (got != want) return luaL_error(L, "%s takes %d arguments, not %d", name, want, got);
    uint64_t c[64];
    int k = 0;
    for (int i = 0; i < want; i++) {
        int a = i + 2;
        switch (n->sig[i + 1]) {
        case 'E': { Entity e = checkEntity(L, a); c[k++] = e.a; c[k++] = e.b; break; }
        case 'V': { Vector3 v = checkVector(L, a); uint64_t two[2]; memcpy(two, &v, 16); c[k++] = two[0]; c[k++] = two[1]; break; }
        case 'f': cell(c, &k, static_cast<float>(luaL_checknumber(L, a))); break;
        case 'i': cell(c, &k, static_cast<int32_t>(luaL_checkinteger(L, a))); break;
        case 'h': cell(c, &k, static_cast<uint32_t>(luaL_checkinteger(L, a))); break;
        case 'b': cell(c, &k, static_cast<int32_t>(lua_isboolean(L, a) ? lua_toboolean(L, a) : luaL_checkinteger(L, a) != 0)); break;
        default:  // 'a'
            c[k++] = lua_isboolean(L, a) ? static_cast<uint64_t>(lua_toboolean(L, a))
                                         : static_cast<uint64_t>(luaL_checkinteger(L, a));
        }
    }
    uint64_t r[4] = {};
    std::string why;
    if (!gameOf(L).native(n->id, c, k, r, &why)) return luaL_error(L, "%s: %s", name, why.c_str());
    switch (n->sig[0]) {
    case 'v': return 0;
    case 'E': { Entity e; e.a = r[0], e.b = r[1]; pushEntity(L, e); return 1; }
    case 'V': { Vector3 v; memcpy(&v, r, 16); pushVector(L, v); return 1; }
    case 'f': { float f; memcpy(&f, r, 4); lua_pushnumber(L, f); return 1; }
    case 'i': { int32_t i; memcpy(&i, r, 4); lua_pushinteger(L, i); return 1; }
    case 'h': { uint32_t h; memcpy(&h, r, 4); lua_pushinteger(L, h); return 1; }
    case 'b': { int32_t b; memcpy(&b, r, 4); lua_pushboolean(L, b != 0); return 1; }
    default: lua_pushinteger(L, static_cast<lua_Integer>(r[0])); return 1;
    }
}

// ---- menu -----------------------------------------------------------------------------------------------------

Page& checkPage(lua_State* L, int i, size_t* index = nullptr) {
    size_t p = *static_cast<size_t*>(luaL_checkudata(L, i, kPage));
    Mod& m = modOf(L);
    if (p >= m.pages.size()) luaL_error(L, "not a page of this mod");
    if (index) *index = p;
    return m.pages[p];
}

Item& addItem(lua_State* L, Item::Kind kind) {
    Page& p = checkPage(L, 1);
    if (p.items.size() >= kMaxItems) luaL_error(L, "a page has at most %d items", static_cast<int>(kMaxItems));
    Item it;
    it.kind = kind;
    it.label = luaL_checkstring(L, 2);
    p.items.push_back(std::move(it));
    modOf(L).host->markDirty();
    return p.items.back();
}

int vhPage(lua_State* L) {
    Mod& m = modOf(L);
    const char* title = luaL_checkstring(L, 1);
    if (m.pages.size() >= kMaxPages) return luaL_error(L, "a mod has at most %d pages", static_cast<int>(kMaxPages));
    m.pages.push_back(Page{title, {}, -1});
    *static_cast<size_t*>(lua_newuserdatauv(L, sizeof(size_t), 0)) = m.pages.size() - 1;
    luaL_setmetatable(L, kPage);
    m.host->markDirty();
    return 1;
}
int pageAction(lua_State* L) {
    int f = ref(L, 3);
    addItem(L, Item::ACTION).fn = f;
    return 0;
}
int pageToggle(lua_State* L) {
    bool on = lua_toboolean(L, 3) != 0;
    int f = lua_isnoneornil(L, 4) ? LUA_NOREF : ref(L, 4);
    Item& it = addItem(L, Item::TOGGLE);
    it.on = std::make_shared<bool>(on);
    it.fn = f;
    return 0;
}
int pageChoice(lua_State* L) {
    luaL_checktype(L, 3, LUA_TTABLE);
    std::vector<std::string> o;
    for (lua_Integer i = 1, n = luaL_len(L, 3); i <= n; i++) {
        lua_geti(L, 3, i);
        o.push_back(luaL_tolstring(L, -1, nullptr));
        lua_pop(L, 2);
    }
    if (o.empty()) return luaL_error(L, "a choice needs at least one option");
    lua_Integer at = luaL_optinteger(L, 4, 1);
    int f = lua_isnoneornil(L, 5) ? LUA_NOREF : ref(L, 5);
    Item& it = addItem(L, Item::CHOICE);
    it.options = std::move(o);
    it.value = std::make_shared<int>(static_cast<int>(std::clamp<lua_Integer>(at, 1, it.options.size()) - 1));
    it.fn = f;
    return 0;
}
int pageLink(lua_State* L) {
    size_t to;
    checkPage(L, 3, &to);
    addItem(L, Item::LINK).page = static_cast<int>(to);
    return 0;
}
int pageInfo(lua_State* L) {
    addItem(L, Item::INFO);
    return 0;
}
int pageClear(lua_State* L) {
    Page& p = checkPage(L, 1);
    for (auto& it : p.items) luaL_unref(L, LUA_REGISTRYINDEX, it.fn);
    p.items.clear();
    modOf(L).host->markDirty();
    return 0;
}
int pageTitle(lua_State* L) {
    checkPage(L, 1).title = luaL_checkstring(L, 2);
    modOf(L).host->markDirty();
    return 0;
}
int pageOpen(lua_State* L) {
    size_t p;
    checkPage(L, 1, &p);
    modOf(L).host->requestOpen(modOf(L), p);
    return 0;
}
int vhBack(lua_State* L) {
    modOf(L).host->requestBack();
    return 0;
}
int vhAskText(lua_State* L) {
    const char* title = luaL_checkstring(L, 1);
    const char* start = luaL_optstring(L, 2, "");
    modOf(L).host->requestAsk(modOf(L), title, start, ref(L, 3));
    return 0;
}

// ---- hotkeys, frames, messages ------------------------------------------------------------------------------

int vhHotkey(lua_State* L) {
    const char* key = luaL_checkstring(L, 1);
    int vk = vm::vkFromName(key);
    if (!vk) return luaL_error(L, "unknown key \"%s\" (names as in ViceMenu.ini: F7, NUMPAD5, K, ...)", key);
    Mod& m = modOf(L);
    for (auto it = m.keys.begin(); it != m.keys.end(); ++it)
        if (it->first == vk) {
            luaL_unref(L, LUA_REGISTRYINDEX, it->second);
            m.keys.erase(it);
            break;
        }
    if (!lua_isnoneornil(L, 2)) m.keys.push_back({vk, ref(L, 2)});
    return 0;
}
int vhOnFrame(lua_State* L) {
    modOf(L).frameFns.push_back(ref(L, 1));
    return 0;
}
int vhNotify(lua_State* L) {
    gameOf(L).notify(luaL_checkstring(L, 1));
    return 0;
}
std::string joined(lua_State* L) {
    std::string s;
    for (int i = 1, n = lua_gettop(L); i <= n; i++) {
        if (i > 1) s += '\t';
        s += luaL_tolstring(L, i, nullptr);
        lua_pop(L, 1);
    }
    return s;
}
int vhLog(lua_State* L) {
    Mod& m = modOf(L);
    m.host->game().log("Lua " + m.folder + ": " + joined(L));
    return 0;
}
int vhTicks(lua_State* L) {
    lua_pushinteger(L, static_cast<lua_Integer>(gameOf(L).ticks()));
    return 1;
}
int vhVersion(lua_State* L) {
    uint32_t v = gameOf(L).version();
    lua_pushfstring(L, "%d.%d.%d", static_cast<int>(v >> 16), static_cast<int>((v >> 8) & 0xFF), static_cast<int>(v & 0xFF));
    return 1;
}

// ---- files --------------------------------------------------------------------------------------------------

int vhReadFile(lua_State* L) {
    std::string text;
    if (!readAll(fileIn(L, 1), &text)) return lua_pushnil(L), 1;
    lua_pushlstring(L, text.data(), text.size());
    return 1;
}
int vhWriteFile(lua_State* L) {
    std::wstring path = fileIn(L, 1);
    size_t n;
    const char* s = luaL_checklstring(L, 2, &n);
    if (n > kMaxFile) return luaL_error(L, "a file is at most %d bytes", static_cast<int>(kMaxFile));
    if (!writeAll(path, std::string(s, n))) return luaL_error(L, "could not write %s", luaL_checkstring(L, 1));
    return 0;
}

// ---- spawning, models, vehicle parts ------------------------------------------------------------------------

int spawnAs(lua_State* L, ModelKind kind) {
    uint64_t model = static_cast<uint64_t>(luaL_checkinteger(L, 1));
    Vector3 at = checkVector(L, 2);
    float heading = static_cast<float>(luaL_optnumber(L, 3, 0));
    Entity e{};
    if (!gameOf(L).spawn(kind, model, at, heading, &e)) return lua_pushnil(L), 1;
    pushEntity(L, e);
    return 1;
}
int vhSpawnVehicle(lua_State* L) { return spawnAs(L, VEHICLE); }
int vhSpawnPed(lua_State* L) { return spawnAs(L, PED); }
int vhSpawnObject(lua_State* L) { return spawnAs(L, OBJECT); }

// GET_ENTITY_MODEL's whole 64-bit key (natives.h types it as a 32-bit Hash).
int vhModelKey(lua_State* L) {
    Entity e = checkEntity(L, 1);
    uint64_t c[2] = {e.a, e.b}, r[4] = {};
    std::string why;
    if (!gameOf(L).native(0x6DEF2C9A2589560Cull, c, 2, r, &why)) return luaL_error(L, "model_key: %s", why.c_str());
    lua_pushinteger(L, static_cast<lua_Integer>(r[0]));
    return 1;
}
int vhModelName(lua_State* L) {
    std::string name;
    ModelKind k;
    if (!gameOf(L).modelInfo(static_cast<uint64_t>(luaL_checkinteger(L, 1)), &name, &k)) return lua_pushnil(L), 1;
    lua_pushstring(L, name.c_str());
    lua_pushstring(L, kindName(k));
    return 2;
}
int vhFindModel(lua_State* L) {
    uint64_t key;
    ModelKind k;
    if (!gameOf(L).findModel(luaL_checkstring(L, 1), &key, &k)) return lua_pushnil(L), 1;
    lua_pushinteger(L, static_cast<lua_Integer>(key));
    lua_pushstring(L, kindName(k));
    return 2;
}
int vhChangeModel(lua_State* L) {
    lua_pushboolean(L, gameOf(L).changeModel(static_cast<uint64_t>(luaL_checkinteger(L, 1))));
    return 1;
}
int vhBackToOwn(lua_State* L) {
    lua_pushboolean(L, gameOf(L).backToOwn());
    return 1;
}
int vhVehicleParts(lua_State* L) {
    bool full = false;
    auto ids = gameOf(L).parts(checkEntity(L, 1), &full);
    lua_createtable(L, static_cast<int>(ids.size()), 0);
    for (size_t i = 0; i < ids.size(); i++) lua_pushinteger(L, ids[i]), lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    lua_pushboolean(L, full);
    return 2;
}
int vhAddPart(lua_State* L) {
    Entity v = checkEntity(L, 1);
    lua_pushboolean(L, gameOf(L).addPart(v, static_cast<uint32_t>(luaL_checkinteger(L, 2))));
    return 1;
}
int vhRemovePart(lua_State* L) {
    Entity v = checkEntity(L, 1);
    lua_pushboolean(L, gameOf(L).removePart(v, static_cast<uint32_t>(luaL_checkinteger(L, 2))));
    return 1;
}
int vhSession(lua_State* L) {
    lua_pushinteger(L, static_cast<lua_Integer>(gameOf(L).session()));
    return 1;
}

// ---- entity values ------------------------------------------------------------------------------------------

int entityEq(lua_State* L) {
    lua_pushboolean(L, checkEntity(L, 1) == checkEntity(L, 2));
    return 1;
}
int entityText(lua_State* L) {
    Entity e = checkEntity(L, 1);
    lua_pushfstring(L, "entity %p:%p", reinterpret_cast<void*>(e.a), reinterpret_cast<void*>(e.b));
    return 1;
}

// ---- the state ----------------------------------------------------------------------------------------------

void* alloc(void* ud, void* p, size_t old, size_t now) {
    Mod& m = *static_cast<Mod*>(ud);
    if (!p) old = 0;
    if (now == 0) {
        free(p);
        m.mem -= old;
        return nullptr;
    }
    if (now > old && m.mem + (now - old) > kMaxMem) return nullptr;  // Lua's "not enough memory" error
    void* q = realloc(p, now);
    if (q) m.mem = m.mem - old + now;
    return q;
}

void countHook(lua_State* L, lua_Debug*) {
    Mod& m = modOf(L);
    if ((m.budget -= kHookEvery) < 0) luaL_error(L, "ran too long (an endless loop?)");
}

int traceback(lua_State* L) {
    const char* msg = lua_tostring(L, 1);
    luaL_traceback(L, L, msg ? msg : luaL_tolstring(L, 1, nullptr), 1);
    return 1;
}

// Only text chunks: Lua bytecode can break out of the sandbox.
const char* kSandbox = R"(
local load, select = load, select
_G.load = function(chunk, name, mode, ...)
  if select('#', ...) > 0 then return load(chunk, name, 't', ...) end
  return load(chunk, name, 't')
end
_G.dofile, _G.loadfile = nil, nil
local os = os
_G.os = {time = os.time, clock = os.clock, date = os.date, difftime = os.difftime}
_G.print = function(...) local t = table.pack(...) for i = 1, t.n do t[i] = tostring(t[i]) end vh.log(table.concat(t, '\t')) end
)";

void openApi(lua_State* L, Mod& m) {
    static const luaL_Reg libs[] = {{LUA_GNAME, luaopen_base}, {LUA_COLIBNAME, luaopen_coroutine},
                                    {LUA_TABLIBNAME, luaopen_table}, {LUA_STRLIBNAME, luaopen_string},
                                    {LUA_MATHLIBNAME, luaopen_math}, {LUA_UTF8LIBNAME, luaopen_utf8},
                                    {LUA_OSLIBNAME, luaopen_os}};
    for (auto& l : libs) {
        luaL_requiref(L, l.name, l.func, 1);
        lua_pop(L, 1);
    }
    luaL_newmetatable(L, kEntity);
    lua_pushcfunction(L, entityEq), lua_setfield(L, -2, "__eq");
    lua_pushcfunction(L, entityText), lua_setfield(L, -2, "__tostring");
    lua_pop(L, 1);
    static const luaL_Reg page[] = {{"action", pageAction}, {"toggle", pageToggle}, {"choice", pageChoice},
                                    {"link", pageLink},     {"info", pageInfo},     {"clear", pageClear},
                                    {"title", pageTitle},   {"open", pageOpen},     {nullptr, nullptr}};
    luaL_newmetatable(L, kPage);
    luaL_newlib(L, page);
    lua_setfield(L, -2, "__index");
    lua_pop(L, 1);
    static const luaL_Reg vh[] = {
        {"native", vhNative},         {"page", vhPage},           {"back", vhBack},
        {"ask_text", vhAskText},      {"hotkey", vhHotkey},       {"on_frame", vhOnFrame},
        {"notify", vhNotify},         {"log", vhLog},             {"ticks", vhTicks},
        {"version", vhVersion},       {"read_file", vhReadFile},  {"write_file", vhWriteFile},
        {"spawn_vehicle", vhSpawnVehicle}, {"spawn_ped", vhSpawnPed}, {"spawn_object", vhSpawnObject},
        {"model_key", vhModelKey},    {"model_name", vhModelName}, {"find_model", vhFindModel},
        {"change_model", vhChangeModel}, {"back_to_own", vhBackToOwn},
        {"vehicle_parts", vhVehicleParts}, {"add_part", vhAddPart}, {"remove_part", vhRemovePart},
        {"session", vhSession},       {nullptr, nullptr}};
    luaL_newlib(L, vh);
    lua_createtable(L, 0, 4);
    lua_pushstring(L, m.folder.c_str()), lua_setfield(L, -2, "folder");
    lua_pushstring(L, m.name.c_str()), lua_setfield(L, -2, "name");
    lua_pushstring(L, m.version.c_str()), lua_setfield(L, -2, "version");
    lua_pushstring(L, m.author.c_str()), lua_setfield(L, -2, "author");
    lua_setfield(L, -2, "mod");
    lua_setglobal(L, "vh");
    if (luaL_dostring(L, kSandbox) != LUA_OK) lua_pop(L, 1);  // our own text: it runs
}

std::string trim(std::string s) {
    s.erase(0, s.find_first_not_of(" \t\r\n"));
    s.erase(s.find_last_not_of(" \t\r\n") + 1);
    return s;
}

}  // namespace

uint32_t parseVersion(const std::string& s) {
    unsigned a, b, c;
    char tail;
    if (sscanf_s(s.c_str(), "%u.%u.%u%c", &a, &b, &c, &tail, 1u) != 3 || a > 255 || b > 255 || c > 255) return 0;
    return a << 16 | b << 8 | c;
}

Host::~Host() { close(); }

void Host::close() {
    for (auto& m : mods_) {
        m->on = false;
        if (m->L) lua_close(m->L);
    }
    mods_.clear();
    askMod_ = openMod_ = openPage_ = -1;
    askNew_ = back_ = false;
}

int Host::loadAll(const std::wstring& dir) {
    close();
    gen_++;
    dirty_ = true;
    std::vector<std::wstring> folders;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if ((fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && fd.cFileName[0] != L'.') folders.push_back(fd.cFileName);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    std::sort(folders.begin(), folders.end());
    int running = 0;
    for (auto& f : folders) {
        if (GetFileAttributesW((dir + L"\\" + f + L"\\main.lua").c_str()) == INVALID_FILE_ATTRIBUTES) continue;
        auto m = std::make_unique<Mod>();
        m->folder = m->name = narrow(f);
        m->dir = dir + L"\\" + f;
        m->host = this;
        mods_.push_back(std::move(m));
        running += load(*mods_.back());
    }
    char line[96];
    snprintf(line, sizeof(line), "Lua mods: %d of %d running", running, static_cast<int>(mods_.size()));
    game_.log(line);
    return running;
}

bool Host::load(Mod& m) {
    std::string text;
    if (readAll(m.dir + L"\\manifest.ini", &text)) {
        size_t at = 0;
        while (at < text.size()) {
            size_t end = text.find('\n', at);
            std::string line = text.substr(at, end == std::string::npos ? std::string::npos : end - at);
            at = end == std::string::npos ? text.size() : end + 1;
            size_t eq = line.find('=');
            if (eq == std::string::npos || line[0] == '#' || line[0] == ';') continue;
            std::string k = trim(line.substr(0, eq)), v = trim(line.substr(eq + 1));
            if (k == "name" && !v.empty()) m.name = v;
            else if (k == "version") m.version = v;
            else if (k == "author") m.author = v;
            else if (k == "min_vicehook") m.minVersion = v;
        }
    }
    if (!m.minVersion.empty() && parseVersion(m.minVersion) > game_.version()) {
        uint32_t v = game_.version();
        char have[16];
        snprintf(have, sizeof(have), "%u.%u.%u", v >> 16, (v >> 8) & 0xFF, v & 0xFF);
        fail(m, "needs ViceHook " + m.minVersion + " or newer (this is " + have + ")");
        return false;
    }
    if (!readAll(m.dir + L"\\main.lua", &text)) {
        fail(m, m.folder + "/main.lua: could not read it");
        return false;
    }
    m.L = lua_newstate(alloc, &m);
    if (!m.L) return fail(m, "no memory for Lua"), false;
    *static_cast<Mod**>(lua_getextraspace(m.L)) = &m;
    m.on = true;
    lua_sethook(m.L, countHook, LUA_MASKCOUNT, kHookEvery);
    m.budget = kBudget;
    openApi(m.L, m);
    std::string chunk = "@" + m.folder + "/main.lua";
    if (luaL_loadbufferx(m.L, text.data(), text.size(), chunk.c_str(), "t") != LUA_OK) {
        fail(m, lua_tostring(m.L, -1));
        lua_pop(m.L, 1);
        return false;
    }
    return run(m, 0);
}

bool Host::run(Mod& m, int nargs) {
    lua_State* L = m.L;
    int fn = lua_gettop(L) - nargs;
    lua_pushcfunction(L, traceback);
    lua_insert(L, fn);
    m.budget = kBudget;
    int st = lua_pcall(L, nargs, 0, fn);
    if (st != LUA_OK) {
        std::string why = lua_tostring(L, -1) ? lua_tostring(L, -1) : "error";
        lua_pop(L, 1);
        fail(m, why);
    }
    lua_remove(L, fn);
    return st == LUA_OK;
}

void Host::fail(Mod& m, const std::string& why) {
    m.on = false;
    m.error = why;
    m.frameFns.clear();
    m.keys.clear();
    m.pages.clear();  // the Lua state stays until the next load: a callback may still be on its stack
    dirty_ = true;
    game_.log("Lua mod " + m.folder + " turned off: " + why);
    std::string first = why.substr(0, why.find('\n'));
    game_.notify("Lua mod " + m.name + " turned off: " + first);
}

void Host::frame() {
    for (auto& mp : mods_) {
        Mod& m = *mp;
        std::vector<int> fns = m.frameFns;
        for (int f : fns) {
            if (!m.on) break;
            lua_rawgeti(m.L, LUA_REGISTRYINDEX, f);
            run(m, 0);
        }
    }
}

bool Host::bound(int vk) const {
    for (auto& m : mods_)
        for (auto& k : m->keys)
            if (k.first == vk) return true;
    return false;
}

bool Host::hotkey(int vk) {
    bool any = false;
    for (auto& mp : mods_) {
        Mod& m = *mp;
        for (auto k : std::vector<std::pair<int, int>>(m.keys)) {
            if (k.first != vk || !m.on) continue;
            lua_rawgeti(m.L, LUA_REGISTRYINDEX, k.second);
            run(m, 0);
            any = true;
        }
    }
    return any;
}

void Host::select(uint32_t gen, size_t mod, size_t page, size_t item) {
    if (gen != gen_ || mod >= mods_.size()) return;
    Mod& m = *mods_[mod];
    if (!m.on || page >= m.pages.size() || item >= m.pages[page].items.size()) return;
    const Item& it = m.pages[page].items[item];
    if (it.fn == LUA_NOREF) return;
    lua_rawgeti(m.L, LUA_REGISTRYINDEX, it.fn);
    int n = 0;
    if (it.kind == Item::TOGGLE) lua_pushboolean(m.L, *it.on), n = 1;
    if (it.kind == Item::CHOICE) lua_pushinteger(m.L, *it.value + 1), n = 1;
    run(m, n);
}

void Host::requestOpen(Mod& m, size_t page) {
    for (size_t i = 0; i < mods_.size(); i++)
        if (mods_[i].get() == &m) openMod_ = static_cast<long>(i), openPage_ = static_cast<long>(page);
}

bool Host::takeOpen(size_t* mod, size_t* page) {
    if (openMod_ < 0) return false;
    *mod = openMod_, *page = openPage_;
    openMod_ = openPage_ = -1;
    return true;
}

void Host::requestAsk(Mod& m, const std::string& title, const std::string& start, int fn) {
    cancelAsk();
    for (size_t i = 0; i < mods_.size(); i++)
        if (mods_[i].get() == &m) askMod_ = static_cast<long>(i);
    askFn_ = fn, askTitle_ = title, askStart_ = start, askNew_ = true;
}

bool Host::takeAsk(std::string* title, std::string* start) {
    if (!askNew_) return false;
    askNew_ = false;
    *title = askTitle_, *start = askStart_;
    return true;
}

void Host::answer(const std::string& text) {
    if (askMod_ < 0 || askMod_ >= static_cast<long>(mods_.size())) return;
    Mod& m = *mods_[askMod_];
    int fn = askFn_;
    askMod_ = -1, askFn_ = LUA_NOREF;
    if (!m.on) return;
    lua_rawgeti(m.L, LUA_REGISTRYINDEX, fn);
    luaL_unref(m.L, LUA_REGISTRYINDEX, fn);
    lua_pushlstring(m.L, text.data(), text.size());
    run(m, 1);
}

void Host::cancelAsk() {
    if (askMod_ >= 0 && askMod_ < static_cast<long>(mods_.size()) && mods_[askMod_]->L)
        luaL_unref(mods_[askMod_]->L, LUA_REGISTRYINDEX, askFn_);
    askMod_ = -1, askFn_ = LUA_NOREF, askNew_ = false;
}

}  // namespace lh
