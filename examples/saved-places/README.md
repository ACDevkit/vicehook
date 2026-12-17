# Saved places

A Lua mod that saves where you stand under a name, so you can go back from the menu. In a vehicle, the vehicle goes
too.

Copy the contents of `mod` to `scripts\saved-places` beside `ViceMenu.asi` (ViceHook and ViceMenu 0.12.0 or newer).
Then pick ViceMenu > Lua mods > Reload Lua mods.

The places are kept in `store.json` in the mod's folder, up to 50. It uses `vh.ask_text`, `vh.store` and pages that
build themselves again ([docs/lua-api.md](../../docs/lua-api.md#storage)).

The test runs offline in the Lua template's stand-in game. From this folder, run
`..\..\build\Release\lua.exe test.lua`, or `lua test.lua` with any Lua 5.4.
