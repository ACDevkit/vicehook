// Keys and pad combos in use (B26). A plugin or a Lua mod says which keys it uses with inputClaim; two that want the
// same keys, or a key the runner or ViceHook itself has, are told in ViceHook.log, and inputClaimsText lists every
// claim with the runners' own keys (ViceMenu's Keys in use page shows it). Claiming is only saying: it doesn't take
// the key away from anyone, so nothing stops working when two mods want one.
//
// The runners' keys were read from their own source in December 2026 (VIctory's from our notes: its source wasn't at
// hand). A runner can change them in any build, so a conflict with one is a warning, not a refusal.
#define VICEHOOK_BUILDING

#include <windows.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

#include "core.h"
#include "../sdk/inc/main.h"

namespace {

struct Claim {
    int id;
    HMODULE module;
    std::string owner, label;
    std::vector<int> keys;  // sorted, no repeats
};
std::mutex g_lock;
std::vector<Claim> g_claims;
int g_nextId = 1;

// Mouse 4 is VK_XBUTTON1; Alt, Shift and Ctrl are their own keys in a combo
struct Known { const char* who; int keys[3]; const char* what; };
constexpr Known kKnown[] = {
    {"larp", {VK_F5}, "force on-foot mode"},           {"larp", {VK_F6}, "mouse capture"},
    {"larp", {VK_F8}, "car camera auto-center"},   {"larp", {VK_F10}, "its menu"},
    {"larp", {VK_OEM_4}, "look sensitivity down"}, {"larp", {VK_OEM_6}, "look sensitivity up"},
    {"VODKA", {VK_F5}, "force on-foot mode"},          {"VODKA", {VK_F6}, "mouse capture"},
    {"VODKA", {VK_F8}, "car camera auto-center"},  {"VODKA", {VK_F10}, "its settings menu"},
    {"darner", {VK_F1}, "its menu"},                   {"darner", {VK_F10}, "its menu"},
    {"darner", {VK_F5}, "force on-foot mode"},         {"darner", {VK_F6}, "mouse capture"},
    {"darner", {VK_F9}, "mouse capture"},              {"darner", {VK_F8}, "car camera auto-center"},
    {"FoxHound", {VK_F3}, "its panel"},                {"FoxHound", {VK_F8}, "a mark in its log"},
    {"VIctory", {VK_F1}, "its keys (F1 to F3)"},       {"VIctory", {VK_F2}, "its keys (F1 to F3)"},
    {"VIctory", {VK_F3}, "its keys (F1 to F3)"},       {"VIctory", {VK_F7}, "its keys (F7 to F9)"},
    {"VIctory", {VK_F8}, "its keys (F7 to F9)"},       {"VIctory", {VK_F9}, "its keys (F7 to F9)"},
    {"Leonida Patrol", {VK_MENU, 'P'}, "duty"}, {"Leonida Patrol", {VK_MENU, 'Y'}, "accept"},
    {"Leonida Patrol", {VK_MENU, 'R'}, "stop"}, {"Leonida Patrol", {VK_MENU, 'X'}, "finish"},
    {"Leonida Patrol", {VK_MENU, 'T'}, "transport"}, {"Leonida Patrol", {VK_MENU, 'H'}, "HUD"},
    {"Leonida Patrol", {VK_MENU, 'B'}, "backup"}, {"Leonida Patrol", {VK_MENU, 'G'}, "command"},
    {"Leonida Patrol", {'Q'}, "lights"},        {"Leonida Patrol", {VK_SHIFT, 'Q'}, "light pattern"},
    {"lightbar", {'O'}, "lights off"},          {"ai-npcs", {VK_XBUTTON1}, "hold to talk"},
};

std::vector<int> sorted(const int* keys, int n) {
    std::vector<int> v;
    for (int i = 0; i < n && i < 3; i++)
        if (keys[i]) v.push_back(keys[i]);
    std::sort(v.begin(), v.end());
    v.erase(std::unique(v.begin(), v.end()), v.end());
    return v;
}

// "Alt+P", "F7", "Mouse 4", "Pad A + Pad RB": modifier keys first
std::string comboText(const std::vector<int>& keys) {
    std::vector<int> k = keys;
    auto mod = [](int vk) { return vk == VK_CONTROL || vk == VK_SHIFT || vk == VK_MENU; };
    std::stable_partition(k.begin(), k.end(), mod);
    std::string s;
    for (int vk : k) {
        if (!s.empty()) s += "+";
        s += vk == VK_MENU ? "Alt" : vk == VK_SHIFT ? "Shift" : vk == VK_CONTROL ? "Ctrl" : vk == VK_XBUTTON1 ? "Mouse 4"
           : vk == VK_XBUTTON2 ? "Mouse 5" : keyName(vk);
    }
    return s;
}

// The runner this is, as kKnown names them: "larp", "VODKA", "darner", "VIctory" (and "FoxHound" for its exe)
std::vector<std::string> runnersHere() {
    char layer[512] = "";
    getLayerName(layer, sizeof(layer));
    std::vector<std::string> r;
    for (const char* w : {"larp", "VODKA", "darner"})
        if (strncmp(layer, w, strlen(w)) == 0) r.push_back(w);
    if (strncmp(layer, "VIctory", 7) == 0) {
        r.push_back("VIctory");
        if (strstr(layer, "(foxhound") || strstr(layer, "(FoxHound")) r.push_back("FoxHound");
    }
    return r;
}

// Every other claim, ViceHook key and key of this runner that has exactly KEYS, as "what (who)" lines. g_lock held.
std::vector<std::string> conflictsOf(const std::vector<int>& keys, int id) {
    std::vector<std::string> out;
    for (const Claim& c : g_claims)
        if (c.id != id && c.keys == keys) out.push_back(c.owner + ": " + c.label);
    for (int w = 0; w < VH_KEY_COUNT; w++) {
        const int vk = getHookKey(w);
        if (vk && keys == std::vector<int>{vk}) out.push_back(std::string("ViceHook: ") + (w == VH_KEY_CONSOLE ? "the console" : "reload plugins"));
    }
    const std::vector<std::string> here = runnersHere();
    for (const Known& k : kKnown)
        if (std::find(here.begin(), here.end(), k.who) != here.end() && sorted(k.keys, 3) == keys)
            out.push_back(std::string(k.who) + ": " + k.what);
    return out;
}

std::string moduleName(HMODULE m) {
    wchar_t path[MAX_PATH] = L"";
    if (!m || !GetModuleFileNameW(m, path, MAX_PATH)) return "a plugin";
    const wchar_t* base = wcsrchr(path, L'\\');
    char b[MAX_PATH * 3] = "";
    WideCharToMultiByte(CP_UTF8, 0, base ? base + 1 : path, -1, b, sizeof(b), nullptr, nullptr);
    return b;
}

int copyOut(const std::string& s, char* out, int cap) {
    if (out && cap > 0) snprintf(out, static_cast<size_t>(cap), "%s", s.c_str());
    return static_cast<int>(s.size());
}

}  // namespace

// On a reload, before the plugins go: their claims go with them (Lua mods' are released by their host).
void inputClaimsDrop(HMODULE module) {
    std::lock_guard<std::mutex> lock(g_lock);
    g_claims.erase(std::remove_if(g_claims.begin(), g_claims.end(), [&](const Claim& c) { return c.module == module; }), g_claims.end());
}

VH_API int inputClaim(HMODULE module, const char* owner, const int* keys, int count, const char* label) {
    if (!keys || count < 1 || count > 3) return 0;
    std::vector<int> k = sorted(keys, count);
    for (int vk : k)
        if (vk < 1 || vk > 254) return 0;
    if (k.empty()) return 0;
    std::lock_guard<std::mutex> lock(g_lock);
    Claim c{g_nextId++, module, owner && *owner ? owner : moduleName(module), label && *label ? label : "(no label)", k};
    for (const std::string& with : conflictsOf(k, 0))
        vhLog("keys: %s for %s (%s) is also %s", comboText(k).c_str(), c.label.c_str(), c.owner.c_str(), with.c_str());
    g_claims.push_back(c);
    return c.id;
}

VH_API void inputRelease(int id) {
    std::lock_guard<std::mutex> lock(g_lock);
    g_claims.erase(std::remove_if(g_claims.begin(), g_claims.end(), [&](const Claim& c) { return c.id == id; }), g_claims.end());
}

VH_API int inputConflicts(int id, char* out, int cap) {
    std::lock_guard<std::mutex> lock(g_lock);
    for (const Claim& c : g_claims)
        if (c.id == id) {
            const std::vector<std::string> with = conflictsOf(c.keys, id);
            std::string s;
            for (const std::string& w : with) s += (s.empty() ? "" : "; ") + w;
            copyOut(s, out, cap);
            return static_cast<int>(with.size());
        }
    copyOut("", out, cap);
    return -1;
}

VH_API int inputClaimsText(char* out, int cap) {
    std::lock_guard<std::mutex> lock(g_lock);
    std::string s;
    std::vector<Claim> list = g_claims;
    std::stable_sort(list.begin(), list.end(), [](const Claim& a, const Claim& b) { return a.keys < b.keys; });
    for (const Claim& c : list) {
        const std::vector<std::string> with = conflictsOf(c.keys, c.id);
        s += comboText(c.keys) + ": " + c.label + " (" + c.owner + ")" + (with.empty() ? "" : ", also " + with[0]) +
             (with.size() > 1 ? " and " + std::to_string(with.size() - 1) + " more" : "") + "\n";
    }
    s += "--\n";
    for (int w = 0; w < VH_KEY_COUNT; w++)
        if (getHookKey(w)) s += comboText({getHookKey(w)}) + ": " + (w == VH_KEY_CONSOLE ? "the console" : "reload plugins") + " (ViceHook)\n";
    const std::vector<std::string> here = runnersHere();
    for (const Known& k : kKnown)
        if (std::find(here.begin(), here.end(), k.who) != here.end())
            s += comboText(sorted(k.keys, 3)) + ": " + k.what + " (" + k.who + ", this runner)\n";
    s += "--\n";
    for (const Known& k : kKnown)
        if (std::find(here.begin(), here.end(), k.who) == here.end()) s += comboText(sorted(k.keys, 3)) + ": " + k.what + " (" + k.who + ")\n";
    return copyOut(s, out, cap);
}

// ---- Who has input (B30): one stack of owners (Kerosene, ViceMenu, a VISE menu, a Lua mod's window). Opening pushes,
// closing pops, and only the owner on top gets input: ViceHook blocks the game as the top owner asks each frame, and an
// owner below the top gets no key presses through its keyboard handler and nothing from getPadState or getMouseState
// (key releases still reach it, so no key stays held). A plugin with no owner in the stack is left alone.
namespace {
struct Owner {
    int id;
    HMODULE module;
    std::string name;
    uint32_t block;
};
std::mutex g_ownerLock;
std::vector<Owner> g_owners;  // bottom to top
int g_nextOwner = 1;
constexpr size_t kOwnersMax = 64;
}  // namespace

VH_API int inputOwnerPush(HMODULE module, const char* name, uint32_t block) {
    if (!name || !*name || strlen(name) > 100) return 0;
    std::lock_guard<std::mutex> lock(g_ownerLock);
    if (g_owners.size() >= kOwnersMax) return 0;
    const int id = g_nextOwner++;
    g_owners.push_back({id, module, name, block & (VH_BLOCK_KEYBOARD | VH_BLOCK_PAD_NAV | VH_BLOCK_MOUSE | VH_BLOCK_MOUSE_POINTER)});
    vhLog("input: %s has input now (%d below it)", name, static_cast<int>(g_owners.size() - 1));
    return id;
}

VH_API BOOL inputOwnerPop(int id) {
    std::lock_guard<std::mutex> lock(g_ownerLock);
    const auto it = std::find_if(g_owners.begin(), g_owners.end(), [&](const Owner& o) { return o.id == id; });
    if (it == g_owners.end()) return FALSE;
    const bool top = it + 1 == g_owners.end();
    const std::string name = it->name;
    g_owners.erase(it);
    if (top) vhLog("input: %s let go; %s has it now", name.c_str(), g_owners.empty() ? "the game" : g_owners.back().name.c_str());
    return TRUE;
}

VH_API BOOL inputOwnerIsTop(int id) {
    std::lock_guard<std::mutex> lock(g_ownerLock);
    return !g_owners.empty() && g_owners.back().id == id;
}

VH_API int inputOwnerTop(char* name, int cap) {
    std::lock_guard<std::mutex> lock(g_ownerLock);
    copyOut(g_owners.empty() ? "" : g_owners.back().name, name, cap);
    return g_owners.empty() ? 0 : g_owners.back().id;
}

uint32_t inputOwnersBlock() {
    std::lock_guard<std::mutex> lock(g_ownerLock);
    return g_owners.empty() ? 0 : g_owners.back().block;
}

bool inputOwnerWithheld(HMODULE module) {
    if (!module) return false;
    std::lock_guard<std::mutex> lock(g_ownerLock);
    if (g_owners.empty() || g_owners.back().module == module) return false;
    return std::any_of(g_owners.begin(), g_owners.end(), [&](const Owner& o) { return o.module == module; });
}

void inputOwnersDrop(HMODULE module) {
    std::lock_guard<std::mutex> lock(g_ownerLock);
    g_owners.erase(std::remove_if(g_owners.begin(), g_owners.end(), [&](const Owner& o) { return o.module == module; }), g_owners.end());
}
