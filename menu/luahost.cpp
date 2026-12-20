// Lua mods: the host (luahost.h) and every function a mod can call (docs/lua-api.md).
#include "luahost.h"

#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <type_traits>

#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
#include "hash64.h"
#include "luanatives.h"
#include "settings.h"

namespace lh {
namespace {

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
    if (!ok) return DeleteFileW(tmp.c_str()), false;
    // A virus scanner can hold the old file for a moment after it was written: try again a few times.
    for (int i = 0; i < 10; i++) {
        if (MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) return true;
        if (GetLastError() != ERROR_ACCESS_DENIED && GetLastError() != ERROR_SHARING_VIOLATION) break;
        Sleep(20);
    }
    DeleteFileW(tmp.c_str());
    return false;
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

const LuaNative* nativeById(uint64_t id) {
    for (auto& n : kLuaNatives)
        if (n.id == id) return &n;
    return nullptr;
}

// vh.buffer(size): memory a native can write into through a pointer argument, read back with its methods.
const char* kBuffer = "vh.buffer";
constexpr size_t kMaxBuffer = 64 * 1024;
struct Buffer {
    size_t size;
    uint8_t* bytes() { return reinterpret_cast<uint8_t*>(this + 1); }
};
Buffer* checkBuffer(lua_State* L, int i) { return static_cast<Buffer*>(luaL_checkudata(L, i, kBuffer)); }
int vhBuffer(lua_State* L) {
    const lua_Integer n = luaL_checkinteger(L, 1);
    if (n < 1 || n > static_cast<lua_Integer>(kMaxBuffer)) return luaL_error(L, "a buffer is 1 to %d bytes", static_cast<int>(kMaxBuffer));
    auto* b = static_cast<Buffer*>(lua_newuserdatauv(L, sizeof(Buffer) + static_cast<size_t>(n), 0));
    b->size = static_cast<size_t>(n);
    memset(b->bytes(), 0, b->size);
    luaL_setmetatable(L, kBuffer);
    return 1;
}
uint8_t* at(lua_State* L, Buffer* b, size_t width) {
    const lua_Integer off = luaL_checkinteger(L, 2);
    if (off < 0 || static_cast<size_t>(off) + width > b->size)
        luaL_error(L, "offset %d and %d bytes are past the buffer's %d", static_cast<int>(off), static_cast<int>(width), static_cast<int>(b->size));
    return b->bytes() + off;
}
template <typename T> int bufGet(lua_State* L) {
    T v;
    memcpy(&v, at(L, checkBuffer(L, 1), sizeof(T)), sizeof(T));
    if constexpr (std::is_floating_point_v<T>) lua_pushnumber(L, v);
    else lua_pushinteger(L, static_cast<lua_Integer>(v));
    return 1;
}
template <typename T> int bufSet(lua_State* L) {
    Buffer* b = checkBuffer(L, 1);
    T v;
    if constexpr (std::is_floating_point_v<T>) v = static_cast<T>(luaL_checknumber(L, 3));
    else v = static_cast<T>(luaL_checkinteger(L, 3));
    memcpy(at(L, b, sizeof(T)), &v, sizeof(T));
    return 0;
}
int bufEntity(lua_State* L) {
    Entity e;
    memcpy(&e, at(L, checkBuffer(L, 1), sizeof(Entity)), sizeof(Entity));
    pushEntity(L, e);
    return 1;
}
int bufVector(lua_State* L) {
    float f[3];
    memcpy(f, at(L, checkBuffer(L, 1), 12), 12);
    pushVector(L, Vector3{f[0], f[1], f[2]});
    return 1;
}
int bufString(lua_State* L) {  // the text from OFFSET up to a 0 byte or the end
    Buffer* b = checkBuffer(L, 1);
    const char* s = reinterpret_cast<const char*>(at(L, b, 0));
    const size_t room = b->size - (reinterpret_cast<const uint8_t*>(s) - b->bytes());
    lua_pushlstring(L, s, strnlen(s, room));
    return 1;
}
int bufSize(lua_State* L) { return lua_pushinteger(L, static_cast<lua_Integer>(checkBuffer(L, 1)->size)), 1; }

template <typename T> void cell(uint64_t* c, int* k, const T& v) {
    uint64_t x = 0;
    memcpy(&x, &v, sizeof(T));
    c[(*k)++] = x;
}

// A native ViceHook has no signature for, by id: each argument as the cell it naturally is, the result as the raw first
// cell (an integer).
int nativeRaw(lua_State* L, uint64_t id) {
    uint64_t c[64];
    int k = 0;
    const int n = lua_gettop(L);
    for (int a = 2; a <= n; a++) {
        if (k > 60) return luaL_error(L, "too many arguments");
        switch (lua_type(L, a)) {
        case LUA_TNIL: c[k++] = 0; break;
        case LUA_TBOOLEAN: c[k++] = lua_toboolean(L, a); break;
        case LUA_TNUMBER:
            if (lua_isinteger(L, a)) c[k++] = static_cast<uint64_t>(lua_tointeger(L, a));
            else cell(c, &k, static_cast<float>(lua_tonumber(L, a)));
            break;
        case LUA_TTABLE: { Vector3 v = checkVector(L, a); uint64_t two[2]; memcpy(two, &v, 16); c[k++] = two[0]; c[k++] = two[1]; break; }
        case LUA_TUSERDATA:
            if (luaL_testudata(L, a, kBuffer)) { c[k++] = reinterpret_cast<uint64_t>(checkBuffer(L, a)->bytes()); break; }
            { Entity e = checkEntity(L, a); c[k++] = e.a; c[k++] = e.b; }
            break;
        default: return luaL_error(L, "argument %d: a %s can't go to a native", a - 1, luaL_typename(L, a));
        }
    }
    uint64_t r[4] = {};
    std::string why;
    if (!gameOf(L).native(id, c, k, r, &why)) return luaL_error(L, "native 0x%llX: %s", static_cast<unsigned long long>(id), why.c_str());
    lua_pushinteger(L, static_cast<lua_Integer>(r[0]));
    return 1;
}

int vhNative(lua_State* L) {
    const LuaNative* n;
    std::string label;
    if (lua_isinteger(L, 1)) {  // by id: its signature when natives.h has it
        const uint64_t id = static_cast<uint64_t>(lua_tointeger(L, 1));
        n = nativeById(id);
        if (!n) return nativeRaw(L, id);
    } else {
        n = findNative(luaL_checkstring(L, 1));
        if (!n) return luaL_error(L, "no native %s in natives.h (names are NAMESPACE::NAME)", lua_tostring(L, 1));
    }
    const char* name = n->name;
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
        default:  // 'a': a raw cell, or a buffer's address for a pointer argument
            if (luaL_testudata(L, a, kBuffer)) c[k++] = reinterpret_cast<uint64_t>(checkBuffer(L, a)->bytes());
            else c[k++] = lua_isboolean(L, a) ? static_cast<uint64_t>(lua_toboolean(L, a))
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
    static const char* const kKinds[] = {"page", "settings", nullptr};
    const bool settings = luaL_checkoption(L, 2, "page", kKinds) == 1;
    if (m.pages.size() >= kMaxPages) return luaL_error(L, "a mod has at most %d pages", static_cast<int>(kMaxPages));
    m.pages.push_back(Page{title, {}, -1, settings});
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
    if (now > old && m.mem + (now - old) > m.host->memoryCap()) return nullptr;  // Lua's "not enough memory" error
    void* q = realloc(p, now);
    if (q) m.mem = m.mem - old + now;
    return q;
}

void countHook(lua_State* L, lua_Debug*) {
    Mod& m = modOf(L);
    if ((m.budget -= kHookEvery) >= 0) return;
    // Level 0: the looping function's own line (luaL_error's level 1 is its caller, which a timer's coroutine lacks).
    luaL_where(L, 0);
    lua_pushstring(L, "ran too long (an endless loop?)");
    lua_concat(L, 2);
    lua_error(L);
}

int traceback(lua_State* L) {
    const char* msg = lua_tostring(L, 1);
    luaL_traceback(L, L, msg ? msg : luaL_tolstring(L, 1, nullptr), 1);
    return 1;
}

// ---- drawing --------------------------------------------------------------------------------------------------

float num(lua_State* L, int i) { return static_cast<float>(luaL_checknumber(L, i)); }
uint32_t color(lua_State* L, int i) { return static_cast<uint32_t>(luaL_checkinteger(L, i)); }

int drawRectL(lua_State* L) {
    gameOf(L).drawRect(num(L, 1), num(L, 2), num(L, 3), num(L, 4), color(L, 5));
    return 0;
}
int drawLineL(lua_State* L) {
    gameOf(L).drawLine(num(L, 1), num(L, 2), num(L, 3), num(L, 4), num(L, 5), color(L, 6));
    return 0;
}
int drawPolyL(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    const lua_Integer n = luaL_len(L, 1);
    if (n % 2 || n < 6 || n > 128) return luaL_error(L, "a polygon is a list {x1, y1, x2, y2, ...} of 3 to 64 points");
    float xy[128];
    for (lua_Integer i = 1; i <= n; i++) {
        lua_geti(L, 1, i);
        int ok = 0;
        xy[i - 1] = static_cast<float>(lua_tonumberx(L, -1, &ok));
        lua_pop(L, 1);
        if (!ok) return luaL_error(L, "polygon point %d is not a number", static_cast<int>(i));
    }
    gameOf(L).drawPoly(xy, static_cast<int>(n / 2), color(L, 2));
    return 0;
}
int drawTextL(lua_State* L) {
    const char* text = luaL_checkstring(L, 1);
    const lua_Integer align = luaL_optinteger(L, 6, 0), font = luaL_optinteger(L, 7, 0);
    if (align < 0 || align > 2) return luaL_error(L, "align is 0 (left), 1 (centre) or 2 (right)");
    if (font < 0 || (font > 5 && font < 64)) return luaL_error(L, "font is 0 to 5, or a number vh.font gave");
    gameOf(L).drawText(text, num(L, 2), num(L, 3), num(L, 4), color(L, 5), static_cast<int>(align), static_cast<int>(font));
    return 0;
}
int drawImageL(lua_State* L) {
    const lua_Integer id = luaL_checkinteger(L, 1);
    gameOf(L).drawImage(static_cast<int>(id), num(L, 2), num(L, 3), num(L, 4), static_cast<float>(luaL_optnumber(L, 5, 0)),
                        static_cast<float>(luaL_optnumber(L, 6, 1)));
    return 0;
}
// The part of a picture vh.draw.image_part and image_part_sdf draw: clamped to the picture; false for a part of no size
// or with a NaN in it (they fail the tests below)
bool clampPart(lua_State* L, int id, float* sx, float* sy, float* sw, float* sh) {
    int tw = 0, th = 0;
    if (gameOf(L).imageSize(id, &tw, &th)) {
        *sx = std::clamp(*sx, 0.f, float(tw)), *sy = std::clamp(*sy, 0.f, float(th));
        *sw = std::min(*sw, tw - *sx), *sh = std::min(*sh, th - *sy);
    }
    return *sw > 0 && *sh > 0 && *sx == *sx && *sy == *sy;
}
// vh.draw.image_part: the part is clamped to the picture, and a part of no size draws nothing
int drawImagePartL(lua_State* L) {
    const int id = static_cast<int>(luaL_checkinteger(L, 1));
    float sx = num(L, 2), sy = num(L, 3), sw = num(L, 4), sh = num(L, 5);
    if (!clampPart(L, id, &sx, &sy, &sw, &sh)) return 0;
    gameOf(L).drawImagePart(id, sx, sy, sw, sh, num(L, 6), num(L, 7), num(L, 8), static_cast<float>(luaL_optnumber(L, 9, 0)),
                            static_cast<float>(luaL_optnumber(L, 10, 1)));
    return 0;
}
// vh.draw.image_part_sdf: the same part, sharp at its drawn size and in a colour (rgba); the spread is the field's reach
// in the picture's pixels (0 to 64: an atlas's own is 4 to 6)
int drawImagePartSdfL(lua_State* L) {
    const int id = static_cast<int>(luaL_checkinteger(L, 1));
    float sx = num(L, 2), sy = num(L, 3), sw = num(L, 4), sh = num(L, 5);
    const float w = num(L, 8), h = num(L, 9), spread = num(L, 11);
    const uint32_t rgba = color(L, 10);
    if (!clampPart(L, id, &sx, &sy, &sw, &sh) || !(w > 0) || !(h > 0) || !(spread >= 0)) return 0;  // NaN fails these too
    gameOf(L).drawImagePartSdf(id, sx, sy, sw, sh, num(L, 6), num(L, 7), w, h, rgba, std::min(spread, 64.f));
    return 0;
}
// vh.text_style{...} (B28): a style for vh.draw.text_styled and vh.draw.game_text, by the fields' names; a name it
// doesn't know is an error, so a typo doesn't pass unseen
int vhTextStyle(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    VhTextStyle st{sizeof(VhTextStyle)};
    st.textSize = 0.025f, st.rgba = 0xFFFFFFFF;
    struct Num { const char* name; float* f; };
    const Num nums[] = {{"size", &st.textSize}, {"outline", &st.outline}, {"shadow_x", &st.shadowX}, {"shadow_y", &st.shadowY},
                        {"shadow_blur", &st.shadowBlur}, {"tracking", &st.tracking}, {"line_spacing", &st.lineSpacing}};
    struct Col { const char* name; uint32_t* c; };
    const Col cols[] = {{"color", &st.rgba}, {"gradient", &st.rgbaBottom}, {"outline_color", &st.outlineRgba}, {"shadow_color", &st.shadowRgba}};
    lua_pushnil(L);
    while (lua_next(L, 1)) {
        const char* k = lua_type(L, -2) == LUA_TSTRING ? lua_tostring(L, -2) : "";
        bool known = false;
        for (const Num& n : nums)
            if (!strcmp(k, n.name)) *n.f = num(L, -1), known = true;
        for (const Col& c : cols)
            if (!strcmp(k, c.name)) *c.c = color(L, -1), known = true;
        if (!strcmp(k, "font")) {
            const lua_Integer f = luaL_checkinteger(L, -1);
            if (f < 0 || (f > 5 && f < 64)) return luaL_error(L, "font is 0 to 5, or a number vh.font gave");
            st.font = static_cast<int>(f), known = true;
        } else if (!strcmp(k, "align")) {
            const lua_Integer a = luaL_checkinteger(L, -1);
            if (a < 0 || a > 2) return luaL_error(L, "align is 0 (left), 1 (centre) or 2 (right)");
            st.align = static_cast<int>(a), known = true;
        } else if (!strcmp(k, "kerning")) {
            st.noKerning = !lua_toboolean(L, -1), known = true;
        } else if (!strcmp(k, "fit")) {
            const char* f = luaL_checkstring(L, -1);
            st.fit = !strcmp(f, "line") ? VH_TEXT_ONE_LINE : !strcmp(f, "wrap") ? VH_TEXT_WRAP : !strcmp(f, "shrink") ? VH_TEXT_SHRINK : -1;
            if (st.fit < 0) return luaL_error(L, "fit is \"line\", \"wrap\" or \"shrink\"");
            known = true;
        }
        if (!known) return luaL_error(L, "vh.text_style has no field %s", lua_type(L, -2) == LUA_TSTRING ? k : luaL_typename(L, -2));
        lua_pop(L, 1);
    }
    const int id = gameOf(L).textStyle(st);
    if (id == -2) return lua_pushnil(L), lua_pushstring(L, "needs a newer ViceHook"), 2;
    if (id < 0) return lua_pushnil(L), lua_pushstring(L, "256 styles made already, or a number that isn't one"), 2;
    return lua_pushinteger(L, id), 1;
}
// vh.layer_begin([layer]) (B29): a new layer, or one of the mod's own recorded again; until vh.layer_end the mod's
// drawing goes into it. vh.draw.layer adds it to the frame, moved. The mod's layers go when it closes or reloads.
int vhLayerBegin(lua_State* L) {
    Mod& m = modOf(L);
    const int asked = static_cast<int>(luaL_optinteger(L, 1, 0));
    if (asked && std::find(m.layers.begin(), m.layers.end(), asked) == m.layers.end()) return luaL_error(L, "layer %d isn't one of this mod's", asked);
    const int id = gameOf(L).layerBegin(asked);
    if (id == -2) return lua_pushnil(L), lua_pushstring(L, "needs a newer ViceHook"), 2;
    if (id < 0) return lua_pushnil(L), lua_pushstring(L, "a layer is being recorded already, or 1024 are made"), 2;
    if (!asked) m.layers.push_back(id);
    m.recording = true;
    return lua_pushinteger(L, id), 1;
}
int vhLayerEnd(lua_State* L) {
    Mod& m = modOf(L);
    if (m.recording) gameOf(L).layerEnd(), m.recording = false;
    return 0;
}
int vhLayerFree(lua_State* L) {
    Mod& m = modOf(L);
    auto& mine = m.layers;
    const int id = static_cast<int>(luaL_checkinteger(L, 1));
    const auto it = std::find(mine.begin(), mine.end(), id);
    if (it == mine.end()) return lua_pushboolean(L, false), 1;
    auto& phone = m.host->phoneOwner();
    if (phone.first == &m && phone.second == id) gameOf(L).phoneShow(0), phone = {nullptr, 0};  // off the phone before it goes
    mine.erase(it);
    gameOf(L).layerFree(id);
    return lua_pushboolean(L, true), 1;
}
// vh.phone (B14): a screen of the mod's own on the in-game phone. show takes a recorded layer of the mod's own, drawn on the phone's
// screen (512 x 1024, the layer's x and y run 0 to 1) while the phone is open; hide gives the game's screen back. One at a time: the
// last mod to show wins, and a mod can only hide its own. A mod's close, reload or turning off takes its layer off the phone first.
int vhPhoneIsOpen(lua_State* L) { return lua_pushboolean(L, gameOf(L).phoneOpen() > 0), 1; }  // false in a ViceHook without it
int vhPhoneShow(lua_State* L) {
    Mod& m = modOf(L);
    const lua_Integer asked = luaL_checkinteger(L, 1);
    const int id = asked < INT_MIN || asked > INT_MAX ? 0 : static_cast<int>(asked);
    if (std::find(m.layers.begin(), m.layers.end(), id) == m.layers.end())
        return lua_pushnil(L), lua_pushstring(L, "that isn't one of this mod's layers (vh.layer_begin makes one)"), 2;
    const int r = gameOf(L).phoneShow(id);
    if (r < 0) return lua_pushnil(L), lua_pushliteral(L, "needs a newer ViceHook"), 2;
    if (!r) return lua_pushnil(L), lua_pushstring(L, "the game's phone can't be drawn on here (ViceHook.log says why)"), 2;
    m.host->phoneOwner() = {&m, id};
    return lua_pushboolean(L, true), 1;
}
int vhPhoneHide(lua_State* L) {
    Mod& m = modOf(L);
    auto& phone = m.host->phoneOwner();
    if (phone.first != &m) return lua_pushboolean(L, false), 1;
    gameOf(L).phoneShow(0);
    phone = {nullptr, 0};
    return lua_pushboolean(L, true), 1;
}
// vh.phone.home_apps(): the ids of the game's tiles on the home screen, as last seen ({} until the phone has been opened, and in a
// game build whose phone ViceHook doesn't know); vh.phone.selected_app(): the one that has focus (nil when none). Both start the looking on
// their first call. The event "phone_select" ({focused, item}) is a ViceHook event: vh.on gets it.
int vhPhoneHomeApps(lua_State* L) {
    std::vector<uint32_t> ids;
    if (gameOf(L).phoneHome(&ids) < 0) return lua_pushnil(L), lua_pushliteral(L, "needs a newer ViceHook"), 2;
    lua_createtable(L, static_cast<int>(ids.size()), 0);
    for (size_t i = 0; i < ids.size(); i++) lua_pushinteger(L, ids[i]), lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    return 1;
}
// vh.phone.home_status(): the game's tiles on the home screen as {id = n, badge = bool}, in the order of home_apps ({} until the phone has
// been opened). Bit 0 of a tile's flags word is the red notification badge; the other bits are not named, so badge is all Lua sees.
int vhPhoneHomeStatus(lua_State* L) {
    std::vector<uint32_t> ids, flags;
    if (gameOf(L).phoneStatus(&ids, &flags) < 0) return lua_pushnil(L), lua_pushliteral(L, "needs a newer ViceHook"), 2;
    lua_createtable(L, static_cast<int>(ids.size()), 0);
    for (size_t i = 0; i < ids.size(); i++) {
        lua_createtable(L, 0, 2);
        lua_pushinteger(L, ids[i]), lua_setfield(L, -2, "id");
        lua_pushboolean(L, flags[i] & 1), lua_setfield(L, -2, "badge");  // VH_PHONE_TILE_BADGE
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    }
    return 1;
}
int vhPhoneSelectedApp(lua_State* L) {
    uint32_t id = 0;
    const int r = gameOf(L).phoneFocused(&id);
    if (r < 0) return lua_pushnil(L), lua_pushliteral(L, "needs a newer ViceHook"), 2;
    if (!r) return lua_pushnil(L), 1;
    return lua_pushinteger(L, id), 1;
}
int vhPhoneScreen(lua_State* L) {
    lua_createtable(L, 0, 2);
    lua_pushinteger(L, 512), lua_setfield(L, -2, "w");
    lua_pushinteger(L, 1024), lua_setfield(L, -2, "h");
    return 1;
}
int drawLayerL(lua_State* L) {
    const int id = static_cast<int>(luaL_checkinteger(L, 1));
    const auto& mine = modOf(L).layers;
    if (std::find(mine.begin(), mine.end(), id) != mine.end())
        gameOf(L).layerDraw(id, static_cast<float>(luaL_optnumber(L, 2, 0)), static_cast<float>(luaL_optnumber(L, 3, 0)));
    return 0;
}
// vh.draw.gradient(x, y, w, h, from, to [, across [, radius [, line]]]): drawGradient
int drawGradientL(lua_State* L) {
    gameOf(L).drawGradient(num(L, 1), num(L, 2), num(L, 3), num(L, 4), static_cast<uint32_t>(luaL_checkinteger(L, 5)),
                           static_cast<uint32_t>(luaL_checkinteger(L, 6)), lua_toboolean(L, 7) ? 1 : 0,
                           static_cast<float>(luaL_optnumber(L, 8, 0)), static_cast<float>(luaL_optnumber(L, 9, 0)));
    return 0;
}
int drawBlurL(lua_State* L) {
    gameOf(L).drawBlur(num(L, 1), num(L, 2), num(L, 3), num(L, 4), num(L, 5), static_cast<uint32_t>(luaL_optinteger(L, 6, 0)));
    return 0;
}
int drawTextStyledL(lua_State* L) {
    gameOf(L).drawTextStyled(luaL_checkstring(L, 1), num(L, 2), num(L, 3), num(L, 4), num(L, 5), static_cast<int>(luaL_checkinteger(L, 6)));
    return 0;
}
int drawGameTextL(lua_State* L) {
    gameOf(L).drawGameText(luaL_checkstring(L, 1), luaL_checkstring(L, 2), num(L, 3), num(L, 4), num(L, 5), num(L, 6),
                           static_cast<int>(luaL_checkinteger(L, 7)));
    return 0;
}
int vhTextWidth(lua_State* L) {
    lua_pushnumber(L, gameOf(L).textWidth(luaL_checkstring(L, 1), num(L, 2)));
    return 1;
}
int vhTexture(lua_State* L) {
    // a picture of the game's own UI store, by its name or key: nil and "pending" while the store opens
    const char* name = lua_type(L, 1) == LUA_TSTRING ? lua_tostring(L, 1) : nullptr;
    if (name && !strncmp(name, "game-picture:", 13)) {
        const int id = gameOf(L).gameTexture(name);
        if (id >= 0) return lua_pushinteger(L, id), 1;
        lua_pushnil(L);
        lua_pushstring(L, id == -2 ? "pending" : "no such picture");
        return 2;
    }
    const int id = gameOf(L).texture(fileIn(L, 1));
    if (id < 0) return lua_pushnil(L), 1;
    lua_pushinteger(L, id);
    return 1;
}

// ---- input --------------------------------------------------------------------------------------------------

int keyArg(lua_State* L, int i) {
    const char* key = luaL_checkstring(L, i);
    int vk = vm::vkFromName(key);
    if (!vk) luaL_error(L, "unknown key \"%s\" (names as in ViceMenu.ini: F7, NUMPAD5, K, ...)", key);
    return vk;
}
// B30: a mod that holds input owners, none of them on top, reads no input (another menu or window is over its own)
bool withheld(lua_State* L) {
    const Mod& m = modOf(L);
    return !m.inputOwners.empty() &&
           std::none_of(m.inputOwners.begin(), m.inputOwners.end(), [&](int id) { return gameOf(L).inputOwnerIsTop(id); });
}
int vhKeyDown(lua_State* L) {
    const int vk = keyArg(L, 1);
    lua_pushboolean(L, !withheld(L) && modOf(L).host->keyDown(vk));
    return 1;
}
int vhKeyPressed(lua_State* L) {
    const int vk = keyArg(L, 1);
    lua_pushboolean(L, !withheld(L) && modOf(L).host->keyPressed(vk));
    return 1;
}
// vh.entity_owner(entity [, owner]) (B32): with an owner (a name, or "" to take it off) it tags the entity and says
// whether it could; without, it reads the tag (nil for none). vh.entities_owned([owner]): the entities OWNER tagged,
// or every tagged one.
int vhEntityOwner(lua_State* L) {
    const Entity e = checkEntity(L, 1);
    if (lua_gettop(L) >= 2) {
        const char* owner = luaL_checkstring(L, 2);
        if (strlen(owner) > 64) return luaL_error(L, "an owner is up to 64 bytes");
        const int r = gameOf(L).entityOwnerSet(e, owner);
        if (r == -2) return lua_pushnil(L), lua_pushstring(L, "needs a newer ViceHook"), 2;
        return lua_pushboolean(L, r == 1), 1;
    }
    const std::string owner = gameOf(L).entityOwnerGet(e);
    return owner.empty() ? (lua_pushnil(L), 1) : (lua_pushstring(L, owner.c_str()), 1);
}
int vhEntitiesOwned(lua_State* L) {
    const std::vector<Entity> list = gameOf(L).entitiesOwnedBy(luaL_optstring(L, 1, ""));
    lua_createtable(L, static_cast<int>(list.size()), 0);
    for (size_t i = 0; i < list.size(); i++) pushEntity(L, list[i]), lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    return 1;
}
// vh.input_owner(name [, block]) (B30): the mod's window or menu takes input over what is open under it until
// vh.input_owner_close; BLOCK is what the game loses meanwhile, "keyboard", "pad" and "mouse" with commas between
int vhInputOwner(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    uint32_t block = 0;
    const std::string what = luaL_optstring(L, 2, "");
    for (size_t at = 0; at < what.size();) {
        size_t end = what.find(',', at);
        if (end == std::string::npos) end = what.size();
        const std::string w = what.substr(at, end - at);
        if (w == "keyboard") block |= 1;  // VH_BLOCK_KEYBOARD
        else if (w == "pad") block |= 2;  // VH_BLOCK_PAD_NAV
        else if (w == "mouse") block |= 4;  // VH_BLOCK_MOUSE
        else if (!w.empty()) return luaL_error(L, "block is \"keyboard\", \"pad\" and \"mouse\" with commas between, not \"%s\"", w.c_str());
        at = end + 1;
    }
    const int id = gameOf(L).inputOwnerPush(name, block);
    if (id == -2) return lua_pushnil(L), lua_pushstring(L, "needs a newer ViceHook"), 2;
    if (id <= 0) return lua_pushnil(L), lua_pushstring(L, "an empty name, one over 100 bytes, or 64 owners already"), 2;
    modOf(L).inputOwners.push_back(id);
    return lua_pushinteger(L, id), 1;
}
int vhInputOwnerClose(lua_State* L) {  // only the mod's own
    auto& mine = modOf(L).inputOwners;
    const int id = static_cast<int>(luaL_checkinteger(L, 1));
    const auto it = std::find(mine.begin(), mine.end(), id);
    if (it == mine.end()) return lua_pushboolean(L, false), 1;
    mine.erase(it);
    return lua_pushboolean(L, gameOf(L).inputOwnerPop(id)), 1;
}
int vhInputIsTop(lua_State* L) { return lua_pushboolean(L, gameOf(L).inputOwnerIsTop(static_cast<int>(luaL_checkinteger(L, 1)))), 1; }
int vhOnKey(lua_State* L) {
    modOf(L).keyFns.push_back(ref(L, 1));
    return 0;
}
void setBool(lua_State* L, const char* k, bool v) { lua_pushboolean(L, v), lua_setfield(L, -2, k); }
void setNum(lua_State* L, const char* k, double v) { lua_pushnumber(L, v), lua_setfield(L, -2, k); }
double stick(SHORT v) { return v < 0 ? v / 32768.0 : v / 32767.0; }
int vhPad(lua_State* L) {
    VhPad p{};
    if (!gameOf(L).pad(&p)) return lua_pushnil(L), 1;
    if (withheld(L)) p = VhPad{};  // a pad with nothing pressed
    static const struct { const char* name; WORD bit; } kButtons[] = {
        {"up", 0x0001}, {"down", 0x0002}, {"left", 0x0004}, {"right", 0x0008}, {"start", 0x0010}, {"back", 0x0020},
        {"ls", 0x0040}, {"rs", 0x0080}, {"lb", 0x0100}, {"rb", 0x0200}, {"a", 0x1000}, {"b", 0x2000}, {"x", 0x4000},
        {"y", 0x8000}};
    lua_createtable(L, 0, 21);
    for (auto& b : kButtons) setBool(L, b.name, (p.buttons & b.bit) != 0);
    setNum(L, "lx", stick(p.thumbLX)), setNum(L, "ly", stick(p.thumbLY));
    setNum(L, "rx", stick(p.thumbRX)), setNum(L, "ry", stick(p.thumbRY));
    setNum(L, "lt", p.leftTrigger / 255.0), setNum(L, "rt", p.rightTrigger / 255.0);
    lua_pushinteger(L, p.buttons), lua_setfield(L, -2, "buttons");
    static const char* const kKinds[] = {nullptr, "xbox", "playstation", "other"};
    if (const int k = gameOf(L).padKind(); k > 0 && k < 4) lua_pushstring(L, kKinds[k]), lua_setfield(L, -2, "kind");
    return 1;
}
int vhMouse(lua_State* L) {
    float x = 0, y = 0;
    bool inside = false;
    int buttons = 0;
    if (!gameOf(L).mouse(&x, &y, &inside, &buttons)) return lua_pushnil(L), 1;
    if (withheld(L)) buttons = 0;
    lua_createtable(L, 0, 6);
    setNum(L, "x", x), setNum(L, "y", y);
    setBool(L, "inside", inside);
    setBool(L, "left", buttons & 1), setBool(L, "right", buttons & 2), setBool(L, "middle", buttons & 4);
    return 1;
}
int vhBlockInput(lua_State* L) {
    const char* what = luaL_checkstring(L, 1);
    if (strcmp(what, "keyboard") == 0) gameOf(L).block(1, 0);       // VH_BLOCK_KEYBOARD
    else if (strcmp(what, "pad") == 0) gameOf(L).block(2, 0);       // VH_BLOCK_PAD_NAV
    else if (strcmp(what, "mouse") == 0) gameOf(L).block(4, 0);     // VH_BLOCK_MOUSE: clicks and the wheel
    else gameOf(L).block(0, keyArg(L, 1));
    return 0;
}

// ---- time ---------------------------------------------------------------------------------------------------

constexpr size_t kMaxTimers = 1000;  // per mod

int addTimer(lua_State* L, bool repeat) {
    Mod& m = modOf(L);
    const lua_Integer ms = luaL_checkinteger(L, 1);
    if (ms < 0 || ms > 0x7FFFFFFF) return luaL_error(L, "the time is 0 to 2147483647 ms");
    if (repeat && ms == 0) return luaL_error(L, "vh.every needs a time over 0 ms");
    if (m.timers.size() >= kMaxTimers) return luaL_error(L, "a mod has at most %d timers", static_cast<int>(kMaxTimers));
    const int fn = ref(L, 2);
    const int id = m.nextTimer++;
    m.timers.push_back({id, gameOf(L).ticks() + static_cast<uint64_t>(ms), repeat ? static_cast<uint64_t>(ms) : 0, fn});
    lua_pushinteger(L, id);
    return 1;
}
int vhAfter(lua_State* L) { return addTimer(L, false); }
int vhEvery(lua_State* L) { return addTimer(L, true); }
int vhCancel(lua_State* L) {
    Mod& m = modOf(L);
    const lua_Integer id = luaL_checkinteger(L, 1);
    for (auto it = m.timers.begin(); it != m.timers.end(); ++it)
        if (it->id == id) {
            luaL_unref(L, LUA_REGISTRYINDEX, it->fn);
            m.timers.erase(it);
            lua_pushboolean(L, 1);
            return 1;
        }
    lua_pushboolean(L, 0);
    return 1;
}
int vhWait(lua_State* L) {
    Mod& m = modOf(L);
    const lua_Integer ms = luaL_optinteger(L, 1, 0);
    if (ms < 0 || ms > 0x7FFFFFFF) return luaL_error(L, "the time is 0 to 2147483647 ms");
    if (std::find(m.threads.begin(), m.threads.end(), L) == m.threads.end())
        return luaL_error(L, "vh.wait works only inside a function vh.after or vh.every runs");
    lua_settop(L, 0);
    lua_pushinteger(L, ms);
    return lua_yield(L, 1);
}
int vhGameTime(lua_State* L) {
    uint64_t ret[4] = {}, none = 0;
    std::string why;
    if (!gameOf(L).native(0x582C0998B0981713ull, &none, 0, ret, &why))  // MISC::GET_GAME_TIMER
        return luaL_error(L, "vh.game_time: %s", why.c_str());
    lua_pushinteger(L, static_cast<int32_t>(ret[0]));
    return 1;
}

// ---- JSON (vh.json, and event payloads) ---------------------------------------------------------------------

constexpr int kJsonDepth = 64;

void jsonString(std::string& out, const char* s, size_t n) {
    out += '"';
    for (size_t i = 0; i < n; i++) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char b[8];
                    snprintf(b, sizeof(b), "\\u%04x", c);
                    out += b;
                } else {
                    out += static_cast<char>(c);
                }
        }
    }
    out += '"';
}

// The value at stack index I as JSON into OUT; false with WHY for what JSON can't hold.
bool jsonEncode(lua_State* L, int i, std::string& out, int depth, std::string* why) {
    i = lua_absindex(L, i);
    switch (lua_type(L, i)) {
        case LUA_TNIL: out += "null"; return true;
        case LUA_TBOOLEAN: out += lua_toboolean(L, i) ? "true" : "false"; return true;
        case LUA_TNUMBER: {
            char b[40];
            if (lua_isinteger(L, i)) {
                snprintf(b, sizeof(b), "%lld", static_cast<long long>(lua_tointeger(L, i)));
            } else {
                const double d = lua_tonumber(L, i);
                if (!std::isfinite(d)) return *why = "a number that is not finite (nan or inf)", false;
                snprintf(b, sizeof(b), "%.17g", d);
                if (!strpbrk(b, ".eE")) strcat_s(b, ".0");  // stays a float when read back
            }
            out += b;
            return true;
        }
        case LUA_TSTRING: {
            size_t n;
            const char* s = lua_tolstring(L, i, &n);
            jsonString(out, s, n);
            return true;
        }
        case LUA_TTABLE: {
            if (depth >= kJsonDepth) return *why = "tables nested deeper than 64", false;
            if (!lua_checkstack(L, 4)) return *why = "tables nested too deep", false;  // a key and a value per level
            const lua_Integer n = luaL_len(L, i);
            lua_Integer count = 0;
            bool keysOk = true, allStrings = true;
            lua_pushnil(L);
            while (lua_next(L, i)) {
                lua_pop(L, 1);
                count++;
                if (lua_type(L, -1) != LUA_TSTRING) allStrings = false;
                if (!lua_isinteger(L, -1) || lua_tointeger(L, -1) < 1 || lua_tointeger(L, -1) > n) keysOk = false;
            }
            if (count == 0) return out += "[]", true;  // an empty table: an empty list
            if (keysOk && count == n) {
                out += '[';
                for (lua_Integer k = 1; k <= n; k++) {
                    if (k > 1) out += ',';
                    lua_geti(L, i, k);
                    const bool ok = jsonEncode(L, -1, out, depth + 1, why);
                    lua_pop(L, 1);
                    if (!ok) return false;
                }
                out += ']';
                return true;
            }
            if (!allStrings) return *why = "a table with keys that are neither 1..n nor all strings", false;
            out += '{';
            bool first = true;
            lua_pushnil(L);
            while (lua_next(L, i)) {
                if (!first) out += ',';
                first = false;
                size_t kn;
                const char* k = lua_tolstring(L, -2, &kn);
                jsonString(out, k, kn);
                out += ':';
                const bool ok = jsonEncode(L, -1, out, depth + 1, why);
                lua_pop(L, 1);
                if (!ok) return lua_pop(L, 1), false;
            }
            out += '}';
            return true;
        }
        default: return *why = std::string("a ") + luaL_typename(L, i) + " can't be JSON", false;
    }
}

struct JsonReader {
    lua_State* L;
    const char* p;
    const char* end;
    std::string why;
    void ws() { while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++; }
    bool fail(const char* w) { return why.empty() && (why = w, true), false; }
    bool lit(const char* s) {
        size_t n = strlen(s);
        if (static_cast<size_t>(end - p) < n || memcmp(p, s, n)) return false;
        p += n;
        return true;
    }
    void utf8(std::string& o, uint32_t c) {
        if (c < 0x80) o += static_cast<char>(c);
        else if (c < 0x800) o += static_cast<char>(0xC0 | c >> 6), o += static_cast<char>(0x80 | (c & 0x3F));
        else if (c < 0x10000) o += static_cast<char>(0xE0 | c >> 12), o += static_cast<char>(0x80 | ((c >> 6) & 0x3F)), o += static_cast<char>(0x80 | (c & 0x3F));
        else o += static_cast<char>(0xF0 | c >> 18), o += static_cast<char>(0x80 | ((c >> 12) & 0x3F)), o += static_cast<char>(0x80 | ((c >> 6) & 0x3F)), o += static_cast<char>(0x80 | (c & 0x3F));
    }
    bool hex4(uint32_t* v) {
        if (end - p < 4) return false;
        *v = 0;
        for (int k = 0; k < 4; k++) {
            const char c = *p++;
            *v = *v * 16 + (c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 99);
            if (*v > 0xFFFF) return false;
        }
        return true;
    }
    bool str() {  // after the opening quote; pushes the string
        std::string o;
        while (p < end && *p != '"') {
            const unsigned char c = static_cast<unsigned char>(*p++);
            if (c < 0x20) return fail("a control character in a string");
            if (c != '\\') { o += static_cast<char>(c); continue; }
            if (p >= end) return fail("a string that doesn't end");
            switch (*p++) {
                case '"': o += '"'; break;
                case '\\': o += '\\'; break;
                case '/': o += '/'; break;
                case 'b': o += '\b'; break;
                case 'f': o += '\f'; break;
                case 'n': o += '\n'; break;
                case 'r': o += '\r'; break;
                case 't': o += '\t'; break;
                case 'u': {
                    uint32_t c1;
                    if (!hex4(&c1)) return fail("a bad \\u escape");
                    if (c1 >= 0xD800 && c1 < 0xDC00) {
                        uint32_t c2;
                        if (!lit("\\u") || !hex4(&c2) || c2 < 0xDC00 || c2 > 0xDFFF) return fail("a lone surrogate in \\u");
                        c1 = 0x10000 + ((c1 - 0xD800) << 10) + (c2 - 0xDC00);
                    }
                    utf8(o, c1);
                    break;
                }
                default: return fail("a bad escape in a string");
            }
        }
        if (p >= end) return fail("a string that doesn't end");
        p++;
        lua_pushlstring(L, o.data(), o.size());
        return true;
    }
    bool value(int depth) {
        if (depth > kJsonDepth) return fail("nested deeper than 64");
        if (!lua_checkstack(L, 4)) return fail("nested too deep");
        ws();
        if (p >= end) return fail("the text ends where a value should be");
        const char c = *p;
        if (c == '"') return p++, str();
        if (lit("true")) return lua_pushboolean(L, 1), true;
        if (lit("false")) return lua_pushboolean(L, 0), true;
        if (lit("null")) return lua_pushnil(L), true;
        if (c == '[') {
            p++;
            lua_newtable(L);
            ws();
            if (p < end && *p == ']') return p++, true;
            for (lua_Integer k = 1;; k++) {
                if (!value(depth + 1)) return false;
                lua_seti(L, -2, k);  // a null leaves a hole, as nil does in Lua
                ws();
                if (p < end && *p == ',') { p++; continue; }
                if (p < end && *p == ']') return p++, true;
                return fail("a list that is not closed with ]");
            }
        }
        if (c == '{') {
            p++;
            lua_newtable(L);
            ws();
            if (p < end && *p == '}') return p++, true;
            for (;;) {
                ws();
                if (p >= end || *p != '"') return fail("an object key that is not a string");
                p++;
                if (!str()) return false;
                ws();
                if (p >= end || *p != ':') return fail("a key without a : after it");
                p++;
                if (!value(depth + 1)) return false;
                lua_rawset(L, -3);
                ws();
                if (p < end && *p == ',') { p++; continue; }
                if (p < end && *p == '}') return p++, true;
                return fail("an object that is not closed with }");
            }
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            const char* s = p;
            if (*p == '-') p++;
            while (p < end && ((*p >= '0' && *p <= '9') || *p == '.' || *p == 'e' || *p == 'E' || *p == '+' || *p == '-')) p++;
            std::string num(s, p);
            if (lua_stringtonumber(L, num.c_str()) != num.size() + 1) return fail("a bad number");
            return true;
        }
        return fail("not JSON");
    }
};

// Decodes JSON TEXT and pushes the value; false with WHY (nothing pushed) when it isn't JSON.
bool jsonDecode(lua_State* L, const char* text, size_t n, std::string* why) {
    const int top = lua_gettop(L);
    JsonReader r{L, text, text + n, {}};
    bool ok = r.value(0);
    if (ok) {
        r.ws();
        if (r.p != r.end) ok = r.fail("more text after the value");
    }
    if (!ok) {
        lua_settop(L, top);
        *why = r.why + " (at byte " + std::to_string(r.p - text) + ")";
    }
    return ok;
}

int vhJsonEncode(lua_State* L) {
    luaL_checkany(L, 1);
    std::string out, why;
    if (!jsonEncode(L, 1, out, 0, &why)) return luaL_error(L, "vh.json.encode: %s", why.c_str());
    lua_pushlstring(L, out.data(), out.size());
    return 1;
}
int vhJsonDecode(lua_State* L) {
    size_t n;
    const char* s = luaL_checklstring(L, 1, &n);
    std::string why;
    if (!jsonDecode(L, s, n, &why)) return lua_pushnil(L), lua_pushstring(L, why.c_str()), 2;
    return 1;
}

// ---- storage: vh.store, one JSON object per mod in its store.json ------------------------------------------------

constexpr size_t kMaxKey = 256;

// Pushes the mod's store table, reading store.json the first time. A file that isn't a JSON object is kept as
// store.json.bad and the store starts empty: a broken file never stops the mod.
void pushStore(lua_State* L) {
    Mod& m = modOf(L);
    if (m.store == -2) {
        const int top = lua_gettop(L);
        const std::wstring path = m.dir + L"\\store.json";
        std::string text, why;
        bool ok = false;
        if (readAll(path, &text)) {
            if (jsonDecode(L, text.data(), text.size(), &why)) {
                if (lua_istable(L, -1)) ok = true;
                else why = "not a JSON object";
            }
            if (!ok) {
                MoveFileExW(path.c_str(), (path + L".bad").c_str(), MOVEFILE_REPLACE_EXISTING);
                m.host->game().log("Lua " + m.folder + ": store.json could not be read (" + why +
                                   "): kept as store.json.bad, the store starts empty");
            }
        }
        if (!ok) lua_settop(L, top), lua_newtable(L);
        m.store = luaL_ref(L, LUA_REGISTRYINDEX);
    }
    lua_rawgeti(L, LUA_REGISTRYINDEX, m.store);
}
const char* storeKey(lua_State* L) {
    size_t n;
    const char* k = luaL_checklstring(L, 1, &n);
    if (n == 0 || n > kMaxKey) luaL_error(L, "a store key is a string of 1 to %d bytes", static_cast<int>(kMaxKey));
    return k;
}
int saveStore(lua_State* L) {  // the store table on top
    Mod& m = modOf(L);
    std::string json, why;
    if (!jsonEncode(L, -1, json, 0, &why)) return luaL_error(L, "vh.store.set: %s", why.c_str());
    if (json.size() > kMaxFile) return luaL_error(L, "vh.store: the store would be %d bytes, over 4 MB", static_cast<int>(json.size()));
    if (json == "[]") json = "{}";  // an empty store is an object
    CreateDirectoryW(m.dir.c_str(), nullptr);  // a built-in mod's folder is made on its first write
    if (!writeAll(m.dir + L"\\store.json", json)) return luaL_error(L, "vh.store: could not write store.json");
    return 0;
}
int storeGet(lua_State* L) {
    const char* k = storeKey(L);
    lua_settop(L, 2);  // the default, or nil, at 2 before the store goes on top
    pushStore(L);
    lua_getfield(L, -1, k);
    if (lua_isnil(L, -1)) lua_pushvalue(L, 2);  // the default (nil when none was given)
    return 1;
}
int storeSet(lua_State* L) {
    const char* k = storeKey(L);
    luaL_checkany(L, 2);
    std::string json, why;
    if (!jsonEncode(L, 2, json, 0, &why)) return luaL_error(L, "vh.store.set: %s", why.c_str());
    pushStore(L);
    jsonDecode(L, json.data(), json.size(), &why);  // a copy: a table changed later does not change the store
    lua_setfield(L, -2, k);
    return saveStore(L);
}
int storeDelete(lua_State* L) {
    const char* k = storeKey(L);
    pushStore(L);
    lua_pushnil(L);
    lua_setfield(L, -2, k);
    return saveStore(L);
}

// ---- API level, hashes --------------------------------------------------------------------------------------

constexpr int kApi = 2;  // vh.api: 1 for ViceMenu 0.9.0 to 0.11.x, 2 since 0.12.0. It only grows.

int vhHas(lua_State* L) {  // vh.has("draw.rect"): that function or table is there
    const std::string path = luaL_checkstring(L, 1);
    lua_getglobal(L, "vh");
    for (size_t at = 0;;) {
        if (!lua_istable(L, -1)) return lua_pushboolean(L, 0), 1;
        const size_t dot = path.find('.', at);
        const std::string part = path.substr(at, dot == std::string::npos ? std::string::npos : dot - at);
        if (part.empty()) return lua_pushboolean(L, 0), 1;
        lua_getfield(L, -1, part.c_str());
        if (dot == std::string::npos) return lua_pushboolean(L, !lua_isnil(L, -1)), 1;
        at = dot + 1;
    }
}
uint32_t joaat(const char* s, bool keepCase = false) {  // KEEPCASE: VISE's joaat_lit (parEnumData keys)
    uint32_t h = 0;
    for (; *s; ++s) {
        h += static_cast<uint8_t>(keepCase ? *s : tolower(static_cast<unsigned char>(*s)));
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    h += h << 15;
    return h;
}
int vhJoaat(lua_State* L) { return lua_pushinteger(L, joaat(luaL_checkstring(L, 1), lua_toboolean(L, 2) != 0)), 1; }
// A name (hashed) or a hash, for the game features that take either. A number must be a whole one that fits 32 bits
// (65.0 is one; 65.5 and 0x100000001 are errors, not the string "65.5" hashed or the low 32 bits of the number).
uint32_t hashArg(lua_State* L, int i) {
    if (lua_type(L, i) != LUA_TNUMBER) return joaat(luaL_checkstring(L, i));
    const lua_Integer v = luaL_checkinteger(L, i);
    luaL_argcheck(L, v >= INT32_MIN && v <= static_cast<lua_Integer>(UINT32_MAX), i, "a hash that fits 32 bits");
    return static_cast<uint32_t>(v);
}

// ---- vh.keep and vh.kept: values that outlive a reload of the mod ---------------------------------------------

int vhKeep(lua_State* L) {
    Mod& m = modOf(L);
    const char* name = luaL_checkstring(L, 1);
    luaL_checkany(L, 2);
    std::string json, why;
    if (!jsonEncode(L, 2, json, 0, &why)) return luaL_error(L, "vh.keep: %s", why.c_str());
    auto& mine = m.host->kept()[m.folder];
    if (lua_isnil(L, 2)) mine.erase(name);
    else mine[name] = json;
    return 0;
}
int vhKept(lua_State* L) {
    Mod& m = modOf(L);
    const char* name = luaL_checkstring(L, 1);
    auto& mine = m.host->kept()[m.folder];
    auto it = mine.find(name);
    std::string why;
    if (it == mine.end() || !jsonDecode(L, it->second.data(), it->second.size(), &why)) lua_pushnil(L);
    return 1;
}

// The mod's .lua files (its folder and the folders under it): names, sizes and write times, as one number.
uint64_t luaStamp(const std::wstring& dir, int depth = 0) {
    uint64_t h = 1469598103934665603ull;
    auto mix = [&](uint64_t v) { h = (h ^ v) * 1099511628211ull; };
    WIN32_FIND_DATAW fd;
    HANDLE f = FindFirstFileW((dir + L"\\*").c_str(), &fd);
    if (f == INVALID_HANDLE_VALUE) return h;
    do {
        const std::wstring name = fd.cFileName;
        if (name == L"." || name == L"..") continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (depth < 4) mix(luaStamp(dir + L"\\" + name, depth + 1));
            continue;
        }
        if (name.size() < 4 || _wcsicmp(name.c_str() + name.size() - 4, L".lua") != 0) continue;
        for (wchar_t c : name) mix(c);
        mix(fd.nFileSizeLow);
        mix(static_cast<uint64_t>(fd.ftLastWriteTime.dwHighDateTime) << 32 | fd.ftLastWriteTime.dwLowDateTime);
    } while (FindNextFileW(f, &fd));
    FindClose(f);
    return h;
}

// ---- game features: map markers, phone tiles, the story flow, saves, weapons, memory --------------------------

uint32_t markerStyle(lua_State* L, int i) {
    if (lua_isnoneornil(L, i)) return 0x85C4987Bu;  // VH_MARKER_WAYPOINT
    if (lua_isinteger(L, i)) return static_cast<uint32_t>(lua_tointeger(L, i));
    static const struct { const char* name; uint32_t style; } kStyles[] = {
        {"waypoint", 0x85C4987Bu}, {"friendly", 0xFAAB68A9u}, {"objective", 0x1857A152u}, {"safehouse", 0xFA79D23Fu}};
    const char* s = luaL_checkstring(L, i);
    for (auto& k : kStyles)
        if (!strcmp(s, k.name)) return k.style;
    luaL_error(L, "marker style \"%s\": waypoint, friendly, objective, safehouse, or a style hash", s);
    return 0;
}
int pushId(lua_State* L, int id) { return id ? (lua_pushinteger(L, id), 1) : (lua_pushnil(L), 1); }
int keepMarker(lua_State* L, int id) {
    if (id) modOf(L).markers.push_back(id);
    return pushId(L, id);
}
int vhMarkerAdd(lua_State* L) { return keepMarker(L, gameOf(L).markerAdd(checkVector(L, 1), markerStyle(L, 2))); }
int vhMarkerAddFor(lua_State* L) { return keepMarker(L, gameOf(L).markerAddFor(checkEntity(L, 1), markerStyle(L, 2))); }
int vhMarkerMove(lua_State* L) {
    return lua_pushboolean(L, gameOf(L).markerMove(static_cast<int>(luaL_checkinteger(L, 1)), checkVector(L, 2))), 1;
}
int vhMarkerRemove(lua_State* L) {
    const int id = static_cast<int>(luaL_checkinteger(L, 1));
    auto& mine = modOf(L).markers;
    mine.erase(std::remove(mine.begin(), mine.end(), id), mine.end());
    return lua_pushboolean(L, gameOf(L).markerRemove(id)), 1;
}
int vhMarkerName(lua_State* L) {
    const uint32_t label = hashArg(L, 2);
    return lua_pushboolean(L, gameOf(L).markerName(static_cast<int>(luaL_checkinteger(L, 1)), label)), 1;
}
int vhMarkerSprite(lua_State* L) {  // a sprite hash, or its name ("BLIP_..."), hashed
    const uint32_t sprite = hashArg(L, 2);
    return lua_pushboolean(L, gameOf(L).markerSprite(static_cast<int>(luaL_checkinteger(L, 1)), sprite)), 1;
}
int vhMarkerColour(lua_State* L) {  // a VH_MARKER_COLOUR_* by name, any blip modifier hash, or nil/0 for the style's own
    static const struct { const char* name; uint32_t mod; } kColours[] = {
        {"red", 0x4A03AC42u},  {"green", 0x0493C56Cu},  {"light_blue", 0xBAA4FFB4u}, {"yellow", 0x020EAFA0u},
        {"gold", 0x1AD05544u}, {"orange", 0x5496DDC0u}, {"purple", 0x3B249995u},     {"pink", 0x550E9B04u},
        {"white", 0x3E772F40u}, {"grey", 0x4BDC0561u}};
    uint32_t colour = 0;
    if (lua_isinteger(L, 2)) colour = static_cast<uint32_t>(lua_tointeger(L, 2));
    else if (!lua_isnoneornil(L, 2)) {
        const char* s = luaL_checkstring(L, 2);
        bool found = false;
        for (auto& k : kColours)
            if (!strcmp(s, k.name)) colour = k.mod, found = true;
        if (!found)
            luaL_error(L, "marker colour \"%s\": red, green, light_blue, yellow, gold, orange, purple, pink, white, grey, "
                          "a blip modifier hash, or nil", s);
    }
    return lua_pushboolean(L, gameOf(L).markerColour(static_cast<int>(luaL_checkinteger(L, 1)), colour)), 1;
}
int vhMarkerScale(lua_State* L) {
    const float scale = static_cast<float>(luaL_checknumber(L, 2));
    return lua_pushboolean(L, gameOf(L).markerScale(static_cast<int>(luaL_checkinteger(L, 1)), scale)), 1;
}
int vhMarkerInfo(lua_State* L) {
    VhMarkerInfo i{};
    if (!gameOf(L).markerInfo(static_cast<int>(luaL_checkinteger(L, 1)), &i)) return lua_pushnil(L), 1;
    lua_createtable(L, 0, 4);
    lua_pushinteger(L, i.style), lua_setfield(L, -2, "style");
    lua_pushinteger(L, i.sprite), lua_setfield(L, -2, "sprite");
    lua_pushinteger(L, i.category), lua_setfield(L, -2, "category");
    return setNum(L, "scale", i.scale), 1;
}
int vhPhoneAdd(lua_State* L) {
    const uint32_t id = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    const bool ok = gameOf(L).phoneAdd(id, static_cast<uint64_t>(luaL_checkinteger(L, 2)));
    auto& mine = modOf(L).phoneApps;
    if (ok && std::find(mine.begin(), mine.end(), id) == mine.end()) mine.push_back(id);
    return lua_pushboolean(L, ok), 1;
}
int vhPhoneRemove(lua_State* L) {
    const uint32_t id = static_cast<uint32_t>(luaL_checkinteger(L, 1));
    auto& mine = modOf(L).phoneApps;
    mine.erase(std::remove(mine.begin(), mine.end(), id), mine.end());
    return lua_pushboolean(L, gameOf(L).phoneRemove(id)), 1;
}
int vhPhoneShown(lua_State* L) {
    const int n = gameOf(L).phoneShown(static_cast<uint32_t>(luaL_checkinteger(L, 1)));
    return n < 0 ? (lua_pushnil(L), 1) : (lua_pushinteger(L, n), 1);
}
int vhFlowState(lua_State* L) {
    VhFlow f{};
    if (!gameOf(L).flowState(&f)) return lua_pushnil(L), 1;
    lua_createtable(L, 0, 4);
    lua_pushboolean(L, f.running), lua_setfield(L, -2, "running");
    lua_pushboolean(L, f.ticking), lua_setfield(L, -2, "ticking");
    lua_pushboolean(L, f.busy), lua_setfield(L, -2, "busy");
    lua_pushinteger(L, f.activeNodes), lua_setfield(L, -2, "active");
    return 1;
}
int vhFlowActive(lua_State* L) {
    std::vector<uint32_t> ids;
    if (gameOf(L).flowActive(&ids) < 0) return lua_pushnil(L), 1;
    lua_createtable(L, static_cast<int>(ids.size()), 0);
    for (size_t i = 0; i < ids.size(); i++) lua_pushinteger(L, ids[i]), lua_seti(L, -2, static_cast<lua_Integer>(i + 1));
    return 1;
}
int vhFlow(lua_State* L) {
    std::string out;
    const int ok = gameOf(L).flowRun(luaL_optstring(L, 1, ""), &out);
    lua_pushboolean(L, ok == 1);
    lua_pushlstring(L, out.data(), out.size());
    return 2;
}
int vhHoldSaves(lua_State* L) {
    const lua_Integer ms = luaL_checkinteger(L, 1);
    if (ms < 0 || ms > 600000) return luaL_error(L, "vh.hold_saves: 0 to 600000 ms");
    const uint32_t bits = gameOf(L).holdSaves(static_cast<uint32_t>(ms));
    return bits == 0xFFFFFFFF ? (lua_pushnil(L), 1) : (lua_pushinteger(L, bits), 1);
}
int vhAutosaveRunning(lua_State* L) {
    const int r = gameOf(L).autosaveRunning();
    return r < 0 ? (lua_pushnil(L), 1) : (lua_pushboolean(L, r), 1);
}
int vhGiveWeapon(lua_State* L) {
    const uint32_t key = hashArg(L, 2);
    return lua_pushboolean(L, gameOf(L).giveWeapon(checkEntity(L, 1), key)), 1;
}
int vhMemRead(lua_State* L) {
    const uint64_t at = static_cast<uint64_t>(luaL_checkinteger(L, 1));
    const lua_Integer n = luaL_checkinteger(L, 2);
    if (n < 1 || n > 4096) return luaL_error(L, "vh.mem_read reads 1 to 4096 bytes");
    std::string bytes(static_cast<size_t>(n), '\0');
    if (!gameOf(L).memRead(at, bytes.data(), bytes.size())) return lua_pushnil(L), 1;
    lua_pushlstring(L, bytes.data(), bytes.size());
    return 1;
}
int vhPerf(lua_State* L) {  // this mod's Lua time per frame: the average and the most in the last 2 s, in ms
    Mod& m = modOf(L);
    if (lua_type(L, 1) == LUA_TSTRING && !strcmp(lua_tostring(L, 1), "reset")) return m.avgMs = m.maxMs = 0, m.maxAt = 0, 0;
    lua_pushnumber(L, m.avgMs);
    lua_pushnumber(L, m.maxMs);
    return 2;
}
int vhGameBase(lua_State* L) { return lua_pushinteger(L, static_cast<lua_Integer>(gameOf(L).gameBase())), 1; }

// ---- the game's HUD (B11) ------------------------------------------------------------------------------------

std::string hudText(lua_State* L, int i, size_t max) {
    size_t n;
    const char* s = luaL_checklstring(L, i, &n);
    if (!n || n > max) luaL_error(L, "vh.hud: a text of 1 to %d bytes", static_cast<int>(max));
    for (size_t k = 0; k < n; k++)
        if (static_cast<unsigned char>(s[k]) < 0x20 || s[k] == 0x7F) luaL_error(L, "vh.hud: no control characters in the text");
    return std::string(s, n);
}
float hudSeconds(lua_State* L, int i, double def) {
    const double s = luaL_optnumber(L, i, def);
    luaL_argcheck(L, s > 0 && s <= 60, i, "0 to 60 seconds");
    return static_cast<float>(s);
}
int hudPushId(lua_State* L, int id) { return id ? (lua_pushinteger(L, id), 1) : (lua_pushnil(L), 1); }
int hudObjectiveL(lua_State* L) {
    const std::string t = hudText(L, 1, 255);
    const double s = luaL_optnumber(L, 2, 0);
    luaL_argcheck(L, s >= 0 && s <= 60, 2, "0 to 60 seconds (0 stays up)");
    return lua_pushboolean(L, gameOf(L).hudShow(0, "", t, static_cast<float>(s)) != 0), 1;
}
int hudObjectiveClearL(lua_State* L) { return gameOf(L).hudClear(0, 0), 0; }
int hudObjectiveTextL(lua_State* L) { return lua_pushstring(L, gameOf(L).hudObjectiveText().c_str()), 1; }
int hudHintL(lua_State* L) {
    const std::string body = hudText(L, 1, 255);
    const std::string title = lua_isnoneornil(L, 2) ? "" : hudText(L, 2, 255);
    return hudPushId(L, gameOf(L).hudShow(7, title, body, hudSeconds(L, 3, 8)));
}
int hudSubtitleL(lua_State* L) { const std::string t = hudText(L, 1, 511); return hudPushId(L, gameOf(L).hudShow(100, "", t, hudSeconds(L, 2, 4))); }
int hudTipL(lua_State* L) { const std::string t = hudText(L, 1, 255); return hudPushId(L, gameOf(L).hudShow(4, "", t, hudSeconds(L, 2, 7.5))); }
int hudToastL(lua_State* L) { const std::string t = hudText(L, 1, 255); return hudPushId(L, gameOf(L).hudShow(11, "", t, hudSeconds(L, 2, 5))); }
int hudPromptL(lua_State* L) {
    const std::string t = hudText(L, 1, 255);
    const int id = gameOf(L).hudShow(200, "", t, 0);
    if (id) modOf(L).prompts.push_back(id);
    return hudPushId(L, id);
}
// vh.hud.choices({texts}, title): up to 4 prompts at once, on A, B, X and Y, and TITLE above them as a hint.
// vh.hud.chosen(id): the one pressed, by its place in the list, or nil.
constexpr uint32_t kChoiceButtons[] = {0x5181713D, 0x3B24C470, 0xE3BF959B, 0xD51B784F};  // INPUT_CONTEXT_A, _B, _X, _Y
int hudChoicesL(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    const int n = static_cast<int>(luaL_len(L, 1));
    if (n < 1 || n > 4) return luaL_error(L, "vh.hud.choices: 1 to 4 choices");
    Mod& m = modOf(L);
    Mod::Choice c{m.nextChoice++, {}, 0};
    for (int i = 1; i <= n; i++) {
        lua_geti(L, 1, i);
        const std::string t = hudText(L, -1, 255);
        lua_pop(L, 1);
        const int id = gameOf(L).promptFor(t, kChoiceButtons[i - 1]);
        if (!id) {
            for (int p : c.prompts) gameOf(L).hudClear(200, p);
            return lua_pushnil(L), 1;
        }
        c.prompts.push_back(id), m.prompts.push_back(id);
    }
    if (!lua_isnoneornil(L, 2)) c.hint = gameOf(L).hudShow(7, "", hudText(L, 2, 255), 60);
    m.choices.push_back(c);
    return lua_pushinteger(L, c.id), 1;
}
int hudChosenL(lua_State* L) {
    const int id = static_cast<int>(luaL_checkinteger(L, 1));
    for (auto& c : modOf(L).choices)
        if (c.id == id)
            for (size_t i = 0; i < c.prompts.size(); i++)
                if (gameOf(L).hudPromptPressed(c.prompts[i])) return lua_pushinteger(L, static_cast<lua_Integer>(i + 1)), 1;
    return lua_pushnil(L), 1;
}
int hudPressedL(lua_State* L) { return lua_pushboolean(L, gameOf(L).hudPromptPressed(static_cast<int>(luaL_checkinteger(L, 1)))), 1; }
// vh.hud.clear(id, kind): KIND "hint", "subtitle", "tip", "toast" or "prompt"
int hudClearL(lua_State* L) {
    static const char* const kNames[] = {"hint", "subtitle", "tip", "toast", "prompt", "choices", nullptr};
    static const int kKinds[] = {7, 100, 4, 11, 200, -1};
    const int id = static_cast<int>(luaL_checkinteger(L, 1));
    const int kind = kKinds[luaL_checkoption(L, 2, nullptr, kNames)];
    if (kind < 0) {  // a vh.hud.choices: its prompts and its title
        Mod& m = modOf(L);
        for (auto it = m.choices.begin(); it != m.choices.end(); ++it)
            if (it->id == id) {
                for (int p : it->prompts) {
                    gameOf(L).hudClear(200, p);
                    m.prompts.erase(std::remove(m.prompts.begin(), m.prompts.end(), p), m.prompts.end());
                }
                if (it->hint) gameOf(L).hudClear(7, it->hint);
                m.choices.erase(it);
                break;
            }
        return 0;
    }
    if (kind == 200) {
        auto& mine = modOf(L).prompts;
        mine.erase(std::remove(mine.begin(), mine.end(), id), mine.end());
    }
    return gameOf(L).hudClear(kind, id), 0;
}

// ---- audio (A11) --------------------------------------------------------------------------------------------

constexpr size_t kMaxSounds = 16;  // per mod, at once
float vol01(lua_State* L, int i) { return static_cast<float>(std::clamp(luaL_checknumber(L, i), 0.0, 1.0)); }
// vh.audio.play and play_at: OPTS (a table or nil) at index I. One id, or nil and why.
int playSound(lua_State* L, int name, int opts, bool at, Vector3 pos, float range) {
    Mod& m = modOf(L);
    const std::wstring path = fileIn(L, name);
    float vol = 1;
    bool loop = false;
    if (!lua_isnoneornil(L, opts)) {
        luaL_checktype(L, opts, LUA_TTABLE);
        if (lua_getfield(L, opts, "volume") != LUA_TNIL) vol = vol01(L, -1);
        lua_pop(L, 1);
        lua_getfield(L, opts, "loop");
        loop = lua_toboolean(L, -1);
        lua_pop(L, 1);
    }
    Game& g = m.host->game();
    auto& mine = m.sounds;  // finished ones first make room
    mine.erase(std::remove_if(mine.begin(), mine.end(), [&](int id) { return g.soundPlaying(id) != 1; }), mine.end());
    if (mine.size() >= kMaxSounds) return luaL_error(L, "vh.audio: a mod plays at most %d sounds at once", static_cast<int>(kMaxSounds));
    std::string why;
    const int id = g.soundPlay(path, vol, loop, at ? &pos : nullptr, range, &why);
    if (!id) return lua_pushnil(L), lua_pushstring(L, why.c_str()), 2;
    mine.push_back(id);
    return lua_pushinteger(L, id), 1;
}
int audioPlay(lua_State* L) { return playSound(L, 1, 2, false, {}, 0); }
int audioPlayAt(lua_State* L) {
    const Vector3 pos = checkVector(L, 2);
    const double range = luaL_optnumber(L, 3, 30);
    luaL_argcheck(L, range > 0, 3, "the range is in metres, above 0");
    return playSound(L, 1, 4, true, pos, static_cast<float>(range));
}
int audioStop(lua_State* L) {
    const int id = static_cast<int>(luaL_checkinteger(L, 1));
    auto& mine = modOf(L).sounds;
    auto it = std::find(mine.begin(), mine.end(), id);
    if (it == mine.end()) return lua_pushboolean(L, false), 1;  // only its own sounds
    mine.erase(it);
    return lua_pushboolean(L, gameOf(L).soundStop(id)), 1;
}
int audioVolume(lua_State* L) {
    const int id = static_cast<int>(luaL_checkinteger(L, 1));
    const float v = vol01(L, 2);
    Mod& m = modOf(L);
    const bool mine = std::find(m.sounds.begin(), m.sounds.end(), id) != m.sounds.end();
    return lua_pushboolean(L, mine && m.host->game().soundVolume(id, v)), 1;
}

// ---- require, vh.exports and vh.import ----------------------------------------------------------------------

// A module name: letters, digits, _ and -, parts joined by dots ("util", "ui.list"), each part not empty. Nothing else:
// no folders by slash, no "..", no drive.
bool moduleName(const char* s) {
    if (!*s || strlen(s) > 128) return false;
    bool partEmpty = true;
    for (const char* p = s; *p; ++p) {
        if (*p == '.') {
            if (partEmpty) return false;
            partEmpty = true;
        } else if (isalnum(static_cast<unsigned char>(*p)) || *p == '_' || *p == '-') {
            partEmpty = false;
        } else {
            return false;
        }
    }
    return !partEmpty;
}
int vhRequire(lua_State* L) {
    Mod& m = modOf(L);
    const char* name = luaL_checkstring(L, 1);
    if (!moduleName(name))
        return luaL_error(L, "require \"%s\": a module name is letters, digits, _ and -, in parts joined by dots", name);
    if (m.modules == -2) lua_newtable(L), m.modules = luaL_ref(L, LUA_REGISTRYINDEX);
    lua_rawgeti(L, LUA_REGISTRYINDEX, m.modules);
    lua_getfield(L, -1, name);
    if (!lua_isnil(L, -1)) return 1;
    lua_pop(L, 1);
    std::wstring rel = wide(name);
    std::replace(rel.begin(), rel.end(), L'.', L'\\');
    rel += L".lua";
    std::string text, chunk;
    if (readAll(m.dir + L"\\" + rel, &text)) {
        chunk = "@" + m.folder + "/" + narrow(rel) + "";
    } else if (!m.host->libDir().empty() && readAll(m.host->libDir() + L"\\" + rel, &text)) {
        chunk = "@lib/" + narrow(rel);
    } else {
        return luaL_error(L, "require \"%s\": no %s in the mod's folder or in scripts\\lib", name, narrow(rel).c_str());
    }
    std::replace(chunk.begin(), chunk.end(), '\\', '/');
    lua_pushboolean(L, 1);
    lua_setfield(L, -2, name);  // a module that requires itself gets true, not a loop
    if (luaL_loadbufferx(L, text.data(), text.size(), chunk.c_str(), "t") != LUA_OK) return lua_error(L);
    lua_pushstring(L, name);
    lua_call(L, 1, 1);
    if (lua_isnil(L, -1)) lua_pop(L, 1), lua_pushboolean(L, 1);
    lua_pushvalue(L, -1);
    lua_setfield(L, -3, name);
    return 1;
}

// vh.exports.<name> = fn publishes fn to other mods; vh.import(folder) gives a table of that mod's exports. A call
// copies its arguments and results as vh.json would (tables are copied, functions can't pass), and runs the function
// in the other mod's own Lua. An error there comes back as an error here; the other mod stays on.
int exportsSet(lua_State* L) {
    Mod& m = modOf(L);
    const char* name = luaL_checkstring(L, 2);
    for (auto it = m.exports.begin(); it != m.exports.end(); ++it)
        if (it->first == name) {
            luaL_unref(L, LUA_REGISTRYINDEX, it->second);
            m.exports.erase(it);
            break;
        }
    if (lua_isnil(L, 3)) return 0;
    luaL_checktype(L, 3, LUA_TFUNCTION);
    lua_pushvalue(L, 3);
    m.exports.push_back({name, luaL_ref(L, LUA_REGISTRYINDEX)});
    return 0;
}
int exportsGet(lua_State* L) {
    Mod& m = modOf(L);
    const char* name = luaL_checkstring(L, 2);
    for (auto& e : m.exports)
        if (e.first == name) return lua_rawgeti(L, LUA_REGISTRYINDEX, e.second), 1;
    return lua_pushnil(L), 1;
}
int callExport(lua_State* L) {
    const char* folder = lua_tostring(L, lua_upvalueindex(1));
    const char* name = lua_tostring(L, lua_upvalueindex(2));
    Mod& me = modOf(L);
    Mod* other = me.host->find(folder);
    if (!other || !other->on) return luaL_error(L, "%s.%s: the mod %s is not running", folder, name, folder);
    int fn = -2;
    for (auto& e : other->exports)
        if (e.first == name) fn = e.second;
    if (fn == -2) return luaL_error(L, "%s.%s: the mod %s exports no %s", folder, name, folder, name);
    // The arguments as one JSON list, read back in the other mod's Lua.
    const int n = lua_gettop(L);
    lua_createtable(L, n, 0);
    for (int i = 1; i <= n; i++) lua_pushvalue(L, i), lua_seti(L, -2, i);
    std::string args, why;
    if (!jsonEncode(L, -1, args, 1, &why)) return luaL_error(L, "%s.%s: an argument can't be passed: %s", folder, name, why.c_str());
    lua_State* O = other->L;
    const int top = lua_gettop(O);
    if (!lua_checkstack(O, n + 4)) return luaL_error(L, "%s.%s: no stack room", folder, name);
    lua_pushcfunction(O, traceback);
    lua_rawgeti(O, LUA_REGISTRYINDEX, fn);
    jsonDecode(O, args.data(), args.size(), &why);
    const int listAt = lua_gettop(O);
    for (int i = 1; i <= n; i++) lua_geti(O, listAt, i);
    lua_remove(O, listAt);
    const int64_t budget = other->budget;
    other->budget = kBudget;
    const int st = lua_pcall(O, n, LUA_MULTRET, top + 1);
    other->budget = budget;
    if (st != LUA_OK) {
        std::string msg = lua_tostring(O, -1) ? lua_tostring(O, -1) : "error";
        lua_settop(O, top);
        return luaL_error(L, "%s.%s failed: %s", folder, name, msg.substr(0, msg.find('\n')).c_str());
    }
    const int results = lua_gettop(O) - (top + 1);
    lua_createtable(O, results, 0);
    for (int i = 1; i <= results; i++) lua_pushvalue(O, top + 1 + i), lua_seti(O, -2, i);
    std::string rets;
    const bool ok = jsonEncode(O, -1, rets, 1, &why);
    lua_settop(O, top);
    if (!ok) return luaL_error(L, "%s.%s: a result can't be passed back: %s", folder, name, why.c_str());
    jsonDecode(L, rets.data(), rets.size(), &why);
    const int at = lua_gettop(L);
    for (int i = 1; i <= results; i++) lua_geti(L, at, i);
    return results;
}
int importIndex(lua_State* L) {
    lua_getfield(L, 1, "__mod");
    lua_pushvalue(L, 2);
    lua_pushcclosure(L, callExport, 2);
    return 1;
}
int vhImport(lua_State* L) {
    const char* folder = luaL_checkstring(L, 1);
    if (!modOf(L).host->find(folder)) return lua_pushnil(L), 1;
    lua_createtable(L, 0, 1);
    lua_pushstring(L, folder);
    lua_setfield(L, -2, "__mod");
    lua_createtable(L, 0, 1);
    lua_pushcfunction(L, importIndex);
    lua_setfield(L, -2, "__index");
    lua_setmetatable(L, -2);
    return 1;
}

// ---- events -------------------------------------------------------------------------------------------------

constexpr size_t kMaxEventSubs = 256, kMaxPayload = 32 * 1024;

bool eventName(const char* s) {
    if (strcmp(s, "*") == 0) return true;
    size_t n = 0;
    for (; s[n]; n++) {
        const char c = s[n];
        if (n >= 128 || !(isalnum(static_cast<unsigned char>(c)) || c == '_' || c == ':' || c == '.' || c == '-')) return false;
    }
    return n > 0;
}
int vhOn(lua_State* L) {
    Mod& m = modOf(L);
    const char* name = luaL_checkstring(L, 1);
    if (!eventName(name)) return luaL_error(L, "\"%s\" is not an event name (1 to 128 letters, digits, _ : . -, or *)", name);
    if (m.eventSubs.size() >= kMaxEventSubs) return luaL_error(L, "a mod has at most %d event handlers", static_cast<int>(kMaxEventSubs));
    const int fn = ref(L, 2);
    const int id = m.nextTimer++;
    m.eventSubs.push_back({id, name, fn});
    lua_pushinteger(L, id);
    return 1;
}
int vhOff(lua_State* L) {
    Mod& m = modOf(L);
    const lua_Integer id = luaL_checkinteger(L, 1);
    for (auto it = m.eventSubs.begin(); it != m.eventSubs.end(); ++it)
        if (it->id == id) {
            luaL_unref(L, LUA_REGISTRYINDEX, it->fn);
            m.eventSubs.erase(it);
            lua_pushboolean(L, 1);
            return 1;
        }
    lua_pushboolean(L, 0);
    return 1;
}
int vhEmit(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    if (!eventName(name) || strcmp(name, "*") == 0)
        return luaL_error(L, "\"%s\" is not an event name (1 to 128 letters, digits, _ : . -)", name);
    std::string json, why;
    if (lua_isnone(L, 2)) json = "null";
    else if (!jsonEncode(L, 2, json, 0, &why)) return luaL_error(L, "vh.emit: %s", why.c_str());
    if (json.size() > kMaxPayload) return luaL_error(L, "vh.emit: the payload is %d bytes as JSON, over 32 KiB", static_cast<int>(json.size()));
    Mod& m = modOf(L);
    const int sent = gameOf(L).emit(name, json);
    if (sent < 0) m.host->event(name, json);  // no bus in this ViceHook: to this host's mods only
    lua_pushboolean(L, sent != 0);
    return 1;
}

// ---- toward VISE's Luau (L2, work/lua-gap.md) ----------------------------------------------------------------

int vhOnUnload(lua_State* L) {
    modOf(L).unloadFns.push_back(ref(L, 1));
    return 0;
}
int vhPlatform(lua_State* L) {  // Wine (and so Proton) has this in its ntdll; Windows doesn't
    static const bool wine = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr;
    return lua_pushstring(L, wine ? "linux" : "windows"), 1;
}
int vhStats(lua_State* L) {
    Mod& m = modOf(L);
    lua_Integer running = 0;
    for (auto& x : m.host->mods()) running += x->on ? 1 : 0;
    lua_createtable(L, 0, 7);
    lua_pushinteger(L, static_cast<lua_Integer>(m.host->mods().size())), lua_setfield(L, -2, "mods");
    lua_pushinteger(L, running), lua_setfield(L, -2, "running");
    lua_pushinteger(L, static_cast<lua_Integer>(m.frameFns.size())), lua_setfield(L, -2, "frame_fns");
    lua_pushinteger(L, static_cast<lua_Integer>(m.timers.size())), lua_setfield(L, -2, "timers");
    lua_pushinteger(L, static_cast<lua_Integer>(m.eventSubs.size())), lua_setfield(L, -2, "handlers");
    lua_pushinteger(L, static_cast<lua_Integer>(m.mem)), lua_setfield(L, -2, "memory");
    lua_pushinteger(L, static_cast<lua_Integer>(m.host->memoryCap())), lua_setfield(L, -2, "memory_cap");
    return 1;
}
int vhImports(lua_State* L) {  // every running mod that exports something: folder -> its names
    lua_newtable(L);
    for (auto& x : modOf(L).host->mods()) {
        if (!x->on || x->exports.empty()) continue;
        lua_createtable(L, static_cast<int>(x->exports.size()), 0);
        for (size_t i = 0; i < x->exports.size(); i++)
            lua_pushstring(L, x->exports[i].first.c_str()), lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
        lua_setfield(L, -2, x->folder.c_str());
    }
    return 1;
}
int vhNativeId(lua_State* L) {
    const LuaNative* n = findNative(luaL_checkstring(L, 1));
    if (!n) return lua_pushnil(L), 1;
    return lua_pushinteger(L, static_cast<lua_Integer>(n->id)), 1;
}
int vhMemString(lua_State* L) {  // up to the first 0 byte, at most 4,096 bytes; read in pieces that stop at a page end
    uint64_t at = static_cast<uint64_t>(luaL_checkinteger(L, 1));
    std::string s;
    char b[256];
    while (s.size() < 4096) {
        const size_t n = static_cast<size_t>(std::min<uint64_t>({sizeof(b), 0x1000 - (at & 0xFFF), 4096 - s.size()}));
        if (!gameOf(L).memRead(at, b, n)) return lua_pushnil(L), 1;
        const size_t len = strnlen(b, n);
        s.append(b, len);
        if (len < n) break;
        at += n;
    }
    return lua_pushlstring(L, s.data(), s.size()), 1;
}
int vhCancelAll(lua_State* L) {
    Mod& m = modOf(L);
    for (auto& t : m.timers) luaL_unref(L, LUA_REGISTRYINDEX, t.fn);
    const size_t n = m.timers.size();
    m.timers.clear();
    return lua_pushinteger(L, static_cast<lua_Integer>(n)), 1;
}
int storeKeys(lua_State* L) {
    pushStore(L);
    std::vector<std::string> keys;
    for (lua_pushnil(L); lua_next(L, -2); lua_pop(L, 1))
        if (lua_type(L, -2) == LUA_TSTRING) keys.push_back(lua_tostring(L, -2));
    std::sort(keys.begin(), keys.end());
    lua_createtable(L, static_cast<int>(keys.size()), 0);
    for (size_t i = 0; i < keys.size(); i++) lua_pushstring(L, keys[i].c_str()), lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    return 1;
}
int storeClear(lua_State* L) {
    Mod& m = modOf(L);
    pushStore(L);
    lua_pop(L, 1);
    luaL_unref(L, LUA_REGISTRYINDEX, m.store);
    lua_newtable(L);
    lua_pushvalue(L, -1);
    m.store = luaL_ref(L, LUA_REGISTRYINDEX);
    return saveStore(L);
}
int audioPlayingL(lua_State* L) {
    const int id = static_cast<int>(luaL_checkinteger(L, 1));
    auto& mine = modOf(L).sounds;
    const bool own = std::find(mine.begin(), mine.end(), id) != mine.end();
    return lua_pushboolean(L, own && gameOf(L).soundPlaying(id) == 1), 1;
}
int audioMoveL(lua_State* L) {
    const int id = static_cast<int>(luaL_checkinteger(L, 1));
    const Vector3 at = checkVector(L, 2);
    auto& mine = modOf(L).sounds;
    const bool own = std::find(mine.begin(), mine.end(), id) != mine.end();
    return lua_pushboolean(L, own && gameOf(L).soundMove(id, at)), 1;
}
// vh.font(file or family, weight, italic): a file in the mod's folder (.ttf, .otf, .ttc) or a font installed in Windows
int vhFont(lua_State* L) {
    const char* what = luaL_checkstring(L, 1);
    const lua_Integer weight = luaL_optinteger(L, 2, 0);
    if (weight < 0 || weight > 999) return luaL_error(L, "the weight is 0 (the font's own) or 1 to 999");
    const char* dot = strrchr(what, '.');
    const bool file = dot && (!_stricmp(dot, ".ttf") || !_stricmp(dot, ".otf") || !_stricmp(dot, ".ttc"));
    const int id = gameOf(L).font(file ? narrow(fileIn(L, 1)) : std::string(what), static_cast<int>(weight), lua_toboolean(L, 3) != 0);
    if (id < 0) return lua_pushnil(L), 1;
    return lua_pushinteger(L, id), 1;
}
// vh.pixels(data, w, h, texture): a picture from W x H premultiplied BGRA pixels (a string or a vh.buffer of w*h*4
// bytes, 0xAARRGGBB each as a little-endian number). With TEXTURE (one vh.pixels gave) it gets the new pixels.
constexpr int kMaxPixelTextures = 64;
int vhPixels(lua_State* L) {
    const lua_Integer w = luaL_checkinteger(L, 2), h = luaL_checkinteger(L, 3);
    if (w < 1 || h < 1 || w > 8192 || h > 8192) return luaL_error(L, "a picture is 1 to 8192 pixels each way");
    size_t n = 0;
    const void* data;
    if (lua_type(L, 1) == LUA_TSTRING) data = lua_tolstring(L, 1, &n);
    else {
        Buffer* b = checkBuffer(L, 1);
        data = b->bytes(), n = b->size;
    }
    const size_t want = static_cast<size_t>(w * h) * 4;
    if (n < want) return luaL_error(L, "%dx%d pixels need %d bytes, not %d", static_cast<int>(w), static_cast<int>(h),
                                    static_cast<int>(want), static_cast<int>(n));
    std::vector<uint32_t> px(want / 4);
    memcpy(px.data(), data, want);
    Mod& m = modOf(L);
    const int tex = lua_isnoneornil(L, 4) ? -1 : static_cast<int>(luaL_checkinteger(L, 4));
    if (tex < 0 && m.pixelTextures >= kMaxPixelTextures)
        return luaL_error(L, "vh.pixels: a mod makes at most %d pictures; give one back new pixels instead", kMaxPixelTextures);
    const int id = gameOf(L).pixels(tex, px.data(), static_cast<int>(w), static_cast<int>(h));
    if (id < 0) return lua_pushnil(L), 1;
    if (tex < 0) m.pixelTextures++;
    return lua_pushinteger(L, id), 1;
}
int vhScreen(lua_State* L) {
    int w = 0, h = 0;
    if (!gameOf(L).screen(&w, &h)) return lua_pushnil(L), 1;
    return lua_pushinteger(L, w), lua_pushinteger(L, h), 2;
}
// vh.draw.clip(x, y, w, h): what is drawn after it shows only inside that box (0..1 of the window); vh.draw.clip()
// ends it. Boxes nest; any the function leaves open are closed when it returns (Host::run), so they never clip another
// mod. ViceHook's clipBegin when it has it (0.24.0); before, a 512 x 512 grid for beginMask, so the edge is soft by
// about a 512th of the window.
int drawClipL(lua_State* L) {
    Mod& m = modOf(L);
    if (lua_isnoneornil(L, 1)) {
        if (m.clips <= 0) return 0;  // nothing of this mod's to end
        --m.clips;
        if (m.maskClips) gameOf(L).mask(nullptr, 0, 0);
        else gameOf(L).clipEnd();
        return 0;
    }
    if (gameOf(L).clipBegin(num(L, 1), num(L, 2), num(L, 3), num(L, 4))) {
        m.maskClips = false;
        ++m.clips;
        return 0;
    }
    m.maskClips = true;
    ++m.clips;
    static constexpr int kGrid = 512;
    auto px = [](double v) { return static_cast<int>(std::clamp(v, 0.0, 1.0) * kGrid + 0.5); };
    const int x0 = px(num(L, 1)), y0 = px(num(L, 2)), x1 = px(num(L, 1) + num(L, 3)), y1 = px(num(L, 2) + num(L, 4));
    std::vector<uint8_t> grid(kGrid * kGrid, 0);
    for (int y = y0; y < y1; y++) memset(grid.data() + y * kGrid + x0, 255, static_cast<size_t>(std::max(0, x1 - x0)));
    gameOf(L).mask(grid.data(), kGrid, kGrid);
    return 0;
}
int vhMissions(lua_State* L) {
    const auto list = gameOf(L).missions();
    lua_createtable(L, static_cast<int>(list.size()), 0);
    for (size_t i = 0; i < list.size(); i++) {
        const auto& s = list[i];
        lua_createtable(L, 0, 7);
        lua_pushinteger(L, s.node), lua_setfield(L, -2, "node");
        lua_pushstring(L, s.title.c_str()), lua_setfield(L, -2, "title");
        lua_pushstring(L, s.id.c_str()), lua_setfield(L, -2, "id");
        lua_pushstring(L, s.kind.c_str()), lua_setfield(L, -2, "kind");
        lua_pushinteger(L, s.chapter), lua_setfield(L, -2, "chapter");
        lua_pushinteger(L, s.order), lua_setfield(L, -2, "order");
        lua_pushboolean(L, s.selfStart), lua_setfield(L, -2, "self_start");
        lua_rawseti(L, -2, static_cast<lua_Integer>(i + 1));
    }
    return 1;
}

// vh.text_label (W2): the text the game shows for a label (a hash, or its name), given back when the mod closes
uint32_t labelArg(lua_State* L, int i) { return hashArg(L, i); }
int vhTextLabel(lua_State* L) {
    const uint32_t id = labelArg(L, 1);
    size_t n = 0;
    const char* text = luaL_checklstring(L, 2, &n);
    if (n >= 512) return luaL_error(L, "vh.text_label: up to 511 bytes");
    Mod& m = modOf(L);
    const bool ok = id && gameOf(L).labelSet(id, std::string(text, n));
    if (ok && std::find(m.labels.begin(), m.labels.end(), id) == m.labels.end()) m.labels.push_back(id);
    return lua_pushboolean(L, ok), 1;
}
int vhTextLabelClear(lua_State* L) {
    const uint32_t id = labelArg(L, 1);
    Mod& m = modOf(L);
    gameOf(L).labelClear(id);
    m.labels.erase(std::remove(m.labels.begin(), m.labels.end(), id), m.labels.end());
    return 0;
}
int vhTextLabelGet(lua_State* L) {
    std::string text;
    if (!gameOf(L).labelGet(labelArg(L, 1), &text)) return lua_pushnil(L), 1;
    return lua_pushlstring(L, text.data(), text.size()), 1;
}

// vh.timecycle_var (W6): one time-cycle variable by name ("postfx_exposure") or its hash
uint32_t timecycleArg(lua_State* L, int i) { return hashArg(L, i); }
int vhTimecycleVar(lua_State* L) {
    float v = 0;
    if (!gameOf(L).timecycleVarGet(timecycleArg(L, 1), &v)) return lua_pushnil(L), 1;
    return lua_pushnumber(L, v), 1;
}
int vhTimecycleVarSet(lua_State* L) {
    const uint32_t var = timecycleArg(L, 1);
    const float v = static_cast<float>(luaL_checknumber(L, 2));
    auto& mine = modOf(L).timecycleVars;
    const bool ok = var && gameOf(L).timecycleVarSet(var, v);
    if (ok && std::find(mine.begin(), mine.end(), var) == mine.end()) mine.push_back(var);
    return lua_pushboolean(L, ok), 1;
}
int vhTimecycleVarClear(lua_State* L) {  // one of the mod's own, or with no name all of them (never another mod's)
    auto& mine = modOf(L).timecycleVars;
    if (lua_isnoneornil(L, 1)) {
        for (uint32_t var : mine) gameOf(L).timecycleVarClear(var);
        lua_pushboolean(L, !mine.empty());
        return mine.clear(), 1;
    }
    const uint32_t var = timecycleArg(L, 1);
    const auto it = std::find(mine.begin(), mine.end(), var);
    if (it == mine.end()) return lua_pushboolean(L, false), 1;  // not this mod's: another mod may hold it
    mine.erase(it);
    gameOf(L).timecycleVarClear(var);
    return lua_pushboolean(L, true), 1;
}

// vh.game_field, vh.game_field_set and vh.game_field_info (B25): a field of the game's by name, read out of this
// build's code (nil and the reason when it isn't confirmed for this build)
int vhGameField(lua_State* L) {
    const Entity e = checkEntity(L, 1);
    const char* name = luaL_checkstring(L, 2);
    double v = 0;
    if (gameOf(L).gameFieldGet(e, name, &v)) return lua_pushnumber(L, v), 1;
    std::string why;
    gameOf(L).gameFieldInfo(name, &why);
    lua_pushnil(L);
    lua_pushstring(L, why.rfind("unavailable", 0) == 0 || why.rfind("no game field", 0) == 0 ? why.c_str() : "not that kind of entity");
    return 2;
}
int vhGameFieldSet(lua_State* L) {
    const Entity e = checkEntity(L, 1);
    const char* name = luaL_checkstring(L, 2);
    return lua_pushboolean(L, gameOf(L).gameFieldSet(e, name, luaL_checknumber(L, 3))), 1;
}
int vhGameFieldInfo(lua_State* L) {
    std::string text;
    const int r = gameOf(L).gameFieldInfo(luaL_checkstring(L, 1), &text);
    lua_pushboolean(L, r == 1);
    lua_pushstring(L, text.c_str());
    return 2;
}
// vh.bone_rotation (W9): a bone by its tag or its name ("SKEL_HEAD"), hashed the game's way: the ElfHash of the
// upper-case name, % 0xFE8F, + 0x170
int boneArg(lua_State* L, int i) {
    if (lua_type(L, i) == LUA_TNUMBER) {
        const lua_Integer t = luaL_checkinteger(L, i);
        luaL_argcheck(L, t >= 0 && t <= 0xFFFF, i, "not a bone tag (0 to 0xFFFF)");
        return static_cast<int>(t);
    }
    uint32_t h = 0;
    for (const char* p = luaL_checkstring(L, i); *p; p++) {
        h = (h << 4) + static_cast<uint8_t>(toupper(static_cast<uint8_t>(*p)));
        const uint32_t top = h & 0xF0000000u;
        h ^= top >> 24;
        h &= ~top;
    }
    return static_cast<int>(h % 0xFE8F + 0x170);
}
// A handle can be reused by a new ped: give a bone back only while the ped is still there
bool pedExists(Game& g, Entity e) {
    uint64_t c[2] = {e.a, e.b}, r[4] = {};
    std::string why;
    return e.valid() && g.native(0xD1F0E9882BD42914ull, c, 2, r, &why) && (r[0] & 0xFF) != 0;  // DOES_ENTITY_EXIST
}
int vhBoneRotation(lua_State* L) {
    const Entity ped = checkEntity(L, 1);
    const int tag = boneArg(L, 2);
    const float x = static_cast<float>(luaL_checknumber(L, 3)), y = static_cast<float>(luaL_checknumber(L, 4)),
                z = static_cast<float>(luaL_checknumber(L, 5));
    const int r = gameOf(L).boneSet(ped, tag, x, y, z);
    if (r < 0) return lua_pushnil(L), lua_pushliteral(L, "needs a newer ViceHook"), 2;
    auto& mine = modOf(L).bones;
    if (r && std::none_of(mine.begin(), mine.end(), [&](const Mod::Bone& b) { return b.ped == ped && b.tag == tag; }))
        mine.push_back({ped, tag});
    return lua_pushboolean(L, r), 1;
}
int vhBoneRotationClear(lua_State* L) {  // one of the mod's own, or with no bone all of its own on that ped
    const Entity ped = checkEntity(L, 1);
    const bool all = lua_isnoneornil(L, 2);
    const int tag = all ? 0 : boneArg(L, 2);
    auto& g = gameOf(L);
    auto& mine = modOf(L).bones;
    bool any = false;
    for (auto it = mine.begin(); it != mine.end();) {
        if (it->ped != ped || (!all && it->tag != tag)) { ++it; continue; }
        if (pedExists(g, ped)) g.boneClear(ped, it->tag);
        it = mine.erase(it), any = true;
    }
    return lua_pushboolean(L, any), 1;
}

// vh.vehicle_plate and vh.vehicle_plate_set (W23). The game draws a plate once, about a second after the car is made,
// so a set only works right after vh.spawn_vehicle: on a plate that is drawn it returns false and the plate stays
int vhVehiclePlate(lua_State* L) {
    std::string text;
    const int r = gameOf(L).plateGet(checkEntity(L, 1), &text);
    if (r < 0) return lua_pushnil(L), lua_pushliteral(L, "needs a newer ViceHook"), 2;
    if (!r) return lua_pushnil(L), lua_pushliteral(L, "no plate yet"), 2;
    return lua_pushlstring(L, text.data(), text.size()), 1;
}
int vhVehiclePlateSet(lua_State* L) {
    const Entity v = checkEntity(L, 1);
    size_t n;
    const char* s = luaL_checklstring(L, 2, &n);
    const std::string text(s, n);
    const int r = text.find('\0') == std::string::npos ? gameOf(L).plateSet(v, text) : 0;  // a NUL would cut the text short
    if (r < 0) return lua_pushnil(L), lua_pushliteral(L, "needs a newer ViceHook"), 2;
    return lua_pushboolean(L, r), 1;
}

// vh.paint_nearest(slot, rgb) and vh.vehicle_paint_nearest(vehicle, slot, rgb) (W28): the paint part of Paint SLOT (1 to 5) whose colour is nearest
// to RGB (a number 0xRRGGBB, or "#rrggbb"), and with a vehicle put on it. part, the colour it stands for and how far it is (CIE76 delta E).
uint32_t rgbArg(lua_State* L, int i) {
    if (lua_type(L, i) == LUA_TNUMBER) {
        const lua_Integer n = luaL_checkinteger(L, i);
        if (n < 0 || n > 0xFFFFFF) luaL_argerror(L, i, "a colour is 0xRRGGBB, 0 to 0xFFFFFF");
        return static_cast<uint32_t>(n);
    }
    const char* s = luaL_checkstring(L, i);
    if (*s == '#') s++;
    char* end = nullptr;
    const unsigned long v = strtoul(s, &end, 16);
    if (strlen(s) != 6 || *end) luaL_argerror(L, i, "a colour is a number 0xRRGGBB or a string \"#rrggbb\"");
    return static_cast<uint32_t>(v);
}
int paintNearestLua(lua_State* L, bool apply) {
    const int at = apply ? 2 : 1;
    const Entity v = apply ? checkEntity(L, 1) : Entity{};
    const lua_Integer slot = luaL_checkinteger(L, at);
    const uint32_t rgb = rgbArg(L, at + 1);
    if (slot < 1 || slot > 5) return lua_pushnil(L), lua_pushliteral(L, "slot is 1 to 5 (Paint 1 to Paint 5)"), 2;
    Game::PaintPick pick;
    const int r = gameOf(L).paintNearest(apply, v, static_cast<int>(slot), rgb, &pick);
    if (r < 0) return lua_pushnil(L), lua_pushliteral(L, "needs a newer ViceHook"), 2;
    if (!r) return lua_pushnil(L), lua_pushstring(L, apply ? "the game would not put that part on this vehicle" : "no colour found"), 2;
    lua_pushinteger(L, pick.part), lua_pushinteger(L, pick.colour), lua_pushnumber(L, pick.distance);
    return 3;
}
int vhPaintNearest(lua_State* L) { return paintNearestLua(L, false); }
int vhVehiclePaintNearest(lua_State* L) { return paintNearestLua(L, true); }

// vh.thumb (W19): a picture of a vehicle or a weapon from the game's files, for vh.draw.image. The export checks the size
int vhThumb(lua_State* L) {
    const char* kind = luaL_checkstring(L, 1);
    const char* key = luaL_checkstring(L, 2);
    const lua_Integer asked = luaL_optinteger(L, 3, 256);
    const int size = asked < INT_MIN || asked > INT_MAX ? -1 : static_cast<int>(asked);  // out of int range: -1, which the export refuses
    std::string why;
    const int id = gameOf(L).thumb(kind, key, size, &why);
    if (id >= 0) return lua_pushinteger(L, id), 1;
    lua_pushnil(L);
    lua_pushstring(L, id == -2 ? "pending" : id == -3 ? "needs a newer ViceHook" : why.c_str());
    return 2;
}

// vh.input_claim, vh.input_release and vh.input_claims (B26): keys a mod uses, as virtual-key codes held together
// ({0x12, 0x50} is Alt+P), so ViceHook can say when another mod or the runner has the same ones
int vhInputClaim(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    std::vector<int> keys;
    for (lua_Integer i = 1; i <= 3; i++) {
        if (lua_rawgeti(L, 1, i) == LUA_TNIL) { lua_pop(L, 1); break; }
        keys.push_back(static_cast<int>(luaL_checkinteger(L, -1)));
        lua_pop(L, 1);
    }
    Mod& m = modOf(L);
    const int id = keys.empty() ? 0 : gameOf(L).inputClaim(m.name.empty() ? m.folder : m.name, keys, luaL_optstring(L, 2, ""));
    if (!id) return lua_pushnil(L), lua_pushstring(L, "keys are 1 to 3 virtual-key codes, 1 to 254"), 2;
    m.keyClaims.push_back(id);
    std::string with;
    gameOf(L).inputConflicts(id, &with);
    lua_pushinteger(L, id);
    lua_pushstring(L, with.c_str());
    return 2;
}
int vhInputRelease(lua_State* L) {  // only the mod's own
    const int id = static_cast<int>(luaL_checkinteger(L, 1));
    auto& mine = modOf(L).keyClaims;
    const auto it = std::find(mine.begin(), mine.end(), id);
    if (it == mine.end()) return lua_pushboolean(L, false), 1;
    mine.erase(it);
    gameOf(L).inputRelease(id);
    return lua_pushboolean(L, true), 1;
}
int vhInputClaims(lua_State* L) { return lua_pushstring(L, gameOf(L).inputClaimsText().c_str()), 1; }

// vh.item_count and vh.item_award (W5): an item or an award by name (hashed with vh.joaat) or its hash
uint32_t itemArg(lua_State* L, int i) { return hashArg(L, i); }
int vhItemCount(lua_State* L) {
    const int n = gameOf(L).itemCount(checkEntity(L, 1), itemArg(L, 2));
    return n < 0 ? (lua_pushnil(L), 1) : (lua_pushinteger(L, n), 1);
}
int vhItemAward(lua_State* L) {  // stays with the save: nothing to give back on reload
    const uint32_t tx = gameOf(L).itemAward(itemArg(L, 1));
    return tx ? (lua_pushinteger(L, tx), 1) : (lua_pushnil(L), 1);
}

// vh.shop_* (W4): a shop's (item, category) pairs. A mod records only the pairs it really changed, and undoing puts back
// only those that are still as it left them, so a pair another mod changed since is left alone.
bool shopHas(const std::vector<uint32_t>& list, uint32_t item, uint32_t category) {
    for (size_t i = 0; i + 1 < list.size(); i += 2)
        if (list[i] == item && (!category || list[i + 1] == category)) return true;
    return false;
}
bool undoShop(Game& g, Mod& m) {
    const bool any = !m.shopChanges.empty();
    std::vector<uint32_t> list;
    for (auto it = m.shopChanges.rbegin(); it != m.shopChanges.rend(); ++it) {
        if (g.shopItems(it->shop, &list) < 0) continue;
        const bool there = shopHas(list, it->item, it->category);
        if (it->added && there) g.shopRemove(it->shop, it->item, it->category);
        else if (!it->added && !there) g.shopAdd(it->shop, it->item, it->category);
    }
    m.shopChanges.clear();
    return any;
}
int vhShopItems(lua_State* L) {
    std::vector<uint32_t> list;
    if (gameOf(L).shopItems(hashArg(L, 1), &list) < 0) return lua_pushnil(L), 1;
    lua_createtable(L, static_cast<int>(list.size() / 2), 0);
    for (size_t i = 0; i + 1 < list.size(); i += 2) {
        lua_createtable(L, 0, 2);
        lua_pushinteger(L, list[i]), lua_setfield(L, -2, "item");
        lua_pushinteger(L, list[i + 1]), lua_setfield(L, -2, "category");
        lua_rawseti(L, -2, static_cast<int>(i / 2 + 1));
    }
    return 1;
}
int vhShopItemAdd(lua_State* L) {
    const uint32_t shop = hashArg(L, 1), item = hashArg(L, 2), category = hashArg(L, 3);
    Game& g = gameOf(L);
    Mod& m = modOf(L);
    std::vector<uint32_t> list;
    if (g.shopItems(shop, &list) < 0) return lua_pushboolean(L, false), 1;
    if (shopHas(list, item, category)) return lua_pushboolean(L, true), 1;  // there already: nothing of ours to undo
    if (!g.shopAdd(shop, item, category)) return lua_pushboolean(L, false), 1;
    auto& ch = m.shopChanges;
    const auto mine = std::find_if(ch.begin(), ch.end(), [&](const Mod::ShopChange& c) {
        return !c.added && c.shop == shop && c.item == item && c.category == category;
    });
    if (mine != ch.end()) ch.erase(mine);  // this mod had taken it out: back as it was
    else ch.push_back({shop, item, category, true});
    return lua_pushboolean(L, true), 1;
}
int vhShopItemRemove(lua_State* L) {
    const uint32_t shop = hashArg(L, 1), item = hashArg(L, 2), category = lua_isnoneornil(L, 3) ? 0 : hashArg(L, 3);
    Game& g = gameOf(L);
    Mod& m = modOf(L);
    std::vector<uint32_t> list;
    if (g.shopItems(shop, &list) < 0 || !shopHas(list, item, category)) return lua_pushboolean(L, false), 1;
    if (!g.shopRemove(shop, item, category)) return lua_pushboolean(L, false), 1;
    auto& ch = m.shopChanges;
    for (size_t i = 0; i + 1 < list.size(); i += 2) {
        if (list[i] != item || (category && list[i + 1] != category)) continue;
        const uint32_t cat = list[i + 1];
        const auto mine = std::find_if(ch.begin(), ch.end(), [&](const Mod::ShopChange& c) {
            return c.added && c.shop == shop && c.item == item && c.category == cat;
        });
        if (mine != ch.end()) ch.erase(mine);  // one this mod added: gone, nothing to undo
        else ch.push_back({shop, item, cat, false});
    }
    return lua_pushboolean(L, true), 1;
}
int vhShopClear(lua_State* L) { return lua_pushboolean(L, undoShop(gameOf(L), modOf(L))), 1; }

// vh.picture_dictionary and the picture swaps (W12). A map sprite is its blip_ name (hashed) or hash; a UI picture is its
// name or its name64 key. A mod gives back only what it swapped, and only while it is the one who swapped it last.
uint64_t pictureKeyArg(lua_State* L, int i) {
    const uint64_t k = lua_type(L, i) == LUA_TNUMBER ? static_cast<uint64_t>(luaL_checkinteger(L, i)) : vm::name64(luaL_checkstring(L, i));
    luaL_argcheck(L, k != 0, i, "a picture key (0 is every picture)");
    return k;
}
uint32_t spriteArg(lua_State* L, int i) {
    const uint32_t s = hashArg(L, i);
    luaL_argcheck(L, s != 0, i, "a sprite (0 is every sprite)");
    return s;
}
void noteSwap(Mod& m, bool ui, uint64_t key) {
    m.host->swapOwners()[{ui, key}] = &m;
    for (const auto& s : m.swaps)
        if (s.ui == ui && s.key == key) return;
    m.swaps.push_back({ui, key});
}
// Gives back one picture the mod swapped. False for one it didn't swap, and for one another mod swapped since: that
// one is theirs now, and the game is left alone.
bool giveBack(Game& g, Mod& m, bool ui, uint64_t key) {
    const auto it = std::find_if(m.swaps.begin(), m.swaps.end(), [&](const Mod::Swap& s) { return s.ui == ui && s.key == key; });
    if (it == m.swaps.end()) return false;
    m.swaps.erase(it);
    auto& owners = m.host->swapOwners();
    const auto o = owners.find({ui, key});
    if (o == owners.end() || o->second != &m) return false;
    owners.erase(o);
    if (ui) g.uiPictureRestore(key);
    else g.mapSpriteRestore(static_cast<uint32_t>(key));
    return true;
}
bool giveBackKind(Game& g, Mod& m, int kind) {  // KIND 0 the map sprites, 1 the UI pictures, -1 both
    bool any = false;
    const auto list = m.swaps;
    for (const auto& s : list)
        if (kind < 0 || s.ui == (kind == 1)) any = giveBack(g, m, s.ui, s.key) || any;
    return any;
}
int vhPictureDictionary(lua_State* L) {
    const int st = gameOf(L).pictureDictionaryLoad(luaL_checkstring(L, 1));
    if (st == 1) return lua_pushboolean(L, true), 1;
    return lua_pushnil(L), lua_pushstring(L, st == 0 ? "loading" : st == -1 ? "no such dictionary" : "needs a newer ViceHook"), 2;
}
int vhMapSprite(lua_State* L) {
    const int64_t s = gameOf(L).mapSpriteAdd(luaL_checkstring(L, 1), luaL_checkstring(L, 2));
    if (s < 0) return lua_pushnil(L), lua_pushliteral(L, "needs a newer ViceHook"), 2;
    if (!s) return lua_pushnil(L), lua_pushliteral(L, "the dictionary isn't loaded yet, or has no such picture"), 2;
    noteSwap(modOf(L), false, static_cast<uint64_t>(s));
    return lua_pushinteger(L, s), 1;
}
int vhMapSpriteSwap(lua_State* L) {
    const uint32_t sprite = spriteArg(L, 1);
    const int r = gameOf(L).mapSpriteSwap(sprite, luaL_checkstring(L, 2), luaL_checkstring(L, 3));
    if (r < 0) return lua_pushnil(L), lua_pushliteral(L, "needs a newer ViceHook"), 2;
    if (r) noteSwap(modOf(L), false, sprite);
    return lua_pushboolean(L, r), 1;
}
int vhMapSpriteRestore(lua_State* L) {  // one sprite of the mod's own, or with none all of its own
    if (lua_isnoneornil(L, 1)) return lua_pushboolean(L, giveBackKind(gameOf(L), modOf(L), 0)), 1;
    const uint32_t sprite = spriteArg(L, 1);
    return lua_pushboolean(L, giveBack(gameOf(L), modOf(L), false, sprite)), 1;
}
// One UI store picture answered with a picture of the mod's: KEY's swap, the dictionary and texture in arguments DICT and TEX. Shared by
// vh.ui_picture_swap and vh.phone.wallpaper_set, so a mod's close, reload or turn-off gives either back by the same rule.
int uiPictureSwapKey(lua_State* L, uint64_t key, int dict, int tex) {
    const int r = gameOf(L).uiPictureSwap(key, luaL_checkstring(L, dict), luaL_checkstring(L, tex));
    if (r < 0) return lua_pushnil(L), lua_pushliteral(L, "needs a newer ViceHook"), 2;
    if (r) noteSwap(modOf(L), true, key);
    return lua_pushboolean(L, r), 1;
}
int vhUiPictureSwap(lua_State* L) { return uiPictureSwapKey(L, pictureKeyArg(L, 1), 2, 3); }
// The phone's wallpaper is the UI store picture with this key (build 1.0.2.1). Found by swapping each of the three pictures the home screen asks
// for once that are no tile's icon and looking at the phone (homePC l2pw-0bfacbb, 2026-12-20): c58e8a5d46542b25 changed the wallpaper,
// 6f2f359f5d2f6df1 is the Reminders widget's icon. A game build that renames it is one edit here.
constexpr uint64_t kPhoneWallpaperKey = 0xC58E8A5D46542B25ull;
int vhPhoneWallpaperSet(lua_State* L) { return uiPictureSwapKey(L, kPhoneWallpaperKey, 1, 2); }
int vhPhoneWallpaperRestore(lua_State* L) {
    return lua_pushboolean(L, giveBack(gameOf(L), modOf(L), true, kPhoneWallpaperKey)), 1;
}
int vhUiPictureRestore(lua_State* L) {
    if (lua_isnoneornil(L, 1)) return lua_pushboolean(L, giveBackKind(gameOf(L), modOf(L), 1)), 1;
    return lua_pushboolean(L, giveBack(gameOf(L), modOf(L), true, pictureKeyArg(L, 1))), 1;
}

// vh.stream_files (W15): a page of the loose streamed files the mod loader registered, at most 256 a call
int vhStreamFiles(lua_State* L) {
    uint32_t type = 0;
    if (lua_isinteger(L, 1)) type = static_cast<uint32_t>(lua_tointeger(L, 1));
    else if (!lua_isnoneornil(L, 1)) {
        const char* t = luaL_checkstring(L, 1);
        if (strcmp(t, "clip_dictionary")) luaL_error(L, "stream file type \"%s\": \"clip_dictionary\", a number, or nil for every type", t);
        type = VH_STREAM_CLIP_DICTIONARY;
    }
    const lua_Integer from = luaL_optinteger(L, 2, 1), count = luaL_optinteger(L, 3, 256);
    if (from < 1 || count < 1 || count > 256) luaL_error(L, "vh.stream_files: from 1 up, count 1 to 256");
    Game& g = gameOf(L);
    const int total = g.streamFiles(type, nullptr, 0);
    if (total < 0) return lua_pushnil(L), 1;
    // shortcut: streamFiles has no offset, so a late page copies every entry before it; use one if the export gets it
    const lua_Integer last = std::min<lua_Integer>(total, from + count - 1);
    std::vector<VhStreamFile> files(last >= from ? static_cast<size_t>(last) : 0);
    const int got = files.empty() ? 0 : g.streamFiles(type, files.data(), static_cast<int>(files.size()));
    lua_createtable(L, 0, 0);
    for (lua_Integer i = from; i <= last && i <= got; i++) {
        const VhStreamFile& f = files[static_cast<size_t>(i - 1)];
        lua_createtable(L, 0, 7);
        lua_pushlstring(L, f.name, strnlen(f.name, sizeof(f.name))), lua_setfield(L, -2, "name");
        lua_pushinteger(L, f.hash), lua_setfield(L, -2, "hash");
        lua_pushinteger(L, f.type), lua_setfield(L, -2, "type");
        lua_pushinteger(L, static_cast<lua_Integer>(f.key)), lua_setfield(L, -2, "key");
        lua_pushinteger(L, f.index), lua_setfield(L, -2, "index");
        lua_pushboolean(L, f.flags & 1), lua_setfield(L, -2, "replaced");
        lua_pushboolean(L, (f.flags & 2) != 0), lua_setfield(L, -2, "added");
        lua_rawseti(L, -2, static_cast<int>(i - from + 1));
    }
    lua_pushinteger(L, total);
    return 2;
}

// vh.game_atlas (W13): the game's font glyphs and button icons as one picture, for vh.draw.image_part
void pushPlace(lua_State* L, const VhAtlasPlace& p) {
    lua_createtable(L, 0, 7);
    lua_pushinteger(L, p.x), lua_setfield(L, -2, "x");
    lua_pushinteger(L, p.y), lua_setfield(L, -2, "y");
    lua_pushinteger(L, p.w), lua_setfield(L, -2, "w");
    lua_pushinteger(L, p.h), lua_setfield(L, -2, "h");
    lua_pushnumber(L, p.originX), lua_setfield(L, -2, "origin_x");
    lua_pushnumber(L, p.originY), lua_setfield(L, -2, "origin_y");
    lua_pushnumber(L, p.advance), lua_setfield(L, -2, "advance");
}
// The atlas table: its picture, size and fonts, the icons when it has them; FONT and SIZE when it's not the default one,
// so vh.game_atlas_glyph and _icon know which atlas a table is. gameAtlasFont's ascent and descent are pixels at the
// default atlas' 32 px to the em (W13), so they're scaled to EM.
int pushAtlas(lua_State* L, int st, const std::string& why, int tex, int w, int h, float em, bool icons, const char* font, int size,
              bool sdf = false, float spread = 0) {
    Game& g = gameOf(L);
    if (st == 0) return lua_pushnil(L), lua_pushliteral(L, "making"), 2;
    if (st < 0) return lua_pushnil(L), lua_pushstring(L, why.empty() ? "failed" : why.c_str()), 2;
    lua_createtable(L, 0, 8);
    if (font) {
        lua_pushstring(L, font), lua_setfield(L, -2, "font");
        if (!sdf) lua_pushinteger(L, size), lua_setfield(L, -2, "size");
    }
    if (sdf) {
        lua_pushboolean(L, 1), lua_setfield(L, -2, "sdf");
        lua_pushnumber(L, spread), lua_setfield(L, -2, "spread");
    }
    lua_pushinteger(L, tex), lua_setfield(L, -2, "texture");
    lua_pushinteger(L, w), lua_setfield(L, -2, "width");
    lua_pushinteger(L, h), lua_setfield(L, -2, "height");
    lua_pushnumber(L, em), lua_setfield(L, -2, "em");
    lua_newtable(L);
    std::string name;
    float ascent = 0, descent = 0;
    for (int i = 0; i < 256 && g.atlasFont(i, &name, &ascent, &descent); i++) {
        lua_createtable(L, 0, 3);
        lua_pushstring(L, name.c_str()), lua_setfield(L, -2, "name");
        lua_pushnumber(L, font ? ascent * em / 32 : ascent), lua_setfield(L, -2, "ascent");
        lua_pushnumber(L, font ? descent * em / 32 : descent), lua_setfield(L, -2, "descent");
        lua_rawseti(L, -2, i + 1);
    }
    lua_setfield(L, -2, "fonts");
    lua_newtable(L);
    for (int i = 0; icons && i < 1024 && g.atlasIconName(i, &name); i++) lua_pushstring(L, name.c_str()), lua_rawseti(L, -2, i + 1);
    lua_setfield(L, -2, "icons");
    return 1;
}
int vhGameAtlas(lua_State* L) {  // (): the default atlas; (font, size): W16's at SIZE px to the em, font nil or "" for every font
    Game& g = gameOf(L);
    int tex = 0, w = 0, h = 0;
    if (lua_isnoneornil(L, 1) && lua_isnoneornil(L, 2)) {
        float em = 0;
        const int st = g.atlas(&tex, &w, &h, &em);
        return pushAtlas(L, st, st < 0 ? g.atlasError() : "", tex, w, h, em, true, nullptr, 0);
    }
    const std::string font = luaL_optstring(L, 1, "");
    const lua_Integer size = luaL_checkinteger(L, 2);
    luaL_argcheck(L, size >= 8 && size <= 512, 2, "a size of 8 to 512 px to the em");
    const float em = static_cast<float>(size);
    const int st = g.atlasAt(font, em, &tex, &w, &h);
    return pushAtlas(L, st, st < 0 ? g.atlasAtError(font, em) : "", tex, w, h, em, font.empty(), font.c_str(), static_cast<int>(size));
}
// Which atlas a table from vh.game_atlas or vh.game_atlas_sdf is: the default one (no font), one at SIZE (font and size),
// or a distance field one (sdf = true and font, no size). Anything else is an error.
struct AtlasRef { std::string font; int size = 0; bool sdf = false; };
AtlasRef atlasArg(lua_State* L, int i) {
    AtlasRef r;
    if (lua_isnoneornil(L, i)) return r;
    luaL_checktype(L, i, LUA_TTABLE);
    const bool hasTexture = lua_getfield(L, i, "texture") == LUA_TNUMBER;
    const int fontType = lua_getfield(L, i, "font"), sizeType = lua_getfield(L, i, "size"), sdfType = lua_getfield(L, i, "sdf");
    const bool sdf = sdfType == LUA_TBOOLEAN && lua_toboolean(L, -1);
    bool good = hasTexture && (sdf || sdfType == LUA_TNIL);  // sdf = false or 5 is not an atlas
    if (sdf) good = good && fontType == LUA_TSTRING && sizeType == LUA_TNIL;
    else good = good && (fontType == LUA_TNIL) == (sizeType == LUA_TNIL) && (fontType == LUA_TNIL || (fontType == LUA_TSTRING && lua_isinteger(L, -2)));
    if (!good) luaL_argerror(L, i, "an atlas from vh.game_atlas or vh.game_atlas_sdf");
    if (fontType != LUA_TNIL) r.font = lua_tostring(L, -3);
    if (sizeType != LUA_TNIL) {
        const lua_Integer size = lua_tointeger(L, -2);
        luaL_argcheck(L, size >= 8 && size <= 512, i, "a size of 8 to 512 px to the em");  // a hand-made table too
        r.size = static_cast<int>(size);
    }
    r.sdf = sdf;
    lua_pop(L, 4);
    return r;
}
int vhGameAtlasSdf(lua_State* L) {  // (font): W17's distance field atlas, every font at 32 px or one alone at 48; draw it with image_part_sdf
    Game& g = gameOf(L);
    const std::string font = luaL_optstring(L, 1, "");
    int tex = 0, w = 0, h = 0;
    float em = 0, spread = 0;
    const int st = g.atlasSdf(font, &tex, &w, &h, &em, &spread);
    return pushAtlas(L, st, st < 0 ? g.atlasSdfError(font) : "", tex, w, h, em, false, font.c_str(), 0, true, spread);
}
int vhGameAtlasGlyph(lua_State* L) {  // a character as a number, or a string's first (UTF-8) character
    const char* font = luaL_checkstring(L, 1);
    uint32_t code;
    if (lua_type(L, 2) == LUA_TNUMBER) code = static_cast<uint32_t>(luaL_checkinteger(L, 2));  // 65.0 too; 65.5 is an error
    else {
        size_t n = 0;
        const auto* s = reinterpret_cast<const unsigned char*>(luaL_checklstring(L, 2, &n));
        if (!n) return luaL_error(L, "vh.game_atlas_glyph: a character or its code");
        if ((s[0] >= 0x80 && s[0] < 0xC0) || s[0] >= 0xF8) return lua_pushnil(L), 1;  // not the start of a UTF-8 character
        const int len = s[0] < 0x80 ? 1 : s[0] < 0xE0 ? 2 : s[0] < 0xF0 ? 3 : 4;
        code = len == 1 ? s[0] : s[0] & (0x3F >> (len - 1));
        for (int i = 1; i < len && i < static_cast<int>(n); i++) code = code << 6 | (s[i] & 0x3F);
    }
    const AtlasRef a = atlasArg(L, 3);
    VhAtlasPlace p{};
    const bool ok = a.sdf    ? gameOf(L).atlasSdfGlyph(a.font, font, code, &p)
                    : a.size ? gameOf(L).atlasAtGlyph(a.font, static_cast<float>(a.size), font, code, &p)
                             : gameOf(L).atlasGlyph(font, code, &p);
    if (!ok) return lua_pushnil(L), 1;
    return pushPlace(L, p), 1;
}
int vhGameAtlasIcon(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    const AtlasRef a = atlasArg(L, 2);
    VhAtlasPlace p{};
    if (a.sdf || !a.font.empty()) return lua_pushnil(L), 1;  // a distance field atlas or one font alone: no icons
    const bool ok = a.size ? gameOf(L).atlasAtIcon(static_cast<float>(a.size), name, &p) : gameOf(L).atlasIcon(name, &p);
    if (!ok) return lua_pushnil(L), 1;
    return pushPlace(L, p), 1;
}

// vh.anim: a clip of an animation dictionary, as ViceMenu's Animations > Clips plays it. Names hash with vh.joaat.
uint64_t animKey(lua_State* L, int i) {
    const uint32_t k = lua_isinteger(L, i) ? static_cast<uint32_t>(lua_tointeger(L, i)) : joaat(luaL_checkstring(L, i));
    return k;  // an int32 argument: the low 4 bytes of the cell
}
// Calls native NAME (natives.h's) with CELLS; false when the game hasn't it. RET: its first result cell.
bool callNative(lua_State* L, const char* name, std::vector<uint64_t> cells, uint64_t* ret = nullptr) {
    const LuaNative* n = findNative(name);
    uint64_t r[4] = {};
    std::string why;
    const bool ok = n && gameOf(L).native(n->id, cells.data(), static_cast<int>(cells.size()), r, &why);
    if (ret) *ret = r[0];
    return ok;
}
bool dictLoaded(lua_State* L, uint64_t d) {
    uint64_t r = 0;
    return callNative(L, "STREAMING::HAS_ANIM_DICT_LOADED", {d}, &r) && static_cast<uint32_t>(r) != 0;
}
int animExists(lua_State* L) {
    uint64_t r = 0;
    return lua_pushboolean(L, callNative(L, "STREAMING::DOES_ANIM_DICT_EXIST", {animKey(L, 1)}, &r) && static_cast<uint32_t>(r)), 1;
}
int animRequest(lua_State* L) {  // asks the game to load it: true once it has
    const uint64_t d = animKey(L, 1);
    callNative(L, "STREAMING::REQUEST_ANIM_DICT", {d});
    return lua_pushboolean(L, dictLoaded(L, d)), 1;
}
int animLoaded(lua_State* L) { return lua_pushboolean(L, dictLoaded(L, animKey(L, 1))), 1; }
int animRelease(lua_State* L) { return lua_pushboolean(L, callNative(L, "STREAMING::REMOVE_ANIM_DICT", {animKey(L, 1)})), 1; }
// vh.anim.play(ped, dict, clip, {loop, blend_in, blend_out, duration}) -> true, or false and why. The dictionary is
// asked for; until it has loaded, false and "loading" (call it again in a later frame).
int animPlay(lua_State* L) {
    const Entity e = checkEntity(L, 1);
    const uint64_t d = animKey(L, 2), c = animKey(L, 3);
    bool loop = false;
    float in = 0.125f, out = 0.125f;
    int32_t ms = -1;
    if (!lua_isnoneornil(L, 4)) {
        luaL_checktype(L, 4, LUA_TTABLE);
        lua_getfield(L, 4, "loop"), loop = lua_toboolean(L, -1), lua_pop(L, 1);
        if (lua_getfield(L, 4, "blend_in") != LUA_TNIL) in = static_cast<float>(luaL_checknumber(L, -1));
        if (lua_getfield(L, 4, "blend_out") != LUA_TNIL) out = static_cast<float>(luaL_checknumber(L, -1));
        if (lua_getfield(L, 4, "duration") != LUA_TNIL) ms = static_cast<int32_t>(luaL_checkinteger(L, -1));
        lua_pop(L, 3);
    }
    callNative(L, "STREAMING::REQUEST_ANIM_DICT", {d});
    if (!dictLoaded(L, d)) return lua_pushboolean(L, 0), lua_pushstring(L, "loading"), 2;
    // The native reads this block from +8 (ViceMenu's playClip, from the native's handler): dictionary, clip, rate,
    // blends, duration, flags {loop, 1, 0x8000} and -1.
    alignas(16) uint8_t b[0x100] = {};
    auto put = [&](int at, const void* v, size_t n) { memcpy(b + 8 + at, v, n); };
    const uint32_t ids[] = {static_cast<uint32_t>(d), static_cast<uint32_t>(c)};
    const float one = 1.f, minusOne = -1.f;
    const uint64_t flags[] = {loop ? 1u : 0u, 1, 0x8000};
    put(0, ids, 8), put(12, &one, 4), put(16, &one, 4), put(24, &in, 4), put(28, &out, 4), put(32, &ms, 4);
    put(48, flags, 24), put(72, &minusOne, 4);
    if (!callNative(L, "TASK::CLEAR_PED_TASKS", {e.a, e.b, 1, 0}) ||
        !callNative(L, "TASK::PLAY_ENTITY_SCRIPTED_ANIM", {e.a, e.b, reinterpret_cast<uint64_t>(b)}))
        return lua_pushboolean(L, 0), lua_pushstring(L, "not in this game"), 2;
    return lua_pushboolean(L, 1), 1;
}
int animStop(lua_State* L) {  // with no dictionary: every task of the ped
    const Entity e = checkEntity(L, 1);
    if (lua_isnoneornil(L, 2)) return lua_pushboolean(L, callNative(L, "TASK::CLEAR_PED_TASKS", {e.a, e.b, 1, 0})), 1;
    float blend = static_cast<float>(luaL_optnumber(L, 4, 1));
    uint64_t f = 0;
    memcpy(&f, &blend, 4);
    return lua_pushboolean(L, callNative(L, "TASK::STOP_ANIM_TASK", {e.a, e.b, animKey(L, 2), animKey(L, 3), f})), 1;
}
int animPlaying(lua_State* L) {
    const Entity e = checkEntity(L, 1);
    uint64_t r = 0;
    return lua_pushboolean(L, callNative(L, "ENTITY::IS_ENTITY_PLAYING_ANIM", {e.a, e.b, animKey(L, 2), animKey(L, 3), 3}, &r) &&
                                  static_cast<uint32_t>(r) != 0), 1;
}

// Only text chunks: Lua bytecode can break out of the sandbox.
#include "vh_lua.h"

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
        {"session", vhSession},       {"text_width", vhTextWidth}, {"texture", vhTexture},
        {"key_down", vhKeyDown},      {"key_pressed", vhKeyPressed}, {"on_key", vhOnKey},
        {"pad", vhPad},               {"mouse", vhMouse},         {"block_input", vhBlockInput},
        {"after", vhAfter},           {"every", vhEvery},         {"cancel", vhCancel},
        {"wait", vhWait},             {"game_time", vhGameTime},
        {"on", vhOn},                 {"off", vhOff},             {"emit", vhEmit},
        {"import", vhImport},         {"buffer", vhBuffer},       {"has", vhHas},
        {"joaat", vhJoaat},           {"model_hash", vhJoaat},
        {"keep", vhKeep},             {"kept", vhKept},
        {"marker_add", vhMarkerAdd},  {"marker_add_for", vhMarkerAddFor}, {"marker_move", vhMarkerMove},
        {"marker_remove", vhMarkerRemove}, {"marker_name", vhMarkerName}, {"marker_sprite", vhMarkerSprite},
        {"marker_colour", vhMarkerColour}, {"marker_scale", vhMarkerScale}, {"marker_info", vhMarkerInfo},
        {"phone_app_add", vhPhoneAdd}, {"phone_app_remove", vhPhoneRemove}, {"phone_app_shown", vhPhoneShown},
        {"flow_state", vhFlowState},  {"flow_active", vhFlowActive}, {"flow", vhFlow},
        {"hold_saves", vhHoldSaves},  {"autosave_running", vhAutosaveRunning},
        {"give_weapon", vhGiveWeapon}, {"mem_read", vhMemRead},  {"game_base", vhGameBase},
        {"perf", vhPerf},
        {"on_unload", vhOnUnload},    {"platform", vhPlatform},   {"stats", vhStats},
        {"imports", vhImports},       {"native_id", vhNativeId},  {"mem_string", vhMemString},
        {"cancel_all", vhCancelAll},  {"font", vhFont},           {"pixels", vhPixels},
        {"screen", vhScreen},         {"missions", vhMissions},
        {"text_label", vhTextLabel},  {"text_label_clear", vhTextLabelClear}, {"text_label_get", vhTextLabelGet},
        {"timecycle_var", vhTimecycleVar}, {"timecycle_var_set", vhTimecycleVarSet}, {"timecycle_var_clear", vhTimecycleVarClear},
        {"bone_rotation", vhBoneRotation}, {"bone_rotation_clear", vhBoneRotationClear},
        {"vehicle_plate", vhVehiclePlate}, {"vehicle_plate_set", vhVehiclePlateSet}, {"paint_nearest", vhPaintNearest}, {"vehicle_paint_nearest", vhVehiclePaintNearest}, {"thumb", vhThumb},
        {"picture_dictionary", vhPictureDictionary}, {"map_sprite", vhMapSprite}, {"map_sprite_swap", vhMapSpriteSwap},
        {"map_sprite_restore", vhMapSpriteRestore}, {"ui_picture_swap", vhUiPictureSwap}, {"ui_picture_restore", vhUiPictureRestore},
        {"item_count", vhItemCount},  {"item_award", vhItemAward},
        {"input_claim", vhInputClaim}, {"input_release", vhInputRelease}, {"input_claims", vhInputClaims},
        {"game_field", vhGameField}, {"game_field_set", vhGameFieldSet}, {"game_field_info", vhGameFieldInfo},
        {"shop_items", vhShopItems},  {"shop_item_add", vhShopItemAdd}, {"shop_item_remove", vhShopItemRemove},
        {"shop_clear", vhShopClear},  {"stream_files", vhStreamFiles},
        {"text_style", vhTextStyle}, {"entity_owner", vhEntityOwner}, {"entities_owned", vhEntitiesOwned}, {"input_owner", vhInputOwner}, {"input_owner_close", vhInputOwnerClose}, {"input_is_top", vhInputIsTop}, {"layer_begin", vhLayerBegin}, {"layer_end", vhLayerEnd}, {"layer_free", vhLayerFree}, {"game_atlas", vhGameAtlas}, {"game_atlas_sdf", vhGameAtlasSdf},  {"game_atlas_glyph", vhGameAtlasGlyph}, {"game_atlas_icon", vhGameAtlasIcon},
        {nullptr, nullptr}};
    luaL_newlib(L, vh);
    static const luaL_Reg draw[] = {{"rect", drawRectL}, {"line", drawLineL}, {"poly", drawPolyL},
                                    {"text", drawTextL}, {"image", drawImageL}, {"image_part", drawImagePartL}, {"image_part_sdf", drawImagePartSdfL}, {"clip", drawClipL},
                                    {"text_styled", drawTextStyledL}, {"game_text", drawGameTextL}, {"layer", drawLayerL}, {"blur", drawBlurL}, {"gradient", drawGradientL}, {nullptr, nullptr}};
    luaL_newlib(L, draw);
    lua_setfield(L, -2, "draw");
    static const luaL_Reg json[] = {{"encode", vhJsonEncode}, {"decode", vhJsonDecode}, {nullptr, nullptr}};
    luaL_newlib(L, json);
    lua_setfield(L, -2, "json");
    static const luaL_Reg store[] = {{"get", storeGet}, {"set", storeSet}, {"delete", storeDelete}, {"keys", storeKeys},
                                     {"clear", storeClear}, {nullptr, nullptr}};
    luaL_newlib(L, store);
    lua_setfield(L, -2, "store");
    static const luaL_Reg audio[] = {{"play", audioPlay}, {"play_at", audioPlayAt}, {"stop", audioStop},
                                     {"volume", audioVolume}, {"playing", audioPlayingL}, {"move", audioMoveL},
                                     {nullptr, nullptr}};
    luaL_newlib(L, audio);
    lua_setfield(L, -2, "audio");
    static const luaL_Reg hud[] = {{"objective", hudObjectiveL}, {"objective_clear", hudObjectiveClearL}, {"objective_text", hudObjectiveTextL},
                                   {"hint", hudHintL}, {"subtitle", hudSubtitleL}, {"tip", hudTipL}, {"toast", hudToastL},
                                   {"prompt", hudPromptL}, {"pressed", hudPressedL}, {"clear", hudClearL},
                                   {"choices", hudChoicesL}, {"chosen", hudChosenL}, {nullptr, nullptr}};
    luaL_newlib(L, hud);
    lua_setfield(L, -2, "hud");
    static const luaL_Reg anim[] = {{"exists", animExists}, {"request", animRequest}, {"loaded", animLoaded},
                                    {"release", animRelease}, {"play", animPlay},     {"stop", animStop},
                                    {"playing", animPlaying}, {nullptr, nullptr}};
    luaL_newlib(L, anim);
    lua_setfield(L, -2, "anim");
    static const luaL_Reg phone[] = {{"is_open", vhPhoneIsOpen}, {"show", vhPhoneShow}, {"hide", vhPhoneHide}, {"screen", vhPhoneScreen}, {"home_apps", vhPhoneHomeApps}, {"home_status", vhPhoneHomeStatus}, {"wallpaper_set", vhPhoneWallpaperSet}, {"wallpaper_restore", vhPhoneWallpaperRestore}, {"selected_app", vhPhoneSelectedApp}, {nullptr, nullptr}};
    luaL_newlib(L, phone);
    lua_setfield(L, -2, "phone");
    lua_newtable(L);  // vh.exports: assignments go to the mod's export list
    lua_createtable(L, 0, 2);
    lua_pushcfunction(L, exportsSet), lua_setfield(L, -2, "__newindex");
    lua_pushcfunction(L, exportsGet), lua_setfield(L, -2, "__index");
    lua_setmetatable(L, -2);
    lua_setfield(L, -2, "exports");
    lua_pushinteger(L, kApi);
    lua_setfield(L, -2, "api");
    static const luaL_Reg buffer[] = {{"i32", bufGet<int32_t>}, {"u32", bufGet<uint32_t>}, {"i64", bufGet<int64_t>},
                                      {"f32", bufGet<float>},   {"u8", bufGet<uint8_t>},   {"set_i32", bufSet<int32_t>},
                                      {"set_u32", bufSet<uint32_t>}, {"set_i64", bufSet<int64_t>}, {"set_f32", bufSet<float>},
                                      {"set_u8", bufSet<uint8_t>}, {"entity", bufEntity}, {"vector", bufVector},
                                      {"string", bufString},    {"size", bufSize},         {nullptr, nullptr}};
    luaL_newmetatable(L, kBuffer);
    luaL_newlib(L, buffer);
    lua_setfield(L, -2, "__index");
    lua_pop(L, 1);
    lua_createtable(L, 0, 4);
    lua_pushstring(L, m.folder.c_str()), lua_setfield(L, -2, "folder");
    lua_pushstring(L, m.name.c_str()), lua_setfield(L, -2, "name");
    lua_pushstring(L, m.version.c_str()), lua_setfield(L, -2, "version");
    lua_pushstring(L, m.author.c_str()), lua_setfield(L, -2, "author");
    lua_setfield(L, -2, "mod");
    lua_setglobal(L, "vh");
    lua_pushcfunction(L, vhRequire);
    lua_setglobal(L, "require");
    if (luaL_dostring(L, kSandbox) != LUA_OK) lua_pop(L, 1);  // our own text: it runs
    // The parts of vh written in Lua (menu/vh.lua): a function of vh that adds them to it
    if (luaL_loadbuffer(L, kVhLua, sizeof(kVhLua) - 1, "=vh.lua") == LUA_OK && lua_pcall(L, 0, 1, 0) == LUA_OK) {
        lua_getglobal(L, "vh");
        if (lua_pcall(L, 1, 0, 0) != LUA_OK) lua_pop(L, 1);
    } else {
        lua_pop(L, 1);
    }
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

void Host::unloading(Mod& m, const char* reason) {
    const std::vector<int> fns(m.unloadFns.rbegin(), m.unloadFns.rend());
    for (int fn : fns) {
        if (!m.on || !m.L) return;
        lua_rawgeti(m.L, LUA_REGISTRYINDEX, fn);
        lua_pushstring(m.L, reason);
        run(m, 1);
    }
}

void Host::close(const char* reason) {
    if (reason)
        for (auto& m : mods_) unloading(*m, reason);
    for (auto& m : mods_) {
        dropGameThings(*m);
        m->on = false;
        if (m->L) lua_close(m->L);
    }
    mods_.clear();
    askMod_ = openMod_ = openPage_ = -1;
    askNew_ = back_ = false;
}

Mod* Host::find(const std::string& folder) {
    for (auto& m : mods_)
        if (m->folder == folder) return m.get();
    return nullptr;
}

int Host::loadAll(const std::wstring& dir) {
    libDir_ = dir + L"\\lib";
    if (!mods_.empty() && game_.emit("mods_reloading", "{}") < 0) event("mods_reloading", "{}");
    close("reload");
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
    std::vector<std::wstring> mine;  // the folders with a main.lua
    for (auto& f : folders)
        if (GetFileAttributesW((dir + L"\\" + f + L"\\main.lua").c_str()) != INVALID_FILE_ATTRIBUTES) mine.push_back(f);
    std::vector<std::pair<std::wstring, const Builtin*>> list;
    for (auto& f : mine) list.push_back({f, nullptr});
    for (auto& b : builtins_) {
        const std::wstring f = wide(b.folder);
        if (std::none_of(mine.begin(), mine.end(), [&](const std::wstring& x) { return _wcsicmp(x.c_str(), f.c_str()) == 0; }))
            list.push_back({f, &b});
    }
    std::sort(list.begin(), list.end(), [](auto& a, auto& b) { return a.first < b.first; });
    int running = 0;
    for (auto& [f, b] : list) {
        auto m = std::make_unique<Mod>();
        m->folder = m->name = narrow(f);
        m->dir = dir + L"\\" + f;
        m->host = this;
        if (b) m->builtinManifest = b->manifest, m->builtinMain = b->main;
        m->stamp = luaStamp(m->dir);
        mods_.push_back(std::move(m));
        if (load(*mods_.back())) {
            running++;
            std::string json = "{\"mod\":";
            jsonString(json, mods_.back()->folder.data(), mods_.back()->folder.size());
            json += '}';
            if (game_.emit("mod_loaded", json) < 0) event("mod_loaded", json);
        }
    }
    char line[96];
    snprintf(line, sizeof(line), "Lua mods: %d of %d running", running, static_cast<int>(mods_.size()));
    game_.log(line);
    return running;
}

bool Host::load(Mod& m) {
    std::string text;
    if (m.builtin() ? (text = m.builtinManifest, true) : readAll(m.dir + L"\\manifest.ini", &text)) {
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
            else if (k == "min_api") m.minApi = atoi(v.c_str());
            else if (k == "repo") m.repo = v;
        }
    }
    if (std::any_of(off_.begin(), off_.end(), [&](const std::string& f) { return _stricmp(f.c_str(), m.folder.c_str()) == 0; })) {
        m.switchedOff = true;
        m.error = "switched off on the Mods page";
        return false;
    }
    if (!m.minVersion.empty() && parseVersion(m.minVersion) > game_.version()) {
        uint32_t v = game_.version();
        char have[16];
        snprintf(have, sizeof(have), "%u.%u.%u", v >> 16, (v >> 8) & 0xFF, v & 0xFF);
        fail(m, "needs ViceHook " + m.minVersion + " or newer (this is " + have + ")");
        return false;
    }
    if (m.minApi > kApi) {
        fail(m, "needs Lua API " + std::to_string(m.minApi) + " or newer (this ViceMenu has " + std::to_string(kApi) + ")");
        return false;
    }
    if (m.builtin()) text = m.builtinMain;
    else if (!readAll(m.dir + L"\\main.lua", &text)) {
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

double nowMs() {
    static LARGE_INTEGER freq = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return f; }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) * 1000.0 / static_cast<double>(freq.QuadPart);
}

bool Host::run(Mod& m, int nargs) {
    lua_State* L = m.L;
    int fn = lua_gettop(L) - nargs;
    lua_pushcfunction(L, traceback);
    lua_insert(L, fn);
    m.budget = kBudget;
    const double t0 = nowMs();
    int st = lua_pcall(L, nargs, 0, fn);
    if (m.recording) game_.layerEnd(), m.recording = false;  // vh.layer_begin with no vh.layer_end: ended here
    for (; m.clips > 0; --m.clips) m.maskClips ? game_.mask(nullptr, 0, 0) : game_.clipEnd();  // left open: ended here
    m.frameMs += nowMs() - t0;
    if (st != LUA_OK) {
        std::string why = lua_tostring(L, -1) ? lua_tostring(L, -1) : "error";
        lua_pop(L, 1);
        fail(m, why);
    }
    lua_remove(L, fn);
    return st == LUA_OK;
}

void Host::dropGameThings(Mod& m) {
    for (int id : m.markers) game_.markerRemove(id);
    for (uint32_t id : m.phoneApps) game_.phoneRemove(id);
    for (int id : m.sounds) game_.soundStop(id);
    for (int id : m.prompts) game_.hudClear(200, id);
    for (auto& c : m.choices)
        if (c.hint) game_.hudClear(7, c.hint);
    m.choices.clear();
    for (uint32_t id : m.labels) game_.labelClear(id);
    for (uint32_t var : m.timecycleVars) game_.timecycleVarClear(var);
    for (int id : m.keyClaims) game_.inputRelease(id);
    m.keyClaims.clear();
    if (phoneOwner_.first == &m) game_.phoneShow(0), phoneOwner_ = {nullptr, 0};  // off the phone before its layer is freed
    for (int id : m.layers) game_.layerFree(id);
    m.layers.clear();
    for (int id : m.inputOwners) game_.inputOwnerPop(id);
    m.inputOwners.clear();
    undoShop(game_, m);
    for (auto& b : m.bones)
        if (pedExists(game_, b.ped)) game_.boneClear(b.ped, b.tag);
    m.bones.clear();
    if (m.host) giveBackKind(game_, m, -1);
    m.prompts.clear();
    m.labels.clear();
    m.timecycleVars.clear();
    m.markers.clear();
    m.phoneApps.clear();
    m.sounds.clear();
}

void Host::fail(Mod& m, const std::string& why) {
    m.on = false;
    m.error = why;
    dropGameThings(m);
    if (m.trial) return;  // reloadMod says what happened
    m.frameFns.clear();
    m.keys.clear();
    m.keyFns.clear();
    m.timers.clear();
    m.eventSubs.clear();
    m.exports.clear();  // the Lua state stays until the next load; its functions are no longer offered
    m.waits.clear();  // their threads stay referenced until the state closes, as callbacks do
    m.pages.clear();  // the Lua state stays until the next load: a callback may still be on its stack
    dirty_ = true;
    game_.log("Lua mod " + m.folder + " turned off: " + why);
    std::string first = why.substr(0, why.find('\n'));
    game_.notify("Lua mod " + m.name + " turned off: " + first);
}

void Host::start(Mod& m, int fn) {
    lua_State* co = lua_newthread(m.L);
    const int ref = luaL_ref(m.L, LUA_REGISTRYINDEX);  // keeps the thread while it waits
    lua_rawgeti(co, LUA_REGISTRYINDEX, fn);
    m.threads.push_back(co);
    resume(m, co, ref);
}

void Host::resume(Mod& m, lua_State* co, int ref) {
    m.budget = kBudget;
    int results = 0;
    const double t0 = nowMs();
    const int st = lua_resume(co, m.L, 0, &results);
    m.frameMs += nowMs() - t0;
    if (st == LUA_YIELD) {
        // Only vh.wait yields to the host: a mod's own coroutine.yield here is the same as vh.wait(0).
        const lua_Integer ms = results ? lua_tointeger(co, -1) : 0;
        lua_pop(co, results);
        m.waits.push_back({co, ref, game_.ticks() + static_cast<uint64_t>(ms)});
        return;
    }
    m.threads.erase(std::remove(m.threads.begin(), m.threads.end(), co), m.threads.end());
    if (st != LUA_OK) {
        const char* msg = lua_tostring(co, -1);
        luaL_traceback(m.L, co, msg ? msg : "error", 0);
        std::string why = lua_tostring(m.L, -1);
        lua_pop(m.L, 1);
        luaL_unref(m.L, LUA_REGISTRYINDEX, ref);
        return fail(m, why);
    }
    luaL_unref(m.L, LUA_REGISTRYINDEX, ref);
}

void Host::key(int vk, bool down, bool quiet) {
    if (vk <= 0 || vk >= 256) return;
    if (down && !down_[vk]) pressed_[vk] = true;
    down_[vk] = down;
    if (!quiet && keyQueue_.size() < 256) keyQueue_.push_back({vk, down});
}

void Host::event(const std::string& name, const std::string& json) {
    if (eventQueue_.size() < 1024) eventQueue_.push_back({name, json});
}

bool Host::wantsEvent(const std::string& name) const {
    for (auto& mp : mods_)
        if (mp->on)
            for (auto& s : mp->eventSubs)
                if (s.name == "*" || s.name == name) return true;
    return false;
}

bool Host::reloadMod(size_t index) {
    if (index >= mods_.size()) return false;
    Mod& old = *mods_[index];
    auto fresh = std::make_unique<Mod>();
    fresh->folder = fresh->name = old.folder;
    fresh->dir = old.dir;
    fresh->host = this;
    fresh->stamp = luaStamp(old.dir);
    fresh->trial = old.on;
    // The old version's vh.on_unload runs before the new main.lua, so what it puts back can't undo what the new one
    // sets. An edit that doesn't even compile is found first and leaves the old version running untouched.
    if (old.on && !old.builtin()) {
        std::string text;
        lua_State* check = luaL_newstate();
        const bool parses = readAll(old.dir + L"\\main.lua", &text) &&
                            luaL_loadbufferx(check, text.data(), text.size(), ("@" + old.folder + "/main.lua").c_str(), "t") == LUA_OK;
        if (!parses) fresh->error = lua_tostring(check, -1) ? lua_tostring(check, -1) : "main.lua could not be read";
        lua_close(check);
        if (!parses) {
            old.stamp = fresh->stamp;
            game_.log("Lua mod " + old.folder + ": the edited files did not load, so the last good version keeps running: " +
                      fresh->error);
            game_.notify("Lua mod " + old.name + ": the edit did not load, the last good version keeps running: " + fresh->error);
            return false;
        }
        unloading(old, "reload");
    }
    const bool ok = load(*fresh);
    fresh->trial = false;
    if (!ok && old.on) {
        old.stamp = fresh->stamp;  // not tried again until the files change again
        game_.log("Lua mod " + old.folder + ": the edited files did not load, so the last good version keeps running: " +
                  fresh->error);
        game_.notify("Lua mod " + old.name + ": the edit did not load, the last good version keeps running: " +
                     fresh->error.substr(0, fresh->error.find('\n')));
        if (fresh->L) lua_close(fresh->L);
        return false;
    }
    dropGameThings(old);
    if (old.L) lua_close(old.L);
    mods_[index] = std::move(fresh);
    gen_++;
    dirty_ = true;
    game_.log("Lua mod " + mods_[index]->folder + " reloaded after its files changed");
    if (ok) {
        std::string json = "{\"mod\":";
        jsonString(json, mods_[index]->folder.data(), mods_[index]->folder.size());
        json += '}';
        if (game_.emit("mod_loaded", json) < 0) event("mod_loaded", json);
    }
    return ok;
}

void Host::frame() {
    if (const uint64_t now = game_.ticks(); now - watchedAt_ >= 500) {  // edited files: that mod alone reloads
        watchedAt_ = now;
        for (size_t i = 0; i < mods_.size(); i++)
            if (luaStamp(mods_[i]->dir) != mods_[i]->stamp) reloadMod(i);
    }
    std::vector<std::pair<std::string, std::string>> events;
    events.swap(eventQueue_);
    for (auto& ev : events) {
        if (ev.first == "vicehook.lua.run") consoleRun(ev.second);
        for (auto& mp : mods_) {
            Mod& m = *mp;
            for (auto s : std::vector<Mod::EventSub>(m.eventSubs)) {
                if (!m.on) break;
                if (s.name != "*" && s.name != ev.first) continue;
                lua_rawgeti(m.L, LUA_REGISTRYINDEX, s.fn);
                lua_pushstring(m.L, ev.first.c_str());
                std::string why;
                if (!jsonDecode(m.L, ev.second.data(), ev.second.size(), &why)) {  // not JSON: the text as it is
                    lua_pushlstring(m.L, ev.second.data(), ev.second.size());
                }
                run(m, 2);
            }
        }
    }
    std::vector<std::pair<int, bool>> keys;
    keys.swap(keyQueue_);
    for (auto& mp : mods_) {
        Mod& m = *mp;
        const bool under = !m.inputOwners.empty() && std::none_of(m.inputOwners.begin(), m.inputOwners.end(), [&](int id) { return game_.inputOwnerIsTop(id); });
        for (auto& k : keys)
            for (int f : std::vector<int>(m.keyFns)) {
                if (!m.on || (under && k.second)) break;  // B30: under another owner only releases come
                lua_rawgeti(m.L, LUA_REGISTRYINDEX, f);
                lua_pushstring(m.L, vm::vkName(k.first).c_str());
                lua_pushboolean(m.L, k.second);
                run(m, 2);
            }
    }
    const uint64_t now = game_.ticks();
    for (auto& mp : mods_) {  // timers that are due, then coroutines whose vh.wait is over
        Mod& m = *mp;
        std::vector<Mod::Timer> due;
        for (auto& t : m.timers)
            if (t.due <= now) due.push_back(t);
        for (auto& t : due) {
            if (!m.on) break;
            auto it = std::find_if(m.timers.begin(), m.timers.end(), [&](const Mod::Timer& x) { return x.id == t.id; });
            if (it == m.timers.end()) continue;  // cancelled by an earlier one
            const int fn = it->fn;
            if (it->every) it->due = std::max(it->due + it->every, now + 1);
            else m.timers.erase(it);  // its function stays referenced until the coroutine is done
            start(m, fn);
            if (!t.every) luaL_unref(m.L, LUA_REGISTRYINDEX, fn);
        }
        std::vector<Mod::Wait> ready;
        for (auto it = m.waits.begin(); it != m.waits.end();)
            if (it->due <= now) ready.push_back(*it), it = m.waits.erase(it);
            else ++it;
        for (auto& w : ready) {
            if (!m.on) break;
            resume(m, w.co, w.ref);
        }
    }
    for (auto& mp : mods_) {
        Mod& m = *mp;
        std::vector<int> fns = m.frameFns;
        for (int f : fns) {
            if (!m.on) break;
            lua_rawgeti(m.L, LUA_REGISTRYINDEX, f);
            run(m, 0);
        }
    }
    memset(pressed_, 0, sizeof(pressed_));  // vh.key_pressed: since the frame before
    const uint64_t later = game_.ticks();
    for (auto& mp : mods_) {  // each mod's time this frame: menu items and hotkeys since the last frame count too
        Mod& m = *mp;
        m.avgMs += (m.frameMs - m.avgMs) / 30;
        if (m.frameMs >= m.maxMs || later - m.maxAt > 2000) m.maxMs = m.frameMs, m.maxAt = later;
        m.frameMs = 0;
        if (m.on && !m.slowSaid && m.avgMs > kSlowMs) {
            m.slowSaid = true;
            char line[160];
            snprintf(line, sizeof(line), "Lua mod %s takes %.1f ms a frame (over %.0f ms): the game may stutter",
                     m.name.c_str(), m.avgMs, kSlowMs);
            game_.log(line);
            game_.notify(line);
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


// F3: the console's "lua" line (src/console.cpp) sends {"id":N,"code":"..."} as "vicehook.lua.run". The code runs as a
// chunk in a fresh state with the vh API and sandbox a mod gets (folder scripts\.console), as an expression first
// ("1+2"), else as statements. What it prints and returns goes back on "vicehook.lua.result", {"id","ok","out"}.
// W11: with "mod":"NAME" it runs in that running mod's own state instead, seeing its globals, and the answer carries
// "mod":"NAME" too; no such mod is ok false.
int consolePrint(lua_State* L) {
    auto* out = static_cast<std::vector<std::string>*>(lua_touserdata(L, lua_upvalueindex(1)));
    std::string line;
    for (int i = 1, n = lua_gettop(L); i <= n; i++) {
        if (i > 1) line += '\t';
        line += luaL_tolstring(L, i, nullptr);
        lua_pop(L, 1);
    }
    if (out->size() < 200) out->push_back(line);
    return 0;
}
// Runs one console line on L: an expression gives its value, statements run; print is caught into out.
static bool consoleExec(lua_State* L, const std::string& code, std::vector<std::string>* out) {
    const int top = lua_gettop(L);
    lua_getglobal(L, "print");  // a named mod keeps its own print afterwards
    lua_pushlightuserdata(L, out);
    lua_pushcclosure(L, consolePrint, 1);
    lua_setglobal(L, "print");
    lua_pushcfunction(L, traceback);
    const std::string expr = "return " + code;
    bool ok = false;
    if (code.empty()) out->push_back("lua: no code");
    else if (luaL_loadbufferx(L, expr.data(), expr.size(), "=lua", "t") != LUA_OK &&
             (lua_pop(L, 1), luaL_loadbufferx(L, code.data(), code.size(), "=lua", "t") != LUA_OK)) {
        out->push_back(lua_tostring(L, -1));
    } else if (lua_pcall(L, 0, LUA_MULTRET, top + 2) == LUA_OK) {
        ok = true;
        for (int i = top + 3, n = lua_gettop(L); i <= n; i++) {
            out->push_back(luaL_tolstring(L, i, nullptr));
            lua_pop(L, 1);
        }
    } else out->push_back(lua_tostring(L, -1) ? lua_tostring(L, -1) : "error");
    lua_pushvalue(L, top + 1);
    lua_setglobal(L, "print");
    lua_settop(L, top);
    return ok;
}

void Host::consoleRun(const std::string& json) {
    Mod m;
    m.folder = m.name = ".console";
    m.dir = libDir_.size() > 4 ? libDir_.substr(0, libDir_.size() - 3) + L".console" : std::wstring(L".console");
    m.host = this;
    std::vector<std::string> out;
    double id = 0;
    bool ok = false;
    m.L = lua_newstate(alloc, &m);
    if (!m.L) return;
    *static_cast<Mod**>(lua_getextraspace(m.L)) = &m;
    m.on = true;
    lua_sethook(m.L, countHook, LUA_MASKCOUNT, kHookEvery);
    m.budget = kBudget;
    openApi(m.L, m);
    std::string why, code, modName;
    bool inMod = false;
    if (jsonDecode(m.L, json.data(), json.size(), &why) && lua_istable(m.L, -1)) {
        lua_getfield(m.L, -1, "id"), id = lua_tonumber(m.L, -1), lua_pop(m.L, 1);
        if (lua_getfield(m.L, -1, "code") == LUA_TSTRING) code = lua_tostring(m.L, -1);
        lua_pop(m.L, 1);
        if (lua_getfield(m.L, -1, "mod") == LUA_TSTRING) modName = lua_tostring(m.L, -1);
        lua_pop(m.L, 1);
    }
    lua_settop(m.L, 0);
    if (modName.empty()) {
        ok = consoleExec(m.L, code, &out);
    } else {  // W11: in a running mod's own state, so the line sees its globals
        Mod* target = nullptr;
        for (auto& mp : mods_)
            if (mp->on && mp->L && (mp->folder == modName || mp->name == modName)) target = mp.get();
        if (!target) out.push_back("no Lua mod " + modName + " is running");
        else {
            const int64_t budget = target->budget;
            target->budget = kBudget;
            ok = consoleExec(target->L, code, &out);
            target->budget = budget;
            inMod = true;
        }
    }
    dropGameThings(m);
    lua_close(m.L);
    m.L = nullptr;
    char b[32];
    snprintf(b, sizeof(b), "%.0f", id);
    std::string r = std::string("{\"id\":") + b + ",\"ok\":" + (ok ? "true" : "false") + ",\"out\":[";
    for (size_t i = 0; i < out.size(); i++) {
        if (i) r += ',';
        jsonString(r, out[i].data(), std::min<size_t>(out[i].size(), 4000));
    }
    r += "]";
    if (inMod) r += ",\"mod\":", jsonString(r, modName.data(), modName.size());  // tells a new host from an old one
    r += "}";
    if (game_.emit("vicehook.lua.result", r) < 0) event("vicehook.lua.result", r);
}

}  // namespace lh
