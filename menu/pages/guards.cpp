// ViceMenu's Spawn > Bodyguards: a squad that follows the player and fights for it. Included by menu.cpp before
// build(): it uses the menu's state and helpers above that point.

std::vector<Ped> g_guards;  // the squad, in the order made or recruited
constexpr size_t kMaxGuards = 7;

// The player's group, made when it has none.
Entity playerGroup() {
    Entity grp = PED::GET_PED_GROUP_INDEX(me());
    if (!grp.valid()) {
        grp = PED::CREATE_GROUP(0);
        PED::SET_PED_AS_GROUP_LEADER(me(), grp, TRUE);
        PED::SET_GROUP_SEPARATION_RANGE(grp, 999.f);
    }
    return grp;
}

void dropGone() {
    g_guards.erase(std::remove_if(g_guards.begin(), g_guards.end(),
                                  [](Ped g) { return !ENTITY::DOES_ENTITY_EXIST(g) || ENTITY::IS_ENTITY_DEAD(g); }),
                   g_guards.end());
}

// P joins the squad: in the player's group and relationship group, armed, and not running from a fight.
bool addGuard(Ped g) {
    dropGone();
    if (!g.valid() || !ENTITY::DOES_ENTITY_EXIST(g) || sameEntity(g, me())) return notify("No one to take on"), false;
    if (g_guards.size() >= kMaxGuards) return notifyf("The squad is full (%d)", static_cast<int>(kMaxGuards)), false;
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(g, TRUE, TRUE);
    PED::SET_PED_AS_GROUP_MEMBER(g, playerGroup());
    PED::SET_PED_RELATIONSHIP_GROUP_HASH(g, PED::GET_PED_RELATIONSHIP_GROUP_HASH(me()));
    PED::SET_PED_COMBAT_ABILITY(g, 2);
    PED::SET_PED_ACCURACY(g, 60);
    PED::SET_PED_KEEP_TASK(g, TRUE);
    giveWeapon(g, 0x29EB8AE0);  // the Fairview Kalinga .50
    g_guards.push_back(g);
    notifyf("%d in the squad", static_cast<int>(g_guards.size()));
    return true;
}

Ped spawnGuard() {
    const SpawnModel* m = findModel("s_m_x_aa_privatesecurityhighend_00");
    if (!m) return notify("No bodyguard model in this build's list"), Ped{};
    Ped g{};
    const Vector3 at = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me(), vec(1.5f, -2.f, 0.f));
    if (!spawnPed(m->key, at, ENTITY::GET_ENTITY_HEADING(me()), &g)) return notify("The game refused the bodyguard"), Ped{};
    return addGuard(g) ? g : Ped{};
}

void guardsFollow() {
    dropGone();
    for (Ped g : g_guards) {
        TASK::CLEAR_PED_TASKS(g, TRUE, FALSE);
        PED::SET_PED_AS_GROUP_MEMBER(g, playerGroup());
    }
    notify("Following you");
}
void guardsStay() {
    dropGone();
    for (Ped g : g_guards) TASK::TASK_STAND_STILL(g, -1);
    notify("Staying here");
}
// Every guard attacks T (the ped the player aims at, when none is given).
bool guardsAttack(Ped target = Ped{}) {
    dropGone();
    alignas(16) Ped t = target;  // the game writes through it with aligned stores: see groundZ
    if (!t.valid()) PLAYER::GET_ENTITY_PLAYER_IS_FREE_AIMING_AT(PLAYER::GET_PLAYER_INDEX(), reinterpret_cast<Any>(&t));
    if (!t.valid() || !ENTITY::IS_ENTITY_A_PED(t)) return notify("Aim at someone first"), false;
    for (Ped g : g_guards) TASK::TASK_COMBAT_PED(g, t, 0, 16, 0, 0);
    notify("Attacking");
    return true;
}
void dismissGuards() {
    for (Ped g : g_guards)
        if (ENTITY::DOES_ENTITY_EXIST(g)) {
            PED::REMOVE_PED_FROM_GROUP(g);
            Ped d = g;
            ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&d));
        }
    g_guards.clear();
    notify("Squad dismissed");
}

int guardsPage() {
    return addPage(Page{tr("Bodyguards"), {
        action("Spawn a bodyguard", [] { spawnGuard(); }),
        action("Recruit the nearest NPC", [] { addGuard(nearestPed()); }),
        action("Follow me", [] { guardsFollow(); }),
        action("Stay here", [] { guardsStay(); }),
        action("Attack what I aim at", [] { guardsAttack(); }),
        action("Dismiss the squad", [] { dismissGuards(); }),
    }});
}
