// ScriptHook VI plugins: an .asi that exports shvi_plugin_load gets a shvi_api table (ABI 1.14) whose functions map onto
// ViceHook's own. Nothing here runs unless such a plugin is in the mods folder. The table's layout is from VISE's
// MIT header for it (sdk/compat/shvi/shvi.h, Copyright (c) 2026 letilav0). The functions that need a part ViceHook
// doesn't have yet answer SHVI_E_UNSUPPORTED (or null): global_ptr, world_get_all, entity_ptr, static_ptr, the present
// callbacks, the calls into game scripts and their objects, contexts and tasks, and the subtitle and help box.
#define VICEHOOK_BUILDING
#include "../sdk/inc/main.h"
#include "../sdk/compat/shvi/shvi.h"
#include "core.h"

#include <algorithm>
#include <array>
#include <mutex>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace {

constexpr int kMaxModules = 16, kMaxScripts = 64;

struct Tick {
    HMODULE module;
    shvi_tick_fn fn;
    void* user;
};
struct Script {
    HMODULE module = nullptr;
    shvi_script_fn fn = nullptr;
    void* user = nullptr;
};
struct Key {
    HMODULE module;
    shvi_keyboard_fn fn;
    void* user;
};

std::recursive_mutex g_lock;
shvi_api g_api;
HMODULE g_tickModules[kMaxModules];  // the module each tick script runs the ticks of
std::vector<Tick> g_ticks;
Script g_scripts[kMaxScripts];
std::vector<Key> g_keys;
struct Hook {
    void* target;
    HMODULE module;
    int id;
};
std::vector<Hook> g_hooks;
bool g_keyHandler;

// A plugin names its module by an address inside it (SHVI_THIS_MODULE): the module that holds it.
HMODULE moduleAt(const void* p) {
    HMODULE m = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       static_cast<LPCWSTR>(p), &m);
    return m;
}

// Natives by name: 0x5649 << 48 | joaat of the lowercase name (shvi_engine_hash), onto the id ViceHook binds.
uint64_t nativeId(uint64_t hash) {
    if ((hash >> 48) != 0x5649) return hash;
    static const std::unordered_map<uint32_t, uint64_t> byName = [] {
        std::unordered_map<uint32_t, uint64_t> m;
        size_t n = 0;
        const NativeInfo* t = nativeTable(&n);
        for (size_t i = 0; i < n; i++) {
            if (!strncmp(t[i].name, "_0x", 3) || !strncmp(t[i].name, "_0X", 3)) continue;  // no name to hash
            m.emplace(static_cast<uint32_t>(shvi_engine_hash(t[i].name)), t[i].id);
        }
        return m;
    }();
    auto it = byName.find(static_cast<uint32_t>(hash));
    return it == byName.end() ? hash : it->second;
}

bool guardTick(shvi_tick_fn fn, void* user) {
    __try {
        fn(user);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool guardKey(shvi_keyboard_fn fn, uint32_t vk, int down, void* user) {
    __try {
        fn(vk, down, user);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
int guardLoad(shvi_plugin_load_fn load, const shvi_api* api, DWORD* fault) {
    __try {
        return load(api);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *fault = GetExceptionCode();
        return SHVI_E_FAILED;
    }
}
bool guardUnload(shvi_plugin_unload_fn unload) {
    __try {
        unload();
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool guardCall(void* fn, const uint64_t* a, uint64_t* ret) {
    using F = uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t,
                           uint64_t, uint64_t, uint64_t);
    __try {
        const uint64_t r = reinterpret_cast<F>(fn)(a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7], a[8], a[9], a[10], a[11]);
        if (ret) *ret = r;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Each module with ticks gets a script of its own that runs them every frame.
void runTicks(int slot) {
    for (;;) {
        std::vector<Tick> ticks;
        {
            std::lock_guard<std::recursive_mutex> lock(g_lock);
            for (const Tick& t : g_ticks)
                if (t.module == g_tickModules[slot]) ticks.push_back(t);
        }
        for (const Tick& t : ticks)
            if (!guardTick(t.fn, t.user)) {
                vhLog("ScriptHook VI tick of module %p faulted: it is dropped", t.module);
                std::lock_guard<std::recursive_mutex> lock(g_lock);
                g_ticks.erase(std::remove_if(g_ticks.begin(), g_ticks.end(),
                                             [&](const Tick& x) { return x.fn == t.fn && x.user == t.user; }),
                              g_ticks.end());
                pluginFault(t.module, "a ScriptHook VI tick");
            }
        scriptWait(0);
    }
}
template <int N> void tickMain() { runTicks(N); }
template <int... N> constexpr auto tickMains(std::integer_sequence<int, N...>) {
    return std::array<void (*)(), sizeof...(N)>{&tickMain<N>...};
}
const auto kTickMains = tickMains(std::make_integer_sequence<int, kMaxModules>());

void runScript(int slot) {
    Script s;
    {
        std::lock_guard<std::recursive_mutex> lock(g_lock);
        s = g_scripts[slot];
    }
    if (s.fn) s.fn(s.user);
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    g_scripts[slot] = Script{};
}
template <int N> void scriptMain() { runScript(N); }
template <int... N> constexpr auto scriptMains(std::integer_sequence<int, N...>) {
    return std::array<void (*)(), sizeof...(N)>{&scriptMain<N>...};
}
const auto kScriptMains = scriptMains(std::make_integer_sequence<int, kMaxScripts>());

void onKey(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL, BOOL up) {
    std::vector<Key> keys;
    {
        std::lock_guard<std::recursive_mutex> lock(g_lock);
        keys = g_keys;
    }
    for (const Key& k : keys)
        if (!guardKey(k.fn, key, up ? 0 : 1, k.user)) {
            vhLog("ScriptHook VI key handler of module %p faulted: it is dropped", k.module);
            std::lock_guard<std::recursive_mutex> lock(g_lock);
            g_keys.erase(std::remove_if(g_keys.begin(), g_keys.end(), [&](const Key& x) { return x.fn == k.fn; }),
                         g_keys.end());
            pluginFault(k.module, "a ScriptHook VI key handler");
        }
}

// ---- The table ----
void aLog(const char* m) { vhLog("[ScriptHook VI] %s", m ? m : ""); }
const char* aGameName() { return "Grand Theft Auto VI"; }
uint32_t aGameBuild() { return getGameVersion(); }
int aIsBlocked() { return stoodDown() ? 1 : 0; }  // an anti-cheat module was seen: nothing runs

int aScriptRegister(void* module, shvi_script_fn fn, void* user) {
    const HMODULE m = moduleAt(module);
    if (!m || !fn) return SHVI_E_INVALID_ARG;
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    for (int i = 0; i < kMaxScripts; i++)
        if (!g_scripts[i].fn) {
            g_scripts[i] = {m, fn, user};
            scriptRegisterAdditionalThread(m, kScriptMains[i]);
            return SHVI_OK;
        }
    return SHVI_E_FAILED;
}
void forget(HMODULE m);
void aModuleUnregister(void* module) {
    if (const HMODULE m = moduleAt(module)) scriptUnregister(m), forget(m);
}
void aScriptWait(uint32_t ms) { scriptWait(ms); }
void aNativeInit(uint64_t hash) { nativeInit(nativeId(hash)); }
void aNativePush64(uint64_t v) { nativePush64(v); }
uint64_t* aNativeCall() { return nativeCall(); }
uint64_t* aGlobalPtr(int32_t) { return nullptr; }  // GTA VI's script VM has no global block of GTA V's kind

int aKeyboardRegister(shvi_keyboard_fn fn, void* user) {
    if (!fn) return SHVI_E_INVALID_ARG;
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    if (!g_keyHandler) keyboardHandlerRegister(onKey), g_keyHandler = true;
    g_keys.push_back({moduleAt(reinterpret_cast<void*>(fn)), fn, user});
    return SHVI_OK;
}
int aTickRegister(void* module, shvi_tick_fn fn, void* user) {
    const HMODULE m = moduleAt(module);
    if (!m || !fn) return SHVI_E_INVALID_ARG;
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    int slot = -1;
    for (int i = 0; i < kMaxModules && slot < 0; i++)
        if (g_tickModules[i] == m) slot = i;
    if (slot < 0) {
        for (int i = 0; i < kMaxModules && slot < 0; i++)
            if (!g_tickModules[i]) slot = i;
        if (slot < 0) return SHVI_E_FAILED;
        g_tickModules[slot] = m;
        scriptRegisterAdditionalThread(m, kTickMains[slot]);
    }
    g_ticks.push_back({m, fn, user});
    return SHVI_OK;
}
int aWorldGetAll(uint32_t, shvi_entity_ref*, int) { return SHVI_E_UNSUPPORTED; }
void* aEntityPtr(const shvi_entity_ref*) { return nullptr; }
void* aStaticPtr(uint32_t, uint32_t, uint32_t) { return nullptr; }
int aPresent(shvi_present_fn, void*) { return SHVI_E_UNSUPPORTED; }
int aNativeExists(uint64_t hash) { return nativeExists(nativeId(hash)) ? 1 : 0; }
int aScriptFunctionCall(uint32_t, uint32_t, const uint64_t*, uint32_t, uint64_t*, uint32_t) { return SHVI_E_UNSUPPORTED; }
int aPin(uint64_t, uint64_t*) { return SHVI_E_UNSUPPORTED; }
int aUnpin(uint64_t) { return SHVI_E_UNSUPPORTED; }
int aSubtitle(const char*, int32_t) { return SHVI_E_UNSUPPORTED; }
int aClear() { return SHVI_E_UNSUPPORTED; }
int aHelp(const char*, int32_t, uint64_t*) { return SHVI_E_UNSUPPORTED; }
int aHelpClear(uint64_t) { return SHVI_E_UNSUPPORTED; }
int aContextEnter(uint32_t) { return SHVI_E_UNSUPPORTED; }
int aTask(uint64_t, uint64_t, const uint64_t*, uint32_t, uint64_t*) { return SHVI_E_UNSUPPORTED; }
int aTaskDone(uint64_t, int32_t*) { return SHVI_E_UNSUPPORTED; }
int aInputBlock(uint32_t flags) {
    if (flags & ~(SHVI_INPUT_BLOCK_KEYBOARD | SHVI_INPUT_BLOCK_PAD_NAV)) return SHVI_E_INVALID_ARG;
    blockGameInput(flags);  // the same two bits as VH_BLOCK_KEYBOARD and VH_BLOCK_PAD_NAV, for this frame
    return SHVI_OK;
}
int aNotify(const char* text, int32_t) {
    if (!text) return SHVI_E_INVALID_ARG;
    showNotification(text);  // shortcut: ViceHook's toasts have one length
    return SHVI_OK;
}
int aTextureLoad(void*, const char* path, uint32_t* id) {
    if (!path || !id) return SHVI_E_INVALID_ARG;
    const int t = createTexture(path);
    if (t < 0) return SHVI_E_FAILED;
    *id = static_cast<uint32_t>(t);
    return SHVI_OK;
}
int aDrawImage(uint32_t id, float x, float y, float w, float h, uint32_t rgba) {
    drawImage(static_cast<int>(id), x, y, w, h, (rgba & 0xFF) / 255.0f);  // the colour's alpha as the opacity
    return SHVI_OK;
}
int aPedCreate(uint64_t model, float x, float y, float z, float heading, uint32_t, shvi_entity_ref* out) {
    if (!out) return SHVI_E_INVALID_ARG;
    if (!scriptCanWait()) return SHVI_E_NOT_READY;
    Ped p{};
    if (!spawnPed(model, Vector3{x, y, z}, heading, &p)) return SHVI_E_FAILED;
    static_assert(sizeof(p) == sizeof(*out), "an entity is 16 bytes in both");
    memcpy(out, &p, sizeof(p));
    return SHVI_OK;
}
void* aGameImage(size_t* size) { return getGameImage(size); }
void* aGameFind(const char* pattern, uint32_t* matches) {
    int n = 0;
    void* at = patternFind(pattern, &n);
    if (matches) *matches = static_cast<uint32_t>(n);
    return at;
}
int aGameCall(void* fn, uint32_t flags, const uint64_t* args, uint32_t argc, uint64_t* ret) {
    if (!fn || argc > SHVI_CALL_MAX_ARGS || (argc && !args)) return SHVI_E_INVALID_ARG;
    if (flags & SHVI_CALL_SCRIPT_HEAP) return SHVI_E_UNSUPPORTED;
    uint64_t a[SHVI_CALL_MAX_ARGS] = {};
    if (argc) memcpy(a, args, argc * sizeof(uint64_t));
    return guardCall(fn, a, ret) ? SHVI_OK : SHVI_E_FAILED;
}
int aGameHook(void* module, void* target, void* detour, void** original) {
    const HMODULE m = moduleAt(module);
    if (!m || !target || !detour) return SHVI_E_INVALID_ARG;
    const int id = hookInstall(m, target, detour, original, nullptr, 0);
    if (!id) return SHVI_E_FAILED;
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    g_hooks.push_back({target, m, id});
    return SHVI_OK;
}
int aGameUnhook(void* target) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    for (auto it = g_hooks.begin(); it != g_hooks.end(); ++it)
        if (it->target == target) {
            if (!hookRemove(it->id)) return SHVI_E_FAILED;
            g_hooks.erase(it);
            return SHVI_OK;
        }
    return SHVI_E_INVALID_ARG;
}

std::vector<HMODULE> g_started;  // the plugins this host started: only they get shvi_plugin_unload

void forget(HMODULE m) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    g_started.erase(std::remove(g_started.begin(), g_started.end(), m), g_started.end());
    g_ticks.erase(std::remove_if(g_ticks.begin(), g_ticks.end(), [&](const Tick& t) { return t.module == m; }), g_ticks.end());
    g_keys.erase(std::remove_if(g_keys.begin(), g_keys.end(), [&](const Key& k) { return k.module == m; }), g_keys.end());
    for (HMODULE& t : g_tickModules)
        if (t == m) t = nullptr;
    for (Script& s : g_scripts)
        if (s.module == m) s = Script{};
    g_hooks.erase(std::remove_if(g_hooks.begin(), g_hooks.end(), [&](const Hook& h) { return h.module == m; }),
                  g_hooks.end());  // the hooks themselves go with the module (hooksDrop)
}

void fill() {
    g_api = {sizeof(shvi_api), SHVI_ABI_MAJOR, SHVI_ABI_MINOR,
             aLog, aGameName, aGameBuild, aIsBlocked, aScriptRegister, aModuleUnregister, aScriptWait,
             aNativeInit, aNativePush64, aNativeCall, aGlobalPtr, aKeyboardRegister,
             aTickRegister, aWorldGetAll, aEntityPtr, aStaticPtr, aPresent, aPresent, aNativeExists,
             aScriptFunctionCall, aPin, aUnpin, aSubtitle, aClear, aHelp, aHelpClear,
             aContextEnter, aClear, aTask, aTaskDone, aClear,
             aInputBlock, aNotify, aTextureLoad, aDrawImage, aPedCreate, aGameImage, aGameFind, aGameCall,
             aGameHook, aGameUnhook};
}

}  // namespace

bool shviLoad(HMODULE module, const char* name) {
    auto load = reinterpret_cast<shvi_plugin_load_fn>(GetProcAddress(module, "shvi_plugin_load"));
    if (!load) return false;
    static std::once_flag once;
    std::call_once(once, fill);
    {
        std::lock_guard<std::recursive_mutex> lock(g_lock);
        g_started.push_back(module);
    }
    DWORD fault = 0;
    const int r = guardLoad(load, &g_api, &fault);
    if (fault) vhLog("ScriptHook VI plugin %s: shvi_plugin_load faulted (0x%08lX)", name, fault);
    if (r != SHVI_OK) {
        vhLog("ScriptHook VI plugin %s: shvi_plugin_load returned %d", name, r);
        shviUnload(module);
        return false;
    }
    vhLog("ScriptHook VI plugin %s: loaded on ViceHook's ScriptHook VI host (ABI %d.%d)", name, SHVI_ABI_MAJOR,
          SHVI_ABI_MINOR);
    return true;
}

void shviUnload(HMODULE module) {
    {
        std::lock_guard<std::recursive_mutex> lock(g_lock);
        if (std::find(g_started.begin(), g_started.end(), module) == g_started.end()) return;  // not started here
    }
    auto unload = reinterpret_cast<shvi_plugin_unload_fn>(GetProcAddress(module, "shvi_plugin_unload"));
    if (unload && !guardUnload(unload)) vhLog("ScriptHook VI plugin of module %p: shvi_plugin_unload faulted", module);
    forget(module);
}
