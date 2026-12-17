// Menu pages for plugins (docs/PLUGINS.md "Menu pages"): a registry in ViceHook.dll that a plugin fills and any menu
// draws (ViceMenu, Kerosene), so a plugin needs no menu of its own. Pages go when their plugin is unloaded.
#define VICEHOOK_BUILDING
#include "../sdk/inc/main.h"
#include "core.h"

#include <algorithm>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>

namespace {

struct MItem {
    VhMenuItem item;  // label and options point into the strings below
    std::string label, options;
};
struct MPage {
    int id;
    HMODULE module;
    std::string title;
    std::vector<MItem> items;
};

std::mutex g_lock;
std::vector<MPage> g_pages;
int g_nextPage = 1, g_openAsked;
uint32_t g_version = 1;

MPage* pageOf(int id) {
    for (auto& p : g_pages)
        if (p.id == id) return &p;
    return nullptr;
}
int clampValue(const VhMenuItem& it, int v) {
    if (it.kind == VH_ITEM_TOGGLE) return v ? 1 : 0;
    if (it.kind == VH_ITEM_CHOICE) {
        const std::string o = it.options ? it.options : "";
        return std::clamp(v, 0, static_cast<int>(std::count(o.begin(), o.end(), '\n')));
    }
    if (it.kind == VH_ITEM_SLIDER) return std::clamp(v, it.min, it.max);
    return 0;
}

struct Call {
    VhMenuCallback fn;
    int page, item, value;
    void* ctx;
    bool ok;
};
bool callGuarded(Call* c) {  // no C++ objects here (__try)
    __try {
        c->fn(c->page, c->item, c->value, c->ctx);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}
void runCall(void* p) {
    auto* c = static_cast<Call*>(p);
    c->ok = callGuarded(c);
}

}  // namespace

void menuDrop(HMODULE module) {
    std::lock_guard<std::mutex> lock(g_lock);
    const size_t before = g_pages.size();
    g_pages.erase(std::remove_if(g_pages.begin(), g_pages.end(), [&](const MPage& p) { return p.module == module; }),
                  g_pages.end());
    if (g_pages.size() != before) g_version++;
}

VH_API int menuPageAdd(HMODULE module, const char* title) {
    if (!title || !*title || strlen(title) > 128) return 0;
    std::lock_guard<std::mutex> lock(g_lock);
    if (g_pages.size() >= 1024) return 0;
    g_pages.push_back({g_nextPage++, module, title, {}});
    g_version++;
    return g_pages.back().id;
}

VH_API int menuItemAdd(int page, const VhMenuItem* item) {
    if (!item || item->size < sizeof(VhMenuItem) || !item->label || !*item->label || strlen(item->label) > 256) return -1;
    if (item->kind < VH_ITEM_ACTION || item->kind > VH_ITEM_INFO) return -1;
    if (item->kind == VH_ITEM_CHOICE && (!item->options || !*item->options || strlen(item->options) > 4096)) return -1;
    if (item->kind == VH_ITEM_SLIDER && (item->min > item->max || item->step <= 0)) return -1;
    std::lock_guard<std::mutex> lock(g_lock);
    MPage* p = pageOf(page);
    if (!p || p->items.size() >= 2000) return -1;
    if (item->kind == VH_ITEM_LINK && !pageOf(item->link)) return -1;
    MItem m{*item, item->label, item->options ? item->options : ""};
    m.item.size = sizeof(VhMenuItem);
    m.item.value = clampValue(*item, item->value);
    p->items.push_back(std::move(m));
    for (auto& i : p->items) i.item.label = i.label.c_str(), i.item.options = i.options.c_str();  // after a move
    g_version++;
    return static_cast<int>(p->items.size()) - 1;
}

VH_API BOOL menuItemSet(int page, int item, int value) {
    std::lock_guard<std::mutex> lock(g_lock);
    MPage* p = pageOf(page);
    if (!p || item < 0 || item >= static_cast<int>(p->items.size())) return FALSE;
    VhMenuItem& it = p->items[item].item;
    const int v = clampValue(it, value);
    if (it.value != v) it.value = v, g_version++;
    return TRUE;
}

VH_API BOOL menuPageOpen(int page) {
    std::lock_guard<std::mutex> lock(g_lock);
    if (!pageOf(page)) return FALSE;
    g_openAsked = page;
    return TRUE;
}

VH_API uint32_t menuRegistryVersion() {
    std::lock_guard<std::mutex> lock(g_lock);
    return g_version;
}

VH_API int menuPageList(int* ids, int cap) {
    std::lock_guard<std::mutex> lock(g_lock);
    for (int i = 0; ids && i < cap && i < static_cast<int>(g_pages.size()); i++) ids[i] = g_pages[i].id;
    return static_cast<int>(g_pages.size());
}

VH_API int menuPageInfo(int page, char* title, int cap) {
    std::lock_guard<std::mutex> lock(g_lock);
    MPage* p = pageOf(page);
    if (!p) return -1;
    if (title && cap > 0) copyUtf8(title, cap, p->title.c_str());
    return static_cast<int>(p->items.size());
}

VH_API int menuItemInfo(int page, int item, VhMenuItem* out, char* label, int labelCap, char* options, int optionsCap) {
    std::lock_guard<std::mutex> lock(g_lock);
    MPage* p = pageOf(page);
    if (!p || item < 0 || item >= static_cast<int>(p->items.size()) || !out || out->size < sizeof(VhMenuItem)) return -1;
    const MItem& m = p->items[item];
    *out = m.item;
    out->label = out->options = nullptr;  // they are copied into LABEL and OPTIONS
    out->callback = nullptr, out->ctx = nullptr;
    if (label && labelCap > 0) copyUtf8(label, labelCap, m.label.c_str());
    if (options && optionsCap > 0) copyUtf8(options, optionsCap, m.options.c_str());
    return m.item.kind;
}

VH_API BOOL menuItemUse(int page, int item, int value) {
    Call c{};
    HMODULE module = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_lock);
        MPage* p = pageOf(page);
        if (!p || item < 0 || item >= static_cast<int>(p->items.size())) return FALSE;
        VhMenuItem& it = p->items[item].item;
        if (it.kind == VH_ITEM_INFO || it.kind == VH_ITEM_LINK) return FALSE;
        if (it.kind != VH_ITEM_ACTION) {
            const int v = clampValue(it, value);
            if (it.value != v) it.value = v, g_version++;
            value = v;
        }
        c = {it.callback, page, item, value, it.ctx, true};
        module = p->module;
    }
    if (!c.fn) return TRUE;
    asScriptOf(module, runCall, &c);
    if (!c.ok) {
        vhLog("menu item %d of page %d (module %p) faulted in its callback: the page is removed", item, page, module);
        std::lock_guard<std::mutex> lock(g_lock);
        g_pages.erase(std::remove_if(g_pages.begin(), g_pages.end(), [&](const MPage& p) { return p.id == page; }),
                      g_pages.end());
        g_version++;
    }
    if (!c.ok) pluginFault(module, "a menu callback");
    return c.ok ? TRUE : FALSE;
}

VH_API int menuTakeOpen() {
    std::lock_guard<std::mutex> lock(g_lock);
    const int p = g_openAsked;
    g_openAsked = 0;
    return pageOf(p) ? p : 0;
}
