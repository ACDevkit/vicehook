# Pad overlay

A Lua mod that draws your pad's sticks, triggers and A, B, X and Y in a corner of the screen, for videos or to check a
pad.

Copy the contents of `mod` to `scripts\pad-overlay` beside `ViceMenu.asi` (ViceHook and ViceMenu 0.12.0 or newer).
Then pick ViceMenu > Lua mods > Reload Lua mods.

It hides when no pad is there. Its page picks the corner, which is kept. It uses `vh.pad` and `vh.draw`
([docs/lua-api.md](../../docs/lua-api.md#input)).

The test runs offline in the Lua template's stand-in game. From this folder, run
`..\..\build\Release\lua.exe test.lua`, or `lua test.lua` with any Lua 5.4.
