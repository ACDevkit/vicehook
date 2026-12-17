# Clock HUD

A Lua mod that draws the game's time in the top right corner, and the real time under it if you want.

Copy the contents of `mod` to `scripts\clock-hud` beside `ViceMenu.asi` (ViceHook and ViceMenu 0.12.0 or newer). Then
pick ViceMenu > Lua mods > Reload Lua mods.

Its settings page, on the Lua mods page, picks 24 or 12 hours and the size. It is made with `vh.settings`
([docs/lua-api.md](../../docs/lua-api.md#settings)).

The test runs offline in the Lua template's stand-in game. From this folder, run
`..\..\build\Release\lua.exe test.lua`, or `lua test.lua` with any Lua 5.4.
