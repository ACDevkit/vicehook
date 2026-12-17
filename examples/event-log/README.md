# Event log

A Lua mod that lists the last 20 events on ViceHook's event bus, from the game and from other mods.

Copy the contents of `mod` to `scripts\event-log` beside `ViceMenu.asi` (ViceHook and ViceMenu 0.12.0 or newer). Then
pick ViceMenu > Lua mods > Reload Lua mods.

Its page shows them, newest first. "Save to events.txt" writes them to the mod's folder, and "Show on screen" draws
the last 5. It listens with `vh.on("*", ...)` ([docs/lua-api.md](../../docs/lua-api.md#events)).

The test runs offline in the Lua template's stand-in game. From this folder, run
`..\..\build\Release\lua.exe test.lua`, or `lua test.lua` with any Lua 5.4.
