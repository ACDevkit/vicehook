# Weather and time

A Lua mod that sets the weather and the hour, and stops the clock.

Copy the contents of `mod` to `scripts\weather-time` beside `ViceMenu.asi` (ViceHook and ViceMenu 0.12.0 or newer).
Then pick ViceMenu > Lua mods > Reload Lua mods.

Your picks are kept. When the mod loads, it sets your weather again, and your hour too if the clock was stopped.
"Forget my picks" lets the game take over again. It uses `vh.store`, `vh.after` and `vh.joaat`
([docs/lua-api.md](../../docs/lua-api.md)).

The test runs offline in the Lua template's stand-in game. From this folder, run
`..\..\build\Release\lua.exe test.lua`, or `lua test.lua` with any Lua 5.4.
