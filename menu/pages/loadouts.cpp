// ViceMenu's Weapons > Loadouts: the weapons you have, saved by name (menu/loadouts.h), and four presets. Included
// by menu.cpp before build(): it uses the menu's state and helpers above that point.

// The weapons of the list (menu/weaponlist.h) the player has now.
std::vector<uint32_t> heldWeapons() {
    std::vector<uint32_t> out;
    for (const WeaponGroup& g : kWeapons)
        for (int i = 0; i < g.count; i++)
            if (WEAPON::HAS_PED_GOT_WEAPON(me(), g.weapons[i].key, 0, FALSE)) out.push_back(g.weapons[i].key);
    return out;
}

bool saveLoadout() {
    if (g_loadouts.size() >= vm::kMaxLoadouts)
        return notifyf("Loadouts are full (%d): forget one first", static_cast<int>(vm::kMaxLoadouts)), false;
    vm::Loadout l{vm::nextLoadoutName(g_loadouts), heldWeapons()};
    if (l.weapons.empty()) return notify("You have no weapons to save"), false;
    g_loadouts.push_back(l);
    g_dirtyPages = true;
    notifyf("Saved %s (%d weapons)", l.name.c_str(), static_cast<int>(l.weapons.size()));
    return true;
}

// Gives each weapon of the set the player doesn't have; the count it has afterwards.
int giveLoadout(const std::vector<uint32_t>& weapons) {
    int have = 0;
    for (uint32_t k : weapons) {
        if (!WEAPON::HAS_PED_GOT_WEAPON(me(), k, 0, FALSE)) giveWeapon(me(), k), WAIT(0);
        have += WEAPON::HAS_PED_GOT_WEAPON(me(), k, 0, FALSE) != FALSE;
    }
    notifyf("Gave %d of %d weapons", have, static_cast<int>(weapons.size()));
    return have;
}

// Presets: the first weapon of some groups of the list (0 pistols, 2 SMGs, 3 shotguns, 4 assault rifles, 6 sniper
// rifles, 7 machine guns, 8 launchers, 9 thrown, 11 melee).
struct LoadoutPreset { const char* name; int groups[4]; };
const LoadoutPreset kLoadoutPresets[] = {
    {"Street", {0, 2, 11, -1}}, {"Assault", {4, 3, 0, 9}}, {"Sniper", {6, 0, 11, -1}}, {"Heavy", {7, 8, 9, -1}}};
std::vector<uint32_t> presetWeapons(const LoadoutPreset& p) {
    std::vector<uint32_t> out;
    for (int g : p.groups)
        if (g >= 0 && g < static_cast<int>(std::size(kWeapons)) && kWeapons[g].count) out.push_back(kWeapons[g].weapons[0].key);
    return out;
}

void buildLoadouts() {
    Page& p = g_pages[LOADOUTS_P];
    p.title = tr("Loadouts");
    p.items.clear();
    p.items.push_back(action("Save my weapons as a loadout", [] { saveLoadout(); }));
    for (size_t i = 0; i < g_loadouts.size(); i++)
        p.items.push_back(action(g_loadouts[i].name, [i] { if (i < g_loadouts.size()) giveLoadout(g_loadouts[i].weapons); }));
    for (const LoadoutPreset& pr : kLoadoutPresets)
        p.items.push_back(action(std::string(tr("Preset")) + ": " + tr(pr.name), [&pr] { giveLoadout(presetWeapons(pr)); }));
    if (!g_loadouts.empty()) p.items.push_back(link("Forget a loadout", LOADOUTS_FORGET_P));
    Page& f = g_pages[LOADOUTS_FORGET_P];
    f.title = tr("Forget a loadout");
    f.items.clear();
    for (size_t i = 0; i < g_loadouts.size(); i++)
        f.items.push_back(action(g_loadouts[i].name, [i] {
            if (i < g_loadouts.size()) g_loadouts.erase(g_loadouts.begin() + static_cast<ptrdiff_t>(i));
            notify("Forgotten");
            g_dirtyPages = true;
        }));
    if (f.items.empty()) f.items.push_back(info("No saved loadouts"));
    for (Page* pg : {&p, &f})
        for (auto& it : pg->items) it.id.clear();  // built again as the list changes: no hotkeys here
}
