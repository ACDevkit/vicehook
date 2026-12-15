# ViceHook plugin template

A starting point for a C++ plugin (`.asi`) for [ViceHook](https://github.com/0x000NULL/vicehook), the GTA VI script
hook. On GitHub it is the template repo
[vicehook-plugin-template](https://github.com/0x000NULL/vicehook-plugin-template): **Use this template** makes your
own copy. It is copied from `template/` in ViceHook at each release, so send changes to ViceHook.

The plugin opens its own small menu on **F12**, with one item, **Heal me**: **Enter** picks it, **Backspace** or F12
closes it. It shows the three things most plugins need: a script loop, a key handler, and drawing on ViceHook's
overlay.

For most mods a Lua mod is enough and needs no compiler. Use the Lua mod template for that,
[vicehook-lua-template](https://github.com/0x000NULL/vicehook-lua-template), which can also add
pages and items to ViceMenu. A C++ plugin is for what Lua can't reach: the overlay, raw engine access, and your own
threads. ViceMenu has no API for C++ plugins, so this plugin draws its own menu.

## What's here

- `src/plugin.cpp`: the plugin.
- `CMakeLists.txt`: builds `MyPlugin.asi`, x64, with warnings as errors.
- `SDK/`: the SDK folder from the ViceHook release zip:
  - `inc/` holds the headers; `natives.h` wraps every native by name;
  - `lib/ViceHook.lib` is the import library.

## Build

You need Visual Studio 2022 (MSVC, x64) and CMake 3.21 or newer.

    cmake -S . -B build -G "Visual Studio 17 2022" -A x64
    cmake --build build --config Release

The plugin is `build\Release\MyPlugin.asi`.

## Install and try it

1. Install ViceHook 0.9.0 or newer.
2. Copy `MyPlugin.asi` into the same mods folder as `ViceHook.dll`.
3. Start the game, or press **Insert** in game to reload every plugin.
4. Press F12, then Enter. You get "My plugin: healed".

Insert reloads plugins from copies, so you can rebuild straight into the mods folder while the game runs.

## Make it yours

- **Name:** rename the project and target in `CMakeLists.txt` (`MyPlugin`).
- **Menu:** change the items in `scriptMain` and the keys in `onKey`.
  - Keys already taken:
    - F1 to F3 and F7 to F9, by VIctory;
    - F5 to F10, by larp and VODKA (larp's F10 is its Controls menu);
    - F4, which opens ViceMenu. While ViceMenu is open it also uses Enter, Backspace, Home, End, the arrows and
      the numpad;
    - F11, by the Garage mod;
    - Insert, by plugin reload.
  - F12 is also the hotkey in ViceHook's Lua template.
  - Pad buttons arrive in `onKey` as `VK_GAMEPAD_*`.
- **Natives:** call them only from the script loop, never from `onKey`. Each one in `SDK/inc/natives.h` says how far its name has been checked: `verified-*` names were checked in game, the others were not.
- **Other ViceHook functions:** spawning, cash, weapons and car parts are in `SDK/inc/main.h`. ViceHook's README lists them all.
- **New ViceHook version:** copy the `SDK/` folder from that release's zip over this one.
- **Publishing:** leave `ViceHook.dll` out of your zip: say which ViceHook your plugin needs and link its releases.
  If you must ship it, see [Shipping ViceHook with your mod](https://github.com/0x000NULL/vicehook#shipping-vicehook-with-your-mod).
  Tag your repository `vicehook` to be listed on [github.com/topics/vicehook](https://github.com/topics/vicehook).

## Licence

MIT (`LICENSE`). Replace it with your own if you like. `SDK/` carries its own terms: see `NOTICE.md`.
