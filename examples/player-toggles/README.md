# Player toggles

A Lua mod that keeps you from getting hurt or falling over, or makes you invisible, from one settings page.

Copy the contents of `mod` to `scripts\player-toggles` beside `ViceMenu.asi` (ViceHook and ViceMenu 0.12.0 or newer).
Then pick ViceMenu > Lua mods > Reload Lua mods.

The settings are kept, and the mod sets them each frame while they're on. Its own page heals you. It is made with
`vh.settings` ([docs/lua-api.md](../../docs/lua-api.md#settings)).

The test runs offline in the Lua template's stand-in game. From this folder, run
`..\..\build\Release\lua.exe test.lua`, or `lua test.lua` with any Lua 5.4.
