# Trip meter

A Lua mod that shows how far you've gone and your top speed in a vehicle, in a small box at the bottom right.

Copy the contents of `mod` to `scripts\trip-meter` beside `ViceMenu.asi` (ViceHook and ViceMenu 0.12.0 or newer). Then
pick ViceMenu > Lua mods > Reload Lua mods.

The total distance is kept between game sessions. A jump of 100 m or more in a quarter second is a teleport, so it
doesn't count. It uses `vh.every`, `vh.draw` and `vh.store` ([docs/lua-api.md](../../docs/lua-api.md#drawing)).

The test runs offline in the Lua template's stand-in game. From this folder, run
`..\..\build\Release\lua.exe test.lua`, or `lua test.lua` with any Lua 5.4.
