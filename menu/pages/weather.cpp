// ViceMenu's Weather page. Included by menu.cpp just before build(), and built as part of it: it uses the
// menu's state and helpers above that point. build() calls these in a fixed order, as each addPage() call
// takes the next page number.

// The game's weather types (weather.xml), one row each; and its time-cycle presets, by the file they are in.
int weatherTypesPage() {
    Page p{tr("Every weather type"), {}};
    for (const WeatherType& wt : kWeatherTypes) {
        const char* w = wt.name;
        Item it = named(action(w, [w] { setWeatherName(w); notifyf("Weather: %s", w); }), "");
        it.label = w;
        p.items.push_back(std::move(it));
    }
    return addPage(std::move(p));
}
int timecyclePage() {
    Page top{tr("Time-cycle presets"), {action("Clear the time-cycle preset", [] { GRAPHICS::CLEAR_TIMECYCLE_MODIFIER(); })}};
    for (const TimecycleGroup& g : kTimecycles) {
        Page p{g.title, {}};
        for (int i = 0; i < g.count; i++) {
            const char* n = g.names[i];
            Item it = named(action(n, [n] { GRAPHICS::SET_TRANSITION_TIMECYCLE_MODIFIER(static_cast<int>(joaat(n)), 0.f); }), "");
            it.label = n;
            p.items.push_back(std::move(it));
        }
        Item l = link(g.title, addPage(std::move(p)));
        l.label = g.title;
        l.id.clear();
        top.items.push_back(std::move(l));
    }
    return addPage(std::move(top));
}

// Weather.
void buildWeatherPage() {
    g_pages[WEATHER_P] = {tr("Weather"), {
        choice("Weather", &S.weather, names(kWeatherNames, 11)),
        action("Apply", [] { setWeather(S.weather); notifyf("Weather: %s", tr(kWeatherNames[S.weather])); }),
        toggle("Keep this weather", &S.holdWeather),
        action("Back to normal weather", [] { S.holdWeather = false; MISC::CLEAR_WEATHER_TYPE_PERSIST(); }),
        choice("Rain", &g_rain, floats(kRain, "%.2f"), [](int i) { MISC::SET_RAIN(kRain[i]); }),
        choice("Wind speed", &g_wind, floats(kWind, "%.0f m/s"), [](int i) { MISC::SET_WIND_SPEED(kWind[i]); }),
        link("Every weather type", weatherTypesPage()),
        link("Time-cycle presets", timecyclePage()),
        action("Lightning flash", [] { MISC::FORCE_LIGHTNING_FLASH(); }),
        toggle("Thermal vision", &S.thermalVision, [](bool on) { setThermalVision(on); }),
        toggle("Night vision", &S.nightVision, [](bool on) { setNightVision(on); }),
        choice("Waves", &g_waves, floats(kWaves, "x%.1f"), [](int i) { MISC::WATER_OVERRIDE_SET_STRENGTH(kWaves[i]); }),
    }};
}
