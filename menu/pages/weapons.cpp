// ViceMenu's Weapons page. Included by menu.cpp just before build(), and built as part of it: it uses the
// menu's state and helpers above that point. build() calls these in a fixed order, as each addPage() call
// takes the next page number.

// Rounds (M16): the ammo kinds that have another kind for the same guns, by the ammo items' keys (idb_ammo), which are
// the ammo types the natives take. The story scripts switch the player's Laird 350 to non-lethal rounds this way.
struct Rounds { uint32_t standard, other; };
constexpr Rounds kRounds[] = {
    {0x743D4F54u, 0xC2A7045Au},  // pistol ammo, rubber pistol ammo
    {0x0D05319Fu, 0x30240037u},  // assault rifle ammo, rubber assault rifle ammo
    {0x4C98087Bu, 0x8328416Bu},  // sniper rifle ammo, sniper rifle non-lethal ammo
};
constexpr uint32_t kAmmoGiven = 0x4EB1D11Au;  // the last argument the scripts give SET_PED_AMMO_BY_TYPE (377 times)
int g_roundsChoice = 0;
// WEAPON's rounds on PED: the other kind (rubber or non-lethal) or the standard kind, with 30 of them if it has fewer.
// The kind now, or 0 when the weapon has only one kind.
uint32_t setRounds(Ped ped, uint32_t weapon, bool other) {
    const uint32_t now = WEAPON::GET_PED_AMMO_TYPE_FROM_WEAPON(ped, weapon);
    for (const Rounds& r : kRounds)
        if (now == r.standard || now == r.other) {
            const uint32_t want = other ? r.other : r.standard;
            if (WEAPON::GET_PED_AMMO_BY_TYPE(ped, want) < 30) WEAPON::SET_PED_AMMO_BY_TYPE(ped, want, 30, kAmmoGiven);
            WEAPON::_SET_AMMO_TYPE_FOR_PED_WEAPON(ped, weapon, want);
            return WEAPON::GET_PED_AMMO_TYPE_FROM_WEAPON(ped, weapon);
        }
    return 0;
}

// Weapons, and Give weapons with a page per group.
void buildWeaponsPage() {
    g_pages[WEAPONS_P] = {tr("Weapons"), {
        toggle("Explosive bullets (aimed target)", &S.explosiveAmmo),
        toggle("One-shot kills (aimed target)", &S.oneShot),
        choice("Gun mode (what a shot does to the target)", &S.gunMode, names(kGunModes, 6)),
        toggle("Infinite ammo (no reload)", &S.infAmmo, [](bool on) { if (!on) WEAPON::SET_PED_INFINITE_AMMO_CLIP(me(), FALSE); }),
        choice("Rounds for the weapon in hand", &g_roundsChoice, {tr("Standard"), tr("Rubber or non-lethal")}, [](int v) {
            const uint32_t w = WEAPON::_GET_PED_CURRENT_HELD_WEAPON(me());
            if (!setRounds(me(), w, v == 1)) notify("This weapon has one kind of round");
        }),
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
