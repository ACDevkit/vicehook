# Stopwatch

A Lua mod with a stopwatch at the top of the screen. F15 starts and stops it, and F16 takes a lap.

Copy the contents of `mod` to `scripts\stopwatch` beside `ViceMenu.asi` (ViceHook and ViceMenu 0.12.0 or newer). Then
pick ViceMenu > Lua mods > Reload Lua mods.

It shows the last lap and your best lap, and the best lap is kept. On a keyboard without F15 and F16, use the items on
its page, or give them keys in ViceMenu. It uses `vh.hotkey`, `vh.ticks` and `vh.draw`
([docs/lua-api.md](../../docs/lua-api.md)).

The test runs offline in the Lua template's stand-in game. From this folder, run
`..\..\build\Release\lua.exe test.lua`, or `lua test.lua` with any Lua 5.4.
