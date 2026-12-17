# Vehicle tools

A Lua mod with repair, flip, boost and stop for the vehicle you're in. Numpad 5 repairs and Numpad 8 boosts.

Copy the contents of `mod` to `scripts\vehicle-tools` beside `ViceMenu.asi` (ViceHook and ViceMenu 0.12.0 or newer).
Then pick ViceMenu > Lua mods > Reload Lua mods.

"Keep it repaired" repairs it once a second with `vh.every`
([docs/lua-api.md](../../docs/lua-api.md#timers-and-waiting)).

The test runs offline in the Lua template's stand-in game. From this folder, run
`..\..\build\Release\lua.exe test.lua`, or `lua test.lua` with any Lua 5.4.
