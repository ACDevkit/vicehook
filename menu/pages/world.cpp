// ViceMenu's World page. Included by menu.cpp just before build(), and built as part of it: it uses the
// menu's state and helpers above that point. build() calls these in a fixed order, as each addPage() call
// takes the next page number.

// World.
void buildWorldPage() {
    g_pages[WORLD_P] = {tr("World"), {
        choice("Traffic", &S.traffic, floats(kDensity, "x%.2f")),
        choice("Pedestrians", &S.peds, floats(kDensity, "x%.2f")),
        toggle("No random police", &S.noCops, [](bool on) { if (!on) PED::SET_CREATE_RANDOM_COPS(TRUE); }),
        toggle("No random trains", &S.noTrains, [](bool on) { if (!on) VEHICLE::SET_RANDOM_TRAINS(TRUE); }),
        toggle("No random boats", &S.noBoats, [](bool on) { if (!on) VEHICLE::SET_RANDOM_BOATS(TRUE); }),
        toggle("Pedestrians flee", &S.fleePeds),
        choice("Gravity", &S.gravity, names(kGravity, 4), [](int i) { MISC::SET_GRAVITY_LEVEL(i); }),
        action("Clear the area (50 m)", [] { MISC::CLEAR_AREA(ENTITY::GET_ENTITY_COORDS(me(), FALSE), 50.f, 0); }),
        action("Explosion ahead", [] {
            Vector3 p = ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS(me(), vec(0, 12, 0));
            FIRE::ADD_EXPLOSION(p, 2, 1.0f, TRUE, FALSE, 1.0f);
        }),
    }};
}
