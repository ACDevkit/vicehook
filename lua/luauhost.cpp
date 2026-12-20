// VISE's Luau scripts on ViceHook (lua/luauhost.h). The `vise` functions are written from what VISE's documents say
// each one does; the code is ours. Units follow those documents: vise.ui in pixels with colours 0..1, entity handles
// as 16-byte strings, 64-bit values as "0x..." strings, positions as Luau vectors.
#include "luauhost.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

#include "lua.h"
#include "luacode.h"
#include "lualib.h"

#include "../menu/luanatives.h"
#include "../menu/settings.h"

// luaL_error never returns (l_noret in Luau): this makes "return LERR(...)" read as the Lua 5.4 code does
#define LERR(L, ...) (luaL_error(L, __VA_ARGS__), 0)
#pragma warning(disable : 4702)  // the 0 after it is never reached, which is the point

namespace lu {
namespace {

// ---- helpers ---------------------------------------------------------------------------------------------------

Script& scriptOf(lua_State* L) { return *static_cast<Script*>(lua_callbacks(L)->userdata); }
lh::Game& gameOf(lua_State* L) { return scriptOf(L).host->game(); }

std::string narrow(const std::wstring& w) {
    if (w.empty()) return {};
    std::string s(WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), s.data(), static_cast<int>(s.size()), nullptr, nullptr);
    return s;
}
std::wstring wide(const std::string& s) {
    if (s.empty()) return {};
    std::wstring w(MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), w.data(), static_cast<int>(w.size()));
    return w;
}
bool readAll(const std::wstring& path, std::string* out) {
    FILE* f = _wfopen(path.c_str(), L"rb");
    if (!f) return false;
    char b[8192];
    out->clear();
    for (size_t n; (n = fread(b, 1, sizeof(b), f)) > 0 && out->size() < (8u << 20);) out->append(b, n);
    fclose(f);
    return true;
}
bool writeAll(const std::wstring& path, const std::string& text) {  // through a temp file: a crash leaves the old one
    const std::wstring tmp = path + L".tmp";
    FILE* f = _wfopen(tmp.c_str(), L"wb");
    if (!f) return false;
    const bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
    fclose(f);
    return ok && MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);
}
uint64_t fileStamp(const std::wstring& path) {
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (!GetFileAttributesExW(path.c_str(), GetFileExInfoStandard, &a)) return 0;
    return (static_cast<uint64_t>(a.ftLastWriteTime.dwHighDateTime) << 32 | a.ftLastWriteTime.dwLowDateTime) ^ a.nFileSizeLow;
}
uint32_t joaat(const char* s, bool keepCase) {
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
// The game's 64-bit name hash: the low half of MurmurHash3 x64 128 of the lowercased name, seed 0 (as the model keys)
uint64_t mm3(const std::string& in) {
    std::string s = in;
    for (char& c : s) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
    const auto* data = reinterpret_cast<const uint8_t*>(s.data());
    const size_t len = s.size(), blocks = len / 16;
    uint64_t h1 = 0, h2 = 0;
    const uint64_t c1 = 0x87c37b91114253d5ull, c2 = 0x4cf5ad432745937full;
    auto rotl = [](uint64_t x, int r) { return (x << r) | (x >> (64 - r)); };
    auto fmix = [](uint64_t k) { k ^= k >> 33; k *= 0xff51afd7ed558ccdull; k ^= k >> 33; k *= 0xc4ceb9fe1a85ec53ull; k ^= k >> 33; return k; };
    for (size_t i = 0; i < blocks; i++) {
        uint64_t k1, k2;
        memcpy(&k1, data + i * 16, 8), memcpy(&k2, data + i * 16 + 8, 8);
        k1 *= c1, k1 = rotl(k1, 31), k1 *= c2, h1 ^= k1;
        h1 = rotl(h1, 27), h1 += h2, h1 = h1 * 5 + 0x52dce729;
        k2 *= c2, k2 = rotl(k2, 33), k2 *= c1, h2 ^= k2;
        h2 = rotl(h2, 31), h2 += h1, h2 = h2 * 5 + 0x38495ab5;
    }
    const uint8_t* tail = data + blocks * 16;
    uint64_t k1 = 0, k2 = 0;
    for (size_t i = len & 15; i > 8; i--) k2 ^= static_cast<uint64_t>(tail[i - 1]) << ((i - 9) * 8);
    if ((len & 15) > 8) k2 *= c2, k2 = rotl(k2, 33), k2 *= c1, h2 ^= k2;
    for (size_t i = std::min<size_t>(len & 15, 8); i > 0; i--) k1 ^= static_cast<uint64_t>(tail[i - 1]) << ((i - 1) * 8);
    if (len & 15) k1 *= c1, k1 = rotl(k1, 31), k1 *= c2, h1 ^= k1;
    h1 ^= len, h2 ^= len;
    h1 += h2, h2 += h1;
    h1 = fmix(h1), h2 = fmix(h2);
    h1 += h2;
    return h1;
}
void pushHex(lua_State* L, uint64_t v) {
    char b[24];
    snprintf(b, sizeof(b), "0x%016llX", static_cast<unsigned long long>(v));
    lua_pushstring(L, b);
}
// A 64-bit value: a number, or a "0x..." (or decimal) string as natives return them
uint64_t check64(lua_State* L, int i) {
    if (lua_type(L, i) == LUA_TSTRING) {
        const char* s = lua_tostring(L, i);
        char* end = nullptr;
        const uint64_t v = _strtoui64(s, &end, (s[0] == '0' && (s[1] == 'x' || s[1] == 'X')) ? 16 : 10);
        if (!end || *end) luaL_error(L, "\"%s\" is not a 64-bit number", s);
        return v;
    }
    const double d = luaL_checknumber(L, i);
    return d < 0 ? static_cast<uint64_t>(static_cast<int64_t>(d)) : static_cast<uint64_t>(d);
}
uint32_t hashArg(lua_State* L, int i) {  // a hash, or a name hashed as the game does
    return lua_type(L, i) == LUA_TSTRING ? joaat(lua_tostring(L, i), false) : static_cast<uint32_t>(static_cast<int64_t>(luaL_checknumber(L, i)));
}
int ref(lua_State* L, int i) {
    luaL_checktype(L, i, LUA_TFUNCTION);
    return lua_ref(L, i);
}
int failWith(lua_State* L, const char* why) { return lua_pushboolean(L, 0), lua_pushstring(L, why), 2; }
int nilWith(lua_State* L, const char* why) { return lua_pushnil(L), lua_pushstring(L, why), 2; }
constexpr const char* kNotYet = "not in ViceHook yet";

// ---- JSON (events, storage, vise.hot, vise.exports) -------------------------------------------------------------

bool encode(lua_State* L, int i, std::string& out, int depth, std::string* why) {
    i = lua_absindex(L, i);
    switch (lua_type(L, i)) {
    case LUA_TNIL: case LUA_TNONE: out += "null"; return true;  // an emit with no payload at all is a null one
    case LUA_TBOOLEAN: out += lua_toboolean(L, i) ? "true" : "false"; return true;
    case LUA_TNUMBER: {
        const double d = lua_tonumber(L, i);
        if (!std::isfinite(d)) return *why = "a number that is not finite", false;
        char b[32];
        if (d == std::floor(d) && std::fabs(d) < 9e15) snprintf(b, sizeof(b), "%.0f", d);
        else snprintf(b, sizeof(b), "%.17g", d);
        out += b;
        return true;
    }
    case LUA_TSTRING: {
        size_t n;
        const char* s = lua_tolstring(L, i, &n);
        out += '"';
        for (size_t k = 0; k < n; k++) {
            const unsigned char c = static_cast<unsigned char>(s[k]);
            if (c == '"' || c == '\\') out += '\\', out += static_cast<char>(c);
            else if (c == '\n') out += "\\n";
            else if (c == '\r') out += "\\r";
            else if (c == '\t') out += "\\t";
            else if (c < 0x20) { char b[8]; snprintf(b, sizeof(b), "\\u%04x", c); out += b; }
            else out += static_cast<char>(c);
        }
        out += '"';
        return true;
    }
    case LUA_TTABLE: {
        if (depth > 32) return *why = "tables nested deeper than 32", false;
        const int n = lua_objlen(L, i);
        int count = 0;
        bool strings = true;
        for (lua_pushnil(L); lua_next(L, i); lua_pop(L, 1)) {
            count++;
            if (lua_type(L, -2) != LUA_TSTRING) strings = false;
        }
        if (count == 0) return out += "[]", true;
        if (count == n) {
            out += '[';
            for (int k = 1; k <= n; k++) {
                if (k > 1) out += ',';
                lua_rawgeti(L, i, k);
                const bool ok = encode(L, -1, out, depth + 1, why);
                lua_pop(L, 1);
                if (!ok) return false;
            }
            return out += ']', true;
        }
        if (!strings) return *why = "a table with keys that are neither 1..n nor all strings", false;
        out += '{';
        bool first = true;
        for (lua_pushnil(L); lua_next(L, i); lua_pop(L, 1)) {
            if (!first) out += ',';
            first = false;
            lua_pushvalue(L, -2);
            encode(L, -1, out, depth + 1, why);
            lua_pop(L, 1);
            out += ':';
            if (!encode(L, -1, out, depth + 1, why)) return lua_pop(L, 2), false;
        }
        return out += '}', true;
    }
    default: return *why = std::string("a ") + luaL_typename(L, i) + " can't be JSON", false;
    }
}
struct Reader {
    const char* p;
    const char* end;
    void ws() { while (p < end && (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n')) p++; }
};
bool decodeValue(lua_State* L, Reader& r, int depth);
bool decodeString(lua_State* L, Reader& r) {
    std::string s;
    for (r.p++; r.p < r.end && *r.p != '"'; r.p++) {
        if (*r.p != '\\') { s += *r.p; continue; }
        if (++r.p >= r.end) return false;
        const char e = *r.p;
        if (e == 'n') s += '\n'; else if (e == 'r') s += '\r'; else if (e == 't') s += '\t'; else if (e == 'b') s += '\b';
        else if (e == 'f') s += '\f';
        else if (e == 'u') {
            if (r.end - r.p < 5) return false;
            const unsigned cp = static_cast<unsigned>(strtoul(std::string(r.p + 1, 4).c_str(), nullptr, 16));
            r.p += 4;
            if (cp < 0x80) s += static_cast<char>(cp);
            else if (cp < 0x800) s += static_cast<char>(0xC0 | cp >> 6), s += static_cast<char>(0x80 | (cp & 0x3F));
            else s += static_cast<char>(0xE0 | cp >> 12), s += static_cast<char>(0x80 | (cp >> 6 & 0x3F)), s += static_cast<char>(0x80 | (cp & 0x3F));
        } else s += e;
    }
    if (r.p >= r.end) return false;
    r.p++;
    lua_pushlstring(L, s.data(), s.size());
    return true;
}
bool decodeValue(lua_State* L, Reader& r, int depth) {
    if (depth > 32) return false;
    r.ws();
    if (r.p >= r.end) return false;
    lua_checkstack(L, 4);
    const char c = *r.p;
    if (c == '"') return decodeString(L, r);
    if (c == '{' || c == '[') {
        lua_newtable(L);
        r.p++;
        r.ws();
        const char close = c == '{' ? '}' : ']';
        int k = 0;
        if (r.p < r.end && *r.p == close) return r.p++, true;
        for (;;) {
            if (c == '{') {
                r.ws();
                if (r.p >= r.end || *r.p != '"' || !decodeString(L, r)) return false;
                r.ws();
                if (r.p >= r.end || *r.p != ':') return false;
                r.p++;
                if (!decodeValue(L, r, depth + 1)) return false;
                lua_rawset(L, -3);
            } else {
                if (!decodeValue(L, r, depth + 1)) return false;
                lua_rawseti(L, -2, ++k);
            }
            r.ws();
            if (r.p < r.end && *r.p == ',') { r.p++; continue; }
            if (r.p < r.end && *r.p == close) return r.p++, true;
            return false;
        }
    }
    if (!strncmp(r.p, "true", 4)) return r.p += 4, lua_pushboolean(L, 1), true;
    if (!strncmp(r.p, "false", 5)) return r.p += 5, lua_pushboolean(L, 0), true;
    if (!strncmp(r.p, "null", 4)) return r.p += 4, lua_pushnil(L), true;
    char* e = nullptr;
    const double d = strtod(r.p, &e);
    if (e == r.p) return false;
    r.p = e;
    lua_pushnumber(L, d);
    return true;
}
bool decode(lua_State* L, const std::string& s) {  // pushes the value, or nothing and false
    const int top = lua_gettop(L);
    Reader r{s.data(), s.data() + s.size()};
    if (decodeValue(L, r, 0)) return true;
    lua_settop(L, top);
    return false;
}

// ---- top level ---------------------------------------------------------------------------------------------------

int viseLog(lua_State* L) {
    std::string msg = luaL_checkstring(L, 1);
    if (msg.size() > 256) msg.resize(256);
    gameOf(L).log("Luau " + scriptOf(L).name + ": " + msg);
    return 0;
}
int viseOnTick(lua_State* L) {
    Script& s = scriptOf(L);
    if (s.ticks.size() >= 8) return LERR(L, "vise.on_tick: a script has at most 8 tick handlers");
    s.ticks.push_back({ref(L, 1)});
    return 0;
}
int viseOnUnload(lua_State* L) {
    Script& s = scriptOf(L);
    if (s.unloadFns.size() >= 8) return LERR(L, "vise.on_unload: a script has at most 8 unload handlers");
    s.unloadFns.push_back(ref(L, 1));
    return 0;
}
int viseWait(lua_State* L) {
    const double ms = luaL_optnumber(L, 1, 0);
    if (!(ms >= 0 && ms <= 60000)) return LERR(L, "vise.wait: 0 to 60000 ms");
    if (!lua_isyieldable(L)) return LERR(L, "vise.wait works only in a vise.on_tick handler");
    lua_settop(L, 0);
    lua_pushnumber(L, ms);
    return lua_yield(L, 1);
}
int viseJoaat(lua_State* L) { return lua_pushnumber(L, joaat(luaL_checkstring(L, 1), false)), 1; }
int viseJoaatLit(lua_State* L) { return lua_pushnumber(L, joaat(luaL_checkstring(L, 1), true)), 1; }
int viseMm3(lua_State* L) { return pushHex(L, mm3(luaL_checkstring(L, 1))), 1; }
int viseVersion(lua_State* L) {
    const uint32_t v = gameOf(L).version();
    char b[32];
    snprintf(b, sizeof(b), "%u.%u.%u", v >> 16, (v >> 8) & 0xFF, v & 0xFF);
    lua_createtable(L, 0, 4);
    lua_pushstring(L, b), lua_setfield(L, -2, "version");
    lua_pushnumber(L, 1), lua_setfield(L, -2, "abi_major");
    lua_pushnumber(L, 7), lua_setfield(L, -2, "abi_minor");
    lua_pushstring(L, "luau (ViceHook)"), lua_setfield(L, -2, "engine");
    return 1;
}
int visePlatform(lua_State* L) {
    static const bool wine = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "wine_get_version") != nullptr;
    return lua_pushstring(L, wine ? "linux" : "windows"), 1;
}
int viseStats(lua_State* L) {
    Host& h = *scriptOf(L).host;
    int listeners = 0, timers = 0, running = 0;
    for (auto& s : h.scripts()) listeners += static_cast<int>(s->subs.size()), timers += static_cast<int>(s->timers.size()), running += s->on;
    lua_createtable(L, 0, 8);
    lua_pushnumber(L, static_cast<double>(GetTickCount64())), lua_setfield(L, -2, "uptime_ms");
    lua_pushnumber(L, 0), lua_setfield(L, -2, "ticks");
    lua_pushnumber(L, running), lua_setfield(L, -2, "scripts_loaded");
    lua_pushnumber(L, listeners), lua_setfield(L, -2, "active_listeners");
    lua_pushnumber(L, timers), lua_setfield(L, -2, "active_timers");
    lua_pushnumber(L, 0), lua_setfield(L, -2, "storage_keys");
    lua_pushnumber(L, 0), lua_setfield(L, -2, "last_tick_us");
    lua_pushnumber(L, 0), lua_setfield(L, -2, "max_tick_us");
    return 1;
}

// ---- perf, hot, exports --------------------------------------------------------------------------------------------

int perfStats(lua_State* L) {
    Host& h = *scriptOf(L).host;
    lua_createtable(L, 0, 5);
    lua_pushnumber(L, 0), lua_setfield(L, -2, "ticks");
    double total = 0;
    lua_createtable(L, static_cast<int>(h.scripts().size()), 0);
    int k = 0;
    for (auto& s : h.scripts()) {
        total += static_cast<double>(s->tickMs);
        lua_createtable(L, 0, 9);
        lua_pushstring(L, s->name.c_str()), lua_setfield(L, -2, "name");
        lua_pushnumber(L, static_cast<double>(s->tickMs)), lua_setfield(L, -2, "total_ms");
        lua_pushnumber(L, static_cast<double>(s->mem) / 1024), lua_setfield(L, -2, "memory_kb");
        lua_pushnumber(L, static_cast<double>(s->subs.size())), lua_setfield(L, -2, "handlers");
        lua_pushnumber(L, static_cast<double>(s->timers.size())), lua_setfield(L, -2, "timers");
        lua_rawseti(L, -2, ++k);
    }
    lua_setfield(L, -2, "scripts");
    lua_pushnumber(L, total), lua_setfield(L, -2, "total_last_ms");
    return 1;
}
int perfReset(lua_State* L) {
    for (auto& s : scriptOf(L).host->scripts()) s->tickMs = 0;
    return 0;
}
int hotKeep(lua_State* L) {  // the provider runs when the script is replaced by a reload; its value goes to the new one
    Script& s = scriptOf(L);
    lua_getfield(L, LUA_REGISTRYINDEX, "vise.hot");
    const int old = lua_isnumber(L, -1) ? static_cast<int>(lua_tonumber(L, -1)) : -1;
    lua_pop(L, 1);
    if (old >= 0) lua_unref(L, old);
    if (lua_isnoneornil(L, 1)) return lua_pushnil(L), lua_setfield(L, LUA_REGISTRYINDEX, "vise.hot"), 0;
    lua_pushnumber(L, ref(L, 1)), lua_setfield(L, LUA_REGISTRYINDEX, "vise.hot");
    (void)s;
    return 0;
}
int hotTake(lua_State* L) {
    auto& kept = scriptOf(L).host->kept();
    auto it = kept.find(scriptOf(L).name);
    if (it == kept.end()) return lua_pushnil(L), 1;
    const std::string json = it->second;
    kept.erase(it);
    if (!decode(L, json)) lua_pushnil(L);
    return 1;
}
int exportsProvide(lua_State* L) {
    Script& s = scriptOf(L);
    const std::string name = luaL_checkstring(L, 1);
    auto& all = s.host->exportsByName();
    auto it = all.find(name);
    if (it != all.end() && it->second.first != &s) return LERR(L, "vise.exports: %s is provided by %s", name.c_str(), it->second.first->name.c_str());
    if (it != all.end()) lua_unref(L, it->second.second);
    all[name] = {&s, ref(L, 2)};
    if (std::find(s.exports.begin(), s.exports.end(), name) == s.exports.end()) s.exports.push_back(name);
    return 0;
}
int exportsRevoke(lua_State* L) {
    Script& s = scriptOf(L);
    auto& all = s.host->exportsByName();
    auto it = all.find(luaL_checkstring(L, 1));
    if (it == all.end() || it->second.first != &s) return lua_pushboolean(L, 0), 1;
    lua_unref(L, it->second.second);
    s.exports.erase(std::remove(s.exports.begin(), s.exports.end(), it->first), s.exports.end());
    all.erase(it);
    return lua_pushboolean(L, 1), 1;
}
int exportsHas(lua_State* L) {
    auto& all = scriptOf(L).host->exportsByName();
    auto it = all.find(luaL_checkstring(L, 1));
    return lua_pushboolean(L, it != all.end() && it->second.first->on), 1;
}
int exportsList(lua_State* L) {
    auto& all = scriptOf(L).host->exportsByName();
    lua_createtable(L, static_cast<int>(all.size()), 0);
    int k = 0;
    for (auto& [name, owner] : all)
        if (owner.first->on) lua_pushstring(L, name.c_str()), lua_rawseti(L, -2, ++k);
    return 1;
}
// Another script's function: the arguments and results cross as JSON copies (two VMs share no values)
int exportsCall(lua_State* L) {
    auto& all = scriptOf(L).host->exportsByName();
    auto it = all.find(luaL_checkstring(L, 1));
    if (it == all.end() || !it->second.first->on) return LERR(L, "vise.exports.call: no script provides %s", lua_tostring(L, 1));
    std::string args = "[", why;
    for (int i = 2; i <= lua_gettop(L); i++) {
        if (i > 2) args += ',';
        if (!encode(L, i, args, 0, &why)) return LERR(L, "vise.exports.call: argument %d: %s", i - 1, why.c_str());
    }
    args += ']';
    Script& t = *it->second.first;
    lua_State* T = t.L;
    const int top = lua_gettop(T);
    lua_getref(T, it->second.second);
    if (!decode(T, args)) return lua_settop(T, top), LERR(L, "vise.exports.call: the arguments");
    const int n = lua_objlen(T, -1);
    for (int k = 1; k <= n; k++) lua_rawgeti(T, top + 2, k);
    lua_remove(T, top + 2);
    std::string results = "[";
    if (lua_pcall(T, n, LUA_MULTRET, 0) != LUA_OK) {
        std::string err = lua_tostring(T, -1) ? lua_tostring(T, -1) : "error";
        lua_settop(T, top);
        return LERR(L, "%s", err.c_str());
    }
    const int got = lua_gettop(T) - top;
    for (int k = 1; k <= got; k++) {
        if (k > 1) results += ',';
        encode(T, top + k, results, 0, &why);
    }
    results += ']';
    lua_settop(T, top);
    if (!decode(L, results)) return 0;
    const int rn = lua_objlen(L, -1), at = lua_gettop(L);
    for (int k = 1; k <= rn; k++) lua_rawgeti(L, at, k);
    return rn;
}

// ---- natives ---------------------------------------------------------------------------------------------------

const LuaNative* findNative(const char* name) {
    auto end = std::end(kLuaNatives);
    auto it = std::lower_bound(std::begin(kLuaNatives), end, name,
                               [](const LuaNative& n, const char* s) { return strcmp(n.name, s) < 0; });
    return it != end && !strcmp(it->name, name) ? it : nullptr;
}
struct Target { uint64_t id = 0; Host::Builtin* builtin = nullptr; };
bool resolve(lua_State* L, const char* name, Target* t) {
    if (name[0] == '0' && (name[1] == 'x' || name[1] == 'X')) return t->id = _strtoui64(name, nullptr, 16), true;
    if (!strncmp(name, "VISE::", 6)) return (t->builtin = scriptOf(L).host->builtin(name)) != nullptr;
    const LuaNative* n = findNative(name);
    return n && (t->id = n->id, true);
}
std::vector<std::string> splitTokens(const std::string& s) {
    std::vector<std::string> out;
    for (size_t at = 0; at < s.size();) {
        size_t c = s.find(',', at);
        if (c == std::string::npos) c = s.size();
        std::string tok = s.substr(at, c - at);
        tok.erase(0, tok.find_first_not_of(' '));
        tok.erase(tok.find_last_not_of(' ') + 1);
        if (!tok.empty()) out.push_back(tok);
        at = c + 1;
    }
    return out;
}
template <typename T> void cell(std::vector<uint64_t>& c, const T& v) {
    uint64_t x = 0;
    memcpy(&x, &v, sizeof(T));
    c.push_back(x);
}
// vise.native.call(target, "<args>-><results>", ...)
int nativeCall(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    const std::string sig = luaL_checkstring(L, 2);
    const size_t arrow = sig.find("->");
    if (arrow == std::string::npos) return LERR(L, "vise.native.call: the signature has no ->");
    const auto args = splitTokens(sig.substr(0, arrow)), rets = splitTokens(sig.substr(arrow + 2));
    if (rets.size() > 1) return LERR(L, "vise.native.call: one result at most");
    int want = 0;  // a v3 is three numbers
    for (auto& k : args) want += k == "v3" || k == "vec3" ? 3 : 1;
    if (lua_gettop(L) - 2 != want)
        return LERR(L, "vise.native.call: %s takes %d arguments, not %d", sig.c_str(), want, lua_gettop(L) - 2);
    Target t;
    if (!resolve(L, name, &t)) return LERR(L, "vise.native.call: no native %s here", name);
    std::vector<uint64_t> c;
    struct Struct { std::vector<uint8_t> mem; uint8_t* at; void* buf; size_t n; };
    std::vector<Struct> sbufs;
    sbufs.reserve(args.size());
    for (int i = 0, a = 3; i < static_cast<int>(args.size()); i++, a++) {
        const std::string& k = args[i];
        if (k == "i32") cell(c, static_cast<int32_t>(luaL_checknumber(L, a)));
        else if (k == "u32") cell(c, static_cast<uint32_t>(static_cast<int64_t>(luaL_checknumber(L, a))));
        else if (k == "b" || k == "bool") cell(c, static_cast<int32_t>(lua_isboolean(L, a) ? lua_toboolean(L, a) : luaL_checknumber(L, a) != 0));
        else if (k == "f32") cell(c, static_cast<float>(luaL_checknumber(L, a)));
        else if (k == "i64" || k == "u64") c.push_back(check64(L, a));
        else if (k == "h" || k == "handle") {
            size_t n = 0;
            const char* h = lua_isnil(L, a) ? nullptr : luaL_checklstring(L, a, &n);
            if (h && n != 16) return LERR(L, "vise.native.call: argument %d is a handle: 16 bytes", i + 1);
            uint64_t two[2] = {};
            if (h) memcpy(two, h, 16);
            c.push_back(two[0]), c.push_back(two[1]);
        } else if (k == "v3" || k == "vec3") {
            float four[4] = {static_cast<float>(luaL_checknumber(L, a)), static_cast<float>(luaL_checknumber(L, a + 1)),
                             static_cast<float>(luaL_checknumber(L, a + 2)), 0};
            a += 2;
            uint64_t two[2];
            memcpy(two, four, 16);
            c.push_back(two[0]), c.push_back(two[1]);
        } else if (k == "str" || k == "string") c.push_back(reinterpret_cast<uint64_t>(luaL_checkstring(L, a)));
        else if (k == "buf" || k == "buffer" || k == "sbuf") {
            size_t n = 0;
            void* b = lua_tobuffer(L, a, &n);
            if (!b || !n) return LERR(L, "vise.native.call: argument %d is a buffer that isn't empty", i + 1);
            if (k == "sbuf") {  // a script struct: its address 8 bytes past a 16-byte boundary
                Struct s{std::vector<uint8_t>(n + 32), nullptr, b, n};
                s.at = reinterpret_cast<uint8_t*>((reinterpret_cast<uintptr_t>(s.mem.data()) + 15) & ~uintptr_t(15)) + 8;
                memcpy(s.at, b, n);
                sbufs.push_back(std::move(s));
                c.push_back(reinterpret_cast<uint64_t>(sbufs.back().at));
            } else c.push_back(reinterpret_cast<uint64_t>(b));
        } else return LERR(L, "vise.native.call: unknown slot \"%s\"", k.c_str());
    }
    uint64_t r[4] = {};
    std::string why;
    const bool ok = t.builtin ? (*t.builtin)(c.data(), static_cast<int>(c.size()), r, &why)
                              : gameOf(L).native(t.id, c.data(), static_cast<int>(c.size()), r, &why);
    for (auto& s : sbufs) memcpy(s.buf, s.at, s.n);
    if (!ok) return LERR(L, "vise.native.call %s: %s", name, why.c_str());
    if (rets.empty()) return 0;
    const std::string& k = rets[0];
    if (k == "b" || k == "bool") return lua_pushboolean(L, static_cast<int32_t>(r[0]) != 0), 1;
    if (k == "i32") return lua_pushnumber(L, static_cast<int32_t>(r[0])), 1;
    if (k == "u32") return lua_pushnumber(L, static_cast<uint32_t>(r[0])), 1;
    if (k == "f32") { float f; memcpy(&f, r, 4); return lua_pushnumber(L, f), 1; }
    if (k == "i64") return lua_pushnumber(L, static_cast<double>(static_cast<int64_t>(r[0]))), 1;
    if (k == "u64") return pushHex(L, r[0]), 1;
    if (k == "h" || k == "handle") return lua_pushlstring(L, reinterpret_cast<const char*>(r), 16), 1;
    if (k == "v3" || k == "vec3") { float f[4]; memcpy(f, r, 16); return lua_pushnumber(L, f[0]), lua_pushnumber(L, f[1]), lua_pushnumber(L, f[2]), 3; }
    if (k == "str" || k == "string") {
        if (!r[0]) return lua_pushnil(L), 1;
        std::string s;
        char b[64];
        for (uint64_t at = r[0]; s.size() < 4096; at += sizeof(b)) {
            if (!gameOf(L).memRead(at, b, sizeof(b))) break;
            const size_t len = strnlen(b, sizeof(b));
            s.append(b, len);
            if (len < sizeof(b)) break;
        }
        return lua_pushlstring(L, s.data(), s.size()), 1;
    }
    return LERR(L, "vise.native.call: unknown result \"%s\"", k.c_str());
}
int nativeAvailable(lua_State* L) { return lua_pushboolean(L, 1), 1; }
int nativeResolve(lua_State* L) {
    const LuaNative* n = findNative(luaL_checkstring(L, 1));
    if (!n) return lua_pushnil(L), 1;
    return pushHex(L, n->id), 1;
}
int nativeHandleValid(lua_State* L) {
    size_t n = 0;
    const char* h = lua_type(L, 1) == LUA_TSTRING ? lua_tolstring(L, 1, &n) : nullptr;
    bool any = false;
    for (size_t i = 0; h && n == 16 && i < 16; i++) any |= h[i] != 0;
    return lua_pushboolean(L, any), 1;
}
int nativeInterface(lua_State* L) { return LERR(L, "vise.native.interface_call: not in ViceHook (a wrong slot crashes the game; plugins can do it in C)"); }

// ---- memory ------------------------------------------------------------------------------------------------------

int memoryRead(lua_State* L) {
    const uint64_t at = check64(L, 1);
    const int n = luaL_checkinteger(L, 2);
    if (n < 1 || n > 4096) return LERR(L, "vise.memory.read: 1 to 4096 bytes");
    std::vector<char> b(n);
    if (!gameOf(L).memRead(at, b.data(), b.size())) return lua_pushnil(L), 1;
    memcpy(lua_newbuffer(L, b.size()), b.data(), b.size());
    return 1;
}
int memoryString(lua_State* L) {
    uint64_t at = check64(L, 1);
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

// ---- input -------------------------------------------------------------------------------------------------------

int keyArg(lua_State* L, int i) {
    if (lua_type(L, i) == LUA_TNUMBER) {
        const int vk = static_cast<int>(lua_tonumber(L, i));
        return vk > 0 && vk < 256 ? vk : 0;
    }
    return vm::vkFromName(luaL_checkstring(L, i));
}
int inputDown(lua_State* L) {
    const int vk = keyArg(L, 1);
    return lua_pushboolean(L, vk && scriptOf(L).down[vk]), 1;
}
int inputPressed(lua_State* L) {
    const int vk = keyArg(L, 1);
    return lua_pushboolean(L, vk && scriptOf(L).pressed[vk]), 1;
}
struct PadButton { const char* names[3]; WORD bit; int trigger; };  // trigger: 1 left, 2 right
const PadButton kPad[] = {
    {{"A", "CROSS"}, 0x1000}, {{"B", "CIRCLE"}, 0x2000}, {{"X", "SQUARE"}, 0x4000}, {{"Y", "TRIANGLE"}, 0x8000},
    {{"LB", "L1"}, 0x0100}, {{"RB", "R1"}, 0x0200}, {{"BACK", "SELECT", "SHARE"}, 0x0020}, {{"START", "OPTIONS", "MENU"}, 0x0010},
    {{"LS", "L3"}, 0x0040}, {{"RS", "R3"}, 0x0080}, {{"UP", "DPAD_UP"}, 0x0001}, {{"DOWN", "DPAD_DOWN"}, 0x0002},
    {{"LEFT", "DPAD_LEFT"}, 0x0004}, {{"RIGHT", "DPAD_RIGHT"}, 0x0008}, {{"LT", "L2"}, 0, 1}, {{"RT", "R2"}, 0, 2}};
const PadButton* padButton(const char* name) {
    for (auto& b : kPad)
        for (const char* n : b.names)
            if (n && !_stricmp(n, name)) return &b;
    return nullptr;
}
bool padHeld(const VhPad& p, const PadButton& b) {
    if (b.trigger) return (b.trigger == 1 ? p.leftTrigger : p.rightTrigger) > 64;
    return (p.buttons & b.bit) != 0;
}
int padConnected(lua_State* L) { VhPad p{}; return lua_pushboolean(L, gameOf(L).pad(&p)), 1; }
int padDown(lua_State* L) {
    VhPad p{};
    const PadButton* b = padButton(luaL_checkstring(L, 1));
    return lua_pushboolean(L, b && gameOf(L).pad(&p) && padHeld(p, *b)), 1;
}
int padPressed(lua_State* L) {  // a pad button is a key to the keyboard handler too (VK_GAMEPAD_*)
    const PadButton* b = padButton(luaL_checkstring(L, 1));
    static const struct { WORD bit; int vk; } kVk[] = {{0x1000, 0xC3}, {0x2000, 0xC4}, {0x4000, 0xC5}, {0x8000, 0xC6},
        {0x0200, 0xC7}, {0x0100, 0xC8}, {0x0001, 0xCB}, {0x0002, 0xCC}, {0x0004, 0xCD}, {0x0008, 0xCE},
        {0x0010, 0xCF}, {0x0020, 0xD0}, {0x0040, 0xD1}, {0x0080, 0xD2}};
    int vk = 0;
    if (b && b->trigger) vk = b->trigger == 1 ? 0xC9 : 0xCA;
    for (auto& k : kVk)
        if (b && !b->trigger && k.bit == b->bit) vk = k.vk;
    return lua_pushboolean(L, vk && scriptOf(L).pressed[vk]), 1;
}
int padAxis(lua_State* L) {
    VhPad p{};
    const std::string a = luaL_checkstring(L, 1);
    if (!gameOf(L).pad(&p)) return lua_pushnumber(L, 0), 1;
    auto stick = [](SHORT v) { const double d = v < 0 ? v / 32768.0 : v / 32767.0; return std::fabs(d) < 0.15 ? 0.0 : d; };
    double v = 0;
    if (!_stricmp(a.c_str(), "LX")) v = stick(p.thumbLX);
    else if (!_stricmp(a.c_str(), "LY")) v = stick(p.thumbLY);
    else if (!_stricmp(a.c_str(), "RX")) v = stick(p.thumbRX);
    else if (!_stricmp(a.c_str(), "RY")) v = stick(p.thumbRY);
    else if (!_stricmp(a.c_str(), "LT")) v = p.leftTrigger / 255.0;
    else if (!_stricmp(a.c_str(), "RT")) v = p.rightTrigger / 255.0;
    return lua_pushnumber(L, v), 1;
}
int padType(lua_State* L) {
    VhPad p{};
    if (!gameOf(L).pad(&p)) return lua_pushstring(L, "none"), 1;
    const int k = gameOf(L).padKind();
    return lua_pushstring(L, k == 1 ? "xbox" : k == 2 ? "dualsense" : "generic"), 1;
}
int padName(lua_State* L) {
    VhPad p{};
    if (!gameOf(L).pad(&p)) return lua_pushnil(L), 1;
    const int k = gameOf(L).padKind();
    return lua_pushstring(L, k == 1 ? "Xbox controller" : k == 2 ? "PlayStation controller" : "Controller"), 1;
}
int padBackend(lua_State* L) {
    VhPad p{};
    if (!gameOf(L).pad(&p)) return lua_pushstring(L, "none"), 1;
    return lua_pushstring(L, gameOf(L).padKind() == 1 ? "xinput" : "sdl3"), 1;
}
int externalMenuOpen(lua_State* L) { return lua_pushboolean(L, 0), 1; }  // no menu of VISE's here

// ---- events, timers, storage ---------------------------------------------------------------------------------

bool eventName(const char* s) {
    size_t n = 0;
    for (; s[n]; n++)
        if (n >= 128 || !(isalnum(static_cast<unsigned char>(s[n])) || strchr("_:.-", s[n]))) return false;
    return n > 0;
}
int eventsOn(lua_State* L) {
    Script& s = scriptOf(L);
    const char* name = luaL_checkstring(L, 1);
    if (!eventName(name)) return LERR(L, "vise.events.on: \"%s\" is not an event name", name);
    if (s.subs.size() >= 64) return LERR(L, "vise.events.on: a script has at most 64 listeners");
    const int id = s.nextId++;
    s.subs.push_back({id, name, ref(L, 2)});
    return lua_pushnumber(L, id), 1;
}
int eventsOff(lua_State* L) {
    Script& s = scriptOf(L);
    const int id = luaL_checkinteger(L, 1);
    for (auto it = s.subs.begin(); it != s.subs.end(); ++it)
        if (it->id == id) {
            lua_unref(L, it->fn);
            s.subs.erase(it);
            return lua_pushboolean(L, 1), 1;
        }
    return lua_pushboolean(L, 0), 1;
}
int eventsEmit(lua_State* L) {
    const char* name = luaL_checkstring(L, 1);
    if (!eventName(name)) return LERR(L, "vise.events.emit: \"%s\" is not an event name", name);
    std::string json, why;
    if (!encode(L, 2, json, 0, &why)) return LERR(L, "vise.events.emit: %s", why.c_str());
    if (json.size() > 32 * 1024) return LERR(L, "vise.events.emit: the payload is over 32 KiB as JSON");
    Host& h = *scriptOf(L).host;
    int listeners = 0;
    for (auto& s : h.scripts())
        for (auto& sub : s->subs) listeners += s->on && sub.name == name;
    if (h.game().emit(name, json) < 0) h.event(name, json);  // no bus: to the scripts here only
    return lua_pushnumber(L, listeners), 1;
}
int addTimer(lua_State* L, bool every) {
    Script& s = scriptOf(L);
    double ms = luaL_checknumber(L, 1);
    if (!(ms >= 0)) return LERR(L, "the time is 0 ms or more");
    if (every) ms = std::max(ms, 1.0);
    if (s.timers.size() >= 256) return LERR(L, "a script has at most 256 timers");
    const int id = s.nextId++;
    const uint64_t at = s.host->game().ticks() + static_cast<uint64_t>(ms);
    s.timers.push_back({id, at, every ? static_cast<uint64_t>(ms) : 0, ref(L, 2)});
    return lua_pushnumber(L, id), 1;
}
int timerAfter(lua_State* L) { return addTimer(L, false); }
int timerEvery(lua_State* L) { return addTimer(L, true); }
int timerCancel(lua_State* L) {
    Script& s = scriptOf(L);
    const int id = luaL_checkinteger(L, 1);
    for (auto it = s.timers.begin(); it != s.timers.end(); ++it)
        if (it->id == id) {
            lua_unref(L, it->fn);
            s.timers.erase(it);
            return lua_pushboolean(L, 1), 1;
        }
    return lua_pushboolean(L, 0), 1;
}
int timerClear(lua_State* L) {
    Script& s = scriptOf(L);
    for (auto& t : s.timers) lua_unref(L, t.fn);
    const size_t n = s.timers.size();
    s.timers.clear();
    return lua_pushnumber(L, static_cast<double>(n)), 1;
}
std::wstring storePath(Script& s) { return s.host->dir() + L"\\.data\\" + wide(s.name) + L".json"; }
void pushStore(lua_State* L) {
    Script& s = scriptOf(L);
    if (s.store < 0) {
        std::string text;
        if (!(readAll(storePath(s), &text) && decode(L, text) && lua_istable(L, -1))) {
            lua_settop(L, lua_gettop(L));
            lua_newtable(L);
        }
        s.store = lua_ref(L, -1);
        lua_pop(L, 1);
    }
    lua_getref(L, s.store);
}
bool saveStore(lua_State* L) {  // the store on top
    Script& s = scriptOf(L);
    std::string json, why;
    if (!encode(L, -1, json, 0, &why)) return false;
    if (json == "[]") json = "{}";
    if (json.size() > 64 * 1024) return false;
    CreateDirectoryW((s.host->dir() + L"\\.data").c_str(), nullptr);
    return writeAll(storePath(s), json);
}
const char* storeKey(lua_State* L) {
    size_t n;
    const char* k = luaL_checklstring(L, 1, &n);
    if (n == 0 || n > 256) luaL_error(L, "a storage key is 1 to 256 bytes");
    return k;
}
int storageGet(lua_State* L) {
    const char* k = storeKey(L);
    pushStore(L);
    lua_getfield(L, -1, k);
    return 1;
}
int storageSet(lua_State* L) {
    const char* k = storeKey(L);
    lua_settop(L, 2);
    std::string json, why;
    if (!encode(L, 2, json, 0, &why)) return LERR(L, "vise.storage.set: %s", why.c_str());
    pushStore(L);
    if (lua_isnil(L, 2)) lua_pushnil(L);
    else decode(L, json);  // a copy
    lua_setfield(L, -2, k);
    return lua_pushboolean(L, saveStore(L)), 1;
}
int storageRemove(lua_State* L) {
    const char* k = storeKey(L);
    pushStore(L);
    lua_getfield(L, -1, k);
    const bool had = !lua_isnil(L, -1);
    lua_pop(L, 1);
    lua_pushnil(L), lua_setfield(L, -2, k);
    saveStore(L);
    return lua_pushboolean(L, had), 1;
}
int storageClear(lua_State* L) {
    Script& s = scriptOf(L);
    pushStore(L);
    lua_pop(L, 1);
    lua_unref(L, s.store);
    lua_newtable(L);
    s.store = lua_ref(L, -1);
    return lua_pushboolean(L, saveStore(L)), 1;
}
int storageKeys(lua_State* L) {
    pushStore(L);
    std::vector<std::string> keys;
    for (lua_pushnil(L); lua_next(L, -2); lua_pop(L, 1))
        if (lua_type(L, -2) == LUA_TSTRING) keys.push_back(lua_tostring(L, -2));
    std::sort(keys.begin(), keys.end());
    lua_createtable(L, static_cast<int>(keys.size()), 0);
    for (size_t i = 0; i < keys.size(); i++) lua_pushstring(L, keys[i].c_str()), lua_rawseti(L, -2, static_cast<int>(i + 1));
    return 1;
}

// ---- audio -------------------------------------------------------------------------------------------------------

// A file under the scripts folder: no absolute path, no "..".
std::wstring scriptsFile(lua_State* L, int i) {
    std::string rel = luaL_checkstring(L, i);
    std::replace(rel.begin(), rel.end(), '/', '\\');
    if (rel.empty() || rel[0] == '\\' || rel.find(':') != std::string::npos || rel.find("..") != std::string::npos)
        luaL_error(L, "\"%s\" is not a path under the scripts folder", lua_tostring(L, i));
    return scriptOf(L).host->dir() + L"\\" + wide(rel);
}
int audioPlay(lua_State* L) {
    Script& s = scriptOf(L);
    std::string why;
    const int id = s.host->game().soundPlay(scriptsFile(L, 1), 1, false, nullptr, 0, &why);
    if (id) s.sounds.push_back(id);
    return lua_pushboolean(L, id != 0), 1;
}
int audioPlayAt(lua_State* L) {
    Script& s = scriptOf(L);
    const Vector3 at{static_cast<float>(luaL_checknumber(L, 2)), static_cast<float>(luaL_checknumber(L, 3)),
                     static_cast<float>(luaL_checknumber(L, 4)), 0};
    float vol = 1, range = 30;
    if (lua_istable(L, 5)) {
        if (lua_getfield(L, 5, "volume") == LUA_TNUMBER) vol = static_cast<float>(std::clamp(lua_tonumber(L, -1), 0.0, 1.0));
        if (lua_getfield(L, 5, "far") == LUA_TNUMBER && lua_tonumber(L, -1) > 0) range = static_cast<float>(lua_tonumber(L, -1));
        lua_pop(L, 2);
    }
    std::string why;
    const int id = s.host->game().soundPlay(scriptsFile(L, 1), vol, false, &at, range, &why);
    if (!id) return lua_pushnil(L), 1;
    s.sounds.push_back(id);
    return lua_pushnumber(L, id), 1;
}
bool ownSound(lua_State* L, int id) {
    auto& v = scriptOf(L).sounds;
    return std::find(v.begin(), v.end(), id) != v.end();
}
int audioMove(lua_State* L) {
    const int id = luaL_checkinteger(L, 1);
    const Vector3 at{static_cast<float>(luaL_checknumber(L, 2)), static_cast<float>(luaL_checknumber(L, 3)),
                     static_cast<float>(luaL_checknumber(L, 4)), 0};
    return lua_pushboolean(L, ownSound(L, id) && gameOf(L).soundMove(id, at)), 1;
}
int audioStop(lua_State* L) {
    const int id = luaL_checkinteger(L, 1);
    if (!ownSound(L, id)) return lua_pushboolean(L, 0), 1;
    auto& v = scriptOf(L).sounds;
    v.erase(std::remove(v.begin(), v.end(), id), v.end());
    return lua_pushboolean(L, gameOf(L).soundStop(id)), 1;
}
int audioPlaying(lua_State* L) {
    const int id = luaL_checkinteger(L, 1);
    return lua_pushboolean(L, ownSound(L, id) && gameOf(L).soundPlaying(id) == 1), 1;
}
int audioListener(lua_State*) { return 0; }  // ViceHook hears from the game camera by itself

// ---- vise.menu: VISE's own menu bridge, which ViceHook doesn't have -----------------------------------------------

int menuSync(lua_State* L) { return lua_pushboolean(L, 0), 1; }
int menuPoll(lua_State* L) { return lua_pushnil(L), 1; }

// ---- vise.ui: pixels, colours 0..1 ----------------------------------------------------------------------------------

struct Ui {
    int w = 0, h = 0;
    float x = 0, y = 0, width = 0;  // the window being built, in pixels
    float row = 0;
    bool inWindow = false;
    uint32_t colors[6] = {};        // vise.ui.push_color's targets (0: the default)
    std::vector<std::pair<int, uint32_t>> pushed;  // what each push replaced
};
Ui& ui(lua_State* L) {
    static Ui u;
    if (!u.w && !gameOf(L).screen(&u.w, &u.h)) u.w = 1280, u.h = 720;
    return u;
}
uint32_t rgba(lua_State* L, int i) {
    auto c = [&](int k) { const double v = luaL_optnumber(L, i + k, k == 3 ? 1 : 0); return static_cast<uint32_t>(std::clamp(v, 0.0, 1.0) * 255 + 0.5); };
    return c(0) << 24 | c(1) << 16 | c(2) << 8 | c(3);
}
float fx(lua_State* L, double px) { return static_cast<float>(px / ui(L).w); }
float fy(lua_State* L, double px) { return static_cast<float>(px / ui(L).h); }
constexpr double kText = 16;  // text height in pixels
int uiAvailable(lua_State* L) { return lua_pushboolean(L, 1), 1; }
int uiOn(lua_State* L) { scriptOf(L).uiFns.push_back(ref(L, 1)); return 0; }
int uiDrawRect(lua_State* L) {
    gameOf(L).drawRect(fx(L, luaL_checknumber(L, 1)), fy(L, luaL_checknumber(L, 2)), fx(L, luaL_checknumber(L, 3)),
                       fy(L, luaL_checknumber(L, 4)), rgba(L, 5));
    return 0;
}
int uiDrawOutline(lua_State* L) {
    const double x = luaL_checknumber(L, 1), y = luaL_checknumber(L, 2), w = luaL_checknumber(L, 3), h = luaL_checknumber(L, 4);
    const uint32_t c = rgba(L, 5);
    const double t = luaL_optnumber(L, 10, 1);
    auto& g = gameOf(L);
    g.drawRect(fx(L, x), fy(L, y), fx(L, w), fy(L, t), c);
    g.drawRect(fx(L, x), fy(L, y + h - t), fx(L, w), fy(L, t), c);
    g.drawRect(fx(L, x), fy(L, y), fx(L, t), fy(L, h), c);
    g.drawRect(fx(L, x + w - t), fy(L, y), fx(L, t), fy(L, h), c);
    return 0;
}
int uiDrawText(lua_State* L) {
    const int font = static_cast<int>(luaL_optnumber(L, 8, 0));
    gameOf(L).drawText(luaL_checkstring(L, 3), fx(L, luaL_checknumber(L, 1)), fy(L, luaL_checknumber(L, 2)), fy(L, kText),
                       rgba(L, 4), 0, font >= 64 ? font : 0);
    return 0;
}
int uiDrawLine(lua_State* L) {
    gameOf(L).drawLine(fx(L, luaL_checknumber(L, 1)), fy(L, luaL_checknumber(L, 2)), fx(L, luaL_checknumber(L, 3)),
                       fy(L, luaL_checknumber(L, 4)), fy(L, luaL_optnumber(L, 9, 1)), rgba(L, 5));
    return 0;
}
int uiDrawImage(lua_State* L) {
    const int tex = gameOf(L).texture(scriptsFile(L, 1));
    if (tex < 0) return lua_pushboolean(L, 0), 1;
    gameOf(L).drawImage(tex, fx(L, luaL_checknumber(L, 2)), fy(L, luaL_checknumber(L, 3)), fx(L, luaL_checknumber(L, 4)),
                        fy(L, luaL_checknumber(L, 5)), static_cast<float>(luaL_optnumber(L, 9, 1)));
    return lua_pushboolean(L, 1), 1;
}
int uiLoadFont(lua_State* L) {
    const int id = gameOf(L).font(narrow(scriptsFile(L, 1)), 0, false);
    if (id < 0) return lua_pushnil(L), 1;
    return lua_pushnumber(L, id), 1;
}
int uiMeasure(lua_State* L) {
    const char* s = luaL_checkstring(L, 1);
    return lua_pushnumber(L, gameOf(L).textWidth(s, fy(L, kText)) * ui(L).w), lua_pushnumber(L, kText), 2;
}
int uiViewport(lua_State* L) { return lua_pushnumber(L, ui(L).w), lua_pushnumber(L, ui(L).h), 2; }
int uiClip(lua_State* L) {
    constexpr int kGrid = 512;
    auto px = [&](double v, int whole) { return static_cast<int>(std::clamp(v / whole, 0.0, 1.0) * kGrid + 0.5); };
    const double x = luaL_checknumber(L, 1), y = luaL_checknumber(L, 2), w = luaL_checknumber(L, 3), h = luaL_checknumber(L, 4);
    const int x0 = px(x, ui(L).w), y0 = px(y, ui(L).h), x1 = px(x + w, ui(L).w), y1 = px(y + h, ui(L).h);
    std::vector<uint8_t> grid(kGrid * kGrid, 0);
    for (int r = y0; r < y1; r++) memset(grid.data() + r * kGrid + x0, 255, static_cast<size_t>(std::max(0, x1 - x0)));
    gameOf(L).mask(grid.data(), kGrid, kGrid);
    return 0;
}
int uiUnclip(lua_State* L) { return gameOf(L).mask(nullptr, 0, 0), 0; }
// A window of rows: text, buttons, checkboxes and sliders, used with the mouse.
constexpr double kRow = 26, kGap = 8;
uint32_t uiColor(lua_State* L, int slot, uint32_t def) { return ui(L).colors[slot] ? ui(L).colors[slot] : def; }
int uiWindow(lua_State* L) {
    const char* title = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TFUNCTION);
    Ui& u = ui(L);
    double x = 40, y = 40, w = 320;
    if (lua_istable(L, 3)) {
        if (lua_getfield(L, 3, "x") == LUA_TNUMBER) x = lua_tonumber(L, -1);
        if (lua_getfield(L, 3, "y") == LUA_TNUMBER) y = lua_tonumber(L, -1);
        if (lua_getfield(L, 3, "w") == LUA_TNUMBER) w = lua_tonumber(L, -1);
        lua_pop(L, 3);
    }
    gameOf(L).drawRect(fx(L, x), fy(L, y), fx(L, w), fy(L, kRow), uiColor(L, 5, 0x1E2530FF));
    gameOf(L).drawText(title, fx(L, x + kGap), fy(L, y + 5), fy(L, kText), uiColor(L, 1, 0xF2F2F7FF), 0, 0);
    u.x = static_cast<float>(x), u.y = static_cast<float>(y + kRow), u.width = static_cast<float>(w), u.row = 0, u.inWindow = true;
    lua_pushvalue(L, 2);
    const int st = lua_pcall(L, 0, 0, 0);
    u.inWindow = false;
    if (st != LUA_OK) lua_error(L);
    return 0;
}
double uiRowY(lua_State* L) {
    Ui& u = ui(L);
    if (!u.inWindow) luaL_error(L, "vise.ui widgets go inside vise.ui.window");
    const double y = u.y + u.row * kRow;
    u.row++;
    gameOf(L).drawRect(fx(L, u.x), fy(L, y), fx(L, u.width), fy(L, kRow), uiColor(L, 0, 0x101418E8));
    return y;
}
bool uiClicked(lua_State* L, double y) {
    float mx, my;
    bool inside;
    int buttons;
    static bool was;
    if (!gameOf(L).mouse(&mx, &my, &inside, &buttons)) return false;
    const bool down = (buttons & 1) != 0, click = down && !was;
    was = down;
    const Ui& u = ui(L);
    return click && inside && mx * u.w >= u.x && mx * u.w <= u.x + u.width && my * u.h >= y && my * u.h < y + kRow;
}
int uiText(lua_State* L) {
    const double y = uiRowY(L);
    gameOf(L).drawText(luaL_checkstring(L, 1), fx(L, ui(L).x + kGap), fy(L, y + 5), fy(L, kText), uiColor(L, 1, 0xF2F2F7FF), 0, 0);
    return 0;
}
int uiButton(lua_State* L) {
    const double y = uiRowY(L);
    gameOf(L).drawRect(fx(L, ui(L).x + 4), fy(L, y + 2), fx(L, ui(L).width - 8), fy(L, kRow - 4), uiColor(L, 2, 0x303840FF));
    gameOf(L).drawText(luaL_checkstring(L, 1), fx(L, ui(L).x + kGap), fy(L, y + 5), fy(L, kText), uiColor(L, 1, 0xF2F2F7FF), 0, 0);
    return lua_pushboolean(L, uiClicked(L, y)), 1;
}
int uiCheckbox(lua_State* L) {
    const char* label = luaL_checkstring(L, 1);
    bool on = lua_toboolean(L, 2) != 0;
    const double y = uiRowY(L);
    const bool changed = uiClicked(L, y);
    if (changed) on = !on;
    gameOf(L).drawRect(fx(L, ui(L).x + kGap), fy(L, y + 6), fx(L, 14), fy(L, 14), on ? 0x3E9AFFFF : 0x303840FF);
    gameOf(L).drawText(label, fx(L, ui(L).x + kGap + 22), fy(L, y + 5), fy(L, kText), uiColor(L, 1, 0xF2F2F7FF), 0, 0);
    return lua_pushboolean(L, on), lua_pushboolean(L, changed), 2;
}
int uiSlider(lua_State* L, bool whole) {
    const char* label = luaL_checkstring(L, 1);
    double v = luaL_checknumber(L, 2);
    const double lo = luaL_checknumber(L, 3), hi = luaL_checknumber(L, 4);
    const double y = uiRowY(L);
    Ui& u = ui(L);
    float mx, my;
    bool inside;
    int buttons;
    bool changed = false;
    const double x0 = u.x + u.width * 0.45, x1 = u.x + u.width - kGap;
    if (gameOf(L).mouse(&mx, &my, &inside, &buttons) && (buttons & 1) && inside && my * u.h >= y && my * u.h < y + kRow &&
        mx * u.w >= x0 && mx * u.w <= x1 && hi > lo) {
        double nv = lo + (mx * u.w - x0) / (x1 - x0) * (hi - lo);
        if (whole) nv = std::round(nv);
        changed = nv != v, v = nv;
    }
    v = std::clamp(v, lo, hi);
    gameOf(L).drawText(label, fx(L, u.x + kGap), fy(L, y + 5), fy(L, kText), uiColor(L, 1, 0xF2F2F7FF), 0, 0);
    gameOf(L).drawRect(fx(L, x0), fy(L, y + kRow * 0.45), fx(L, x1 - x0), fy(L, kRow * 0.1), 0x303840FF);
    gameOf(L).drawRect(fx(L, x0), fy(L, y + kRow * 0.45), fx(L, (x1 - x0) * (hi > lo ? (v - lo) / (hi - lo) : 0)), fy(L, kRow * 0.1), 0x3E9AFFFF);
    return lua_pushnumber(L, v), lua_pushboolean(L, changed), 2;
}
int uiSliderFloat(lua_State* L) { return uiSlider(L, false); }
int uiSliderInt(lua_State* L) { return uiSlider(L, true); }
int uiSeparator(lua_State* L) {
    const double y = uiRowY(L);
    gameOf(L).drawRect(fx(L, ui(L).x + kGap), fy(L, y + kRow / 2), fx(L, ui(L).width - 2 * kGap), fy(L, 1), 0x303840FF);
    return 0;
}
int uiSameLine(lua_State* L) { if (ui(L).row > 0) ui(L).row--; return 0; }  // the next row draws over the last: kept simple
int uiPushColor(lua_State* L) {
    static const char* const kTargets[] = {"window_bg", "text", "button", "button_hover", "border", "title_bg"};
    int slot = -1;
    if (lua_type(L, 1) == LUA_TNUMBER) slot = static_cast<int>(lua_tonumber(L, 1));
    else
        for (int i = 0; i < 6; i++)
            if (!strcmp(kTargets[i], luaL_checkstring(L, 1))) slot = i;
    if (slot < 0 || slot > 5) return LERR(L, "vise.ui.push_color: an unknown target");
    Ui& u = ui(L);
    u.pushed.push_back({slot, u.colors[slot]});
    u.colors[slot] = rgba(L, 2);
    return 0;
}
int uiPopColor(lua_State* L) {
    Ui& u = ui(L);
    for (int n = luaL_optinteger(L, 1, 1); n > 0 && !u.pushed.empty(); n--) {
        u.colors[u.pushed.back().first] = u.pushed.back().second;
        u.pushed.pop_back();
    }
    return 0;
}
int uiCanvasCreate(lua_State* L) {
    const int w = luaL_checkinteger(L, 1), h = luaL_checkinteger(L, 2);
    if (w < 1 || h < 1 || w > 4096 || h > 4096) return lua_pushnil(L), 1;
    std::vector<uint32_t> px(static_cast<size_t>(w) * h, 0);
    const int id = gameOf(L).pixels(-1, px.data(), w, h);
    if (id < 0) return lua_pushnil(L), 1;
    return lua_pushnumber(L, id), 1;
}
int uiCanvasUpdate(lua_State* L) {  // RGBA8 bytes; the size comes from the buffer and the stride
    const int id = luaL_checkinteger(L, 1);
    size_t n = 0;
    const auto* b = static_cast<const uint8_t*>(lua_tobuffer(L, 2, &n));
    if (!b) return LERR(L, "vise.ui.canvas_update: a buffer of RGBA8 pixels");
    const int stride = luaL_optinteger(L, 3, 0);
    if (stride <= 0) return lua_pushboolean(L, 0), 1;  // the width is needed to know the rows
    const int w = stride / 4, h = static_cast<int>(n / static_cast<size_t>(stride));
    std::vector<uint32_t> px(static_cast<size_t>(w) * h);
    for (int r = 0; r < h; r++)
        for (int c = 0; c < w; c++) {
            const uint8_t* p = b + r * stride + c * 4;
            const uint32_t a = p[3];  // premultiplied BGRA for ViceHook
            px[r * w + c] = a << 24 | (p[0] * a / 255) << 16 | (p[1] * a / 255) << 8 | (p[2] * a / 255);
        }
    return lua_pushboolean(L, gameOf(L).pixels(id, px.data(), w, h) >= 0), 1;
}
int uiCanvasDraw(lua_State* L) {
    gameOf(L).drawImage(luaL_checkinteger(L, 1), fx(L, luaL_checknumber(L, 2)), fy(L, luaL_checknumber(L, 3)),
                        fx(L, luaL_checknumber(L, 4)), fy(L, luaL_checknumber(L, 5)), static_cast<float>(luaL_optnumber(L, 6, 1)));
    return 0;
}
int uiCanvasDestroy(lua_State* L) { return lua_pushboolean(L, 1), 1; }
int uiPushFont(lua_State* L) { return lua_pushboolean(L, 0), 1; }
int uiPopFont(lua_State*) { return 0; }

// ---- vise.gameui, vise.story, vise.subtitle, vise.wardrobe, vise.shop, vise.spawn ----------------------------------

int gameuiGeneration(lua_State* L) { return lua_pushnumber(L, 1), 1; }
int gameuiStatus(lua_State* L) { return lua_pushstring(L, "ready"), 1; }
int noticeKind(lua_State* L, int i) {
    if (lua_type(L, i) == LUA_TNUMBER) return static_cast<int>(lua_tonumber(L, i));
    const std::string k = luaL_checkstring(L, i);
    return k == "toast" ? 11 : 4;  // tip, and the rest as a tip
}
// Choices: a prompt per choice on A, B, X and Y (hudPromptFor), at most four. PREFIX goes before each text.
constexpr uint32_t kChoiceButtons[] = {0x5181713D, 0x3B24C470, 0xE3BF959B, 0xD51B784F};  // INPUT_CONTEXT_A, _B, _X, _Y
bool makeChoices(lua_State* L, int list, const std::string& prefix, std::vector<int>* prompts) {
    const int n = lua_objlen(L, list);
    for (int i = 1; i <= n && i <= 4; i++) {
        lua_rawgeti(L, list, i);
        const std::string t = prefix + (lua_isstring(L, -1) ? lua_tostring(L, -1) : "");
        lua_pop(L, 1);
        const int id = gameOf(L).promptFor(t, kChoiceButtons[i - 1]);
        if (!id) {
            for (int p : *prompts) gameOf(L).hudClear(200, p);
            return prompts->clear(), false;
        }
        prompts->push_back(id);
    }
    return n > 0;
}
void dropChoice(lua_State* L, int id, bool notice) {
    auto& all = scriptOf(L).choices;
    for (auto it = all.begin(); it != all.end(); ++it)
        if (it->id == id && it->notice == notice) {
            for (int p : it->prompts) gameOf(L).hudClear(200, p);
            all.erase(it);
            return;
        }
}
// The choice pressed (1-based) closes the choices; 0 while none is; -1 when there are none by that id.
int pollChoice(lua_State* L, int id, bool notice) {
    for (auto& c : scriptOf(L).choices)
        if (c.id == id && c.notice == notice) {
            for (size_t i = 0; i < c.prompts.size(); i++)
                if (gameOf(L).hudPromptPressed(c.prompts[i])) return dropChoice(L, id, notice), static_cast<int>(i + 1);
            return 0;
        }
    return -1;
}
// A notice or HUD message; with ANSWERS (argument 6), a prompt per answer that hud_poll reads.
int showWithAnswers(lua_State* L, int kind, const char* none) {
    const int id = gameOf(L).hudShow(kind, luaL_optstring(L, 2, ""), luaL_optstring(L, 3, ""), static_cast<float>(luaL_optnumber(L, 5, 5)));
    if (!id) return failWith(L, none);
    if (lua_istable(L, 6)) {
        Script::Choice c{id, {}, true};
        if (makeChoices(L, 6, "", &c.prompts)) scriptOf(L).choices.push_back(c);
    }
    return lua_pushnumber(L, id), 1;
}
int gameuiNotice(lua_State* L) { return showWithAnswers(L, noticeKind(L, 1) == 11 ? 11 : 4, "the game took no notice"); }
int gameuiHud(lua_State* L) { return showWithAnswers(L, luaL_checkinteger(L, 1), "the game took no message"); }
int gameuiHudPoll(lua_State* L) {
    const int r = pollChoice(L, luaL_checkinteger(L, 1), true);
    return lua_pushnumber(L, r < 0 ? 0 : r), 1;  // a notice with no answers never has one
}
int gameuiCancel(lua_State* L) {
    const int id = luaL_checkinteger(L, 1);
    gameOf(L).hudClear(4, id);
    dropChoice(L, id, true);
    return lua_pushboolean(L, 1), 1;
}
int gameuiGroup(lua_State* L) {
    const std::string heading = luaL_optstring(L, 1, "");
    luaL_checktype(L, 2, LUA_TTABLE);
    if (lua_objlen(L, 2) > 4) return failWith(L, "at most 4 choices (A, B, X and Y)");
    Script& s = scriptOf(L);
    Script::Choice c{s.nextId++, {}, false};
    if (!makeChoices(L, 2, heading.empty() ? heading : heading + " ", &c.prompts)) return failWith(L, "the game took no prompt");
    s.choices.push_back(c);
    return lua_pushnumber(L, c.id), 1;
}
int gameuiGroupPoll(lua_State* L) {
    const int r = pollChoice(L, luaL_checkinteger(L, 1), false);
    if (r < 0) return failWith(L, "no group by that id");
    return lua_pushnumber(L, r), 1;
}
int gameuiGroupClose(lua_State* L) { dropChoice(L, luaL_checkinteger(L, 1), false); return lua_pushboolean(L, 1), 1; }
int gameuiPrompt(lua_State* L) {
    const int id = gameOf(L).hudShow(200, "", luaL_checkstring(L, 1), 0);
    if (!id) return failWith(L, "the game took no prompt");
    scriptOf(L).prompts.push_back(id);
    return lua_pushnumber(L, id), 1;
}
int gameuiPromptPressed(lua_State* L) { return lua_pushboolean(L, gameOf(L).hudPromptPressed(luaL_checkinteger(L, 1))), 1; }
int gameuiPromptHide(lua_State* L) {
    const int id = luaL_checkinteger(L, 1);
    gameOf(L).hudClear(200, id);
    auto& mine = scriptOf(L).prompts;
    mine.erase(std::remove(mine.begin(), mine.end(), id), mine.end());
    return lua_pushboolean(L, 1), 1;
}
int gameuiMissionFlag(lua_State* L) {
    VhFlow f{};
    if (!gameOf(L).flowState(&f)) return nilWith(L, "the story flow can't be read");
    return lua_pushboolean(L, !f.ticking), 1;
}
int notYet(lua_State* L) { return failWith(L, kNotYet); }
int notYetNil(lua_State* L) { return nilWith(L, kNotYet); }
int returnFalse(lua_State* L) { return lua_pushboolean(L, 0), 1; }
int returnZero(lua_State* L) { return lua_pushnumber(L, 0), 1; }
int returnNil(lua_State* L) { return lua_pushnil(L), 1; }
int returnEmpty(lua_State* L) { return lua_newtable(L), 1; }
// Text labels (ViceHook's textLabelSet): by hash, or a key made for a text of the script's own
int textSet(lua_State* L) {
    Script& s = scriptOf(L);
    const uint32_t id = static_cast<uint32_t>(check64(L, 1));
    if (!id || !s.host->game().labelSet(id, luaL_checkstring(L, 2))) return failWith(L, "the label was not set");
    if (std::find(s.labels.begin(), s.labels.end(), id) == s.labels.end()) s.labels.push_back(id);
    return lua_pushboolean(L, 1), 1;
}
int textClear(lua_State* L) {
    Script& s = scriptOf(L);
    const uint32_t id = static_cast<uint32_t>(check64(L, 1));
    s.host->game().labelClear(id);
    s.labels.erase(std::remove(s.labels.begin(), s.labels.end(), id), s.labels.end());
    return lua_pushboolean(L, 1), 1;
}
int textKey(lua_State* L) {  // a label hash of our own for TEXT: the script's name and the text, hashed
    Script& s = scriptOf(L);
    const char* text = luaL_checkstring(L, 1);
    const uint32_t id = joaat(("vh_luau_" + s.name + "_" + text).c_str(), false) | 0x80000000u;
    if (!s.host->game().labelSet(id, text)) return failWith(L, "the label was not set");
    if (std::find(s.labels.begin(), s.labels.end(), id) == s.labels.end()) s.labels.push_back(id);
    return lua_pushnumber(L, id), 1;
}
int phoneAppAdd(lua_State* L) {
    const uint32_t id = joaat(luaL_checkstring(L, 1), false);
    const uint64_t icon = lua_isnoneornil(L, 3) ? 0 : check64(L, 3);
    if (!gameOf(L).phoneAdd(id, icon)) return failWith(L, "the phone took no tile");
    return lua_pushnumber(L, id), 1;
}
int phoneAppRemove(lua_State* L) {
    return lua_pushboolean(L, gameOf(L).phoneRemove(static_cast<uint32_t>(luaL_checknumber(L, 1)))), 1;
}
int phoneAppPoll(lua_State* L) {
    const int n = gameOf(L).phoneShown(static_cast<uint32_t>(luaL_checknumber(L, 1)));
    if (n < 0) return failWith(L, "no such tile");
    return lua_pushnumber(L, n), 1;
}

int storyRun(lua_State* L) {
    std::string node;
    if (lua_type(L, 1) == LUA_TSTRING) node = lua_tostring(L, 1);
    else { char b[16]; snprintf(b, sizeof(b), "0x%08X", static_cast<uint32_t>(luaL_checknumber(L, 1))); node = b; }
    std::string out;
    const int ok = gameOf(L).flowRun("launch " + node, &out);
    if (!ok) return nilWith(L, out.c_str());
    return lua_pushboolean(L, 1), 1;
}
int storyFlow(lua_State* L, int what) {
    VhFlow f{};
    if (!gameOf(L).flowState(&f)) return nilWith(L, "the story flow can't be read");
    if (what == 0) return lua_pushboolean(L, !f.ticking), 1;
    if (what == 1) return lua_pushboolean(L, f.running), 1;
    if (what == 2) return lua_pushnumber(L, f.activeNodes), 1;
    lua_createtable(L, 0, 4);
    lua_pushboolean(L, f.running), lua_setfield(L, -2, "running");
    lua_pushboolean(L, f.ticking), lua_setfield(L, -2, "ticking");
    lua_pushboolean(L, f.busy), lua_setfield(L, -2, "busy");
    lua_pushnumber(L, f.activeNodes), lua_setfield(L, -2, "active");
    return 1;
}
int storyMissionActive(lua_State* L) { return storyFlow(L, 0); }
int storyIsRunning(lua_State* L) { return storyFlow(L, 1); }
int storyActiveCount(lua_State* L) { return storyFlow(L, 2); }
int storyStatus(lua_State* L) { return storyFlow(L, 3); }
int storyActiveNode(lua_State* L) {
    std::vector<uint32_t> ids;
    if (gameOf(L).flowActive(&ids) < 0) return nilWith(L, "the story flow can't be read");
    const int i = luaL_checkinteger(L, 1);
    if (i < 0 || i >= static_cast<int>(ids.size())) return nilWith(L, "no such node");
    return lua_pushnumber(L, ids[i]), 1;
}
int storyRefresh(lua_State* L) { return lua_pushboolean(L, 1), 1; }
int storyPass(lua_State* L) {
    char b[48];
    snprintf(b, sizeof(b), "pass 0x%08X", static_cast<uint32_t>(luaL_checknumber(L, 1)));
    std::string out;
    if (!gameOf(L).flowRun(b, &out)) return nilWith(L, out.c_str());
    return lua_pushboolean(L, 1), 1;
}
int storyList(lua_State* L) {
    const auto list = gameOf(L).missions();
    lua_createtable(L, static_cast<int>(list.size()), 0);
    for (size_t i = 0; i < list.size(); i++) {
        lua_createtable(L, 0, 4);
        lua_pushnumber(L, list[i].node), lua_setfield(L, -2, "hash");
        lua_pushstring(L, list[i].title.c_str()), lua_setfield(L, -2, "name");
        lua_pushstring(L, list[i].id.c_str()), lua_setfield(L, -2, "id");
        lua_pushnumber(L, list[i].chapter), lua_setfield(L, -2, "chapter");
        lua_rawseti(L, -2, static_cast<int>(i + 1));
    }
    return 1;
}
int subtitleShow(lua_State* L) {
    const int id = gameOf(L).hudShow(100, "", luaL_checkstring(L, 1), static_cast<float>(luaL_optnumber(L, 2, 4000) / 1000));
    if (!id) return nilWith(L, "the game took no subtitle");
    return lua_pushnumber(L, id), 1;
}
int subtitleClear(lua_State* L) { gameOf(L).hudClear(100, static_cast<int>(luaL_optnumber(L, 1, 0))); return lua_pushboolean(L, 1), 1; }

// vise.anim: a clip on a ped, the same way ViceHook's vh.anim plays one (menu/luahost.cpp)
bool callN(lua_State* L, const char* name, std::vector<uint64_t> cells, uint64_t* ret = nullptr) {
    const LuaNative* n = findNative(name);
    uint64_t r[4] = {};
    std::string why;
    const bool ok = n && gameOf(L).native(n->id, cells.data(), static_cast<int>(cells.size()), r, &why);
    if (ret) *ret = r[0];
    return ok;
}
Entity handleArg(lua_State* L, int i) {
    size_t n = 0;
    const char* h = luaL_checklstring(L, i, &n);
    if (n != 16) luaL_error(L, "a handle is 16 bytes");
    Entity e;
    memcpy(&e, h, 16);
    return e;
}
uint64_t animHash(lua_State* L, int i) { return hashArg(L, i); }
int animHashL(lua_State* L) { return lua_pushnumber(L, hashArg(L, 1)), 1; }
bool loaded(lua_State* L, uint64_t d) { uint64_t r = 0; return callN(L, "STREAMING::HAS_ANIM_DICT_LOADED", {d}, &r) && static_cast<uint32_t>(r); }
int animExists(lua_State* L) { uint64_t r = 0; return lua_pushboolean(L, callN(L, "STREAMING::DOES_ANIM_DICT_EXIST", {animHash(L, 1)}, &r) && static_cast<uint32_t>(r)), 1; }
int animRequest(lua_State* L) { const uint64_t d = animHash(L, 1); callN(L, "STREAMING::REQUEST_ANIM_DICT", {d}); return lua_pushboolean(L, loaded(L, d)), 1; }
int animLoaded(lua_State* L) { return lua_pushboolean(L, loaded(L, animHash(L, 1))), 1; }
int animRelease(lua_State* L) { return lua_pushboolean(L, callN(L, "STREAMING::REMOVE_ANIM_DICT", {animHash(L, 1)})), 1; }
int animPlay(lua_State* L) {
    const Entity e = handleArg(L, 1);
    const uint64_t d = animHash(L, 2), c = animHash(L, 3);
    bool loop = false;
    if (lua_istable(L, 4)) lua_getfield(L, 4, "loop"), loop = lua_toboolean(L, -1), lua_pop(L, 1);
    callN(L, "STREAMING::REQUEST_ANIM_DICT", {d});
    lua_createtable(L, 0, 2);
    if (!loaded(L, d)) return lua_pushboolean(L, 0), lua_setfield(L, -2, "ok"), lua_pushstring(L, "loading"), lua_setfield(L, -2, "status"), 1;
    alignas(16) uint8_t b[0x100] = {};
    auto put = [&](int at, const void* v, size_t n) { memcpy(b + 8 + at, v, n); };
    const uint32_t ids[] = {static_cast<uint32_t>(d), static_cast<uint32_t>(c)};
    const float one = 1.f, blend = 0.125f, minusOne = -1.f;
    const int32_t forever = -1;
    const uint64_t flags[] = {loop ? 1u : 0u, 1, 0x8000};
    put(0, ids, 8), put(12, &one, 4), put(16, &one, 4), put(24, &blend, 4), put(28, &blend, 4), put(32, &forever, 4);
    put(48, flags, 24), put(72, &minusOne, 4);
    const bool ok = callN(L, "TASK::CLEAR_PED_TASKS", {e.a, e.b, 1, 0}) &&
                    callN(L, "TASK::PLAY_ENTITY_SCRIPTED_ANIM", {e.a, e.b, reinterpret_cast<uint64_t>(b)});
    lua_pushboolean(L, ok), lua_setfield(L, -2, "ok");
    lua_pushstring(L, ok ? "playing" : "not in this game"), lua_setfield(L, -2, "status");
    return 1;
}
int animStop(lua_State* L) {
    const Entity e = handleArg(L, 1);
    if (lua_isnoneornil(L, 2)) return lua_pushboolean(L, callN(L, "TASK::CLEAR_PED_TASKS", {e.a, e.b, 1, 0})), 1;
    float blend = static_cast<float>(luaL_optnumber(L, 4, 1));
    uint64_t f = 0;
    memcpy(&f, &blend, 4);
    return lua_pushboolean(L, callN(L, "TASK::STOP_ANIM_TASK", {e.a, e.b, animHash(L, 2), animHash(L, 3), f})), 1;
}
int animPlaying(lua_State* L) {
    const Entity e = handleArg(L, 1);
    uint64_t r = 0;
    return lua_pushboolean(L, callN(L, "ENTITY::IS_ENTITY_PLAYING_ANIM", {e.a, e.b, animHash(L, 2), animHash(L, 3),
                                                                           static_cast<uint64_t>(luaL_optinteger(L, 4, 3))}, &r) &&
                                  static_cast<uint32_t>(r)), 1;
}

// ---- require: scripts\lib\<name>.luau only ---------------------------------------------------------------------------

bool compileInto(lua_State* L, const std::string& source, const std::string& chunk, std::string* why) {
    lua_CompileOptions opts{};
    opts.optimizationLevel = 1;
    opts.debugLevel = 1;
    size_t n = 0;
    char* bc = luau_compile(source.data(), source.size(), &opts, &n);
    const int st = luau_load(L, chunk.c_str(), bc, n, 0);
    free(bc);
    if (st != 0) return *why = lua_tostring(L, -1) ? lua_tostring(L, -1) : "load failed", lua_pop(L, 1), false;
    return true;
}
int viseRequire(lua_State* L) {
    const std::string name = luaL_checkstring(L, 1);
    for (char c : name)
        if (!(isalnum(static_cast<unsigned char>(c)) || c == '_' || c == '-' || c == '.'))
            return LERR(L, "require: \"%s\" is not a module name (scripts/lib/<name>.luau)", name.c_str());
    if (name.find("..") != std::string::npos) return LERR(L, "require: \"%s\" is not a module name", name.c_str());
    lua_getfield(L, LUA_REGISTRYINDEX, "vise.modules");
    lua_getfield(L, -1, name.c_str());
    if (!lua_isnil(L, -1)) return 1;
    lua_pop(L, 1);
    std::string rel = name;
    std::replace(rel.begin(), rel.end(), '.', '\\');
    std::string text, why;
    if (!readAll(scriptOf(L).host->dir() + L"\\lib\\" + wide(rel) + L".luau", &text))
        return LERR(L, "require: no scripts/lib/%s.luau", name.c_str());
    lua_pushboolean(L, 1), lua_setfield(L, -2, name.c_str());  // a module that requires itself gets true, not a loop
    if (!compileInto(L, text, "=lib/" + name, &why)) return LERR(L, "%s", why.c_str());
    // its own environment, reading the script's globals
    lua_newtable(L);
    lua_newtable(L);
    lua_pushvalue(L, LUA_GLOBALSINDEX);
    lua_setfield(L, -2, "__index");
    lua_setmetatable(L, -2);
    lua_setfenv(L, -2);
    lua_call(L, 0, 1);
    if (lua_isnil(L, -1)) lua_pop(L, 1), lua_pushboolean(L, 1);
    lua_pushvalue(L, -1);
    lua_setfield(L, -3, name.c_str());
    return 1;
}

// ---- the vise table ----------------------------------------------------------------------------------------------

void lib(lua_State* L, const char* name, const luaL_Reg* fns) {
    lua_newtable(L);
    for (; fns->name; fns++) lua_pushcfunction(L, fns->func, fns->name), lua_setfield(L, -2, fns->name);
    lua_setfield(L, -2, name);
}
void openVise(lua_State* L) {
    lua_newtable(L);
    static const luaL_Reg top[] = {
        {"log", viseLog}, {"on_tick", viseOnTick}, {"on_unload", viseOnUnload}, {"wait", viseWait}, {"joaat", viseJoaat},
        {"joaat_lit", viseJoaatLit}, {"mm3_64", viseMm3}, {"version", viseVersion}, {"platform", visePlatform},
        {"stats", viseStats}, {nullptr, nullptr}};
    for (const luaL_Reg* f = top; f->name; f++) lua_pushcfunction(L, f->func, f->name), lua_setfield(L, -2, f->name);
    static const luaL_Reg perf[] = {{"stats", perfStats}, {"reset", perfReset}, {nullptr, nullptr}};
    lib(L, "perf", perf);
    static const luaL_Reg hot[] = {{"keep", hotKeep}, {"take", hotTake}, {nullptr, nullptr}};
    lib(L, "hot", hot);
    static const luaL_Reg exp[] = {{"provide", exportsProvide}, {"revoke", exportsRevoke}, {"has", exportsHas},
                                   {"call", exportsCall}, {"list", exportsList}, {nullptr, nullptr}};
    lib(L, "exports", exp);
    static const luaL_Reg nat[] = {{"available", nativeAvailable}, {"resolve", nativeResolve}, {"handle_valid", nativeHandleValid},
                                   {"call", nativeCall}, {"interface_call", nativeInterface}, {nullptr, nullptr}};
    lib(L, "native", nat);
    static const luaL_Reg mem[] = {{"read", memoryRead}, {"read_string", memoryString}, {nullptr, nullptr}};
    lib(L, "memory", mem);
    static const luaL_Reg in[] = {{"is_key_down", inputDown}, {"is_down", inputDown}, {"just_pressed", inputPressed},
        {"pad_connected", padConnected}, {"pad_is_down", padDown}, {"pad_just_pressed", padPressed}, {"pad_axis", padAxis},
        {"pad_type", padType}, {"pad_name", padName}, {"pad_backend", padBackend}, {"external_menu_open", externalMenuOpen},
        {nullptr, nullptr}};
    lib(L, "input", in);
    static const luaL_Reg ev[] = {{"on", eventsOn}, {"off", eventsOff}, {"emit", eventsEmit}, {nullptr, nullptr}};
    lib(L, "events", ev);
    static const luaL_Reg tm[] = {{"after", timerAfter}, {"every", timerEvery}, {"cancel", timerCancel}, {"clear", timerClear}, {nullptr, nullptr}};
    lib(L, "timer", tm);
    static const luaL_Reg st[] = {{"get", storageGet}, {"set", storageSet}, {"remove", storageRemove}, {"clear", storageClear},
                                  {"keys", storageKeys}, {nullptr, nullptr}};
    lib(L, "storage", st);
    static const luaL_Reg au[] = {{"play", audioPlay}, {"play_at", audioPlayAt}, {"move", audioMove}, {"stop", audioStop},
                                  {"playing", audioPlaying}, {"listener", audioListener}, {nullptr, nullptr}};
    lib(L, "audio", au);
    static const luaL_Reg mn[] = {{"sync", menuSync}, {"poll_cmd", menuPoll}, {nullptr, nullptr}};
    lib(L, "menu", mn);
    static const luaL_Reg u[] = {{"available", uiAvailable}, {"on_menu", uiOn}, {"on_hud", uiOn}, {"window", uiWindow},
        {"text", uiText}, {"button", uiButton}, {"checkbox", uiCheckbox}, {"slider_float", uiSliderFloat},
        {"slider_int", uiSliderInt}, {"separator", uiSeparator}, {"same_line", uiSameLine}, {"push_color", uiPushColor},
        {"pop_color", uiPopColor}, {"draw_rect", uiDrawRect}, {"draw_text", uiDrawText}, {"draw_line", uiDrawLine},
        {"draw_image", uiDrawImage}, {"load_font", uiLoadFont}, {"push_font", uiPushFont}, {"pop_font", uiPopFont},
        {"measure_text", uiMeasure}, {"canvas_create", uiCanvasCreate}, {"canvas_update", uiCanvasUpdate},
        {"canvas_draw", uiCanvasDraw}, {"canvas_destroy", uiCanvasDestroy}, {"viewport_size", uiViewport},
        {"push_clip_rect", uiClip}, {"pop_clip_rect", uiUnclip}, {"draw_rect_outline", uiDrawOutline}, {nullptr, nullptr}};
    lib(L, "ui", u);
    // vise.gameui: the HUD parts ViceHook has; the rest answer false and "not in ViceHook yet"
    lua_newtable(L);
    static const luaL_Reg gu[] = {{"generation", gameuiGeneration}, {"available", uiAvailable}, {"status", gameuiStatus},
        {"notice", gameuiNotice}, {"cancel", gameuiCancel}, {"hud", gameuiHud}, {"hud_poll", gameuiHudPoll}, {"prompt", gameuiPrompt},
        {"prompt_pressed", gameuiPromptPressed}, {"prompt_hide", gameuiPromptHide}, {"group", gameuiGroup}, {"group_poll", gameuiGroupPoll},
        {"group_close", gameuiGroupClose}, {"page", notYet}, {"page_update", notYet}, {"page_poll", notYet}, {"page_close", notYet},
        {"picture_load", notYet}, {"picture_rgba", notYet}, {"picture_release", notYet}, {"picture_bind", notYet},
        {"mission_flag", gameuiMissionFlag}, {"save_get", notYet}, {"save_set", notYet}, {"game_atlas", notYetNil},
        {"texture_set", notYetNil}, {"texture_set_release", notYet}, {"phone_contact_add", notYet},
        {"phone_contact_remove", notYet}, {"phone_contact_poll", notYet}, {"text_key", textKey}, {"text_key_release", textClear},
        {"text_set", textSet}, {"text_clear", textClear}, {nullptr, nullptr}};
    for (const luaL_Reg* f = gu; f->name; f++) lua_pushcfunction(L, f->func, f->name), lua_setfield(L, -2, f->name);
    static const luaL_Reg phone[] = {{"app_add", phoneAppAdd}, {"app_remove", phoneAppRemove}, {"app_poll", phoneAppPoll},
        {"home_apps", notYet}, {"unlocked_apps", notYet}, {"home_status", notYet}, {"selected_app", notYet},
        {"open_app", notYet}, {"messages", notYet}, {"reminders", notYet}, {"app_lock", notYet}, {"label_watch", notYet},
        {"label_show", notYet}, {"label_rows", notYet}, {"reminder_add", notYet}, {"message_send", notYet},
        {"feed_post", notYet}, {"wallpaper_set", notYet}, {"picture_set", notYet}, {"is_open", returnFalse},
        {"screen_rect", returnNil}, {"set_screen_rect", notYet}, {"call_show", notYet}, {"call_update", notYet},
        {"call_end", notYet}, {"call_state", notYet}, {"screen_state", notYet}, {"overlay_set", notYet}, {nullptr, nullptr}};
    lib(L, "phone", phone);
    static const luaL_Reg pause[] = {{"row_add", notYet}, {"row_remove", notYet}, {nullptr, nullptr}};
    lib(L, "pause", pause);
    static const luaL_Reg sets[] = {{"section_add", notYet}, {"section_remove", notYet}, {"row_add", notYet}, {"row_remove", notYet}, {nullptr, nullptr}};
    lib(L, "settings", sets);
    static const luaL_Reg radio[] = {{"station_add", notYet}, {"station_remove", notYet}, {"tile_set", notYet}, {nullptr, nullptr}};
    lib(L, "radio", radio);
    static const luaL_Reg map[] = {{"style_add", notYet}, {"style_remove", notYet}, {"sprite_add", notYet}, {"sprite_remove", notYet},
                                   {"sprite_swap", notYet}, {"row_add", notYet}, {"row_remove", notYet}, {nullptr, nullptr}};
    lib(L, "map", map);
    lua_setfield(L, -2, "gameui");
    static const luaL_Reg story[] = {{"run_flow", storyRun}, {"is_mission_active", storyMissionActive}, {"list_missions", storyList},
        {"flow_status", storyStatus}, {"flow_is_running", storyIsRunning}, {"flow_active_count", storyActiveCount},
        {"flow_active_node", storyActiveNode}, {"flow_refresh", storyRefresh}, {"flow_pass_node", storyPass}, {nullptr, nullptr}};
    lib(L, "story", story);
    static const luaL_Reg sub[] = {{"show", subtitleShow}, {"clear", subtitleClear}, {nullptr, nullptr}};
    lib(L, "subtitle", sub);
    static const luaL_Reg ward[] = {{"count", notYetNil}, {"get", notYetNil}, {"has", notYetNil}, {"add", notYetNil}, {nullptr, nullptr}};
    lib(L, "wardrobe", ward);
    lua_newtable(L);
    static const luaL_Reg anim[] = {{"hash", animHashL}, {"dict_exists", animExists}, {"request_dict", animRequest},
        {"has_dict_loaded", animLoaded}, {"release_dict", animRelease}, {"play", animPlay}, {"stop", animStop},
        {"is_playing", animPlaying}, {"list_custom", returnEmpty}, {nullptr, nullptr}};
    for (const luaL_Reg* f = anim; f->name; f++) lua_pushcfunction(L, f->func, f->name), lua_setfield(L, -2, f->name);
    static const luaL_Reg pose[] = {{"set", notYet}, {"clear", notYet}, {"clear_all", notYet}, {"is_available", returnFalse}, {nullptr, nullptr}};
    lib(L, "pose", pose);
    static const luaL_Reg graph[] = {{"list", returnEmpty}, {"has", returnFalse}, {"send_signal", returnFalse},
        {"trigger_event", returnFalse}, {"set_bool", returnFalse}, {"set_float", returnFalse}, {"set_int", returnFalse},
        {"set_hash", returnFalse}, {"get_bool", returnFalse}, {"get_float", returnFalse}, {"get_int", returnFalse},
        {"get_hash", returnFalse}, {"request_transition", returnFalse}, {nullptr, nullptr}};
    lib(L, "graph", graph);
    lua_newtable(L), lua_setfield(L, -2, "flags");
    lua_newtable(L), lua_setfield(L, -2, "ik_flags");
    lua_setfield(L, -2, "anim");
    static const luaL_Reg shop[] = {{"is_available", returnFalse}, {"add_item", notYet}, {"remove_item", notYet},
                                    {"clear", notYet}, {"observed_count", returnZero}, {nullptr, nullptr}};
    lib(L, "shop", shop);
    static const luaL_Reg spawn[] = {{"available", returnFalse}, {"is_enabled", returnFalse}, {"set_enabled", returnFalse},
        {"stats", returnNil}, {"add_rule", notYet}, {"on_ped", notYet}, {"on_vehicle", notYet}, {"on_spawn", notYet},
        {"remove", returnFalse}, {"clear", returnZero}, {nullptr, nullptr}};
    lib(L, "spawn", spawn);
    lua_setglobal(L, "vise");
    lua_pushcfunction(L, viseWait, "WAIT"), lua_setglobal(L, "WAIT");
    lua_pushcfunction(L, viseRequire, "require"), lua_setglobal(L, "require");
}
// Written in Luau: vise.time over os, and vise.perf.now_ms
const char* kPrelude = R"(
local os = os
vise.time = {
  now = function(fields) return os.time(fields) end,
  date = function(format, t) return os.date(format, t) end,
  clock = function() return os.clock() end,
  diff = function(a, b) return os.difftime(a, b) end,
}
vise.perf.now_ms = function() return os.clock() * 1000 end
)";

void* alloc(void* ud, void* ptr, size_t osize, size_t nsize) {
    auto* s = static_cast<Script*>(ud);
    if (nsize == 0) {
        free(ptr);
        s->mem -= osize;
        return nullptr;
    }
    if (nsize > osize && s->mem + (nsize - osize) > Host::kMemCap) return nullptr;
    void* p = realloc(ptr, nsize);
    if (p) s->mem = s->mem - osize + nsize;
    return p;
}
void interrupt(lua_State* L, int gc) {
    if (gc >= 0) return;
    Script& s = scriptOf(L);
    if (--s.budget < 0) {
        s.budget = Host::kBudget;  // the error's own unwinding may pass more safepoints
        luaL_error(L, "the call ran too long (an endless loop?)");
    }
}

}  // namespace

// ---- Host ----------------------------------------------------------------------------------------------------------

Host::~Host() { close(); }

// VISE::_SET_TEXT_LABEL "u32,str->b", _CLEAR_TEXT_LABEL "u32->b", _GET_TEXT_LABEL "u32->str"
void Host::builtinDefaults() {
    builtins_["VISE::_SET_TEXT_LABEL"] = [this](const uint64_t* c, int n, uint64_t* r, std::string* why) {
        if (n != 2 || !c[1]) return *why = "takes a label and a text", false;
        return r[0] = game_.labelSet(static_cast<uint32_t>(c[0]), reinterpret_cast<const char*>(c[1])), true;
    };
    builtins_["VISE::_CLEAR_TEXT_LABEL"] = [this](const uint64_t* c, int n, uint64_t* r, std::string* why) {
        if (n != 1) return *why = "takes a label", false;
        return game_.labelClear(static_cast<uint32_t>(c[0])), r[0] = 1, true;
    };
    builtins_["VISE::_GET_TEXT_LABEL"] = [this](const uint64_t* c, int n, uint64_t* r, std::string* why) {
        if (n != 1) return *why = "takes a label", false;
        r[0] = game_.labelGet(static_cast<uint32_t>(c[0]), &labelOut_) ? reinterpret_cast<uint64_t>(labelOut_.c_str()) : 0;
        return true;
    };
    // Time-cycle variables (ViceHook's timecycleVarSet/Clear/Get, W6). _GET gives this frame's value, so while a
    // variable is held it reads the held value, where VISE gives the game's own from under it.
    builtins_["VISE::_SET_TIMECYCLE_VAR_OVERRIDE"] = [this](const uint64_t* c, int n, uint64_t* r, std::string* why) {
        if (n != 2) return *why = "takes a variable and a value", false;
        float v;
        memcpy(&v, &c[1], 4);
        const uint32_t var = static_cast<uint32_t>(c[0]);
        r[0] = var && game_.timecycleVarSet(var, v);
        if (r[0]) held_.insert(var);
        return true;
    };
    builtins_["VISE::_CLEAR_TIMECYCLE_VAR_OVERRIDE"] = [this](const uint64_t* c, int n, uint64_t* r, std::string* why) {
        if (n != 1) return *why = "takes a variable", false;
        const uint32_t var = static_cast<uint32_t>(c[0]);
        r[0] = var && held_.erase(var) > 0;  // 0 would clear every variable, other mods' too
        if (r[0]) game_.timecycleVarClear(var);
        return true;
    };
    builtins_["VISE::_GET_TIMECYCLE_VAR"] = [this](const uint64_t* c, int n, uint64_t* r, std::string* why) {
        if (n != 1) return *why = "takes a variable", false;
        float v = NAN;
        if (!game_.timecycleVarGet(static_cast<uint32_t>(c[0]), &v)) v = NAN;
        uint64_t x = 0;
        memcpy(&x, &v, 4);
        return r[0] = x, true;
    };
}

Script* Host::find(const std::string& name) {
    for (auto& s : scripts_)
        if (s->name == name) return s.get();
    return nullptr;
}

bool Host::run(Script& s, lua_State* L, int nargs) {
    s.budget = kBudget;
    const uint64_t t0 = GetTickCount64();
    const int st = lua_pcall(L, nargs, 0, 0);
    s.tickMs += GetTickCount64() - t0;
    if (st != LUA_OK) {
        const std::string why = lua_tostring(L, -1) ? lua_tostring(L, -1) : "error";
        lua_pop(L, 1);
        fail(s, why);
        return false;
    }
    return true;
}

void Host::dropGameThings(Script& s) {
    for (int id : s.sounds) game_.soundStop(id);
    for (uint32_t id : s.labels) game_.labelClear(id);
    for (int id : s.prompts) game_.hudClear(200, id);
    for (auto& c : s.choices)
        for (int p : c.prompts) game_.hudClear(200, p);
    s.sounds.clear(), s.labels.clear(), s.prompts.clear(), s.choices.clear();
}

void Host::fail(Script& s, const std::string& why) {
    if (!s.on) return;
    s.on = false;
    s.error = why;
    dropGameThings(s);
    s.ticks.clear(), s.timers.clear(), s.subs.clear(), s.uiFns.clear();
    for (auto it = exports_.begin(); it != exports_.end();) it = it->second.first == &s ? exports_.erase(it) : std::next(it);
    s.exports.clear();
    game_.log("Luau script " + s.name + " turned off: " + why);
    game_.notify("Luau script " + s.name + " turned off: " + why.substr(0, why.find('\n')));
}

bool Host::load(Script& s) {
    std::string text, why;
    s.stamp = fileStamp(s.path);
    if (!readAll(s.path, &text)) return s.error = "can't read the file", false;
    if (text.size() > 256 * 1024) return s.error = "over the 256 KiB source limit", false;
    s.mem = 0;
    lua_State* L = lua_newstate(alloc, &s);
    if (!L) return s.error = "no memory for a VM", false;
    s.L = L;
    lua_callbacks(L)->userdata = &s;
    lua_callbacks(L)->interrupt = interrupt;
    luaL_openlibs(L);
    openVise(L);
    lua_newtable(L), lua_setfield(L, LUA_REGISTRYINDEX, "vise.modules");
    s.budget = kBudget;
    if (!compileInto(L, kPrelude, "=prelude", &why)) return s.error = "prelude: " + why, false;
    if (lua_pcall(L, 0, 0, 0) != LUA_OK) return s.error = std::string("prelude: ") + (lua_tostring(L, -1) ? lua_tostring(L, -1) : "error"), false;
    luaL_sandbox(L);  // the libraries and vise read-only; the script's own globals in its thread
    lua_State* T = lua_newthread(L);
    lua_ref(L, -1);
    lua_pop(L, 1);
    luaL_sandboxthread(T);
    if (!compileInto(T, text, "=" + s.name + ".luau", &why)) return s.error = why, false;
    s.on = true;
    s.budget = kBudget;
    if (lua_pcall(T, 0, 0, 0) != LUA_OK) {
        s.error = lua_tostring(T, -1) ? lua_tostring(T, -1) : "error";
        s.on = false;
        return false;
    }
    return s.on;
}

void Host::unload(Script& s, const char* reason) {
    if (s.on && s.L) {
        if (reason) {
            for (auto it = s.unloadFns.rbegin(); it != s.unloadFns.rend() && s.on; ++it) {
                lua_getref(s.L, *it);
                lua_pushstring(s.L, reason);
                run(s, s.L, 1);
            }
            lua_getfield(s.L, LUA_REGISTRYINDEX, "vise.hot");  // vise.hot.keep's provider: its value for the next load
            if (!strcmp(reason, "reload") && lua_isnumber(s.L, -1) && s.on) {
                lua_getref(s.L, static_cast<int>(lua_tonumber(s.L, -1)));
                if (lua_pcall(s.L, 0, 1, 0) == LUA_OK) {
                    std::string json, why;
                    if (encode(s.L, -1, json, 0, &why)) kept_[s.name] = json;
                }
            }
            lua_settop(s.L, 0);
        }
    }
    dropGameThings(s);
    for (auto it = exports_.begin(); it != exports_.end();) it = it->second.first == &s ? exports_.erase(it) : std::next(it);
    s.on = false;
    if (s.L) lua_close(s.L);
    s.L = nullptr;
}

void Host::close(const char* reason) {
    for (auto& s : scripts_) unload(*s, reason);
    scripts_.clear();
    for (uint32_t var : held_) game_.timecycleVarClear(var);
    held_.clear();
}

int Host::loadAll(const std::wstring& dir) {
    close(scripts_.empty() ? nullptr : "reload");
    dir_ = dir;
    std::vector<std::wstring> files;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*.luau").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) files.push_back(fd.cFileName);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    std::sort(files.begin(), files.end());
    int running = 0;
    for (auto& f : files) {
        auto s = std::make_unique<Script>();
        s->name = narrow(f.substr(0, f.size() - 5));
        s->path = dir + L"\\" + f;
        s->host = this;
        scripts_.push_back(std::move(s));
        Script& sc = *scripts_.back();
        if (load(sc)) running++;
        else game_.log("Luau script " + sc.name + " not loaded: " + sc.error);
    }
    char line[96];
    snprintf(line, sizeof(line), "Luau scripts: %d of %d running", running, static_cast<int>(scripts_.size()));
    game_.log(line);
    return running;
}

// An edit: the new version loads beside the old, which gives way only when it loaded (an edit that fails changes
// nothing). The old one's vise.on_unload("reload") and vise.hot.keep run first.
bool Host::reload(size_t i) {
    Script& old = *scripts_[i];
    auto fresh = std::make_unique<Script>();
    fresh->name = old.name, fresh->path = old.path, fresh->host = this;
    unload(old, "reload");
    const bool ok = load(*fresh);
    if (!ok) game_.log("Luau script " + fresh->name + " not reloaded: " + fresh->error);
    else game_.log("Luau script " + fresh->name + " reloaded");
    scripts_[i] = std::move(fresh);
    return ok;
}

void Host::key(int vk, bool down) {
    if (vk <= 0 || vk >= 256) return;
    down_[vk] = down;
    for (auto& s : scripts_) {
        s->down[vk] = down;
        if (down) s->pressed[vk] = true;
    }
}

void Host::event(const std::string& name, const std::string& json) {
    if (events_.size() < 1024) events_.push_back({name, json});
}

void Host::resumeTick(Script& s, Script::Tick& t, double dt) {
    int nargs = 0;
    if (!t.co) {
        t.co = lua_newthread(s.L);
        t.coRef = lua_ref(s.L, -1);
        lua_pop(s.L, 1);
        lua_getref(t.co, t.fn);
        lua_pushnumber(t.co, dt);
        nargs = 1;
    }
    s.budget = kBudget;
    const uint64_t t0 = GetTickCount64();
    const int st = lua_resume(t.co, nullptr, nargs);
    s.tickMs += GetTickCount64() - t0;
    if (st == LUA_YIELD) {
        const double ms = lua_gettop(t.co) > 0 ? lua_tonumber(t.co, -1) : 0;
        lua_settop(t.co, 0);
        t.due = game_.ticks() + static_cast<uint64_t>(ms);
        return;
    }
    if (st != LUA_OK) {
        const std::string why = lua_tostring(t.co, -1) ? lua_tostring(t.co, -1) : "error";
        lua_unref(s.L, t.coRef), t.co = nullptr;
        return fail(s, why);
    }
    lua_unref(s.L, t.coRef);
    t.co = nullptr;
}

void Host::frame() {
    const uint64_t now = game_.ticks();
    const double dt = lastFrame_ ? (now - lastFrame_) / 1000.0 : 0;
    lastFrame_ = now;
    if (now - watchedAt_ >= 500) {  // edited files reload, one script at a time
        watchedAt_ = now;
        for (size_t i = 0; i < scripts_.size(); i++)
            if (fileStamp(scripts_[i]->path) != scripts_[i]->stamp && fileStamp(scripts_[i]->path)) reload(i);
    }
    std::vector<std::pair<std::string, std::string>> evs;
    evs.swap(events_);
    for (auto& [name, json] : evs)
        for (auto& sp : scripts_) {
            Script& s = *sp;
            for (size_t k = 0; s.on && k < s.subs.size(); k++)
                if (s.subs[k].name == name) {
                    lua_getref(s.L, s.subs[k].fn);
                    if (!decode(s.L, json)) lua_pushnil(s.L);
                    run(s, s.L, 1);
                }
        }
    for (auto& sp : scripts_) {
        Script& s = *sp;
        for (size_t k = 0; s.on && k < s.timers.size(); k++) {
            if (s.timers[k].due > now) continue;
            const int fn = s.timers[k].fn;
            if (s.timers[k].every) s.timers[k].due = now + s.timers[k].every;
            else s.timers.erase(s.timers.begin() + static_cast<long>(k--));
            lua_getref(s.L, fn);
            run(s, s.L, 0);
        }
        for (size_t k = 0; s.on && k < s.ticks.size(); k++)
            if (!s.ticks[k].co || now >= s.ticks[k].due) resumeTick(s, s.ticks[k], dt);
        for (size_t k = 0; s.on && k < s.uiFns.size(); k++) {
            lua_getref(s.L, s.uiFns[k]);
            run(s, s.L, 0);
        }
        memset(s.pressed, 0, sizeof(s.pressed));
    }
}

}  // namespace lu
