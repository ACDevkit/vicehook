// VISE plugins: an .asi that exports vise_plugin_init gets a vise_host_api_v1 table (ABI 1.8) whose functions map onto
// ViceHook's own. Nothing here runs unless such a plugin is in the mods folder. The table's layout is VISE's
// (sdk/compat/vise/vise.h, MIT, Copyright (c) 2026 letilav0). Absent, with their capability 0: register_ui (VISE's own
// ImGui tabs), the pause menu entries (they wait on pause menu rows of ViceHook's own) and invoke_interface (VISE's
// type ids).
#define VICEHOOK_BUILDING
#include "../sdk/inc/main.h"
#include "../sdk/compat/vise/vise.h"
#include "core.h"

#include <algorithm>
#include <array>
#include <intrin.h>
#include <map>
#include <cstring>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr int kMaxPlugins = 16, kMaxScripts = 64;

struct Callback {
    uint32_t id;
    void* fn;
    void* user;
};
struct Plugin {
    HMODULE module = nullptr;
    std::string name;
    vise_host_api_v1 host{};
    std::vector<Callback> ticks, huds;
    ULONGLONG last = 0;
};
struct Script {
    HMODULE module = nullptr;
    vise_script_fn fn = nullptr;
    void* user = nullptr;
    uint32_t id = 0;
};
struct Key {
    uint32_t id;
    HMODULE module;
    vise_key_fn fn;
    void* user;
};
struct Hook {
    uint32_t id;
    HMODULE module;
    int vh;
};
struct Sub {
    uint32_t id;
    HMODULE module;
    vise_event_fn fn;
    void* user;
    int vh;
};

std::recursive_mutex g_lock;  // a callback may register another
Plugin g_plugins[kMaxPlugins];
Script g_scripts[kMaxScripts];
std::vector<Key> g_keys;
std::vector<Hook> g_hooks;
std::vector<Sub*> g_subs;
uint32_t g_nextId = 1;
bool g_keyHandler;

Plugin* pluginOf(void* ctx) { return static_cast<Plugin*>(ctx); }
vise_handle_t handle(uint32_t id) { return {id, 1}; }
std::string text(vise_str_view_t v) { return v.data && v.len ? std::string(v.data, v.len) : std::string(); }
uint32_t rgba(float r, float g, float b, float a) {
    auto c = [](float f) { return static_cast<uint32_t>(std::clamp(f, 0.0f, 1.0f) * 255.0f + 0.5f); };
    return c(r) << 24 | c(g) << 16 | c(b) << 8 | c(a);
}
bool callbackGone(std::vector<Callback>& list, uint32_t id) {
    auto it = std::find_if(list.begin(), list.end(), [&](const Callback& c) { return c.id == id; });
    if (it == list.end()) return false;
    list.erase(it);
    return true;
}

// ---- The draw table: VISE's pixels and 0..1 floats, onto the overlay's 0..1 of the window and 0xRRGGBBAA ----
struct Draw {
    float w, h;
};
void VISE_CALL dRect(void* ctx, float x, float y, float w, float h, float r, float g, float b, float a, float) {
    const Draw* d = static_cast<Draw*>(ctx);
    drawRect(x / d->w, y / d->h, w / d->w, h / d->h, rgba(r, g, b, a));
}
void VISE_CALL dLine(void* ctx, float x1, float y1, float x2, float y2, float r, float g, float b, float a, float t) {
    const Draw* d = static_cast<Draw*>(ctx);
    drawLine(x1 / d->w, y1 / d->h, x2 / d->w, y2 / d->h, t, rgba(r, g, b, a));
}
void VISE_CALL dOutline(void* ctx, float x, float y, float w, float h, float r, float g, float b, float a, float, float t) {
    dLine(ctx, x, y, x + w, y, r, g, b, a, t), dLine(ctx, x + w, y, x + w, y + h, r, g, b, a, t);
    dLine(ctx, x + w, y + h, x, y + h, r, g, b, a, t), dLine(ctx, x, y + h, x, y, r, g, b, a, t);
}
constexpr float kScalePx = 16.0f;  // font_scale 1.0: VISE's overlay font size
void VISE_CALL dTextPx(void* ctx, float x, float y, vise_str_view_t s, float px, int32_t weight, float r, float g,
                       float b, float a, int32_t align) {
    const Draw* d = static_cast<Draw*>(ctx);
    if (!(px > 0) || px > 1e4f) return;
    const std::string t = text(s);
    (void)weight;  // shortcut: every weight draws in the overlay's one text font (Segoe UI SemiBold)
    drawText(t.c_str(), x / d->w, y / d->h, px / d->h, rgba(r, g, b, a), align);
}
void VISE_CALL dText(void* ctx, float x, float y, vise_str_view_t s, float scale, float r, float g, float b, float a,
                     int32_t align) {
    dTextPx(ctx, x, y, s, scale * kScalePx, 0, r, g, b, a, align);
}
void VISE_CALL dMeasurePx(void* ctx, vise_str_view_t s, float px, int32_t, float* ow, float* oh) {
    const Draw* d = static_cast<Draw*>(ctx);
    const bool ok = px > 0 && px < 1e4f;
    if (ow) *ow = ok ? getTextWidth(text(s).c_str(), px / d->h) * d->w : 0;
    if (oh) *oh = ok ? px : 0;
}
void VISE_CALL dMeasure(void* ctx, vise_str_view_t s, float scale, float* ow, float* oh) {
    dMeasurePx(ctx, s, scale * kScalePx, 0, ow, oh);
}

// ---- Calls into plugin code, each behind a fault guard: a fault drops that callback ----
bool guardTick(vise_tick_fn fn, void* user, double dt) {
    __try {
        fn(user, dt);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool guardHud(vise_hud_fn fn, void* user, const vise_draw_api_v1* d) {
    __try {
        fn(user, d);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool guardKey(vise_key_fn fn, void* user, uint32_t vk, int32_t down, uint32_t mods) {
    __try {
        fn(user, vk, down, mods);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
vise_status_t guardInit(vise_plugin_entry_fn init, const vise_host_api_v1* host, vise_plugin_info_v1* info, DWORD* fault) {
    __try {
        return init(host, info);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        *fault = GetExceptionCode();
        return VISE_ERR_INTERNAL;
    }
}
bool guardShutdown(vise_plugin_shutdown_fn down, const vise_host_api_v1* host) {
    __try {
        down(host);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
bool guardEvent(vise_event_fn fn, void* user, vise_str_view_t name, vise_str_view_t json) {
    __try {
        fn(user, name, json);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Each VISE plugin's ticks and HUDs run in a script of its own, so a tick may call natives (VISE runs them on its
// script tick thread). The slot is the plugin's index.
void runPlugin(int slot) {
    for (;;) {
        Plugin& p = g_plugins[slot];
        std::vector<Callback> ticks, huds;
        {
            std::lock_guard<std::recursive_mutex> lock(g_lock);
            ticks = p.ticks, huds = p.huds;
        }
        const ULONGLONG now = GetTickCount64();
        const double dt = p.last ? (now - p.last) / 1000.0 : 0.0;
        p.last = now;
        for (const Callback& c : ticks)
            if (!guardTick(reinterpret_cast<vise_tick_fn>(c.fn), c.user, dt)) {
                vhLog("VISE plugin %s: a tick faulted: it is dropped", p.name.c_str());
                std::lock_guard<std::recursive_mutex> lock(g_lock);
                callbackGone(p.ticks, c.id);
                pluginFault(p.module, "a VISE tick");
            }
        if (!huds.empty()) {
            float w = 0, h = 0;
            if (overlayClientSize(&w, &h)) {
                Draw d{w, h};
                vise_draw_api_v1 api{sizeof(api), &d, w, h, dRect, dOutline, dLine, dText, dMeasure, dTextPx, dMeasurePx};
                for (const Callback& c : huds)
                    if (!guardHud(reinterpret_cast<vise_hud_fn>(c.fn), c.user, &api)) {
                        vhLog("VISE plugin %s: a HUD faulted: it is dropped", p.name.c_str());
                        std::lock_guard<std::recursive_mutex> lock(g_lock);
                        callbackGone(p.huds, c.id);
                        pluginFault(p.module, "a VISE HUD");
                    }
            }
        }
        scriptWait(0);
    }
}
template <int N> void pluginMain() { runPlugin(N); }
template <int... N> constexpr auto pluginMains(std::integer_sequence<int, N...>) {
    return std::array<void (*)(), sizeof...(N)>{&pluginMain<N>...};
}
const auto kPluginMains = pluginMains(std::make_integer_sequence<int, kMaxPlugins>());

// register_script: a fiber of ViceHook's, one slot each.
void runScript(int slot) {
    Script s;
    {
        std::lock_guard<std::recursive_mutex> lock(g_lock);
        s = g_scripts[slot];
    }
    if (s.fn) s.fn(s.user);  // a fault ends this script; ViceHook's script guard counts it against the plugin
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    if (g_scripts[slot].id == s.id) g_scripts[slot] = Script{};  // done: the slot is free again
}
template <int N> void scriptMain() { runScript(N); }
template <int... N> constexpr auto scriptMains(std::integer_sequence<int, N...>) {
    return std::array<void (*)(), sizeof...(N)>{&scriptMain<N>...};
}
const auto kScriptMains = scriptMains(std::make_integer_sequence<int, kMaxScripts>());

// ---- The host table ----
void VISE_CALL hLog(void* ctx, vise_log_level_t level, vise_str_view_t message) {
    static const char* const kLevel[] = {"trace", "debug", "info", "warn", "error"};
    const std::string m = text(message);
    vhLog("[%s] %s%s%s", pluginOf(ctx)->name.c_str(), level >= VISE_LOG_WARN && level <= VISE_LOG_ERROR ? kLevel[level] : "",
          level >= VISE_LOG_WARN && level <= VISE_LOG_ERROR ? ": " : "", m.c_str());
}

vise_status_t addCallback(void* ctx, std::vector<Callback> Plugin::*list, void* fn, void* user, vise_handle_t* out) {
    if (!fn || !out) return VISE_ERR_INVALID_ARG;
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    const uint32_t id = g_nextId++;
    (pluginOf(ctx)->*list).push_back({id, fn, user});
    *out = handle(id);
    return VISE_OK;
}
vise_status_t VISE_CALL hRegisterTick(void* ctx, vise_tick_fn fn, void* user, vise_handle_t* out) {
    return addCallback(ctx, &Plugin::ticks, reinterpret_cast<void*>(fn), user, out);
}
vise_status_t VISE_CALL hUnregisterTick(void* ctx, vise_handle_t h) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    return callbackGone(pluginOf(ctx)->ticks, h.id) ? VISE_OK : VISE_ERR_NOT_FOUND;
}

vise_status_t VISE_CALL hQueryCapability(void*, vise_str_view_t name, int32_t* out) {
    if (!out) return VISE_ERR_INVALID_ARG;
    static const char* const kHave[] = {"script_tick", "events", "keyboard", "fibers", "overlay_draw",
                                        "natives",     "target_image", "hooks", "log_read"};
    const std::string n = text(name);
    *out = 0;  // "overlay" and "pause_menu" too: their functions are absent here
    for (const char* h : kHave)
        if (n == h) *out = 1;
    return VISE_OK;
}

vise_status_t VISE_CALL hRegisterUi(void*, vise_str_view_t, vise_ui_fn, void*, vise_handle_t*) { return VISE_ERR_NOT_SUPPORTED; }
vise_status_t VISE_CALL hUnregisterUi(void*, vise_handle_t) { return VISE_ERR_NOT_FOUND; }

vise_status_t VISE_CALL hInvokeNative(void*, uint64_t hash, vise_native_ctx_v1* c) {
    if (!c || c->size != sizeof(*c) || c->arg_count > VISE_NATIVE_MAX_ARGS) return VISE_ERR_INVALID_ARG;
    if (!scriptCanCall()) return VISE_ERR_UNAVAILABLE;
    if (!nativeExists(hash)) return VISE_ERR_NOT_FOUND;
    nativeInit(hash);
    for (uint32_t i = 0; i < c->arg_count; i++) nativePush64(c->args[i]);
    const uint64_t* r = nativeCall();
    if (nativeLastFault()) return VISE_ERR_INTERNAL;
    const NativeInfo* info = nativeInfo(hash);
    const int cells = info ? cellsOf(info->ret) : 1;
    c->return_count = static_cast<uint32_t>(std::min<int>(cells, VISE_NATIVE_MAX_RETURNS));
    for (uint32_t i = 0; i < c->return_count; i++) c->returns[i] = r[i];
    return VISE_OK;
}
vise_status_t VISE_CALL hInvokeInterface(void*, uint32_t, uint32_t, vise_native_ctx_v1*) { return VISE_ERR_NOT_SUPPORTED; }
vise_status_t VISE_CALL hResolveNativeName(void*, vise_str_view_t name, uint64_t* out) {
    if (!out || !name.data || !name.len) return VISE_ERR_INVALID_ARG;
    std::string n = text(name);
    if (const size_t at = n.rfind("::"); at != std::string::npos) n = n.substr(at + 2);  // "PLAYER::PLAYER_PED_ID"
    for (auto& ch : n) ch = static_cast<char>(toupper(static_cast<unsigned char>(ch)));
    const NativeInfo* info = nativeByName(n);
    if (!info) return VISE_ERR_NOT_FOUND;
    *out = info->id;
    return VISE_OK;
}

vise_status_t VISE_CALL hIsMenuOpen(void*, int32_t* out) {
    if (!out) return VISE_ERR_INVALID_ARG;
    *out = inputBlocked(VH_BLOCK_KEYBOARD) ? 1 : 0;  // ViceMenu, or another plugin, holds the keys
    return VISE_OK;
}
vise_status_t VISE_CALL hTargetImage(void*, vise_target_image_info_v1* out) {
    if (!out || out->size != sizeof(*out)) return VISE_ERR_INVALID_ARG;
    size_t size = 0;
    uint8_t* base = static_cast<uint8_t*>(getGameImage(&size));
    if (!base) return VISE_ERR_UNAVAILABLE;
    static char name[64];
    if (!getGameBuildName(name, sizeof(name))) snprintf(name, sizeof(name), "unknown %u", getGameVersion());
    out->coff_timestamp = getGameVersion();
    out->base_address = reinterpret_cast<uint64_t>(base);
    out->image_size = size;
    out->build = {name, strlen(name)};
    return VISE_OK;
}

void viseEvent(const char* name, const char* json, void* ctx) {
    const Sub* s = static_cast<Sub*>(ctx);
    const vise_str_view_t n{name, strlen(name)};
    vise_str_view_t j{json, json ? strlen(json) : 0};
    if (j.len == 4 && !memcmp(json, "null", 4)) j = {json, 0};  // VISE: no payload is an empty view
    if (!guardEvent(s->fn, s->user, n, j)) {
        vhLog("VISE event handler of module %p faulted on \"%s\": unsubscribed", s->module, name);
        eventUnsubscribe(s->vh);
        pluginFault(s->module, "a VISE event handler");
    }
}
vise_status_t VISE_CALL hSubscribe(void* ctx, vise_str_view_t name, vise_event_fn fn, void* user, vise_handle_t* out) {
    if (!fn || !out || !name.data || !name.len || name.len > VISE_EVENT_MAX_NAME_BYTES) return VISE_ERR_INVALID_ARG;
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    auto* s = new Sub{g_nextId++, pluginOf(ctx)->module, fn, user, 0};
    s->vh = eventSubscribe(s->module, text(name).c_str(), viseEvent, s);
    if (!s->vh) {
        delete s;
        return VISE_ERR_INVALID_ARG;
    }
    g_subs.push_back(s);
    *out = handle(s->id);
    return VISE_OK;
}
vise_status_t VISE_CALL hUnsubscribe(void* ctx, vise_handle_t h) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    for (auto it = g_subs.begin(); it != g_subs.end(); ++it)
        if ((*it)->id == h.id && (*it)->module == pluginOf(ctx)->module) {
            eventUnsubscribe((*it)->vh);
            // shortcut: the Sub stays allocated (a delivery in flight may hold it) until the plugin is unloaded
            (*it)->fn = nullptr;
            return VISE_OK;
        }
    return VISE_ERR_NOT_FOUND;
}
vise_status_t VISE_CALL hEmit(void* ctx, vise_str_view_t name, vise_str_view_t json, uint32_t flags) {
    if (!name.data || !name.len || name.len > VISE_EVENT_MAX_NAME_BYTES || json.len > VISE_EVENT_MAX_PAYLOAD_BYTES ||
        (json.len && !json.data) || memchr(name.data, 0, name.len) || (json.len && memchr(json.data, 0, json.len)))
        return VISE_ERR_INVALID_ARG;
    const std::string n = text(name), j = text(json);
    if (n == "*") return VISE_ERR_INVALID_ARG;
    // ViceHook always delivers at the next tick, as VISE_EVENT_EMIT_DEFERRED asks
    const HMODULE skip = flags & VISE_EVENT_EMIT_EXCLUDE_SELF ? pluginOf(ctx)->module : nullptr;
    return eventEmitFrom(n.c_str(), j.empty() ? nullptr : j.c_str(), skip) ? VISE_OK : VISE_ERR_INVALID_ARG;
}

vise_status_t VISE_CALL hRegisterScript(void* ctx, vise_script_fn fn, void* user, vise_handle_t* out) {
    if (!fn || !out) return VISE_ERR_INVALID_ARG;
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    for (int i = 0; i < kMaxScripts; i++)
        if (!g_scripts[i].fn) {
            g_scripts[i] = {pluginOf(ctx)->module, fn, user, g_nextId++};
            scriptRegisterAdditionalThread(g_scripts[i].module, kScriptMains[i]);
            *out = handle(g_scripts[i].id);
            return VISE_OK;
        }
    return VISE_ERR_OUT_OF_MEMORY;
}
vise_status_t VISE_CALL hUnregisterScript(void* ctx, vise_handle_t h) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    for (int i = 0; i < kMaxScripts; i++)
        if (g_scripts[i].fn && g_scripts[i].id == h.id && g_scripts[i].module == pluginOf(ctx)->module) {
            scriptKill(kScriptMains[i]);
            g_scripts[i] = Script{};
            return VISE_OK;
        }
    return VISE_ERR_NOT_FOUND;
}
vise_status_t VISE_CALL hScriptWait(void*, double ms) {
    if (!(ms >= 0 && ms <= 60000)) return VISE_ERR_INVALID_ARG;
    if (!scriptCanWait()) return VISE_ERR_UNAVAILABLE;
    scriptWait(static_cast<DWORD>(ms));
    return VISE_OK;
}

vise_status_t VISE_CALL hRegisterHud(void* ctx, vise_hud_fn fn, void* user, vise_handle_t* out) {
    return addCallback(ctx, &Plugin::huds, reinterpret_cast<void*>(fn), user, out);
}
vise_status_t VISE_CALL hUnregisterHud(void* ctx, vise_handle_t h) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    return callbackGone(pluginOf(ctx)->huds, h.id) ? VISE_OK : VISE_ERR_NOT_FOUND;
}

void onKey(DWORD key, WORD, BYTE, BOOL, BOOL alt, BOOL wasDown, BOOL up) {
    std::vector<Key> keys;
    {
        std::lock_guard<std::recursive_mutex> lock(g_lock);
        keys = g_keys;
    }
    uint32_t mods = (GetKeyState(VK_SHIFT) < 0 ? VISE_KEY_MOD_SHIFT : 0) | (GetKeyState(VK_CONTROL) < 0 ? VISE_KEY_MOD_CTRL : 0) |
                    (alt ? VISE_KEY_MOD_ALT : 0) | (wasDown && !up ? VISE_KEY_MOD_REPEAT : 0);
    for (const Key& k : keys)
        if (!guardKey(k.fn, k.user, key, up ? 0 : 1, mods)) {
            vhLog("VISE key handler of module %p faulted: it is dropped", k.module);
            std::lock_guard<std::recursive_mutex> lock(g_lock);
            g_keys.erase(std::remove_if(g_keys.begin(), g_keys.end(), [&](const Key& x) { return x.id == k.id; }), g_keys.end());
            pluginFault(k.module, "a VISE key handler");
        }
}
vise_status_t VISE_CALL hRegisterKey(void* ctx, vise_key_fn fn, void* user, vise_handle_t* out) {
    if (!fn || !out) return VISE_ERR_INVALID_ARG;
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    if (!g_keyHandler) keyboardHandlerRegister(onKey), g_keyHandler = true;
    g_keys.push_back({g_nextId++, pluginOf(ctx)->module, fn, user});
    *out = handle(g_keys.back().id);
    return VISE_OK;
}
vise_status_t VISE_CALL hUnregisterKey(void* ctx, vise_handle_t h) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    for (auto it = g_keys.begin(); it != g_keys.end(); ++it)
        if (it->id == h.id && it->module == pluginOf(ctx)->module) return g_keys.erase(it), VISE_OK;
    return VISE_ERR_NOT_FOUND;
}

vise_status_t VISE_CALL hRegisterPause(void*, const vise_pause_entry_desc_v1*, vise_handle_t*) { return VISE_ERR_NOT_SUPPORTED; }
vise_status_t VISE_CALL hPauseHandle(void*, vise_handle_t) { return VISE_ERR_NOT_FOUND; }
vise_status_t VISE_CALL hPauseActive(void*, vise_handle_t, int32_t) { return VISE_ERR_NOT_FOUND; }

vise_status_t VISE_CALL hRegisterHook(void* ctx, const vise_hook_desc_v1* d, vise_handle_t* out) {
    if (!d || !out || d->size != sizeof(*d) || d->flags || d->reserved || !d->detour ||
        d->expected_len > VISE_HOOK_MAX_EXPECTED_BYTES || (d->expected_len && !d->expected))
        return VISE_ERR_INVALID_ARG;
    size_t size = 0;
    uint8_t* base = static_cast<uint8_t*>(getGameImage(&size));
    if (!base) return VISE_ERR_UNAVAILABLE;
    if (d->target_rva >= size) return VISE_ERR_INVALID_ARG;
    uint8_t* target = base + d->target_rva;
    if (d->expected_len && memcmp(target, d->expected, d->expected_len)) return VISE_ERR_NOT_FOUND;
    const int id = hookInstall(pluginOf(ctx)->module, target, d->detour, d->original, d->expected,
                               static_cast<int>(d->expected_len));
    if (!id) return VISE_ERR_NOT_SUPPORTED;  // ViceHook.log says why (hooked already, or code MinHook can't move)
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    g_hooks.push_back({g_nextId++, pluginOf(ctx)->module, id});
    *out = handle(g_hooks.back().id);
    return VISE_OK;
}
vise_status_t VISE_CALL hUnregisterHook(void*, vise_handle_t h) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    for (auto it = g_hooks.begin(); it != g_hooks.end(); ++it)
        if (it->id == h.id) {
            if (!hookRemove(it->vh)) return VISE_ERR_UNAVAILABLE;
            g_hooks.erase(it);
            return VISE_OK;
        }
    return VISE_ERR_NOT_FOUND;
}

vise_status_t VISE_CALL hReadLog(void*, uint64_t after, vise_log_line_fn fn, void* user, uint64_t* outLast) {
    if (!fn || !outLast) return VISE_ERR_INVALID_ARG;
    std::vector<std::pair<uint64_t, std::string>> lines;
    logHistory(after, &lines);
    *outLast = after;
    for (auto& [seq, line] : lines) {  // outside every lock: a line logged here comes on a later call
        fn(user, seq, VISE_LOG_INFO, {line.data(), line.size()});
        *outLast = seq;
    }
    return VISE_OK;
}

}  // namespace

// ---- vise_menu_ext_v1 (D2): the extension table vise-menu.asi gives other VISE plugins (its ABI 1.1: submenus,
// actions, toggles, a toggle's state, whether the menu is open), as pages of ViceHook's own menu registry, which
// ViceMenu shows under Plugins. A VISE plugin finds it with GetModuleHandle("vise-menu.asi") and GetProcAddress:
// its imports of GetModuleHandleW and GetModuleHandleA are pointed at ViceHook's when it loads, which answer that one
// name with ViceHook.dll, which exports vise_menu_get_ext_v1. Layout from VISE's sdk/examples/custom_menu_plugin.cpp
// (MIT). Items can't be taken off ViceHook's registry: unregister answers VISE_ERR_NOT_SUPPORTED.
namespace {
typedef uint64_t MenuHandle;
struct MenuExtV1 {
    uint32_t size;
    uint16_t major, minor;
    vise_status_t(VISE_CALL* registerSubmenu)(const char*, const char*, const char*, MenuHandle*);
    vise_status_t(VISE_CALL* unregisterSubmenu)(MenuHandle);
    vise_status_t(VISE_CALL* registerAction)(const char*, const char*, const char*, void(VISE_CALL*)(void*), void*, MenuHandle*);
    vise_status_t(VISE_CALL* registerToggle)(const char*, const char*, const char*, int32_t, void(VISE_CALL*)(void*, int32_t), void*, MenuHandle*);
    vise_status_t(VISE_CALL* unregisterItem)(MenuHandle);
    vise_status_t(VISE_CALL* setToggleState)(MenuHandle, int32_t);
    int32_t(VISE_CALL* isMenuOpen)();
};
struct MenuCall { void* fn; void* user; bool toggle; };
std::map<std::pair<HMODULE, std::string>, int> g_menuPages;  // a plugin's page_id -> ViceHook page
HMODULE callerOf(void* ret) {
    HMODULE m = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, static_cast<LPCWSTR>(ret), &m);
    return m;
}
int menuPageFor(HMODULE m, const char* pageId, const char* title) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    auto it = g_menuPages.find({m, pageId});
    if (it != g_menuPages.end()) return it->second;
    const int page = menuPageAdd(m, title && *title ? title : pageId);
    if (page > 0) g_menuPages[{m, pageId}] = page;
    return page;
}
void menuCall(int, int, int value, void* ctx) {
    auto* c = static_cast<MenuCall*>(ctx);
    if (c->toggle) reinterpret_cast<void(VISE_CALL*)(void*, int32_t)>(c->fn)(c->user, value);
    else reinterpret_cast<void(VISE_CALL*)(void*)>(c->fn)(c->user);
}
vise_status_t menuItem(HMODULE m, const char* pageId, const char* label, int kind, int value, void* fn, void* user, MenuHandle* out) {
    if (!pageId || !*pageId || !label || !*label || !fn) return VISE_ERR_INVALID_ARG;
    const int page = menuPageFor(m, pageId, nullptr);
    if (page <= 0) return VISE_ERR_INVALID_ARG;
    // shortcut: the MenuCall is never freed (a few bytes per item and reload); free it in menuDrop if that grows
    VhMenuItem it{sizeof(VhMenuItem), kind, label, nullptr, value, 0, 0, 0, 0, menuCall, new MenuCall{fn, user, kind == VH_ITEM_TOGGLE}};
    const int item = menuItemAdd(page, &it);
    if (item < 0) return VISE_ERR_INVALID_ARG;
    if (out) *out = (static_cast<uint64_t>(page) << 32) | static_cast<uint32_t>(item + 1);
    return VISE_OK;
}
vise_status_t VISE_CALL mxRegisterSubmenu(const char* pageId, const char* title, const char*, MenuHandle* out) {
    if (!pageId || !*pageId) return VISE_ERR_INVALID_ARG;
    const int page = menuPageFor(callerOf(_ReturnAddress()), pageId, title);
    if (page <= 0) return VISE_ERR_INVALID_ARG;
    if (out) *out = static_cast<uint64_t>(page) << 32;
    return VISE_OK;
}
vise_status_t VISE_CALL mxUnregister(MenuHandle) { return VISE_ERR_NOT_SUPPORTED; }
vise_status_t VISE_CALL mxRegisterAction(const char* pageId, const char* label, const char*, void(VISE_CALL* fn)(void*), void* user, MenuHandle* out) {
    return menuItem(callerOf(_ReturnAddress()), pageId, label, VH_ITEM_ACTION, 0, reinterpret_cast<void*>(fn), user, out);
}
vise_status_t VISE_CALL mxRegisterToggle(const char* pageId, const char* label, const char*, int32_t initial, void(VISE_CALL* fn)(void*, int32_t), void* user, MenuHandle* out) {
    return menuItem(callerOf(_ReturnAddress()), pageId, label, VH_ITEM_TOGGLE, initial ? 1 : 0, reinterpret_cast<void*>(fn), user, out);
}
vise_status_t VISE_CALL mxSetToggle(MenuHandle h, int32_t on) {
    if (!(h & 0xFFFFFFFF)) return VISE_ERR_INVALID_ARG;
    return menuItemSet(static_cast<int>(h >> 32), static_cast<int>((h & 0xFFFFFFFF) - 1), on ? 1 : 0) ? VISE_OK : VISE_ERR_NOT_FOUND;
}
int32_t VISE_CALL mxIsMenuOpen() { return inputBlocked(VH_BLOCK_KEYBOARD) ? 1 : 0; }
const MenuExtV1 g_menuExt = {sizeof(MenuExtV1), 1, 1, mxRegisterSubmenu, mxUnregister, mxRegisterAction, mxRegisterToggle, mxUnregister, mxSetToggle, mxIsMenuOpen};

// The module that exports vise_menu_get_ext_v1: ViceHook.dll, or a test exe built with this file
HMODULE WINAPI myGetModuleHandleW(LPCWSTR name) {
    if (name && (!_wcsicmp(name, L"vise-menu.asi") || !_wcsicmp(name, L"vise-menu"))) return callerOf(const_cast<MenuExtV1*>(&g_menuExt));
    return GetModuleHandleW(name);
}
HMODULE WINAPI myGetModuleHandleA(LPCSTR name) {
    if (name && (!_stricmp(name, "vise-menu.asi") || !_stricmp(name, "vise-menu"))) return callerOf(const_cast<MenuExtV1*>(&g_menuExt));
    return GetModuleHandleA(name);
}
void patchModuleLookups(HMODULE module);
// Some find vise-menu.asi by walking the loaded modules and reading each one's file name (Modmee's core:
// K32EnumProcessModules, then GetModuleFileNameW): to those, ViceHook's own file is "vise-menu.asi" in its folder
DWORD fileNameAsMenu(HMODULE m, wchar_t* out, DWORD size) {
    wchar_t path[MAX_PATH];
    const DWORD n = GetModuleFileNameW(m, path, MAX_PATH);
    if (!n || n >= MAX_PATH) return 0;
    std::wstring s(path, n);
    s = s.substr(0, s.find_last_of(L"\\/") + 1) + L"vise-menu.asi";
    if (!size) return SetLastError(ERROR_INSUFFICIENT_BUFFER), 0;
    const DWORD copied = static_cast<DWORD>(std::min<size_t>(s.size(), size - 1));
    wmemcpy(out, s.c_str(), copied), out[copied] = 0;
    if (copied < s.size()) return SetLastError(ERROR_INSUFFICIENT_BUFFER), size;
    return copied;
}
DWORD WINAPI myGetModuleFileNameW(HMODULE m, LPWSTR out, DWORD size) {
    if (m && m == callerOf(const_cast<MenuExtV1*>(&g_menuExt))) return fileNameAsMenu(m, out, size);
    return GetModuleFileNameW(m, out, size);
}
DWORD WINAPI myGetModuleFileNameA(HMODULE m, LPSTR out, DWORD size) {
    if (m && m == callerOf(const_cast<MenuExtV1*>(&g_menuExt))) {
        wchar_t w[MAX_PATH];
        const DWORD n = fileNameAsMenu(m, w, MAX_PATH);
        if (!n || !size) return n;
        const int got = WideCharToMultiByte(CP_ACP, 0, w, static_cast<int>(n), out, static_cast<int>(size - 1), nullptr, nullptr);
        out[got > 0 ? got : 0] = 0;
        return got > 0 ? static_cast<DWORD>(got) : 0;
    }
    return GetModuleFileNameA(m, out, size);
}
// A plugin's own DLLs (Modmee's modmee_core.dll, which modmee.asi loads itself and which asks for vise-menu.asi) get
// the same lookups: the plugin's LoadLibrary imports point here, and what they load is patched as it loads
HMODULE WINAPI myLoadLibraryW(LPCWSTR name) {
    HMODULE m = LoadLibraryW(name);
    if (m) patchModuleLookups(m);
    return m;
}
HMODULE WINAPI myLoadLibraryA(LPCSTR name) {
    HMODULE m = LoadLibraryA(name);
    if (m) patchModuleLookups(m);
    return m;
}
HMODULE WINAPI myLoadLibraryExW(LPCWSTR name, HANDLE file, DWORD flags) {
    HMODULE m = LoadLibraryExW(name, file, flags);
    if (m && !(flags & (LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE | LOAD_LIBRARY_AS_IMAGE_RESOURCE))) patchModuleLookups(m);
    return m;
}
HMODULE WINAPI myLoadLibraryExA(LPCSTR name, HANDLE file, DWORD flags) {
    HMODULE m = LoadLibraryExA(name, file, flags);
    if (m && !(flags & (LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE | LOAD_LIBRARY_AS_IMAGE_RESOURCE))) patchModuleLookups(m);
    return m;
}
// Points MODULE's imports of GetModuleHandleW and GetModuleHandleA (from any DLL) at the two above, and its
// LoadLibrary imports at the four above, and GetModuleFileName at the two that call ViceHook vise-menu.asi. A system
// DLL is left alone.
void patchModuleLookups(HMODULE module) {
    if (module == callerOf(const_cast<MenuExtV1*>(&g_menuExt))) return;  // ViceHook itself: these call its own imports
    wchar_t path[MAX_PATH];
    if (GetModuleFileNameW(module, path, MAX_PATH)) {
        wchar_t sys[MAX_PATH];
        const UINT n = GetSystemDirectoryW(sys, MAX_PATH);
        if (n && !_wcsnicmp(path, sys, n)) return;
    }
    auto* base = reinterpret_cast<uint8_t*>(module);
    auto* nt = reinterpret_cast<IMAGE_NT_HEADERS64*>(base + reinterpret_cast<IMAGE_DOS_HEADER*>(base)->e_lfanew);
    const IMAGE_DATA_DIRECTORY& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return;
    for (auto* d = reinterpret_cast<IMAGE_IMPORT_DESCRIPTOR*>(base + dir.VirtualAddress); d->Name; d++) {
        if (!d->OriginalFirstThunk) continue;
        auto* names = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + d->OriginalFirstThunk);
        auto* slots = reinterpret_cast<IMAGE_THUNK_DATA64*>(base + d->FirstThunk);
        for (; names->u1.AddressOfData; names++, slots++) {
            if (IMAGE_SNAP_BY_ORDINAL64(names->u1.Ordinal)) continue;
            const char* fn = reinterpret_cast<IMAGE_IMPORT_BY_NAME*>(base + names->u1.AddressOfData)->Name;
            void* to = !strcmp(fn, "GetModuleHandleW") ? reinterpret_cast<void*>(myGetModuleHandleW)
                     : !strcmp(fn, "GetModuleHandleA") ? reinterpret_cast<void*>(myGetModuleHandleA)
                     : !strcmp(fn, "LoadLibraryW") ? reinterpret_cast<void*>(myLoadLibraryW)
                     : !strcmp(fn, "LoadLibraryA") ? reinterpret_cast<void*>(myLoadLibraryA)
                     : !strcmp(fn, "LoadLibraryExW") ? reinterpret_cast<void*>(myLoadLibraryExW)
                     : !strcmp(fn, "LoadLibraryExA") ? reinterpret_cast<void*>(myLoadLibraryExA)
                     : !strcmp(fn, "GetModuleFileNameW") ? reinterpret_cast<void*>(myGetModuleFileNameW)
                     : !strcmp(fn, "GetModuleFileNameA") ? reinterpret_cast<void*>(myGetModuleFileNameA) : nullptr;
            if (!to) continue;
            DWORD old;
            if (VirtualProtect(&slots->u1.Function, 8, PAGE_READWRITE, &old)) {
                slots->u1.Function = reinterpret_cast<ULONGLONG>(to);
                VirtualProtect(&slots->u1.Function, 8, old, &old);
            }
        }
    }
}
}  // namespace

extern "C" __declspec(dllexport) const void* VISE_CALL vise_menu_get_ext_v1() { return &g_menuExt; }

bool viseLoad(HMODULE module, const char* name) {
    auto init = reinterpret_cast<vise_plugin_entry_fn>(GetProcAddress(module, "vise_plugin_init"));
    if (!init) return false;
    patchModuleLookups(module);  // before its init, which may look for vise-menu.asi
    int slot = -1;
    {
        std::lock_guard<std::recursive_mutex> lock(g_lock);
        for (int i = 0; i < kMaxPlugins && slot < 0; i++)
            if (!g_plugins[i].module) slot = i;
        if (slot < 0) return vhLog("VISE plugin %s: no room (%d VISE plugins at most)", name, kMaxPlugins), false;
        Plugin& p = g_plugins[slot];
        p = Plugin{};
        p.module = module, p.name = name;
        p.host = {sizeof(vise_host_api_v1), VISE_ABI_MAJOR, VISE_ABI_MINOR, &p,
                  hLog, hRegisterTick, hUnregisterTick, hQueryCapability, hRegisterUi, hUnregisterUi,
                  hInvokeNative, hInvokeInterface, hResolveNativeName, hIsMenuOpen, hTargetImage,
                  hSubscribe, hUnsubscribe, hEmit,
                  hRegisterScript, hUnregisterScript, hScriptWait, hRegisterHud, hUnregisterHud, hRegisterKey, hUnregisterKey,
                  hRegisterPause, hPauseHandle, hPauseActive, hPauseHandle,
                  hRegisterHook, hUnregisterHook, hReadLog};
    }
    Plugin& p = g_plugins[slot];
    vise_plugin_info_v1 info{sizeof(info), VISE_ABI_MAJOR, VISE_ABI_MINOR, {}, {}, {}};
    DWORD fault = 0;
    const vise_status_t st = guardInit(init, &p.host, &info, &fault);
    if (fault) vhLog("VISE plugin %s: vise_plugin_init faulted (0x%08lX)", name, fault);
    if (st != VISE_OK) {
        vhLog("VISE plugin %s: vise_plugin_init returned %s: its callbacks are not run", name, vise_status_name(st));
        viseUnload(module);
        return false;
    }
    vhLog("VISE plugin %s: %.*s %.*s by %.*s, ABI %u.%u, on ViceHook's VISE host (ABI %d.%d)", name,
          static_cast<int>(info.name.len), info.name.data ? info.name.data : "", static_cast<int>(info.version.len),
          info.version.data ? info.version.data : "", static_cast<int>(info.author.len),
          info.author.data ? info.author.data : "", info.abi_major, info.abi_minor, VISE_ABI_MAJOR, VISE_ABI_MINOR);
    scriptRegister(module, kPluginMains[slot]);
    return true;
}

// Before the module goes (a reload): its shutdown, then everything it registered. Its ViceHook scripts, event
// subscriptions and hooks go with the module's (core.cpp's reload).
void viseUnload(HMODULE module) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    for (Plugin& p : g_plugins) {
        if (p.module != module) continue;
        auto down = reinterpret_cast<vise_plugin_shutdown_fn>(GetProcAddress(module, "vise_plugin_shutdown"));
        if (down && !guardShutdown(down, &p.host)) vhLog("VISE plugin %s: vise_plugin_shutdown faulted", p.name.c_str());
        p = Plugin{};
    }
    for (auto it = g_menuPages.begin(); it != g_menuPages.end();)  // menuDrop takes the pages themselves
        it = it->first.first == module ? g_menuPages.erase(it) : std::next(it);
    for (Script& s : g_scripts)
        if (s.module == module) s = Script{};
    g_keys.erase(std::remove_if(g_keys.begin(), g_keys.end(), [&](const Key& k) { return k.module == module; }), g_keys.end());
    g_subs.erase(std::remove_if(g_subs.begin(), g_subs.end(), [&](Sub* s) {
        if (s->module != module) return false;
        delete s;
        return true;
    }), g_subs.end());
    g_hooks.erase(std::remove_if(g_hooks.begin(), g_hooks.end(), [&](const Hook& h) { return h.module == module; }),
                  g_hooks.end());  // hooksDrop removes the hooks themselves
}

// Tests: the host table a plugin got, by its module.
const void* viseHostOf(HMODULE module) {
    std::lock_guard<std::recursive_mutex> lock(g_lock);
    for (Plugin& p : g_plugins)
        if (p.module == module) return &p.host;
    return nullptr;
}
