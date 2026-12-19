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
- `build\Release\loadertest.exe build\loader\Release\xinput1_4.dll build\Release\fakehook_lean.dll` runs the optional
  loader (`xinput1_4.dll`) under a host that imports it. XInput is passed on and the ordinals are the system's.
  `ViceHook.dll` is loaded from `mods` when there is one, and nothing is loaded when there is none. It also checks
  that no `xinput1_4.dll` is in `build\Release`.
- `build\Release\crashtest.exe build\Release\testplugin.asi` lets a child process die in `testplugin.asi` and
  checks the crash report it leaves names the plugin, the exception and ViceHook's own lines.
- `build\Release\oldhost.exe` runs ViceMenu under a stand-in for ViceHook 0.2.0. ViceMenu loads and logs what that
  DLL is missing. It shows its notice in place of the menu and leaves `ViceMenu.ini` alone. Under a DLL that isn't
  ViceHook, ViceMenu refuses to load and nothing crashes. The same goes for no `ViceHook.dll` at all. Last, the
  `ViceHook.dll` built here gets loaded after the stand-in. It stays off and says to remove or move the older one. A
  renamed copy says to rename it as well.
- `python tools/langcheck.py` checks that the zh-CN table has every menu text, with the same format specifiers.

## CI and releases

CI is GitHub Actions (`.github/workflows/build.yml`). It builds and runs all of these on every push and pull
request. It also builds `template/`.

Releases are built by GitHub Actions too (`.github/workflows/release.yml`), from the tag `vX.Y.Z`. The workflow runs
`tools/release.ps1 X.Y.Z`, which builds, tests and packs the release. Then it attests every file, and also `bin`'s two
files and the loader's `xinput1_4.dll` on their own, and makes a draft release. On a PC, `pwsh tools/release.ps1 X.Y.Z`
does the same build as a dry run, and its files are never shipped.

`gh workflow run release.yml -f version=X.Y.Z` runs the whole workflow from main with no tag. It makes the draft
`dryrun-vX.Y.Z`, titled "DRY RUN vX.Y.Z (delete me)", after it deletes an earlier draft of that name. The workflow
never publishes it. Delete it after a look.

Every run also:

- checks that the table in `installer/install.ps1` has the two `bin` files of every published release (the SHA-256
  on its release page, since 0.9.1)
- checks that the templates' copies match ViceHook's (`template/SDK/inc` and `sdk/inc`;
  `template/SDK/LICENSE-nativedb` and `data/LICENSE-nativedb`; `natives.lua` and `fake-game.lua` in `template-lua/`
  and `examples/garage/`)
- checks that `template/SDK/lib/ViceHook.lib` has every export of `main.h`
- builds `template/`
- runs the Lua template's and Garage's tests
- runs `build\Release\loadertest.exe` on the loader before it packs the loader zip
- runs `tests\releasetest.ps1`, which runs a copy of `tools/release.ps1` with stand-ins for `git` and `gh` and checks
  that `-Publish` and `-Finish` stop where they should

`-Publish` runs on main only. It fetches main and checks that HEAD is `origin/main` and that `build.yml` passed on
it. A tag `vX.Y.Z` that already exists, here or on origin, must be on HEAD. Then it makes the tag and pushes it. It
waits for the workflow, downloads the draft's files and checks each one's attestation and `.sha256`. Those files
then get tested in game. After that, `-Finish` publishes the draft and adds the two SHA-256 to
`installer/install.ps1` on main. It pushes each template to its template repo as one commit, "From ViceHook X.Y.Z".
The repos are made on first use. The originals live here, so change the templates in ViceHook and never in their
repos. [CONTRIBUTING.md](../CONTRIBUTING.md) has what a pull request needs.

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
- `python tools/apidocs.py [OUT]` builds the site's
  [API reference](https://projects.ethanaldrich.net/vicehook/api.html): `api.html` and the pages in `api/`, under
  `build/site` by default. There is a page for each export, made from `sdk/abi/exports.txt` and the comments in
  `sdk/inc/main.h`, a page for each Lua `vh` function, from `tools/vh.d.lua` and `docs/lua-api.md`, and the cookbook.
  `apidocs.py check` fails when an export or a `vh` function has no page or nothing says what it does. CI runs it.

## ViceHook's self-test

`build\Release\ViceHookTest.asi` tests ViceHook's exports in the game without ViceMenu. It is never in the release
zip. Put it next to `ViceHook.dll` with a file named `ViceHookTest.selftest`, and leave ViceMenu out. Once you're in the
world it logs PASS/FAIL lines to `ViceHook.log`, the same way as ViceMenu's self-test, and ends with
`selftest: done: N PASS (M accepted), F FAIL; ...`.

With an empty file it checks that natives answer, spawns a prop, a person and a car by their keys, measures and draws
text on the overlay, watches a native, hooks a game function by pattern and takes the hook off, and reads, stops and
starts the story flow (last). With `vh-slow.asi` and `vh-fault.asi` next to it, it also checks that a slow plugin is
timed and that a plugin that faults three times is switched off.

A word in the file runs only part of it:

- `phone`: a tile of `phoneAppAdd` on the phone, which it opens itself
- `marker`: the map markers of `mapMarkerAdd`, which stay for 20 s so you can look at them
- `draw`: the drawing calls added in 0.11.0, each drawn for 2 s
- `hud`: the game's objective line, hints, subtitles, notices and prompts from plugins
- `helpers`: money, giving an item, time-cycle modifiers, outfits and `worldGetAll`
- `frame`: drawing in the game's own frame (`ViceHook.ini` `[overlay]` `in_frame` on or off)
- `lock`: a native that faults while it holds the natives' lock
- `drill`: a build ViceHook doesn't know (see [NEW-BUILD.md](NEW-BUILD.md))
- `pausemap`: the run script's way into the map's index (`selftest: pausemappic`, see [CONSOLE.md](CONSOLE.md))

A part that reloads the plugins itself (`textlabel`) calls `carryOverReload()` just before, so its PASS and FAIL
counts so far go to the new copy of the plugin and the done line counts the whole part.
- `others KEY`: another project's plugin on the VISE or ScriptHook VI host, opened with KEY
- `pipe`: `GET_ENTITY_COORDS` sent through the control pipe with the console closed (needs the run script)
- `crash`: `vh-crash.asi` crashes the game, for its crash report
- `hold`: no checks, only in the world, for the console and the pipe

It waits 15 s after reaching the world before it checks anything. Loaded into a world that is already running, by a
reload in a live game (`tools/live.py`), it waits 1 s, except `hud` and `phone`, which keep 15 s. `settle N` in the
file sets the wait to N seconds. The line `selftest: player ped found, checking in N s (...)` says which. Checks that
look for a line in `ViceHook.log` read only what was logged since the plugins were last loaded, so a line from an
earlier run in the same game can't pass them. `phone` measures frame rates over 5 s each in a live game, not 20 s.

## ViceMenu's self-test

A file named `ViceMenu.selftest` next to `ViceMenu.asi` makes the menu test itself once you're in the world. It logs
PASS/FAIL lines to `ViceHook.log`.

First it drives the Garage Lua mod's own menu items. Then, in order, it:

- reads and writes the clock and position back, heals, and teleports toward a point 300 m away
- spawns a prop, a ped and a vehicle, and paints the vehicle
- writes and reads `ViceMenu.ini`, and searches
- saves the vehicle to the garage and spawns it again
- gives a weapon and then every pistol
- saves a position and goes back to it, and teleports to a landmark
- moves and turns a prop, saves it as a set, deletes it and loads the set back
- adds a performance part
- sets a menu key and a hotkey, asks the update question, and reads About
- checks that a press made while an action runs doesn't run it again
- reads ViceMenu.ini again after something else changed it (the garage is kept)
- changes the player's model and back
- opens the menu for a minute while it changes the paint and rims every 8 s
- draws three of the game's own previews (a vehicle, a weapon icon and a rim) for 2 s each

A word in the file runs only part of it:

- `garage`: only the Garage mod's menu items
- `model`: only Change model, and what dying as the other model does
- `weather`: every weather type, time-cycle presets, thermal and night vision, with pictures; `weather1` is the
  first half (the sky pictures and every weather type), `weather2` the second (presets, thermal, night vision)
- `gamepic`: only the game's own previews: a vehicle, a weapon icon and a rim, each from the game's UI texture
  store and drawn for 2 s, and a key the store doesn't have

It waits 15 s after reaching the world. After a reload in a live game it waits 1 s, except `garage`, `guard` and
`edge`, which keep 15 s; `settle N` in the file sets it, and the "checking in N s" line says which.
