// ViceMenu's Vehicle pages. Included by menu.cpp just before build(), and built as part of it: it uses the
// menu's state and helpers above that point. build() calls these in a fixed order, as each addPage() call
// takes the next page number.

// Vehicle.
void buildVehiclePage() {
    g_pages[VEHICLE_P] = {tr("Vehicle"), {
        link("Looks", LOOKS_P),
        link("Performance parts", PERF_P),
        link("Garage (saved vehicles)", GARAGE_P),
        action("Repair and clean", [] { repairVehicle(); if (myVehicle().valid()) notify("Vehicle repaired"); }),
        toggle("Indestructible", &S.vehGod, [](bool on) {
            Vehicle v = myVehicle();
            if (!on && v.valid()) {
                ENTITY::SET_ENTITY_INVINCIBLE(v, FALSE);
                VEHICLE::SET_VEHICLE_CAN_BE_VISIBLY_DAMAGED(v, TRUE);
                VEHICLE::SET_VEHICLE_TYRES_CAN_BURST(v, TRUE);
            }
        }),
        toggle("Auto repair", &S.vehAutoRepair),
        choice("Engine power", &S.power, floats(kPower, "x%.0f"), [](int i) {
            Vehicle v = myVehicle();
            if (i == 0 && v.valid()) VEHICLE::SET_VEHICLE_CHEAT_POWER_INCREASE(v, 1.0f);
        }),
        action("Speed boost", [] { boost(15.f); }),
        action("Jump", [] {
            Vehicle v = myVehicle();
            if (v.valid()) launch(v, ENTITY::GET_ENTITY_SPEED(v), 9.f);
        }),
        action("Fix tyres", [] { fixTyres(); }),
        action("Open all doors", [] { vehicleDoors(true); }),
        action("Close all doors", [] { vehicleDoors(false); }),
        action("Lock doors", [] {
            Vehicle v = myVehicle();
            if (v.valid()) { VEHICLE::SET_VEHICLE_DOORS_LOCKED(v, 2); notify("Doors locked"); }
        }),
        action("Unlock doors", [] {
            Vehicle v = myVehicle();
            if (v.valid()) { VEHICLE::SET_VEHICLE_DOORS_LOCKED(v, 1); notify("Doors unlocked"); }
        }),
        action("Lights on", [] { Vehicle v = myVehicle(); if (v.valid()) VEHICLE::SET_VEHICLE_LIGHTS(v, 3); }),
        action("Lights normal", [] { Vehicle v = myVehicle(); if (v.valid()) VEHICLE::SET_VEHICLE_LIGHTS(v, 0); }),
        action("Stop", [] { boost(0.f); }),
        action("Flip upright", [] { flipVehicle(); }),
        action("Engine on", [] {
            Vehicle v = myVehicle();
            if (v.valid()) VEHICLE::SET_VEHICLE_ENGINE_ON(v, TRUE, TRUE, FALSE);
        }),
        choice("Siren", &g_siren, names(kSirenNames, 3), [](int i) { setSiren(i); }),
        toggle("Seatbelt (never fall off)", &S.seatbelt, [](bool on) { if (!on) PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE(me(), 0); }),
        toggle("Invisible vehicle", &S.vehInvisible, [](bool on) {
            Vehicle v = myVehicle();
            if (!on && v.valid()) ENTITY::SET_ENTITY_VISIBLE(v, TRUE);
        }),
        action("Explode", [] {
            Vehicle v = myVehicle();
            if (v.valid()) VEHICLE::EXPLODE_VEHICLE(v, TRUE, FALSE, Entity{});
        }),
        toggle("Fly (W goes where the camera points)", &S.fly),
        toggle("Auto drive", &S.autoDrive, [](bool on) { if (!autoDrive(on)) S.autoDrive = false; }),
        action("Drive me to the waypoint", [] { driveToWaypoint(); }),
    }};
}

// Vehicle > Performance parts.
void buildPerfPage() {
    g_pages[PERF_P].title = tr("Performance parts");
    for (int i = 0; i < static_cast<int>(std::size(kPerf)); i++) {
        std::vector<std::string> o;
        for (int k = 1; k <= kPerf[i].count; k++) o.push_back(std::to_string(k));
        g_pages[PERF_P].items.push_back(choice(kPerf[i].title, &g_perf[i], o, [i](int k) { applyPerf(i, k); }));
    }
    g_pages[PERF_P].items.push_back(info("Not tried in game yet: what each part"));
    g_pages[PERF_P].items.push_back(info("does is not known (README)"));
}

// Vehicle > Looks, a page per slot.
void buildLooksPage() {
    for (int i = 0; i < static_cast<int>(std::size(kLooks)); i++) {
        std::vector<std::string> o;
        for (int k = 1; k <= kLooks[i].count; k++)   // the colour's name where the game's data gives one, else its number
            o.push_back(kLooks[i].names && kLooks[i].names[k - 1] ? kLooks[i].names[k - 1] : std::to_string(k));
        if (o.size() <= 30) {
            g_pages[LOOKS_P].items.push_back(choice(kLooks[i].title, &S.look[i], o, [i](int k) { applyLook(i, k); }));
            continue;
        }
        // Rims (475): a page per first letter, as stepping through them one by one would take too long.
        std::map<std::string, Page> byLetter;
        for (int k = 0; k < static_cast<int>(o.size()); k++) {
            unsigned char c = o[k][0];
            std::string letter = isdigit(c) ? "0-9" : std::string(1, static_cast<char>(toupper(c)));
            Page& p = byLetter[letter];
            if (p.title.empty()) p.title = std::string(tr(kLooks[i].title)) + ": " + letter;
            Item it;
            it.label = o[k];
            it.id = std::string(kLooks[i].title) + ": " + o[k];
            if (kLooks[i].slot == vm::native::rimSlot)
                it.preview = {vm::Preview::Rim, kLooks[i].ids[k]};
            it.action = [i, k] { if (applyLook(i, k)) S.look[i] = k; };
            p.items.push_back(std::move(it));
        }
        Page slot{tr(kLooks[i].title), {}};
        for (auto& [letter, p] : byLetter) {
            std::string label = letter + " (" + std::to_string(p.items.size()) + ")";
            int at = addPage(std::move(p));
            Item l;
            l.label = label;
            l.page = at;
            slot.items.push_back(std::move(l));
        }
        g_pages[LOOKS_P].items.push_back(link(kLooks[i].title, addPage(std::move(slot))));
    }
    g_pages[LOOKS_P].title = tr("Looks");
}
