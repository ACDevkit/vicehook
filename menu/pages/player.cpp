// ViceMenu's Player page. Included by menu.cpp just before build(), and built as part of it: it uses the
// menu's state and helpers above that point. build() calls these in a fixed order, as each addPage() call
// takes the next page number.

// Player.
void buildPlayerPage() {
    g_pages[PLAYER_P] = {tr("Player"), {
        toggle("God mode", &S.god, [](bool on) {
            if (!on) { ENTITY::SET_ENTITY_INVINCIBLE(me(), FALSE); ENTITY::SET_ENTITY_CAN_BE_DAMAGED(me(), TRUE); }
        }),
        action("Heal and restore vitals", [] { heal(); notify("Healed"); }),
        toggle("Never wanted", &S.neverWanted, [](bool on) {
            if (on) { S.savedWanted = PLAYER::GET_MAX_WANTED_LEVEL(); PLAYER::SET_MAX_WANTED_LEVEL(0); clearWanted(); }
            else {
                PLAYER::_SET_DISABLE_PLAYER_WANTED_LEVEL(me(), FALSE);
                PLAYER::SET_MAX_WANTED_LEVEL(S.savedWanted > 0 ? S.savedWanted : 5);
            }
        }),
        action("Clear wanted level", [] { clearWanted(); notify("Wanted level cleared"); }),
        choice("Wanted level to set", &S.wanted, {"0", "1", "2", "3", "4", "5"}),
        action("Set wanted level", [] {
            setWanted(S.wanted);
            notifyf("Wanted level %d", PLAYER::GET_PLAYER_WANTED_LEVEL(me()));
        }),
        toggle("Police ignore you", &S.policeIgnore, [](bool on) { if (!on) PLAYER::SET_POLICE_IGNORE_PLAYER(me(), FALSE); }),
        toggle("Everyone ignores you", &S.everyoneIgnore, [](bool on) { if (!on) PLAYER::SET_EVERYONE_IGNORE_PLAYER(me(), FALSE); }),
        toggle("No ragdoll", &S.noRagdoll, [](bool on) { if (!on) PED::SET_PED_CAN_RAGDOLL(me(), TRUE); }),
        toggle("Invisible", &S.invisible, [](bool on) { if (!on) ENTITY::SET_ENTITY_VISIBLE(me(), TRUE); }),
        toggle("Unlimited stamina", &S.stamina),
        toggle("Fast run", &S.fastRun, [](bool on) { if (!on) PED::SET_PED_MOVE_RATE_OVERRIDE(me(), 1.0f); }),
        choice("Run speed", &S.runRate, floats(kRates, "x%.2f")),
        toggle("Freeze in place", &S.freeze, [](bool on) { if (!on) ENTITY::FREEZE_ENTITY_POSITION(me(), FALSE); }),
        toggle("Super jump", &S.superJump),
        toggle("Walk on water (on foot)", &S.walkOnWater),
        action("Launch up", [] { launch(me(), 0.f, 25.f); }),
        action("Bring the other character here", [] { bringOtherCharacter(); }),
        link("Change model", g_modelShelf = modelPage()),
        link("Animations", animationsPage()),
        action("Switch to the other character", [] { switchCharacter(); }),
        choice("Health regeneration", &S.regen, names(kRegenNames, 5), [](int i) { setRegen(i); }),
        action("Fill focus", [] { fillFocus(); notifyf("Focus %.0f", focusAmount()); }),
        toggle("Unlimited focus", &S.focus),
        action("Refill stamina", [] { PED::_RESTORE_PED_STAMINA(me(), 100.f); }),
        action("Show wallet and stash", [] {
            notifyf("Wallet $%lld, stash $%lld", static_cast<long long>(cashBalance()), static_cast<long long>(stashBalance()));
        }),
        action("Show heat", [] { notifyf("Heat %d", LAW::GET_WANTED_SCORE(me())); }),
        action("Show relationship (Jason and Lucia)", [] { notifyf("Relationship: %d of 4", relationshipLevel()); }),
        action("Show bank (checking and savings)", [] {
            notifyf("Checking $%lld, savings $%lld", static_cast<long long>(checkingBalance()), static_cast<long long>(savingsBalance()));
        }),
        action("Show cash", [] { notifyf("Cash: $%lld", static_cast<long long>(cashBalance())); }),
        action("Add cash (story cheat, +$250,000)", [] {
            int64_t before = cashBalance();
            if (!addStoryCash()) return notify("The cash cheat did not run (ViceHook.log says why)");
            for (int i = 0; i < 40 && cashBalance() == before; i++) WAIT(50);  // it lands a few frames later
            notifyf("Cash: $%lld -> $%lld", static_cast<long long>(before), static_cast<long long>(cashBalance()));
        }),
    }};
}
