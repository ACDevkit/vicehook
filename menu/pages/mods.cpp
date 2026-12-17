// ViceMenu: Lua mods (each mod's pages, and Main > Time from the built-in time mod) and the plugins' pages. Included by
// menu.cpp at this point of it and built as part of it: it uses the state and helpers above that point, and the code
// after it uses what it defines.

// Lua mods' pages: the Lua mods page lists the mods, each links to its first page. Menu indexes for mod pages come from
// g_modSlots (pages added since build()); a page given up (a reload, a mod turned off) frees its slot.
std::vector<int> g_modSlots;

// A built-in mod's items are translated and keep the ids the C++ page gave them ("Hour +1"), so hotkeys, favourites
// and help still find them; a mod of your own's are "<mod>: <label>".
Item modItem(uint32_t gen, size_t mi, size_t pi, size_t ii, const lh::Mod& m) {
    const lh::Item& h = m.pages[pi].items[ii];
    Item it;
    const bool builtin = builtinPage(m) >= 0;
    it.label = builtin ? tr(h.label.c_str()) : h.label;
    const std::string id = builtin ? h.label : m.name + ": " + h.label;
    auto use = [gen, mi, pi, ii] { g_lua.select(gen, mi, pi, ii); };
    switch (h.kind) {
    case lh::Item::ACTION: it.id = id; it.action = use; break;
    case lh::Item::TOGGLE:
        it.id = id;
        it.flag = h.on.get();
        it.onToggle = [use, keep = h.on](bool) { use(); };
        break;
    case lh::Item::CHOICE:
        if (builtin) it.id = id;
        it.value = h.value.get();
        it.options = h.options;
        it.onChoice = [use, keep = h.value](int) { use(); };
        break;
    case lh::Item::LINK: it.page = m.pages[h.page].menu; break;
    default: break;
    }
    return it;
}

// ---- Plugins: the pages plugins put in ViceHook's menu registry (menuPageAdd), rebuilt when it changes ----
std::map<int, int> g_pluginSlot;     // registry page id -> its g_pages index
std::vector<int> g_pluginSlotsFree;  // g_pages of pages that went, for the next ones
std::deque<bool> g_pluginFlags;      // toggles' values, at stable addresses
std::deque<int> g_pluginValues;      // choices' and sliders' indexes
uint32_t g_pluginVersion;

void buildPlugins() {
    static auto list = hookProc<decltype(::menuPageList)>("menuPageList");
    static auto pageInfo = hookProc<decltype(::menuPageInfo)>("menuPageInfo");
    static auto itemInfo = hookProc<decltype(::menuItemInfo)>("menuItemInfo");
    static auto use = hookProc<decltype(::menuItemUse)>("menuItemUse");
    Page& top = g_pages[PLUGINS_P];
    top = {tr("Plugins"), {}};
    if (!list || !pageInfo || !itemInfo || !use) {
        top.items.push_back(info("This ViceHook has no menu pages for plugins (0.12.0 and newer)"));
        return;
    }
    std::vector<int> ids(static_cast<size_t>(std::max(0, list(nullptr, 0))));
    ids.resize(static_cast<size_t>(std::clamp(list(ids.data(), static_cast<int>(ids.size())), 0, static_cast<int>(ids.size()))));
    for (auto it = g_pluginSlot.begin(); it != g_pluginSlot.end();)  // pages that went
        if (std::find(ids.begin(), ids.end(), it->first) == ids.end()) {
            g_pages[it->second] = {tr("Plugins"), {info("This page is gone (the plugin was reloaded)")}};
            g_pluginSlotsFree.push_back(it->second);
            it = g_pluginSlot.erase(it);
        } else {
            ++it;
        }
    for (int id : ids)
        if (!g_pluginSlot.count(id)) {
            int slot;
            if (g_pluginSlotsFree.empty()) slot = addPage(Page{});
            else slot = g_pluginSlotsFree.back(), g_pluginSlotsFree.pop_back();
            g_pluginSlot[id] = slot;
        }
    g_pluginFlags.clear();
    g_pluginValues.clear();
    for (int id : ids) {
        char title[256] = {};
        const int n = pageInfo(id, title, sizeof(title));
        Page p{title, {}};
        for (int i = 0; i < n; i++) {
            VhMenuItem it{sizeof(VhMenuItem)};
            char label[512] = {}, options[8192] = {};
            const int kind = itemInfo(id, i, &it, label, sizeof(label), options, sizeof(options));
            Item item;
            item.label = label;
            switch (kind) {
            case VH_ITEM_ACTION: item.action = [id, i] { use(id, i, 0); }; break;
            case VH_ITEM_TOGGLE:
                g_pluginFlags.push_back(it.value != 0);
                item.flag = &g_pluginFlags.back();
                item.onToggle = [id, i](bool on) { use(id, i, on ? 1 : 0); };
                break;
            case VH_ITEM_CHOICE:
            case VH_ITEM_SLIDER: {
                if (kind == VH_ITEM_CHOICE) {
                    for (const char *s = options, *e; *s; s = *e ? e + 1 : e) {
                        e = s + strcspn(s, "\n");
                        item.options.emplace_back(s, e);
                    }
                    g_pluginValues.push_back(it.value);
                } else {
                    for (int v = it.min; v <= it.max && item.options.size() < 1000; v += it.step) item.options.push_back(std::to_string(v));
                    g_pluginValues.push_back((it.value - it.min) / it.step);
                }
                item.value = &g_pluginValues.back();
                const int min = it.min, step = it.step;
                const bool slider = kind == VH_ITEM_SLIDER;
                item.onChoice = [id, i, min, step, slider](int at) { use(id, i, slider ? min + at * step : at); };
                break;
            }
            case VH_ITEM_LINK:
                if (g_pluginSlot.count(it.link)) item.page = g_pluginSlot[it.link];
                break;
            default: break;  // INFO, or one that went: a line to read
            }
            p.items.push_back(std::move(item));
        }
        if (p.items.empty()) p.items.push_back(info("(empty)"));
        g_pages[g_pluginSlot[id]] = std::move(p);
        Item l;
        l.label = title;
        l.page = g_pluginSlot[id];
        top.items.push_back(std::move(l));
    }
    if (ids.empty()) top.items.push_back(info("No plugin has added a page (menuPageAdd in docs/PLUGINS.md)"));
}

int builtinPage(const lh::Mod& m) { return m.builtin() && m.folder == "time" ? TIME_P : -1; }

void buildMods() {
    auto& mods = g_lua.mods();
    g_pages[TIME_P] = {tr("Time"), {info("The Time mod isn't running: ViceMenu > Lua mods says why")}};
    for (auto& m : mods)  // a built-in mod's first page is its fixed page
        if (builtinPage(*m) >= 0 && !m->pages.empty()) m->pages[0].menu = builtinPage(*m);
    std::set<int> used;
    for (auto& m : mods)
        for (auto& p : m->pages)
            if (p.menu >= 0) used.insert(p.menu);
    std::vector<int> spare;
    for (int s : g_modSlots)
        if (!used.count(s)) spare.push_back(s), g_pages[s] = {tr("Lua mods"), {info("This page is gone (the mod was reloaded or turned off)")}};
    for (auto& m : mods)
        for (auto& p : m->pages)
            if (p.menu < 0) {
                if (spare.empty()) g_modSlots.push_back(p.menu = addPage(Page{}));
                else p.menu = spare.back(), spare.pop_back();
            }
    Page& list = g_pages[MODS_P];
    list = {tr("Lua mods"), {}};
    uint32_t gen = g_lua.generation();
    for (size_t mi = 0; mi < mods.size(); mi++) {
        lh::Mod& m = *mods[mi];
        for (size_t pi = 0; pi < m.pages.size(); pi++) {
            Page p{builtinPage(m) >= 0 ? tr(m.pages[pi].title.c_str()) : m.pages[pi].title, {}};
            for (size_t ii = 0; ii < m.pages[pi].items.size(); ii++) p.items.push_back(modItem(gen, mi, pi, ii, m));
            if (p.items.empty()) p.items.push_back(info("(empty)"));
            g_pages[m.pages[pi].menu] = std::move(p);
        }
        std::string label = m.version.empty() ? m.name : m.name + " " + m.version;
        if (!m.on) {
            std::string why = m.error.substr(0, m.error.find('\n'));
            if (why.size() > 70) why = why.substr(0, 67) + "...";
            list.items.push_back(info(trf("%s: off (%s)", label.c_str(), why.c_str())));
        } else if (m.pages.empty()) {
            list.items.push_back(info(trf("%s: running, no page", label.c_str())));
        } else {
            Item l;
            l.label = label;
            l.page = m.pages[0].menu;
            list.items.push_back(std::move(l));
            for (size_t pi = 1; pi < m.pages.size(); pi++)  // vh.settings' page, under the mod
                if (m.pages[pi].settings) {
                    Item s;
                    s.label = trf("%s: settings", m.name.c_str());
                    s.page = m.pages[pi].menu;
                    list.items.push_back(std::move(s));
                }
        }
    }
    if (mods.empty()) list.items.push_back(info("No Lua mods: each goes in scripts\\<name>\\main.lua beside ViceMenu.asi"));
    list.items.push_back(action("Reload Lua mods", [] { g_luaReload = true; }));
    list.items.push_back(action("Time per frame", [] {
        std::string s;
        for (auto& m : g_lua.mods())
            if (m->on) {
                char b[96];
                snprintf(b, sizeof(b), "%s%s %.2f ms", s.empty() ? "" : ", ", m->name.c_str(), m->avgMs);
                s += b;
            }
        notifyText(s.empty() ? tr("No Lua mod is running") : s, "Lua time per frame: " + s);
    }));
    g_cursor.resize(g_pages.size(), 0);    g_dirtyPages = true;  // favourites and search find the mods' rows (Main > Time's too)
}
