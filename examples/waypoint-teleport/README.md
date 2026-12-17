# Waypoint teleport

A Lua mod that takes you, or the vehicle you're in, to the map's waypoint. Press Page Up, or use the item on its page.

Copy the contents of `mod` to `scripts\waypoint-teleport` beside `ViceMenu.asi` (ViceHook and ViceMenu 0.12.0 or
newer). Then pick ViceMenu > Lua mods > Reload Lua mods.

It holds you 300 m up until the ground there loads, for up to 5 seconds, then puts you on the ground. If the game
finds no ground, you go back where you were. It uses `vh.after`, `vh.wait`, and `vh.native` by id with `vh.buffer`
([docs/lua-api.md](../../docs/lua-api.md#natives)).

The test runs offline in the Lua template's stand-in game. From this folder, run
`..\..\build\Release\lua.exe test.lua`, or `lua test.lua` with any Lua 5.4.
