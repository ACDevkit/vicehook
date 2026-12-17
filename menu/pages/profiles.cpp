// ViceMenu: Misc > Profiles. Included by menu.cpp at this point of it and built as part of it: it uses the state and
// helpers above that point, and the code after it uses what it defines.

void useProfile(const std::string& name);
void settingsOff();
void settingsReset();
void buildProfiles() {
    Page& p = g_pages[PROFILES_P];
    p.title = tr("Profiles");
    p.items.clear();
    p.items.push_back(named(action("Save these settings as a profile (type a name)", [] { startNaming(NAME_PROFILE, ""); }), ""));
    for (const vm::Profile& pr : g_profiles) {
        const std::string name = pr.name;
        p.items.push_back(named(action(trf("Use %s", name.c_str()), [name] { useProfile(name); }), "Use profile " + name));
        p.items.push_back(named(action(trf("Save these settings to %s", name.c_str()), [name] {
            vm::keepProfile(g_profiles, name, fieldValues());
            notifyf("Profile %s saved", name.c_str());
        }), ""));
        p.items.push_back(named(action(trf("Delete %s", name.c_str()), [name] {
            g_profiles.erase(std::remove_if(g_profiles.begin(), g_profiles.end(), [&](const vm::Profile& q) { return q.name == name; }),
                             g_profiles.end());
            notifyf("Profile %s deleted", name.c_str());
            g_dirtyPages = true;
        }), ""));
    }
    if (g_profiles.empty()) p.items.push_back(info("No profiles yet"));
    p.items.push_back(action("Turn everything off", [] { settingsOff(); notify("Everything off"); }));
    p.items.push_back(action("Reset every setting", [] { settingsReset(); notify("Every setting back to its default"); }));
}
