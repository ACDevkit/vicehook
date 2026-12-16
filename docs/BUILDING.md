# Building

You need Visual Studio 2022 (MSVC, x64), CMake 3.21+ and Python 3. Python has been needed since 0.9.0, because the
build makes the natives page. MinHook and Lua 5.4.7 get fetched at configure time. Lua comes as source from lua.org
and is checked by its SHA-256.

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
cmake --install build --config Release --prefix dist
```

## Offline tests

None of these need the game.

- `build\Release\selftest.exe [path to game_scarlett_master.exe]` tests the console's argument parser and the
  tracer's hook on a stand-in handler. Give it the exe and it checks more. It checks the native scan against your
  dump, and the natives, code and VM offsets that `flow` relies on. It also checks that each engine pattern
  (`src/patterns.cpp`) matches exactly once, at the address build 1.0.2.1 used. It only maps the file. No game code
  runs.
- `build\Release\reloadtest.exe build\Release\testplugin.asi` tests plugin loading from copies, the paths plugins
  see, and hot reload.
- `build\Release\overlaytest.exe <image> out.png` renders rectangles, text, images and notifications into a PNG. It
  uses the overlay's paint code. It also checks that repainting only the changed part gives the same pixels as a
  whole repaint. It does that for the kind of changes a menu makes.
- `build\Release\dirtytest.exe` checks the overlay's changed-part logic (`src/overlay_dirty.h`). It runs random draw
  lists against whole repaints.
- `build\Release\settingstest.exe` tests ViceMenu's ini reading and writing, key names and search matching.
- `build\Release\luatest.exe` tests Lua mods without the game: loading, reloading, a failing mod getting turned off
  by itself, and the sandbox. `build\Release\lua.exe tools/test.lua` runs those mods' own tests. Run it in
  `template-lua/` and `examples/garage/`.
- `powershell -NoProfile -ExecutionPolicy Bypass -File tests\installtest.ps1 build\Release` runs the installer the
  way `install.bat` does, on Windows PowerShell 5.1. It runs against made-up mods folders, with stand-ins for other
  projects' `ViceHook.dll`.
- `build\Release\oldhost.exe` runs ViceMenu under a stand-in for ViceHook 0.2.0. ViceMenu loads and logs what that
  DLL is missing. It shows its notice in place of the menu and leaves `ViceMenu.ini` alone. Under a DLL that isn't
  ViceHook, ViceMenu refuses to load and nothing crashes. The same goes for no `ViceHook.dll` at all. Last, the
  `ViceHook.dll` built here gets loaded after the stand-in. It stays off and says to remove or move the older one. A
  renamed copy says to rename it as well.
- `python tools/langcheck.py` checks that the zh-CN table has every menu text, with the same format specifiers.

## CI and releases

CI is GitHub Actions (`.github/workflows/build.yml`). It builds and runs all of these on every push and pull
request. It also builds `template/`.

`pwsh tools/release.ps1 X.Y.Z` builds, tests and packs a release. Every run also:

- checks that every older release zip in the repository's root has the SHA-256 of its two `bin` files in the table
  in `installer/install.ps1`
- checks that the templates' copies match ViceHook's (`template/SDK/inc` and `sdk/inc`;
  `template/SDK/LICENSE-nativedb` and `data/LICENSE-nativedb`; `natives.lua` and `fake-game.lua` in `template-lua/`
  and `examples/garage/`)
- checks that `template/SDK/lib/ViceHook.lib` has every export of `main.h`
- builds `template/`
- runs the Lua template's and Garage's tests

`-Publish` also tags it and makes the GitHub release. It pushes each template to its template repo as one commit,
"From ViceHook X.Y.Z". The repos are made on first use. The originals live here. So change the templates in ViceHook
and never in their repos. [CONTRIBUTING.md](../CONTRIBUTING.md) has what a pull request needs.

## Generators

- `python tools/gen_natives.py` regenerates `sdk/inc/natives.h` and `src/native_table.inc` from `data/`.
- `python tools/storylist.py STORYFLOW.json` regenerates `menu/storylist.h` from the save editor's story data.
- `python tools/landmarks.py ZDATB MISSIONS.tsv SCRIPTS.md` regenerates `menu/landmarks.h`.
  `python tools/perflist.py VEHPARTS.json` regenerates `menu/perflist.h`. Each script says where its inputs come
  from.
- `python tools/luanatives.py` regenerates `menu/luanatives.h` from `sdk/inc/natives.h`. It also regenerates the
  `natives.lua` lists that the Lua template and Garage carry.
- `python tools/nativedb_page.py [OUT]` builds the site's
  [natives page](https://projects.ethanaldrich.net/vicehook/natives.html) from `data/natives-1794606036.json`. The
  build runs it. The `nativedb_page` target writes `build/natives.html`. It writes it again whenever the data or the
  script changes.

## ViceMenu's self-test

A file named `ViceMenu.selftest` next to `ViceMenu.asi` makes the menu test itself once you're in the world. It logs
PASS/FAIL lines to `ViceHook.log`.

First it drives the Garage Lua mod's own menu items. Then, in order, it:

- reads and writes the clock and position back, heals, and teleports toward a point 300 m away
- spawns a prop, a ped and a vehicle, and paints the vehicle
- writes and reads `ViceMenu.ini`, and searches
- saves the vehicle to the garage and spawns it again
- gives a weapon and then every pistol
- asks the story flow for its status
- saves a position and goes back to it, and teleports to a landmark
- moves and turns a prop, saves it as a set, deletes it and loads the set back
- adds a performance part
- sets a menu key and a hotkey, asks the update question, and reads About
- checks that a press made while an action runs doesn't run it again
- reads ViceMenu.ini again after something else changed it (the garage is kept)
- changes the player's model and back
- opens the menu for a minute while it changes the paint and rims every 8 s

A word in the file runs only part of it:

- `garage`: only the Garage mod's menu items
- `model`: only Change model, and what dying as the other model does
- `phone`: only a tile of `phoneAppAdd` on the phone, which it opens itself
- `marker`: only the map markers of `mapMarkerAdd`, which stay for 20 s so you can look at them
