// ViceMenu: the pages built again while the menu runs: search, favourites, recently spawned, the garage, the story and
// missions on offer. Included by menu.cpp at this point of it and built as part of it: it uses the state and helpers
// above that point, and the code after it uses what it defines.

// ---------------------------------------------------------------------------
// Pages built again while the menu runs: search, favourites, recent, garage, story
// ---------------------------------------------------------------------------
constexpr int kMaxResults = 200;

void buildSearch() {
    Page& p = g_pages[SEARCH_P];
    p.title = tr("Search");
    p.items.clear();
    p.items.push_back(info(trf("Type a name: %s_", g_query.c_str())));
    if (g_query.empty()) {
        p.items.push_back(info("Letters, digits and - (for _); Backspace deletes"));
        return;
    }
    // Options on every page: a copy of the row works as the row itself (toggles and choices point at the same value)
    int options = 0;
    for (size_t pi = 0; pi < g_pages.size(); pi++) {
        if (pi == SEARCH_P || pi == FAV_P || pi == RECENT_P) continue;
        const Page& pg = g_pages[pi];
        for (const Item& it : pg.items) {
            const bool usable = it.flag || it.value || it.action || it.onStep || it.page >= 0;
            if (!usable || it.model || !vm::matchesItem(pg.title, it.label, it.id, g_query)) continue;
            if (options++ >= kMaxResults) continue;
            Item copy = it;
            copy.label = it.label + "  (" + pg.title + ")";
            p.items.push_back(std::move(copy));
        }
    }
    int found = options;
    forEachModel([&](const SpawnModel& m, int kind) {
        if (vm::matchesQuery(m.name, g_query) && found++ < kMaxResults) p.items.push_back(spawnItem(&m, kind));
    });
    if (!found) p.items.push_back(info("Nothing found"));
    else if (found > kMaxResults) p.items.push_back(info(trf("%d more: type more of the name", found - kMaxResults)));
}

void buildKeyPage(int page, const char* title, const std::vector<uint64_t>& keys, const char* empty) {
    Page& p = g_pages[page];
    p.title = tr(title);
    p.items.clear();
    for (uint64_t k : keys) {
        int kind = 0;
        if (const SpawnModel* m = findByKey(k, &kind)) p.items.push_back(spawnItem(m, kind));
    }
    if (p.items.empty()) p.items.push_back(info(empty));
}

std::string garageLabel(const GarageCar& c, vm::Preview* preview = nullptr) {
    int kind = 0, looks = 0;
    const SpawnModel* m = findByKey(c.key, &kind);
    if (preview && m && kind == SPAWN_VEHICLE) *preview = {vm::Preview::Vehicle, m->key, m->name};
    for (int l : c.look) looks += l >= 0;
    return trf("%s (%d looks)", m ? m->name : vm::hex64(c.key).c_str(), looks);
}

void buildGarage() {
    Page& p = g_pages[GARAGE_P];
    p.title = tr("Garage (saved vehicles)");
    p.items.clear();
    p.items.push_back(action("Save this vehicle (with the looks set here)", [] { saveVehicle(); g_dirtyPages = true; }));
    for (size_t i = 0; i < g_garage.size(); i++) {
        vm::Preview preview;
        const std::string label = garageLabel(g_garage[i], &preview);
        p.items.push_back(action(label, [i] { if (i < g_garage.size()) spawnSaved(g_garage[i]); }));
        p.items.back().preview = preview;
    }
    if (!g_garage.empty()) p.items.push_back(link("Forget a saved vehicle", FORGET_P));
    Page& f = g_pages[FORGET_P];
    f.title = tr("Forget a saved vehicle");
    f.items.clear();
    for (size_t i = 0; i < g_garage.size(); i++)
        f.items.push_back(action(garageLabel(g_garage[i]), [i] {
            if (i >= g_garage.size()) return;
            g_garage.erase(g_garage.begin() + static_cast<ptrdiff_t>(i));
            notify("Forgotten");
            g_dirtyPages = true;
        }));
    if (f.items.empty()) f.items.push_back(info("The garage is empty"));
    for (Page* pg : {&p, &f})
        for (auto& it : pg->items) it.id.clear();  // built again as the garage changes: no hotkeys here
}


std::string flowText(const char* line, bool* ok = nullptr) {
    static char out[65536];
    int r = flowRun(line, out, sizeof(out));
    if (ok) *ok = r != 0;
    return out;
}

// The flow's answer, as the console prints it (English): its first lines as notifications, all of it in the log.
void notifyLines(const std::string& text, int max) {
    size_t at = 0;
    for (int n = 0; at < text.size(); n++) {
        size_t nl = text.find('\n', at);
        std::string line = text.substr(at, nl == std::string::npos ? std::string::npos : nl - at);
        at = nl == std::string::npos ? text.size() : nl + 1;
        if (n < max) notifyText(line, line);
        else logLine(("ViceMenu: " + line).c_str());
    }
}

void flowNode(const char* verb, uint32_t node, int lines) {
    char l[40];
    snprintf(l, sizeof(l), "%s 0x%08X", verb, node);
    notifyLines(flowText(l), lines);
}

void buildStory() {
    Page& p = g_pages[STORY_P];
    p.title = tr("Story");
    p.items.clear();
    Page& a = g_pages[ARM_P];
    a.title = tr("Arm a mission that starts by itself");
    a.items.clear();
    if (!gameStoryKnown()) {
        p.items.push_back(info("The story tools know game build 1.0.2.1 only"));
        a.items.push_back(info("The story tools know game build 1.0.2.1 only"));
        return;
    }
    p.items.push_back(action("Flow status", [] { notifyLines(flowText(""), 3); }));
    p.items.push_back(named(action("Missions on offer: pass one", [] { g_offersDirty = true; g_stack.push_back(OFFER_P); }), ""));
    p.items.push_back(link("Arm a mission that starts by itself", ARM_P));
    p.items.push_back(action("Show armed missions", [] { notifyLines(flowText("arm"), 3); }));
    p.items.push_back(action("Clear armed missions", [] { notifyLines(flowText("arm clear"), 1); }));
    p.items.push_back(info("Save first: a pass can't be undone"));
    p.items.push_back(info("Pass only missions on offer, never one in progress"));
    for (const StoryMission& m : kStory)
        if (m.selfStart && *m.title)
            a.items.push_back(named(action(trf("Chapter %d: %s", m.chapter, m.title), [&m] { flowNode("arm", m.node, 2); }),
                                    en("Chapter %d: %s", m.chapter, m.title)));
}

// Missions whose node is active now, to pass with `flow pass` (an idle offer only).
void buildOffers() {
    Page& p = g_pages[OFFER_P];
    p.title = tr("Missions on offer");
    p.items.clear();
    static uint32_t ids[5000];
    int n = getFlowActiveNodes(ids, static_cast<int>(std::size(ids)));
    bool ok = n >= 0;
    std::set<uint32_t> active(ids, ids + std::clamp(n, 0, static_cast<int>(std::size(ids))));
    for (const StoryMission& m : kStory)
        if (*m.title && active.count(m.node))
            p.items.push_back(action(trf("Pass: %s (chapter %d)", m.title, m.chapter), [&m] {
                flowNode("pass", m.node, 3);
                g_offersDirty = true;
            }));
    if (p.items.empty()) p.items.push_back(info(ok ? "No named mission is on offer" : "The flow did not answer (ViceHook.log says why)"));
    for (auto& it : p.items) it.id.clear();  // what is on offer changes: no hotkeys here
}
