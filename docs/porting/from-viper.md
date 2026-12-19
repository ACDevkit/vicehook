# Moving a VIper mod

How to move a [VIper](https://github.com/viper-community/viper) mod to a ViceHook plugin or Lua mod.

ViceHook doesn't load VIper mods. VIper's SDK is a `no_std` Rust crate under the GPL-3.0, built into each mod, and its
mods run from VIper's own hook on the game's cheat-input handler. So a VIper mod is a real port, not a drop-in. The
two can be installed side by side while you move, as long as each has its own proxy DLL.

Most VIper mods are an action or a menu that calls a few game commands. Those port best to a Lua mod: no compiler,
and the same calls by name. A mod that needs memory, hooks or patterns ports to a C++ plugin (`main.h`).

## How the pieces map

| VIper | ViceHook Lua | ViceHook C++ |
| --- | --- | --- |
| `viper::register!(register)` and `fn register(m: &mut Mod)` | `main.lua`, run once at start | `DllMain`: `scriptRegister(module, main)` |
| `m.action("name", key, closure)` | `vh.hotkey("F6", fn)` | `keyboardHandlerRegister` |
| `m.mod_menu(...)`, `m.menu(...)` | `vh.page(...)` or a `vh.ui.window` | `menuPageAdd`, `menuItemAdd` |
| `Mod::on_start`, `Mod::on_unload` | top of `main.lua`, `vh.on_unload(fn)` | the script's start, `unloadHandlerRegister` |
| `g.after(ms, fn)`, `g.every(ms, fn)` | `vh.after(ms, fn)`, `vh.every(ms, fn)` | `scriptWait(ms)` in the script's loop |
| `g.when(timeout, condition, then)`, `g.sequence(...)` | a coroutine: `vh.wait(ms)` in a loop until the condition | `scriptWait(0)` in a loop until the condition |
| No per-frame callback (VIper runs a few times a second) | `vh.on_frame(fn)`, every frame | the script's loop, every frame |
| `g.notify(text)` | `vh.notify(text)` | `showNotification` |
| `g.player()`, `ped.position()`, `ped.teleport(to)` | `vh.native("PLAYER::PLAYER_PED_ID")`, `ENTITY::GET_ENTITY_COORDS`, `ENTITY::SET_ENTITY_COORDS` | the same natives through `natives.h` |
| `player.give_weapon(weapon, ammo)` | `vh.give_weapon(...)` | `giveWeapon` |
| `player.never_wanted(on)`, `g.set_max_wanted_level(n)` | `PLAYER::SET_MAX_WANTED_LEVEL` and `PLAYER::CLEAR_PLAYER_WANTED_LEVEL` | the same natives |
| `g.spawn_vehicle(model, at, heading)`, `g.spawn_ped`, `g.spawn_object` | `vh.spawn_vehicle`, `vh.spawn_ped`, `vh.spawn_object` | `spawnVehicle`, `spawnPed`, `spawnObject` |
| `commands::...` and `g.call_by_hash(hash, ...)` | `vh.native(name or id, ...)` | `nativeInit`, `nativePush64`, `nativeCall` |
| `g.store()` (a key-value file per mod) | `vh.store` | your own file in the mods folder |
| `g.read_mod_file`, `g.write_mod_file` | `vh.read_file`, `vh.write_file` | plain file calls |
| `m.on_game_event(...)` | `vh.on(name, fn)` for ViceHook's events | `eventSubscribe` |
| `g.emit`, `m.on`, `m.export`, `g.call_export` (the mod bus) | `vh.emit`, `vh.on`, `vh.exports`, `vh.import` | `eventEmit`, `eventSubscribe` |
| `g.create_texture`, `g.show_image` | `vh.texture`, `vh.draw.image` | `createTextureFromPixels`, `drawImage` |
| `g.set_player_model(model)` | `vh.change_model(...)` | the `CHANGE_PLAYER_PED` native |
| `mods/<mod>.toml` settings and `[keys]` | `vh.settings(...)` | your own `.ini` |

## Things to watch

- VIper mods check the game build with its patcher and stop on any other build. ViceHook finds its parts by pattern,
  so a port doesn't need a build check of its own. `getGameBuildName` tells you the build if you want it.
- VIper draws through the game's own UI. ViceHook draws an overlay (`vh.draw`, `drawText`), and can also use the game's
  HUD: `vh.hud.tip`, `vh.hud.subtitle`, `vh.hud.objective`.
- A VIper action returning an error is logged and the mod goes on. In ViceHook's Lua an error turns off that mod (its
  pages, hotkeys and frame functions stop), so check results where they can fail.
- Don't copy code from a VIper mod into an MIT or closed plugin: VIper and its mods are GPL-3.0. Write the port from
  what the mod does.
