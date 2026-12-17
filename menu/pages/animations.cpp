// ViceMenu's Animations page: the game's scenarios by category (menu/scenariolist.h). Included by menu.cpp before
// build(), and built as part of it: it uses the menu's state and helpers above that point.

// The player plays a scenario where it stands, facing the way it faces. Stop ends it.
bool playScenario(uint32_t hash) {
    if (myVehicle().valid()) return notify("Get out of the vehicle first"), false;
    const Ped p = me();
    TASK::CLEAR_PED_TASKS(p, TRUE, FALSE);
    TASK::TASK_START_SCENARIO_IN_PLACE_HASH(p, hash, -1, TRUE, 0, ENTITY::GET_ENTITY_HEADING(p), FALSE);
    return true;
}
void stopScenario() { TASK::CLEAR_PED_TASKS(me(), TRUE, FALSE); }

// No hotkey ids and no favourites for the 1,399 rows: the names are the game's, not ours to keep.
int animationsPage() {
    Page top{tr("Animations"), {
        action("Stop the animation", [] { stopScenario(); }),
        info("The animal ones play when you are that animal (Change model)"),
    }};
    for (const ScenarioGroup& g : kScenarioGroups) {
        Page group{tr(g.title), {}};
        for (int i = 0; i < g.count; i++) {
            const Scenario* s = &g.items[i];
            group.items.push_back(named(action(s->name, [s] { playScenario(s->hash); }), ""));
        }
        top.items.push_back(link(g.title, addPage(std::move(group))));
    }
    return addPage(std::move(top));
}
