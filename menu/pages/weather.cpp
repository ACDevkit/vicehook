// ViceMenu's Weather page. Included by menu.cpp just before build(), and built as part of it: it uses the
// menu's state and helpers above that point. build() calls these in a fixed order, as each addPage() call
// takes the next page number.

// Weather.
void buildWeatherPage() {
    g_pages[WEATHER_P] = {tr("Weather"), {
        choice("Weather", &S.weather, names(kWeatherNames, 11)),
        action("Apply", [] { setWeather(S.weather); notifyf("Weather: %s", tr(kWeatherNames[S.weather])); }),
        toggle("Keep this weather", &S.holdWeather),
        action("Back to normal weather", [] { S.holdWeather = false; MISC::CLEAR_WEATHER_TYPE_PERSIST(); }),
        choice("Rain", &g_rain, floats(kRain, "%.2f"), [](int i) { MISC::SET_RAIN(kRain[i]); }),
        choice("Wind speed", &g_wind, floats(kWind, "%.0f m/s"), [](int i) { MISC::SET_WIND_SPEED(kWind[i]); }),
    }};
}
