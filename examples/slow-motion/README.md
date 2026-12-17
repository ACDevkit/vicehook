# Slow motion

A Lua mod that slows the game. Numpad 0 steps it from 100% to 75%, 50%, 25% and back to 100%.

Copy the contents of `mod` to `scripts\slow-motion` beside `ViceMenu.asi` (ViceHook and ViceMenu 0.12.0 or newer).
Then pick ViceMenu > Lua mods > Reload Lua mods.

A tag at the top of the screen shows the speed while it is slowed. The speed stays through a reload of the mod, with
`vh.keep` ([docs/lua-api.md](../../docs/lua-api.md#editing-a-mod-while-the-game-runs)).

The test runs offline in the Lua template's stand-in game. From this folder, run
`..\..\build\Release\lua.exe test.lua`, or `lua test.lua` with any Lua 5.4.
