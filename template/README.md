# ViceHook plugin template

This is a starting point for a C++ plugin (`.asi`) for [ViceHook](https://github.com/0x000NULL/vicehook), the GTA VI
script hook. On GitHub it's the template repo
[vicehook-plugin-template](https://github.com/0x000NULL/vicehook-plugin-template), and "Use this template" there
makes your own copy. It gets copied from `template/` in ViceHook at each release, so send changes to ViceHook.

The plugin adds a page, "My plugin", to ViceMenu > Plugins, with one item, "Heal me". It shows what most plugins
need: a script loop, and a menu page through ViceHook's menu functions, so the plugin draws no menu of its own. Any
menu that reads ViceHook's menu pages shows it too.

For most mods a Lua mod is enough and you don't need a compiler. Use the Lua mod template for that,
[vicehook-lua-template](https://github.com/0x000NULL/vicehook-lua-template). A Lua mod can also add pages and items
to ViceMenu. A C++ plugin is for what Lua can't get to. That's raw engine access, hooks and your own threads.

## What's here

- `src/plugin.cpp` is the plugin.
- `CMakeLists.txt` builds `MyPlugin.asi`, x64, with warnings as errors.
- `SDK/` is the SDK folder from the ViceHook release zip. `inc/` has the headers (`natives.h` wraps every native by
  name) and `lib/ViceHook.lib` is the import library.
- `SDK/sim/` is vhsim, the plugin simulator. It builds with the plugin, into `build\vhsim`.

## Build

You need Visual Studio 2022 (MSVC, x64) and CMake 3.21 or newer.

    cmake -S . -B build -G "Visual Studio 17 2022" -A x64
    cmake --build build --config Release

The plugin ends up at `build\Release\MyPlugin.asi`.

## Test it without the game

vhsim runs the plugin against a stand-in ViceHook, picks a menu item and checks which natives it called:

    build\vhsim\vhsim.exe build\Release\MyPlugin.asi --result PLAYER_PED_ID=7 --result GET_ENTITY_MAX_HEALTH=200 --select "My plugin/Heal me" --expect "native ENTITY::SET_ENTITY_HEALTH(7, 0, 200," --expect "toast: My plugin: healed"

GitHub runs the same check on every push (`.github/workflows/build.yml`). `SDK/sim/README.md` has the rest. Turn it off
with `-DVICEHOOK_SIM=OFF`.

## Install and try it

1. Install ViceHook 0.12.0 or newer.
2. Copy `MyPlugin.asi` into the same mods folder as `ViceHook.dll`.
3. Start the game, or press Insert in game to reload every plugin.
4. Open ViceMenu (F4), then Plugins > My plugin > Heal me. You get "My plugin: healed".

Insert reloads plugins from copies. So you can rebuild straight into the mods folder while the game is running.

## Changing it

- To rename it, change the project and target in `CMakeLists.txt` (`MyPlugin`).
- For the menu, add items in `scriptMain` with `menuItemAdd`: actions, toggles, choices, sliders, links to more
  pages and lines to read (`SDK/inc/main.h`, "Menu pages"). Their callbacks may call natives.
- For keys of your own, register a handler with `keyboardHandlerRegister`. Only call natives from the script loop or
  a menu callback, never from a key handler. Each native in `SDK/inc/natives.h` says how far its
  name has been checked. `verified-*` names were checked in game and the others weren't.
- Spawning, cash, weapons and car parts are in `SDK/inc/main.h`. ViceHook's
  [docs/PLUGINS.md](https://github.com/0x000NULL/vicehook/blob/main/docs/PLUGINS.md) lists all the functions.
- For a new ViceHook version, copy the `SDK/` folder from that release's zip over this one.

Keys that are already taken, if you add your own:

- F1 to F3 and F7 to F9, by VIctory
- F5 to F10, by larp and VODKA (larp's F10 is its Controls menu)
- F4, which opens ViceMenu. While ViceMenu is open it also uses Enter, Backspace, Home, End, the arrows and the
  numpad.
- F11, by the Garage mod
- Insert, by plugin reload

F12 is also the hotkey in ViceHook's Lua template.

## Publishing

Leave `ViceHook.dll` out of your zip. Say which ViceHook your plugin needs and link its releases. If you have to ship
it, read [Shipping ViceHook with your mod](https://github.com/0x000NULL/vicehook#shipping-vicehook-with-your-mod).
If you tag your repository `vicehook`, it gets listed on
[github.com/topics/vicehook](https://github.com/topics/vicehook).

## Licence

MIT (`LICENSE`). Replace it with your own if you want. `SDK/` has its own terms, see `NOTICE.md`.
