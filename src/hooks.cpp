// Hooks for plugins (hookInstall, hookRemove; docs/PLUGINS.md): an inline detour by MinHook on any function, with the
// bytes the plugin expects there checked first. Refused while ViceHook stands down; a plugin's hooks are removed when
// it is unloaded, so the game's bytes are back before its DLL goes.
#define VICEHOOK_BUILDING
#include "../sdk/inc/main.h"
#include "core.h"

#include <MinHook.h>

#include <algorithm>
#include <cstring>
#include <mutex>
#include <vector>

namespace {
struct Hook {
    int id;
    HMODULE module;
    void* target;
};
std::mutex g_lock;
std::vector<Hook> g_hooks;
int g_nextId = 1;

bool removeLocked(std::vector<Hook>::iterator it) {
    const bool ok = MH_DisableHook(it->target) == MH_OK && MH_RemoveHook(it->target) == MH_OK;
    if (!ok) vhLog("hooks: the hook on %p could not be removed", it->target);
    g_hooks.erase(it);
    return ok;
}
}  // namespace

void hooksDrop(HMODULE module) {
    std::lock_guard<std::mutex> lock(g_lock);
    for (auto it = g_hooks.begin(); it != g_hooks.end();) {
        if (it->module != module) { ++it; continue; }
        removeLocked(it);
        it = g_hooks.begin();
    }
}

VH_API int hookInstall(HMODULE module, void* target, void* detour, void** original, const void* expected, int expectedSize) {
    if (stoodDown() || !target || !detour || !original || expectedSize < 0 || expectedSize > 64 || (expectedSize && !expected))
        return 0;
    if (expectedSize) {
        uint8_t have[64];
        if (!memRead(target, have, static_cast<size_t>(expectedSize)) || memcmp(have, expected, static_cast<size_t>(expectedSize))) {
            vhLog("hooks: the bytes at %p are not the ones module %p expects: not hooked", target, module);
            return 0;
        }
    }
    std::lock_guard<std::mutex> lock(g_lock);
    for (auto& h : g_hooks)
        if (h.target == target) return 0;  // one hook per function
    if (MH_CreateHook(target, detour, original) != MH_OK) return 0;
    if (MH_EnableHook(target) != MH_OK) {
        MH_RemoveHook(target);
        return 0;
    }
    g_hooks.push_back({g_nextId++, module, target});
    return g_hooks.back().id;
}

VH_API BOOL hookRemove(int id) {
    std::lock_guard<std::mutex> lock(g_lock);
    auto it = std::find_if(g_hooks.begin(), g_hooks.end(), [&](const Hook& h) { return h.id == id; });
    return it != g_hooks.end() && removeLocked(it) ? TRUE : FALSE;
}
