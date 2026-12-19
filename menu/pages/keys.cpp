// ViceMenu: Keys, Hotkeys, About and the update question. Included by menu.cpp at this point of it and built as part of
// it: it uses the state and helpers above that point, and the code after it uses what it defines.

// ---------------------------------------------------------------------------
// Keys, hotkeys, About, and the update question asked once
// ---------------------------------------------------------------------------
// Waiting for a key: for menu key K (its first or second key: SLOT), or for the hotkey of the item ID.
struct Capture { bool active; int k, slot; std::string id, label; };
Capture g_capture;

std::string keyName(int vk) { return vk ? vkLabel(vk) : tr("none"); }
std::string keyLabel(Key k) { return vkLabel(g_bind.key[k][0]); }

// ViceHook's console and reload keys never reach the menu, and a plugin can move them at any time (Kerosene's Hotkeys
// page does), so they are read again every frame: no binding takes one, and an open key that became one is said once.
int g_openTaken;  // the open key ViceHook has, as last said; 0 for none
void readHookKeys() {
    g_bind.hookKey[0] = getHookKey(VH_KEY_CONSOLE);
    g_bind.hookKey[1] = getHookKey(VH_KEY_RELOAD);
    int taken = 0;
    for (int vk : g_bind.key[K_OPEN])
        if (vk && (vk == g_bind.hookKey[0] || vk == g_bind.hookKey[1])) taken = vk;
    if (taken && taken != g_openTaken) {  // two short toasts: a toast's box is 0.30 of the window wide
        notifyf("%s is ViceHook's key now: RB + d-pad right opens ViceMenu", vkLabel(taken).c_str());
        notify("Pick another key for Open / close on the Keys page");
    }
    g_openTaken = taken;
}

// A menu key's keys for the screen: "Num 5, Enter".
std::string keysText(Key k) {
    std::string s = keyName(g_bind.key[k][0]);
    if (g_bind.key[k][1] && g_bind.key[k][1] != g_bind.key[k][0]) s += ", " + vkLabel(g_bind.key[k][1]);
    return s;
}

// Two menu keys for the footer: "Num 8/2, Up/Down".
std::string pairText(Key a, Key b) {
    auto pair = [](int x, int y) {
        std::string p = vkLabel(x), q = vkLabel(y);
        return p.rfind("Num ", 0) == 0 && q.rfind("Num ", 0) == 0 ? p + "/" + q.substr(4) : p + "/" + q;
    };
    std::string s = pair(g_bind.key[a][0], g_bind.key[b][0]);
    if (g_bind.key[a][1] && g_bind.key[b][1]) s += ", " + pair(g_bind.key[a][1], g_bind.key[b][1]);
    return s;
}

// The item a hotkey runs: a toggle or action with that id.
Item* findItem(const std::string& id) {
    for (auto& pg : g_pages)
        for (auto& it : pg.items)
            if (hotkeyable(it) && it.id == id) return &it;
    return nullptr;
}

void buildKeys() {
    Page& p = g_pages[KEYS_P];
    p.title = tr("Keys");
    p.items.clear();
    p.items.push_back(info("Select one, then press the new key"));
    for (int k = K_OPEN; k < K_COUNT; k++)
        for (int s = 0; s < 2; s++) {
            std::string name = keyName(g_bind.key[k][s]);
            std::string label = s ? trf("%s, second key: %s", tr(kKeyTitle[k]), name.c_str())
                                  : trf("%s: %s", tr(kKeyTitle[k]), name.c_str());
            p.items.push_back(action(label, [k, s] { g_capture = {true, k, s, "", tr(kKeyTitle[k])}; }));
        }
    p.items.push_back(action("Put the menu keys back to the defaults", [] {
        g_bind.resetKeys();
        notify("Menu keys back to the defaults");
        g_dirtyPages = true;
    }));
    p.items.push_back(link("Hotkeys", HOTKEYS_P));
    p.items.push_back(link("Keys in use", KEYSINUSE_P));
    p.items.push_back(info(trf("On any option, %s sets its hotkey", keysText(K_HOTKEY).c_str())));
    p.items.push_back(info("Hold Ctrl, Shift or Alt with the key, or two pad buttons"));
    p.items.push_back(info("The pad's buttons are fixed"));
    for (auto& it : p.items) it.id.clear();
}

void buildHotkeys() {
    Page& p = g_pages[HOTKEYS_P];
    p.title = tr("Hotkeys");
    p.items.clear();
    static std::vector<int> when;  // the Works choices' values: kept here, as a choice points at its value
    when.assign(g_bind.hot.size(), 0);
    for (size_t i = 0; i < g_bind.hot.size(); i++) {
        const vm::Hotkey& h = g_bind.hot[i];
        const std::string keys = vm::chordName(h, true), id = h.id;
        Item* target = findItem(id);
        p.items.push_back(action(keys + ": " + (target ? target->label : id), [keys, id] {
            g_bind.setHotkey(id, 0, nullptr);
            notifyf("Hotkey %s removed", keys.c_str());
            g_dirtyPages = true;
        }));
        when[i] = h.when;
        std::vector<std::string> opts;
        for (const char* w : vm::kWhen) opts.push_back(tr(w));
        p.items.push_back(choice("Works", &when[i], opts, [id](int w) {
            std::string why;
            if (!g_bind.setWhen(id, w, &why)) notifyf("%s: %s", tr(vm::kWhen[w]), why.c_str());
            g_dirtyPages = true;  // back to what it is when refused
        }));
    }
    if (p.items.empty()) p.items.push_back(info(trf("No hotkeys yet: on any option, %s sets one", keysText(K_HOTKEY).c_str())));
    else p.items.push_back(info("Select one to remove it"));
    for (auto& it : p.items) it.id.clear();
}

// ViceMenu's own keys as claims in ViceHook's list (B26): the open keys and each hotkey, claimed again whenever the
// pages are built, so the Keys in use page and a conflict in the log say what ViceMenu has. ViceHook older than the
// claims (no inputClaim): nothing.
std::vector<int> g_menuClaims;
void claimMenuKeys() {
    static auto claim = hookProc<decltype(::inputClaim)>("inputClaim");
    static auto release = hookProc<decltype(::inputRelease)>("inputRelease");
    if (!claim || !release) return;
    for (int id : g_menuClaims) release(id);
    g_menuClaims.clear();
    for (int s = 0; s < 2; s++) {
        const int vk = g_bind.key[K_OPEN][s];
        if (vk && (s == 0 || vk != g_bind.key[K_OPEN][0])) g_menuClaims.push_back(claim(g_module, "ViceMenu", &vk, 1, "open / close ViceMenu"));
    }
    for (const vm::Hotkey& h : g_bind.hot) {
        std::vector<int> keys;
        if (h.mods & vm::CH_CTRL) keys.push_back(VK_CONTROL);
        if (h.mods & vm::CH_SHIFT) keys.push_back(VK_SHIFT);
        if (h.mods & vm::CH_ALT) keys.push_back(VK_MENU);
        if (h.vk) keys.push_back(h.vk);
        if (h.pad) keys.push_back(h.pad);
        Item* target = findItem(h.id);
        const std::string label = "hotkey: " + (target ? target->label : h.id);
        if (!keys.empty() && keys.size() <= 3) g_menuClaims.push_back(claim(g_module, "ViceMenu", keys.data(), static_cast<int>(keys.size()), label.c_str()));
    }
}

// Keys in use: every key a plugin, a Lua mod or ViceMenu has claimed, the ones two want first; then ViceHook's and this
// runner's own, then the other runners' and the VISE mods' we know (ViceHook's list, in English as the log has it)
void buildKeysInUse() {
    claimMenuKeys();
    Page& p = g_pages[KEYSINUSE_P];
    p.title = tr("Keys in use");
    p.items.clear();
    static auto text = hookProc<decltype(::inputClaimsText)>("inputClaimsText");
    if (!text) {
        p.items.push_back(info("This ViceHook is older than the list of keys in use"));
        return;
    }
    std::string all(static_cast<size_t>(text(nullptr, 0)) + 1, '\0');
    text(all.data(), static_cast<int>(all.size()));
    std::vector<std::string> claims, here, other;
    std::istringstream in(all.c_str());
    int part = 0;
    for (std::string line; std::getline(in, line);) {
        if (line == "--") { part++; continue; }
        (part == 0 ? claims : part == 1 ? here : other).push_back(line);
    }
    std::stable_partition(claims.begin(), claims.end(), [](const std::string& l) { return l.find(", also ") != std::string::npos; });
    auto plain = [&p](std::string l) {  // the section's heading says "this runner": the line needn't
        const size_t at = l.find(", this runner)");
        if (at != std::string::npos) l.replace(at, 14, ")");
        for (auto& row : wrapRows(l, 40)) { Item i; i.label = row; p.items.push_back(i); }
    };
    const size_t clashes = std::count_if(claims.begin(), claims.end(), [](const std::string& l) { return l.find(", also ") != std::string::npos; });
    if (claims.empty()) p.items.push_back(info("No plugin or Lua mod has claimed a key"));
    else if (clashes) p.items.push_back(info(trf("%d of them share keys with something else", static_cast<int>(clashes))));
    for (const std::string& l : claims) plain(l);
    p.items.push_back(info("ViceHook and this runner"));
    for (const std::string& l : here) plain(l);
    p.items.push_back(info("Other runners and VISE mods"));
    for (const std::string& l : other) plain(l);
    for (auto& it : p.items) it.id.clear();
}

// ViceHook's build, "0.9.1 release 1a2b3c4": About, Copy for bug report and the self-test's last line.
std::string hookBuild() {
    char b[128] = "";
    getHookBuild(b, sizeof(b));
    return b;
}

// For the About page and a bug report: English, so a report reads the same whatever the menu's language.
std::vector<std::string> aboutLines() {
    uint32_t game = getGameVersion();
    char layer[512] = "", log[1024] = "", pats[256] = "", build[128] = "";
    getLayerName(layer, sizeof(layer));
    getGameBuildName(build, sizeof(build));
    getLogPath(log, sizeof(log));
    getPatterns(pats, sizeof(pats));
    return {"ViceHook " + hookBuild(),
            en("Game build: %u (%s)", game, build[0] ? build : game ? "a build ViceHook does not know" : "no game found"),
            std::string("Layer: ") + layer, en("Natives bound: %d", getNativeCount()), std::string("Patterns: ") + pats,
            std::string("Log: ") + log};
}


void buildAbout() {
    Page& p = g_pages[ABOUT_P];
    p.title = tr("About");
    p.items.clear();
    for (auto& l : aboutLines())
        for (auto& row : wrapRows(l, 40)) {  // the layer and the log's path are wider than the panel
            Item i;
            i.label = row;
            p.items.push_back(i);
        }
    p.items.push_back(info("Like ViceMenu? Star ViceHook on GitHub"));  // not in aboutLines: not in bug reports
    p.items.push_back(info("Help and chat: discord.gg/JMUHz5CDF3"));
    p.items.push_back(action("Copy the Discord invite", [] {
        if (copyText("https://discord.gg/JMUHz5CDF3")) notify("Copied the Discord invite: paste it in your browser");
        else notify("The clipboard could not be opened");
    }));
    // Copy for bug report stays last: the self-test selects the last item
    p.items.push_back(action("Copy for bug report", [] {
        std::string text;
        for (auto& l : aboutLines()) text += l + "\r\n";
        if (copyText(text)) notify("Copied: paste it into the bug report, with ViceHook.log");
        else notify("The clipboard could not be opened");
    }));
}

void startUpdateCheck();

void answerUpdates(bool yes) {
    g_updateAnswer = yes;
    g_checkUpdates = yes;
    if (yes) {
        startUpdateCheck();
        notify("Update check on: once per start (Misc turns it off)");
    } else {
        notify("No update check (Misc turns it on)");
    }
    if (g_stack.back() == ASK_P) g_stack.pop_back();
}

void buildAsk() {
    g_pages[ASK_P] = {tr("Check for new versions at start?"), {
        named(action("Yes", [] { answerUpdates(true); }), ""),
        named(action("No", [] { answerUpdates(false); }), ""),
        info("Yes: at each start, ViceMenu asks GitHub"),
        info("for the latest release; nothing else is sent"),
    }};
}

void buildPlaces() {
    Page& p = g_pages[PLACES_P];
    p.title = tr("Saved positions");
    p.items.clear();
    p.items.push_back(named(action("Save this position (type a name)", [] { startNaming(NAME_PLACE, ""); }), ""));
    p.items.push_back(action("Save this position now", [] { savePlaceHere(vm::nextPlaceName(g_places)); }));
    for (size_t i = 0; i < g_places.size(); i++)  // a hotkey names a position by its name: "Go to Home"
        p.items.push_back(named(action(g_places[i].name, [i] { goToPlace(i); }), "Go to " + g_places[i].name));
    if (!g_places.empty()) p.items.push_back(link("Forget a saved position", PLACES_FORGET_P));
    Page& f = g_pages[PLACES_FORGET_P];
    f.title = tr("Forget a saved position");
    f.items.clear();
    for (size_t i = 0; i < g_places.size(); i++)
        f.items.push_back(named(action(g_places[i].name, [i] {
            if (i >= g_places.size()) return;
            notifyf("Forgot %s", g_places[i].name.c_str());
            g_places.erase(g_places.begin() + static_cast<ptrdiff_t>(i));
            g_dirtyPages = true;
        }), ""));
    if (f.items.empty()) f.items.push_back(info("No saved positions"));
}

void buildName() {
    Page& p = g_pages[NAME_P];
    p.title = g_nameFor == NAME_LUA       ? g_nameTitle
              : g_nameFor == NAME_SET     ? tr("Name the prop set")
              : g_nameFor == NAME_PROFILE ? tr("Name this profile")
              : g_nameFor == NAME_COORDS  ? tr("Type x y and z (z is optional)")
              : g_nameFor == NAME_SPAWN   ? tr("Type a model name or its key")
                                          : tr("Name this position");
    p.items.clear();
    p.items.push_back(info(trf("Name: %s_", g_name.c_str())));
    p.items.push_back(named(action("Save", [] { commitName(); }), ""));
    p.items.push_back(info("Letters, digits, space, - and _ (Shift: capitals)"));
    p.items.push_back(info("Backspace deletes a letter"));
}

void buildProps() {
    pruneProps();
    Page& p = g_pages[PROPS_P];
    p.title = tr("Prop editor");
    p.items.clear();
    p.items.push_back(link("Spawn a prop", g_propShelf));
    for (size_t i = 0; i < g_props.size(); i++)
        p.items.push_back(named(action(trf("Edit: %s", g_props[i].name), [i] {
            g_sel = static_cast<int>(i);
            g_dirtyPages = true;
            g_stack.push_back(PROPEDIT_P);
        }), ""));
    p.items.push_back(named(action("Save these props as a set", [] { startNaming(NAME_SET, ""); }), ""));
    p.items.push_back(link("Load a set", SETS_P));
    if (!g_props.empty())
        p.items.push_back(action("Delete all these props", [] {
            int n = static_cast<int>(g_props.size());
            while (!g_props.empty()) deleteProp(g_props.size() - 1);
            notifyf("Deleted %d props", n);
        }));
    else p.items.push_back(info("No props yet: spawn one first"));

    Page& e = g_pages[PROPEDIT_P];
    e.title = g_sel >= 0 && g_sel < static_cast<int>(g_props.size()) ? trf("Edit: %s", g_props[g_sel].name) : tr("Edit a prop");
    e.items.clear();
    e.items.push_back(choice("Move step", &g_moveStep, floats(kMoveSteps, "%.2f m")));
    e.items.push_back(stepper("Move east / west", [](int d) { moveProp(0, d); }));
    e.items.push_back(stepper("Move north / south", [](int d) { moveProp(1, d); }));
    e.items.push_back(stepper("Move up / down", [](int d) { moveProp(2, d); }));
    e.items.push_back(choice("Turn step", &g_turnStep, floats(kTurnSteps, "%.0f deg")));
    e.items.push_back(stepper("Turn (heading)", [](int d) { turnProp(2, d); }));
    e.items.push_back(stepper("Tilt forward / back", [](int d) { turnProp(0, d); }));
    e.items.push_back(stepper("Roll left / right", [](int d) { turnProp(1, d); }));
    e.items.push_back(action("Level it (no tilt or roll)", [] {
        if (LiveProp* lp = selectedProp()) {
            Vector3 r = ENTITY::GET_ENTITY_ROTATION(lp->e, 2);
            ENTITY::SET_ENTITY_ROTATION(lp->e, vec(0, 0, r.z), 2, TRUE);
        }
    }));
    e.items.push_back(action("Delete this prop", [] {
        if (selectedProp()) {
            deleteProp(static_cast<size_t>(g_sel));
            notify("Prop deleted");
            if (g_stack.back() == PROPEDIT_P) g_stack.pop_back();
        }
    }));
}

std::string narrow(const std::wstring& w) {
    std::string s(w.size() * 3 + 1, '\0');
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), &s[0], static_cast<int>(s.size()), nullptr, nullptr);
    s.resize(static_cast<size_t>(std::max(0, n)));
    return s;
}

void buildSets() {
    Page& p = g_pages[SETS_P];
    p.title = tr("Load a prop set");
    p.items.clear();
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((setsDir() + L"\\*.txt").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            std::wstring file = fd.cFileName;
            std::string label = narrow(file.substr(0, file.size() - 4));
            p.items.push_back(named(action(label, [file, label] { loadSet(setsDir() + L"\\" + file, label); }), ""));
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (p.items.empty()) p.items.push_back(info("No sets yet: save one from the prop editor"));
}
