# Vehicle spawner

A Lua mod that spawns a vehicle 6 m in front of you. Pick one from a short list, or type any vehicle name from
ViceMenu's spawn lists.

Copy the contents of `mod` to `scripts\vehicle-spawner` beside `ViceMenu.asi` (ViceHook and ViceMenu 0.12.0 or newer).
Then pick ViceMenu > Lua mods > Reload Lua mods.

With "Get in" on, you get in at once. The last 5 names you typed stay on the page. It uses `vh.find_model`,
`vh.spawn_vehicle` and `vh.store` ([docs/lua-api.md](../../docs/lua-api.md#spawning-and-models)).

The test runs offline in the Lua template's stand-in game. From this folder, run
`..\..\build\Release\lua.exe test.lua`, or `lua test.lua` with any Lua 5.4.
