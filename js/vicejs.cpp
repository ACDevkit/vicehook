// ViceJS.asi: JavaScript scripts on QuickJS (quickjs-ng, MIT). It runs every mods\js\*.js, each in a context of its
// own, on this plugin's script fiber, and runs it again when the file changes. A script gets `vh` (docs/javascript.md):
// natives by name with the types natives.h gives them (the Lua host's table, menu/luanatives.h), a tick, the keys, a
// spawn, the log and notifications. QuickJS has no file, network or process calls of its own, and none are added.
// TypeScript: compile it to .js; js/types/vh.d.ts types every native (tools/jsnatives.py).
#include <windows.h>

#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#include "../sdk/inc/main.h"
#include "../menu/luanatives.h"
#include "quickjs.h"

namespace {

HMODULE g_module;
JSRuntime* g_rt;

void logf(const char* fmt, ...) {
    char b[2048];
    va_list a;
    va_start(a, fmt);
    vsnprintf(b, sizeof(b), fmt, a);
    va_end(a);
    logLine(b);
}

struct Script {
    std::string file;
    FILETIME written{};
    JSContext* ctx = nullptr;
    std::vector<JSValue> ticks;
};
std::map<std::string, Script> g_scripts;

Script* scriptOf(JSContext* ctx) { return static_cast<Script*>(JS_GetContextOpaque(ctx)); }

// "SyntaxError: unexpected token in expression: '}'\n    at broken.js:4:30": the message and where.
void logException(JSContext* ctx, const char* what) {
    JSValue e = JS_GetException(ctx);
    const char* msg = JS_ToCString(ctx, e);
    std::string where;
    if (JS_IsError(e)) {
        JSValue st = JS_GetPropertyStr(ctx, e, "stack");
        if (const char* s = JS_ToCString(ctx, st)) where = s, JS_FreeCString(ctx, s);
        JS_FreeValue(ctx, st);
    }
    // One line: "at bad.js:3:9", the stack's frames after each other
    std::string one;
    for (char c : where)
        if (!((c == ' ' || c == '\n') && (one.empty() || one.back() == ' '))) one += c == '\n' ? ' ' : c;
    while (!one.empty() && one.back() == ' ') one.pop_back();
    where = one;
    logf("ViceJS: %s: %s %s%s", scriptOf(ctx)->file.c_str(), what, msg ? msg : "(no message)",
         where.empty() ? "" : (" " + where).c_str());
    if (msg) JS_FreeCString(ctx, msg);
    JS_FreeValue(ctx, e);
}

// ---- values ------------------------------------------------------------------------------------------------------
// An entity is {a, b}: its two 64-bit halves as BigInts. A vector is {x, y, z}.
JSValue newEntity(JSContext* ctx, const Entity& e) {
    JSValue o = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, o, "a", JS_NewBigUint64(ctx, e.a));
    JS_SetPropertyStr(ctx, o, "b", JS_NewBigUint64(ctx, e.b));
    return o;
}
bool toEntity(JSContext* ctx, JSValueConst v, Entity* e) {
    JSValue a = JS_GetPropertyStr(ctx, v, "a"), b = JS_GetPropertyStr(ctx, v, "b");
    const bool ok = JS_IsBigInt(a) && JS_IsBigInt(b) && !JS_ToBigUint64(ctx, &e->a, a) && !JS_ToBigUint64(ctx, &e->b, b);
    JS_FreeValue(ctx, a), JS_FreeValue(ctx, b);
    return ok;
}
JSValue newVector(JSContext* ctx, const Vector3& v) {
    JSValue o = JS_NewObject(ctx);
    JS_SetPropertyStr(ctx, o, "x", JS_NewFloat64(ctx, v.x));
    JS_SetPropertyStr(ctx, o, "y", JS_NewFloat64(ctx, v.y));
    JS_SetPropertyStr(ctx, o, "z", JS_NewFloat64(ctx, v.z));
    return o;
}
bool toVector(JSContext* ctx, JSValueConst v, Vector3* out) {
    double c[3];
    const char* k[] = {"x", "y", "z"};
    for (int i = 0; i < 3; i++) {
        JSValue p = JS_GetPropertyStr(ctx, v, k[i]);
        const bool ok = JS_IsNumber(p) && !JS_ToFloat64(ctx, &c[i], p);
        JS_FreeValue(ctx, p);
        if (!ok) return false;
    }
    *out = {};
    out->x = static_cast<float>(c[0]), out->y = static_cast<float>(c[1]), out->z = static_cast<float>(c[2]);
    return true;
}
uint32_t joaat(const char* t) {
    uint32_t h = 0;
    for (; *t; t++) {
        h += static_cast<uint8_t>(*t >= 'A' && *t <= 'Z' ? *t + 32 : *t);
        h += h << 10;
        h ^= h >> 6;
    }
    h += h << 3;
    h ^= h >> 11;
    return h + (h << 15);
}

// ---- vh ------------------------------------------------------------------------------------------------------------
const LuaNative* findNative(const char* name) {
    auto end = std::end(kLuaNatives);
    auto it = std::lower_bound(std::begin(kLuaNatives), end, name,
                               [](const LuaNative& n, const char* s) { return strcmp(n.name, s) < 0; });
    return it != end && !strcmp(it->name, name) ? it : nullptr;
}
void cell(uint64_t* c, int* k, const void* v, size_t n) {
    c[*k] = 0;
    memcpy(&c[(*k)++], v, n);
}

// vh.native("ENTITY::GET_ENTITY_COORDS", me, false)
JSValue jsNative(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const char* name = argc ? JS_ToCString(ctx, argv[0]) : nullptr;
    if (!name) return JS_ThrowTypeError(ctx, "vh.native: the first argument is the native's name, NAMESPACE::NAME");
    const LuaNative* n = findNative(name);
    JS_FreeCString(ctx, name);
    if (!n) return JS_ThrowReferenceError(ctx, "vh.native: no native by that name in natives.h (names are NAMESPACE::NAME)");
    const int want = static_cast<int>(strlen(n->sig)) - 1;
    if (argc - 1 != want) return JS_ThrowTypeError(ctx, "%s takes %d arguments, not %d", n->name, want, argc - 1);
    uint64_t c[64];
    int k = 0;
    for (int i = 0; i < want; i++) {
        JSValueConst a = argv[i + 1];
        switch (n->sig[i + 1]) {
        case 'E': {
            Entity e;
            if (!toEntity(ctx, a, &e)) return JS_ThrowTypeError(ctx, "%s: argument %d is an entity, {a, b}", n->name, i + 1);
            c[k++] = e.a, c[k++] = e.b;
            break;
        }
        case 'V': {
            Vector3 v;
            if (!toVector(ctx, a, &v)) return JS_ThrowTypeError(ctx, "%s: argument %d is a vector, {x, y, z}", n->name, i + 1);
            memcpy(&c[k], &v, 16);
            k += 2;
            break;
        }
        case 'f': {
            double d;
            if (JS_ToFloat64(ctx, &d, a)) return JS_EXCEPTION;
            const float f = static_cast<float>(d);
            cell(c, &k, &f, 4);
            break;
        }
        case 'b': {
            const int32_t b = JS_ToBool(ctx, a);
            cell(c, &k, &b, 4);
            break;
        }
        case 'h':  // a number, or a name hashed as the game does (joaat of the lower case name)
            if (JS_IsString(a)) {
                const char* s = JS_ToCString(ctx, a);
                const uint32_t h = s ? joaat(s) : 0;
                if (s) JS_FreeCString(ctx, s);
                cell(c, &k, &h, 4);
                break;
            }
            [[fallthrough]];
        case 'i': {
            int32_t v;
            if (JS_ToInt32(ctx, &v, a)) return JS_EXCEPTION;
            cell(c, &k, &v, 4);
            break;
        }
        default: {  // 'a': a raw cell, a number or a BigInt
            if (JS_IsBigInt(a)) {
                if (JS_ToBigUint64(ctx, &c[k++], a)) return JS_EXCEPTION;
            } else {
                double d;
                if (JS_ToFloat64(ctx, &d, a)) return JS_EXCEPTION;
                c[k++] = static_cast<uint64_t>(static_cast<int64_t>(d));
            }
        }
        }
    }
    nativeInit(n->id);
    for (int i = 0; i < k; i++) nativePush64(c[i]);
    const uint64_t* r = nativeCall();
    switch (n->sig[0]) {
    case 'v': return JS_UNDEFINED;
    case 'E': { Entity e; e.a = r[0], e.b = r[1]; return newEntity(ctx, e); }
    case 'V': { Vector3 v; memcpy(&v, r, 16); return newVector(ctx, v); }
    case 'f': { float f; memcpy(&f, r, 4); return JS_NewFloat64(ctx, f); }
    case 'i': { int32_t i; memcpy(&i, r, 4); return JS_NewInt32(ctx, i); }
    case 'h': { uint32_t h; memcpy(&h, r, 4); return JS_NewUint32(ctx, h); }
    case 'b': { int32_t b; memcpy(&b, r, 4); return JS_NewBool(ctx, b != 0); }
    default: return JS_NewBigUint64(ctx, r[0]);
    }
}

JSValue jsOnTick(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    if (argc < 1 || !JS_IsFunction(ctx, argv[0])) return JS_ThrowTypeError(ctx, "vh.onTick takes a function");
    scriptOf(ctx)->ticks.push_back(JS_DupValue(ctx, argv[0]));
    return JS_UNDEFINED;
}
JSValue jsText(JSContext* ctx, int argc, JSValueConst* argv, void (*out)(const char*), bool named) {
    const char* s = argc ? JS_ToCString(ctx, argv[0]) : nullptr;
    if (!s) return JS_EXCEPTION;
    if (named) logf("ViceJS: %s: %s", scriptOf(ctx)->file.c_str(), s);
    else out(s);
    JS_FreeCString(ctx, s);
    return JS_UNDEFINED;
}
JSValue jsLog(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) { return jsText(ctx, argc, argv, nullptr, true); }
JSValue jsNotify(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    return jsText(ctx, argc, argv, showNotification, false);
}

volatile bool g_down[256], g_pressed[256];
void onKey(DWORD vk, WORD, BYTE, BOOL, BOOL, BOOL wasDown, BOOL up) {
    if (vk > 255) return;
    if (!up && !wasDown) g_pressed[vk] = true;
    g_down[vk] = !up;
}
JSValue jsKey(JSContext* ctx, int argc, JSValueConst* argv, volatile bool* keys) {
    int32_t vk = -1;
    if (argc) JS_ToInt32(ctx, &vk, argv[0]);
    return JS_NewBool(ctx, vk >= 0 && vk < 256 && keys[vk]);
}
JSValue jsKeyDown(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) { return jsKey(ctx, argc, argv, g_down); }
JSValue jsKeyPressed(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) { return jsKey(ctx, argc, argv, g_pressed); }

// The game's model key of a name: the low 64 bits of MurmurHash3 x64 128 (seed 0), as tools/spawnlist.py makes them.
uint64_t rotl(uint64_t x, int r) { return (x << r) | (x >> (64 - r)); }
uint64_t fmix(uint64_t k) {
    k ^= k >> 33, k *= 0xff51afd7ed558ccdull, k ^= k >> 33, k *= 0xc4ceb9fe1a85ec53ull, k ^= k >> 33;
    return k;
}
uint64_t modelKey(const std::string& s) {
    const uint64_t c1 = 0x87c37b91114253d5ull, c2 = 0x4cf5ad432745937full;
    const auto* d = reinterpret_cast<const uint8_t*>(s.data());
    const size_t n = s.size(), blocks = n / 16;
    uint64_t h1 = 0, h2 = 0;
    for (size_t i = 0; i < blocks; i++) {
        uint64_t k1, k2;
        memcpy(&k1, d + i * 16, 8), memcpy(&k2, d + i * 16 + 8, 8);
        k1 *= c1, k1 = rotl(k1, 31), k1 *= c2, h1 ^= k1;
        h1 = rotl(h1, 27), h1 += h2, h1 = h1 * 5 + 0x52dce729;
        k2 *= c2, k2 = rotl(k2, 33), k2 *= c1, h2 ^= k2;
        h2 = rotl(h2, 31), h2 += h1, h2 = h2 * 5 + 0x38495ab5;
    }
    const uint8_t* t = d + blocks * 16;
    const size_t rest = n & 15;
    uint64_t k1 = 0, k2 = 0;
    for (size_t i = rest; i > 8; i--) k2 = (k2 << 8) | t[i - 1];
    for (size_t i = std::min<size_t>(rest, 8); i > 0; i--) k1 = (k1 << 8) | t[i - 1];
    if (rest > 8) k2 *= c2, k2 = rotl(k2, 33), k2 *= c1, h2 ^= k2;
    if (rest) k1 *= c1, k1 = rotl(k1, 31), k1 *= c2, h1 ^= k1;
    h1 ^= n, h2 ^= n;
    h1 += h2, h2 += h1;
    h1 = fmix(h1), h2 = fmix(h2);
    return h1 + h2;
}
JSValue jsModelKey(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    const char* s = argc ? JS_ToCString(ctx, argv[0]) : nullptr;
    if (!s) return JS_EXCEPTION;
    const uint64_t k = modelKey(s);
    JS_FreeCString(ctx, s);
    return JS_NewBigUint64(ctx, k);
}
// vh.spawnVehicle("banshee" or a key, {x, y, z}, heading): an entity, or null. It waits a few frames for the game.
JSValue jsSpawnVehicle(JSContext* ctx, JSValueConst, int argc, JSValueConst* argv) {
    uint64_t key = 0;
    Vector3 at;
    double heading = 0;
    if (argc < 2) return JS_ThrowTypeError(ctx, "vh.spawnVehicle(model, {x, y, z}, heading)");
    if (JS_IsString(argv[0])) {
        const char* s = JS_ToCString(ctx, argv[0]);
        key = modelKey(s ? s : "");
        if (s) JS_FreeCString(ctx, s);
    } else if (JS_ToBigUint64(ctx, &key, argv[0])) {
        return JS_EXCEPTION;
    }
    if (!toVector(ctx, argv[1], &at)) return JS_ThrowTypeError(ctx, "vh.spawnVehicle: the position is {x, y, z}");
    if (argc > 2 && JS_ToFloat64(ctx, &heading, argv[2])) return JS_EXCEPTION;
    Vehicle v{};
    if (!spawnVehicle(key, at, static_cast<float>(heading), &v)) return JS_NULL;
    return newEntity(ctx, v);
}

void addVh(JSContext* ctx) {
    JSValue g = JS_GetGlobalObject(ctx), vh = JS_NewObject(ctx);
    struct Fn { const char* name; JSCFunction* fn; int args; };
    for (const Fn& f : {Fn{"native", jsNative, 1}, Fn{"onTick", jsOnTick, 1}, Fn{"log", jsLog, 1},
                        Fn{"notify", jsNotify, 1}, Fn{"keyDown", jsKeyDown, 1}, Fn{"keyPressed", jsKeyPressed, 1},
                        Fn{"modelKey", jsModelKey, 1}, Fn{"spawnVehicle", jsSpawnVehicle, 3}})
        JS_SetPropertyStr(ctx, vh, f.name, JS_NewCFunction(ctx, f.fn, f.name, f.args));
    JS_SetPropertyStr(ctx, g, "vh", vh);
    JS_FreeValue(ctx, g);
}

// ---- scripts -------------------------------------------------------------------------------------------------------
std::wstring folder() {
    wchar_t p[MAX_PATH];
    const std::wstring s(p, GetModuleFileNameW(GetModuleHandleW(L"ViceHook.dll"), p, MAX_PATH));
    return s.substr(0, s.find_last_of(L"\\/") + 1) + L"js";
}
std::string utf8(const std::wstring& w) {
    char b[MAX_PATH * 3];
    return WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, b, sizeof(b), nullptr, nullptr) > 0 ? b : "";
}

void stop(Script& s) {
    for (JSValue& f : s.ticks) JS_FreeValue(s.ctx, f);
    s.ticks.clear();
    if (s.ctx) JS_FreeContext(s.ctx);
    s.ctx = nullptr;
}

void start(Script& s, const std::wstring& path) {
    std::string src;
    if (FILE* f = _wfopen(path.c_str(), L"rb")) {
        char b[4096];
        for (size_t n; (n = fread(b, 1, sizeof(b), f)) > 0;) src.append(b, n);
        fclose(f);
    } else {
        return logf("ViceJS: %s: can't be read", s.file.c_str());
    }
    s.ctx = JS_NewContext(g_rt);
    JS_SetContextOpaque(s.ctx, &s);
    addVh(s.ctx);
    JSValue r = JS_Eval(s.ctx, src.c_str(), src.size(), s.file.c_str(), JS_EVAL_TYPE_GLOBAL);
    if (JS_IsException(r)) {
        logException(s.ctx, "not started:");
        stop(s);
        return;
    }
    JS_FreeValue(s.ctx, r);
    logf("ViceJS: %s: started", s.file.c_str());
}

// New, changed and deleted files since the last look.
void look() {
    const std::wstring dir = folder();
    std::map<std::string, std::pair<std::wstring, FILETIME>> now;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((dir + L"\\*.js").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do now[utf8(fd.cFileName)] = {dir + L"\\" + fd.cFileName, fd.ftLastWriteTime};
        while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    for (auto it = g_scripts.begin(); it != g_scripts.end();) {
        if (now.count(it->first)) { ++it; continue; }
        stop(it->second);
        logf("ViceJS: %s: stopped (the file is gone)", it->first.c_str());
        it = g_scripts.erase(it);
    }
    for (auto& [name, p] : now) {
        auto it = g_scripts.find(name);
        if (it != g_scripts.end() && !CompareFileTime(&it->second.written, &p.second)) continue;
        Script& s = g_scripts[name];
        stop(s);
        s.file = name, s.written = p.second;
        start(s, p.first);
    }
}

void tick() {
    for (auto& [name, s] : g_scripts) {
        if (!s.ctx) continue;
        for (size_t i = 0; i < s.ticks.size();) {
            JSValue r = JS_Call(s.ctx, s.ticks[i], JS_UNDEFINED, 0, nullptr);
            if (JS_IsException(r)) {
                logException(s.ctx, "a tick failed, so it is stopped:");
                JS_FreeValue(s.ctx, s.ticks[i]);
                s.ticks.erase(s.ticks.begin() + static_cast<ptrdiff_t>(i));
                continue;
            }
            JS_FreeValue(s.ctx, r);
            i++;
        }
    }
    for (JSContext* c; JS_ExecutePendingJob(g_rt, &c) > 0;) {}  // promises the ticks made
}

void scriptMain() {
    g_rt = JS_NewRuntime();
    JS_UpdateStackTop(g_rt);  // this fiber's stack (1 MB): QuickJS stops a script well before its end
    JS_SetMaxStackSize(g_rt, 512 * 1024);
    JS_SetMemoryLimit(g_rt, 256u << 20);
    for (ULONGLONG next = 0;; WAIT(0)) {
        if (GetTickCount64() >= next) next = GetTickCount64() + 1000, look();
        tick();
        for (auto& p : g_pressed) p = false;
    }
}

// Before ViceHook unloads this plugin: every context, then the runtime.
void onUnload() {
    for (auto& [name, s] : g_scripts) stop(s);
    g_scripts.clear();
    if (g_rt) JS_FreeRuntime(g_rt);
    g_rt = nullptr;
    logLine("ViceJS: scripts stopped");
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
