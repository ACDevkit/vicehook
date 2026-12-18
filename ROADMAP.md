# Roadmap

This is where ViceHook is going, in rough order. There are no dates. A release ships when its parts pass the
offline tests and the in-game self-test under VIctory and larp. The [CHANGELOG](CHANGELOG.md) says what each
release has, and [STABILITY.md](STABILITY.md) says what stays the same for plugin and Lua mod authors.

## Now (0.14)

- Loads plugins and `.asi` files into the game, binds the game's natives by id and calls them.
- Lua mods, an SDK for C and C++ plugins, events, hooks, memory reads and writes, and fault isolation, so one bad
  plugin doesn't take the game down.
- ViceMenu, the native console, the call tracer and hot reload.
- Sound, the game's HUD, markers and lists of the peds, vehicles and objects around you, from plugins and Lua.

## 1.0

- The promise in STABILITY.md starts: nothing in the SDK or `vh.*` is removed or changed for all of 1.x.
- One installer for every layer, with a Mods page to add and remove mods.
- ViceMenu's new interface, with mouse, keys and pad.

## 1.1: runs more of what's out there

- VISE plugins and ScriptHook VI plugins run on ViceHook.
- More mod package formats in the installer.
- Works next to the other loaders and menus people already use, and says clearly when it can't.

## 1.2 and 1.3: ViceMenu 2

- Part one: full catalogues, player, weapons, vehicles and world.
- Part two: wardrobe and body, an object spooner, camera, NPCs, missions and a sandbox.

## 1.4: deeper into the game

- Mods can use the game's own UI.
- Drawing inside the game's frame, so screen capture picks up the menu and mod overlays.
- Custom radio, loose-file mods, spawn rules and more audio.

## 1.5: more languages for mods

- Mods in C#, JavaScript and Rust, and Luau scripts written for VISE.
- An editor and command-line tools for building and testing mods.

## Later

- Native Linux.
- Model import.
- Whatever the game's next updates need. A new build can move what ViceHook depends on, and
  [docs/NEW-BUILD.md](docs/NEW-BUILD.md) says what happens then.

## Not planned

- Online play. ViceHook is for offline story mode only.
- Shipping any game code or data. ViceHook needs your own copy of the game.

## Asking for something

Open an [issue](https://github.com/0x000NULL/vicehook/issues) or ask on the
[Discord server](https://discord.gg/JMUHz5CDF3). The order above changes when people need something sooner.
