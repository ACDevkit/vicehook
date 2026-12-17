# Map markers

A Lua mod that drops markers on the map where you stand, up to 20, and marks your car when you get out of it.

Copy the contents of `mod` to `scripts\map-markers` beside `ViceMenu.asi` (ViceHook and ViceMenu 0.12.0 or newer).
Then pick ViceMenu > Lua mods > Reload Lua mods.

The markers are kept and put back when the mod loads. It uses `vh.marker_add`, `vh.marker_add_for` and `vh.store`
([docs/lua-api.md](../../docs/lua-api.md#game-features)).

The test runs offline in the Lua template's stand-in game. From this folder, run
`..\..\build\Release\lua.exe test.lua`, or `lua test.lua` with any Lua 5.4.
