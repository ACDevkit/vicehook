// Shared entity ownership (B32). A plugin or a Lua mod tags an entity it made or uses with its name, so a cleanup tool
// or another menu can read the tag and leave the entity alone, or ask first. Tagging is only saying: it doesn't stop
// anyone from deleting the entity. A tag lives as long as its entity: tags on entities that are gone are dropped each
// second (and when read), so a handle the game gives out again isn't still tagged. Script thread: the game is asked
// whether an entity exists.
#define VICEHOOK_BUILDING

#include <windows.h>

#include <algorithm>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "core.h"
#include "../sdk/inc/main.h"

namespace {

struct Tag {
    Entity entity;
    std::string owner;
};
std::mutex g_lock;
std::vector<Tag> g_tags;
ULONGLONG g_prunedAt = 0;
constexpr size_t kTagsMax = 4096, kOwnerMax = 64;

bool same(const Entity& a, const Entity& b) { return a.a == b.a && a.b == b.b; }

bool exists(Entity e) {  // DOES_ENTITY_EXIST
    nativeInit(0xD1F0E9882BD42914ull);
    nativePush64(e.a), nativePush64(e.b);
    return (nativeCall()[0] & 0xFF) != 0;
}

void prune() {  // under g_lock, script thread
    g_tags.erase(std::remove_if(g_tags.begin(), g_tags.end(), [](const Tag& t) { return !exists(t.entity); }), g_tags.end());
    g_prunedAt = GetTickCount64();
}

int copyOut(const std::string& s, char* out, int cap) {
    if (out && cap > 0) {
        const size_t n = std::min(s.size(), static_cast<size_t>(cap - 1));
        memcpy(out, s.data(), n);
        out[n] = 0;
    }
    return static_cast<int>(s.size());
}

}  // namespace

// Once a second from the tick: tags of entities that are gone go
void entityOwnersTick() {
    if (GetTickCount64() - g_prunedAt < 1000) return;
    std::lock_guard<std::mutex> lock(g_lock);
    if (g_tags.empty()) return void(g_prunedAt = GetTickCount64());
    prune();
}

VH_API BOOL entityOwnerSet(Entity entity, const char* owner) {
    if (!onScriptThread() || (owner && strlen(owner) > kOwnerMax)) return FALSE;
    const bool clear = !owner || !*owner;
    if (!clear && !exists(entity)) return FALSE;
    std::lock_guard<std::mutex> lock(g_lock);
    const auto it = std::find_if(g_tags.begin(), g_tags.end(), [&](const Tag& t) { return same(t.entity, entity); });
    if (clear) {
        if (it == g_tags.end()) return FALSE;
        g_tags.erase(it);
        return TRUE;
    }
    if (it != g_tags.end()) return it->owner = owner, TRUE;
    if (g_tags.size() >= kTagsMax) prune();
    if (g_tags.size() >= kTagsMax) return FALSE;
    g_tags.push_back({entity, owner});
    return TRUE;
}

VH_API int entityOwnerGet(Entity entity, char* out, int cap) {
    copyOut("", out, cap);
    if (!onScriptThread()) return 0;
    std::lock_guard<std::mutex> lock(g_lock);
    const auto it = std::find_if(g_tags.begin(), g_tags.end(), [&](const Tag& t) { return same(t.entity, entity); });
    if (it == g_tags.end()) return 0;
    if (!exists(entity)) return g_tags.erase(it), 0;  // gone since the last second's check
    return copyOut(it->owner, out, cap);
}

VH_API int entitiesOwnedBy(const char* owner, Entity* out, int cap) {
    if (!onScriptThread()) return 0;
    std::lock_guard<std::mutex> lock(g_lock);
    prune();
    int n = 0;
    for (const Tag& t : g_tags) {
        if (owner && *owner && t.owner != owner) continue;
        if (out && n < cap) out[n] = t.entity;
        n++;
    }
    return n;
}
