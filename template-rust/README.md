# ViceHook Rust plugin template

This is a starting point for a Rust plugin (`.asi`) for [ViceHook](https://github.com/0x000NULL/vicehook), the GTA VI
script hook. On GitHub it's the template repo
[vicehook-rust-template](https://github.com/0x000NULL/vicehook-rust-template), and "Use this template" there makes
your own copy. It gets copied from `template-rust/` in ViceHook at each release, so send changes to ViceHook.

The plugin puts a Banshee 5 m in front of you when you press F7, and writes where it went to `ViceHook.log`. It shows
what most plugins need: a script loop, a key, natives and ViceHook's own functions.

For most mods a Lua mod is enough and you don't need a compiler. Use the Lua mod template for that,
[vicehook-lua-template](https://github.com/0x000NULL/vicehook-lua-template). There's also a C++ one,
[vicehook-plugin-template](https://github.com/0x000NULL/vicehook-plugin-template).

## What's here

- `src/lib.rs` is the plugin.
- `Cargo.toml` builds it as a DLL. It gets the `vicehook` crate from ViceHook's repository.
- `build.ps1` builds it and names it `my-plugin.asi`.

The `vicehook` crate has two layers. `vicehook::sys` is every export of `ViceHook.dll`, made from ViceHook's export
list, and each one is `unsafe`. The rest is safe: `vicehook::plugin!` for the entry point, `vicehook::natives` with
every native typed, and `wait`, `log`, `notify`, `spawn_vehicle`, `model_key`, `key_down` and `key_pressed`.
`ViceHook.dll` is linked by name, so you don't need `ViceHook.lib`.

## Build

You need Rust (stable, `x86_64-pc-windows-msvc`) and Git, so cargo can get the crate.

    .\build.ps1

The plugin ends up at `target\release\my-plugin.asi`.

## Install and try it

1. Install ViceHook 0.19.0 or newer.
2. Copy `my-plugin.asi` into the same mods folder as `ViceHook.dll`.
3. Start the game, or press Insert in game to reload every plugin.
4. Press F7. A Banshee shows up in front of you, and `ViceHook.log` gets a line with where it is.

Insert reloads plugins from copies. So you can rebuild straight into the mods folder while the game is running.

## Changing it

- To rename it, change `name` in `Cargo.toml` and the file names in `build.ps1`.
- Call natives only from the function you give `vicehook::plugin!` and what it calls. That's the game's script fiber.
- Each native in `vicehook::natives` says how far its name has been checked. `verified-*` names were checked in game
  and the others weren't.
- To stay on one ViceHook release, add `tag = "v0.20.0"` (or newer) to the `vicehook` line in `Cargo.toml`.

F7 is also one of VIctory's keys, so change it if you play on VIctory. Keys that are already taken:

- F1 to F3 and F7 to F9, by VIctory
- F5 to F10, by larp and VODKA (larp's F10 is its Controls menu)
- F4, which opens ViceMenu
- F11, by the Garage mod
- Insert, by plugin reload

## Publishing

Leave `ViceHook.dll` out of your zip. Say which ViceHook your plugin needs and link its releases. If you tag your
repository `vicehook`, it gets listed on [github.com/topics/vicehook](https://github.com/topics/vicehook).

## How it's built

Most of this code is written by an AI coding agent. I set the goals and the rules, write some of the code myself and
review the rest. I test releases in the game before they ship.

## Licence

MIT (`LICENSE`). Replace it with your own if you want.
