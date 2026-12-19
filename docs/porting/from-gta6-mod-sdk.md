# Running gta6-mod-sdk mods on ViceHook

[gta6-mod-sdk](https://github.com/KillianG/gta6-mod-sdk) mods are DLLs that export `victory_mod_query` (its C ABI
version 1). `ViceModSdk.asi` runs them under ViceHook, unchanged. You don't need to port anything.

1. Put `ViceModSdk.asi` in the mods folder, beside `ViceHook.dll`. It comes in the release zip's `bin` folder.
2. Put the mod DLLs in `mods\gta6-mod-sdk\`. That is the same folder the SDK's own host uses.
3. Start the game. Each mod is named in `ViceHook.log` as it loads:
   `[gta6-mod-sdk] Example Mod 1.0.0 (example_mod.dll): loaded on ViceHook's gta6-mod-sdk host`.
4. Press F5 for the mods' menu: Up and Down pick a row, Left and Right change it (Shift for a large step), Enter runs it.

If `gta6-mod-sdk.dll` (the SDK's own host) is loaded too, `ViceModSdk.asi` stands aside and logs that, so no mod runs
twice.

## What a mod gets

| Part | On ViceHook |
| --- | --- |
| `log` | `ViceHook.log`, as `[gta6-mod-sdk] <mod name>: <message>` |
| `title_base`, `title_size` | the game image (`getGameImage`) |
| `scan_title` | `patternFind`: it needs 4 to 256 fixed bytes and looks in the game's code. Other patterns get 0 |
| `install_hook` | `hookInstall`. The hooks come off on a reload, before the mods' `on_unload` |
| `read_memory`, `write_memory` | `memRead`, `memWrite` (never on a bad address; writes only to pages that are already writable) |
| Frame: `draw_text`, `measure_text`, `draw_rect` | ViceHook's overlay, in the window's pixels |
| Frame: `key_down`, `key_pressed` | the keys plugins get |
| Menu: rows, info lines, status line | an F5 panel drawn by `ViceModSdk.asi` |
| Menu: `notify` | `showNotification` |
| Player: position, waypoint, teleport | natives. `teleport_player` refuses in a vehicle (`VICTORY_GAME_NOT_ON_FOOT`) |
| World clock | natives |
| Wallet, `add_cash` | `moneyGet`, `moneyAdd`. `bank` is checking plus savings |
| God mode, unlimited ammo | held every frame by natives. Their counters stay at 0 |
| Wanted: normal and never | natives. Never wanted holds the max wanted level at 0 and puts the old max back after |
| `give_weapon` | `giveWeapon`, at once instead of on the next update. Its rounds are not used |

These answer "not available" for now: the hide-identity wanted mode, the weapon list (`weapon_count` is 0),
`weapon_equipped` (-1), vehicles and jam guns. A mod that checks `available()` or the result codes, as the SDK asks,
keeps working without them.

## Limits

- A mod that faults in a call is turned off and named in the log. The other mods keep running.
- Mods load once, at start. A ViceHook reload (`reload` in the console) unloads them with `ViceModSdk.asi` and loads
  them again. Windows keeps a loaded mod's DLL in use, so to put in a new build of a mod, close the game first, or
  rename the old DLL (Windows allows that) and reload.
- The SDK's external-window mode (`external-window.txt`) is not used: everything draws on ViceHook's overlay.
