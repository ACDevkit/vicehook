// ViceMenu's Weapons page. Included by menu.cpp just before build(), and built as part of it: it uses the
// menu's state and helpers above that point. build() calls these in a fixed order, as each addPage() call
// takes the next page number.

// Weapons, and Give weapons with a page per group.
void buildWeaponsPage() {
    g_pages[WEAPONS_P] = {tr("Weapons"), {
        toggle("Explosive bullets (aimed target)", &S.explosiveAmmo),
        toggle("One-shot kills (aimed target)", &S.oneShot),
        choice("Gun mode (what a shot does to the target)", &S.gunMode, names(kGunModes, 6)),
        toggle("Infinite ammo (no reload)", &S.infAmmo, [](bool on) { if (!on) WEAPON::SET_PED_INFINITE_AMMO_CLIP(me(), FALSE); }),
        action("Give every weapon", [] { giveGroups(0, std::size(kWeapons), true); }),
        link("Loadouts", LOADOUTS_P),
    }};
    {
        Page give{tr("Give weapons"), {}};
        for (size_t gi = 0; gi < std::size(kWeapons); gi++) {
            auto& g = kWeapons[gi];
            Page group{tr(g.title), {named(action("Give all of these", [gi] { giveGroups(gi, gi + 1); }),
                                           std::string("Give all ") + g.title)}};
            for (int i = 0; i < g.count; i++) {
                const GiveWeapon* w = &g.weapons[i];
                group.items.push_back(action(w->name, [w] {
                    if (giveWeapon(me(), w->key)) notifyf("Gave %s", w->name);
                    else notifyf("The game refused %s (ViceHook.log says why)", w->name);
                }));
                group.items.back().preview = {vm::Preview::Weapon, w->key};
            }
            give.items.push_back(link(g.title, addPage(std::move(group))));
        }
        g_pages[WEAPONS_P].items.push_back(link("Give weapons", addPage(std::move(give))));
    }
}
