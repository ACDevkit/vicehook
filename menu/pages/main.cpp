// ViceMenu's Main page. Included by menu.cpp just before build(), and built as part of it: it uses the
// menu's state and helpers above that point. build() calls these in a fixed order, as each addPage() call
// takes the next page number.

// Main: the first page.
void buildMainPage() {
    g_pages[MAIN] = {tr("ViceMenu"), {link("Favourites", FAV_P), link("Player", PLAYER_P), link("Weapons", WEAPONS_P), link("Vehicle", VEHICLE_P),
                                  link("Spawn", SPAWN_P), link("Story", STORY_P), link("Teleport", TELEPORT_P), link("Time", TIME_P),
                                  link("Weather", WEATHER_P), link("World", WORLD_P), link("Misc", MISC_P),
                                  link("Mods", MODLIST_P), link("Lua mods", MODS_P), link("Plugins", PLUGINS_P), link("Keys", KEYS_P),
                                  link("About", ABOUT_P)}};
}
