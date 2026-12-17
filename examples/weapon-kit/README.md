# Weapon kit

A Lua mod that gives the weapons you picked, all at once. Use the page or press Numpad 0.

Copy the contents of `mod` to `scripts\weapon-kit` beside `ViceMenu.asi` (ViceHook and ViceMenu 0.12.0 or newer). Then
pick ViceMenu > Lua mods > Reload Lua mods.

"Give it when I respawn" gives the kit again each time you're back on your feet. The picks are kept. It uses
`vh.give_weapon`, `vh.store` and the `player_spawned` event ([docs/lua-api.md](../../docs/lua-api.md#game-features)).

The test runs offline in the Lua template's stand-in game. From this folder, run
`..\..\build\Release\lua.exe test.lua`, or `lua test.lua` with any Lua 5.4.
