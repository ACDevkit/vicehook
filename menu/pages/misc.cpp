// ViceMenu's Misc page. Included by menu.cpp just before build(), and built as part of it: it uses the
// menu's state and helpers above that point. build() calls these in a fixed order, as each addPage() call
// takes the next page number.

// Misc.
void buildMiscPage() {
    g_pages[MISC_P] = {tr("Misc"), {
        toggle("Show position", &S.showCoords),
        toggle("Speedometer", &S.showSpeed),
        toggle("Warn when a save starts with mods on", &S.saveWarning),
        action("Clear screen effects", [] { GRAPHICS::CLEAR_TIMECYCLE_MODIFIER(); }),
        action("Next radio track", [] { AUDIO::SKIP_RADIO_FORWARD(); }),
        action("Stop camera shake", [] { CAM::STOP_GAMEPLAY_CAM_SHAKING(TRUE); }),
        action("Log position", [] {
            Vector3 p = ENTITY::GET_ENTITY_COORDS(mover(), FALSE);
            notifyf("Position %.2f %.2f %.2f", p.x, p.y, p.z);
        }),
        choice("Accent", &S.accent, [] {
            std::vector<std::string> o;
            for (auto& p : vm::kPresets) o.push_back(tr(p.name));
            return o;
        }()),
        choice("Layout", &S.layout, [] {
            std::vector<std::string> o;
            for (auto& l : vm::kLayouts) o.push_back(tr(l.name));
            return o;
        }()),
        choice("Language", &g_langChoice, [] {
            std::vector<std::string> o{tr("Automatic"), "English"};
            for (auto& l : g_langs) o.push_back(l.machine ? l.name + " " + tr("(machine-made)") : l.name);
            return o;
        }(), [](int) { g_rebuildAll = true; }),
        link("Profiles", PROFILES_P),
        toggle("Check for a new version at start", &g_checkUpdates, [](bool on) { setUpdateAnswer(on); }),
        link("Updates", UPDATES_P),
    }};
}
