// The plugin simulator's stand-in ViceHook.dll: a plugin loads against it as it would against ViceHook, with no game.
// Its scripts run on fibers, a tick at a time, as in ViceHook; each native it calls is written to a transcript by name
// with its arguments, and gets the result a test set for it (sim_result) or zeros. Menu pages, keys, notifications and
// log lines go in the transcript too. Every other export does nothing and gives 0 (stubs.inc). vhsim.exe (run.cpp)
// drives it through the sim_* functions below. Build it as ViceHook.dll, in its own folder beside vhsim.exe.
#define VICEHOOK_BUILDING
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "../inc/main.h"

namespace {

struct SimName { uint64_t id; const char* name; };
#include "names.inc"

std::vector<std::string> g_lines;  // the transcript
void note(const std::string& s) { g_lines.push_back(s); }

const char* nameOf(uint64_t id) {
    static std::unordered_map<uint64_t, const char*> names;
    if (names.empty())
        for (const SimName& n : kNativeNames) names[n.id] = n.name;
    auto it = names.find(id);
    return it == names.end() ? nullptr : it->second;
}

struct Script { HMODULE module; void (*main)(); LPVOID fiber = nullptr; ULONGLONG wakeAt = 0; bool done = false; };
std::vector<Script*> g_scripts;
Script* g_current = nullptr;
LPVOID g_runner = nullptr;
ULONGLONG g_now = 0;  // the simulated clock: each tick is 33 ms

void WINAPI fiberMain(void* p) {
    Script* s = static_cast<Script*>(p);
    s->main();
    s->done = true;
    for (;;) SwitchToFiber(g_runner);
}

uint64_t g_native = 0;
std::vector<uint64_t> g_args;
std::map<uint64_t, std::vector<uint64_t>> g_results;
alignas(16) uint64_t g_ret[8];

struct Item { std::string label; VhMenuItem item; };
struct Page { HMODULE module; std::string title; std::vector<Item> items; };
std::vector<Page> g_pages;
std::vector<KeyboardHandler> g_keys;
std::vector<void (*)()> g_unloads;

}  // namespace

void simCalled(const char* name) { note(std::string("called ") + name); }

// ---- what ViceHook does, as far as a test needs

VH_API void scriptRegister(HMODULE module, void (*main)()) { g_scripts.push_back(new Script{module, main}); }
VH_API void scriptRegisterAdditionalThread(HMODULE module, void (*main)()) { scriptRegister(module, main); }
VH_API void scriptUnregister(HMODULE module) {
    for (Script* s : g_scripts)
        if (s->module == module) s->done = true;
}
VH_API void scriptWait(DWORD ms) {
    if (!g_current || GetCurrentFiber() != g_current->fiber) return;
    g_current->wakeAt = g_now + ms;
    SwitchToFiber(g_runner);
}

VH_API void nativeInit(uint64_t id) { g_native = id, g_args.clear(); }
VH_API void nativePush64(uint64_t v) { g_args.push_back(v); }
VH_API uint64_t* nativeCall() {
    const char* name = nameOf(g_native);
    char id[24];
    snprintf(id, sizeof(id), "0x%016llX", static_cast<unsigned long long>(g_native));
    std::string line = std::string("native ") + (name ? name : id) + "(";
    for (size_t i = 0; i < g_args.size(); i++) line += (i ? ", " : "") + std::to_string(static_cast<long long>(g_args[i]));
    note(line + ")");
    memset(g_ret, 0, sizeof(g_ret));
    auto it = g_results.find(g_native);
    if (it != g_results.end())
        for (size_t i = 0; i < it->second.size() && i < 8; i++) g_ret[i] = it->second[i];
    return g_ret;
}

VH_API void keyboardHandlerRegister(KeyboardHandler handler) { g_keys.push_back(handler); }
VH_API void keyboardHandlerUnregister(KeyboardHandler handler) {
    for (auto& k : g_keys)
        if (k == handler) k = nullptr;
}
VH_API void unloadHandlerRegister(HMODULE, void (*handler)()) { g_unloads.push_back(handler); }
VH_API void showNotification(const char* utf8) { note(std::string("toast: ") + (utf8 ? utf8 : "")); }
VH_API void logLine(const char* utf8) { note(std::string("log: ") + (utf8 ? utf8 : "")); }
VH_API void drawText(const char* utf8, float, float, float, uint32_t, int) { note(std::string("text: ") + (utf8 ? utf8 : "")); }
VH_API void drawRect(float, float, float, float, uint32_t) {}
VH_API uint32_t getHookVersion() { return 0x7F0000; }  // newer than any release: a plugin's version checks pass

VH_API int menuPageAdd(HMODULE module, const char* title) {
    if (!title || !*title) return 0;
    g_pages.push_back(Page{module, title, {}});
    note("menu: page " + std::to_string(g_pages.size()) + " \"" + title + "\"");
    return static_cast<int>(g_pages.size());
}
VH_API int menuItemAdd(int page, const VhMenuItem* item) {
    if (page < 1 || page > static_cast<int>(g_pages.size()) || !item || !item->label) return 0;
    Item it{item->label, *item};
    it.item.label = nullptr;
    g_pages[page - 1].items.push_back(it);
    note("menu: item \"" + g_pages[page - 1].title + "/" + it.label + "\"");
    return static_cast<int>(g_pages[page - 1].items.size());
}
VH_API BOOL menuItemSet(int page, int item, int value) {
    if (page < 1 || page > static_cast<int>(g_pages.size()) || item < 1 || item > static_cast<int>(g_pages[page - 1].items.size())) return FALSE;
    g_pages[page - 1].items[item - 1].item.value = value;
    return TRUE;
}

#include "stubs.inc"

// ---- for vhsim.exe

extern "C" __declspec(dllexport) void sim_tick() {
    if (!g_runner) g_runner = IsThreadAFiber() ? GetCurrentFiber() : ConvertThreadToFiber(nullptr);
    for (size_t i = 0; i < g_scripts.size(); i++) {
        Script* s = g_scripts[i];
        if (s->done || g_now < s->wakeAt) continue;
        if (!s->fiber) s->fiber = CreateFiber(1 << 20, fiberMain, s);
        g_current = s;
        SwitchToFiber(s->fiber);
        g_current = nullptr;
    }
    g_now += 33;
}

// Sets what native ID gives back: up to 8 cells
extern "C" __declspec(dllexport) void sim_result(uint64_t id, const uint64_t* cells, int n) {
    g_results[id].assign(cells, cells + n);
}
extern "C" __declspec(dllexport) uint64_t sim_native_id(const char* name) {
    for (const SimName& n : kNativeNames)
        if (!_stricmp(n.name, name) || (strstr(n.name, "::") && !_stricmp(strstr(n.name, "::") + 2, name))) return n.id;
    return 0;
}

// Uses the item "PAGE/ITEM" as the player would: its callback runs, as a script would run it. FALSE: no such item.
extern "C" __declspec(dllexport) BOOL sim_select(const char* path) {
    const char* slash = strrchr(path, '/');
    if (!slash) return FALSE;
    const std::string page(path, slash), label(slash + 1);
    for (size_t p = 0; p < g_pages.size(); p++)
        for (size_t i = 0; i < g_pages[p].items.size(); i++) {
            Item& it = g_pages[p].items[i];
            if (g_pages[p].title != page || it.label != label) continue;
            note("select \"" + page + "/" + label + "\"");
            if (it.item.kind == VH_ITEM_TOGGLE) it.item.value = !it.item.value;
            if (it.item.callback) it.item.callback(static_cast<int>(p + 1), static_cast<int>(i + 1), it.item.value, it.item.ctx);
            return TRUE;
        }
    return FALSE;
}

// A key press: down, a tick, up, as ViceHook passes one to the keyboard handlers
extern "C" __declspec(dllexport) void sim_key(int vk) {
    note("key " + std::to_string(vk));
    for (auto k : g_keys)
        if (k) k(static_cast<DWORD>(vk), 1, 0, FALSE, FALSE, FALSE, FALSE);
    sim_tick();
    for (auto k : g_keys)
        if (k) k(static_cast<DWORD>(vk), 1, 0, FALSE, FALSE, TRUE, TRUE);
}

extern "C" __declspec(dllexport) int sim_lines() { return static_cast<int>(g_lines.size()); }
extern "C" __declspec(dllexport) const char* sim_line(int i) { return i >= 0 && i < static_cast<int>(g_lines.size()) ? g_lines[i].c_str() : nullptr; }
extern "C" __declspec(dllexport) void sim_unload() {
    for (auto u : g_unloads) u();
    g_unloads.clear();
}
