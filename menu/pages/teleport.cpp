// ViceMenu's Teleport page. Included by menu.cpp just before build(), and built as part of it: it uses the
// menu's state and helpers above that point. build() calls these in a fixed order, as each addPage() call
// takes the next page number.

// Teleport, and Landmarks.
void buildTeleportPage() {
    g_pages[TELEPORT_P] = {tr("Teleport"), {
        action("To map waypoint", [] { startWaypointTeleport(); }),
        link("Saved positions", PLACES_P),
        link("Landmarks (mission starts)", LANDMARKS_P),
        action("Into the nearest vehicle", [] { enterNearestVehicle(); }),
        action("To the other character", [] { goToOtherCharacter(); }),
        action("Forward 5 m", [] { step(5, 0); }),
        action("Up 5 m", [] { step(0, 5); }),
        action("Down 5 m", [] { step(0, -5); }),
        toggle("No-clip (W/S, Space/Ctrl, Shift)", &S.noclip, [](bool on) { if (!on) stopNoclip(); }),
    }};
    g_pages[LANDMARKS_P].title = tr("Landmarks (mission starts)");
    for (const Landmark& l : kLandmarks)  // held above, then lowered onto the ground once it loads, as the waypoint
        g_pages[LANDMARKS_P].items.push_back(action(l.name, [&l] { teleportToward(vec(l.x, l.y, l.z), l.name); }));
}
