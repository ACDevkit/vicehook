# Contributing to ViceHook

Pull requests and issues are welcome. Read these notes first. It usually saves a round of review.

## Building and testing

You need Visual Studio 2022 (Desktop C++), CMake 3.21 or newer and Python 3:

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
build\Release\selftest.exe [path\to\game_scarlett_master.exe]   # console parser, tracer, fault cutoff, key blocking; with the exe: the native scan and engine patterns
build\Release\settingstest.exe                                    # ViceMenu.ini, keys and hotkeys, key routing, search, clipboard
build\Release\reloadtest.exe build\Release\testplugin.asi         # plugin loading and hot reload
build\Release\overlaytest.exe assets\social-preview.png out.png   # the overlay's drawing
build\Release\dirtytest.exe                                       # the overlay's changed-part repaints
build\Release\luatest.exe                                         # Lua mods: load, reload, a failing mod, the sandbox
build\Release\oldhost.exe                                         # ViceMenu under an older ViceHook.dll or another project's build
powershell -NoProfile -ExecutionPolicy Bypass -File tests\installtest.ps1 build\Release   # the installer, on made-up mods folders
cmake -S template -B template/build -G "Visual Studio 17 2022" -A x64   # the C++ template builds as it is
cmake --build template/build --config Release
cd template-lua && ..\build\Release\lua.exe tools/test.lua && cd ..   # the Lua template's tests
cd examples\garage && ..\..\build\Release\lua.exe tools/test.lua && cd ..\..   # Garage's tests
python tools/langcheck.py                                         # the zh-CN table covers every menu text
```

CI runs the same things on every push and pull request. It builds `template/` too. Anything that needs the game
gets checked in game with ViceMenu's self-test. Put an empty `ViceMenu.selftest` file next to `ViceMenu.asi`. It logs
PASS/FAIL lines to `ViceHook.log` ([docs/BUILDING.md](docs/BUILDING.md#vicemenus-self-test)). Say in the pull request
what you ran in game, and on which layer and build.

A build names the commit it was made from (`getHookBuild`, and the first line of `ViceHook.log`). The commit is
taken when CMake configures. So configure again before a build you hand out.

The installer is `installer/install.ps1`, in the zip with `install.bat`. It must run on Windows PowerShell 5.1 as
Windows ships it. It must also stay ASCII, because 5.1 reads a script without a BOM in the ANSI code page.
`tests\installtest.ps1` runs it the way `install.bat` does. It runs against made-up folder trees with stand-ins for
other projects' `ViceHook.dll` (`tests/fakehook.c`, built in Release). CI runs that too.

To try it by hand, never run it against your own mods folders first. Stage the release
(`cmake --install build --config Release --prefix stage`), then run:
`powershell -ExecutionPolicy Bypass -File stage\install.ps1 -SearchRoot <tree>\Games -LocalAppData <tree>\LocalAppData -AppData <tree>\AppData -DarnerHome <tree>\none -LarpModsDir <tree>\none`
`-DryRun` changes nothing. Name a folder that doesn't exist, not `''`. Windows PowerShell drops an empty argument to
a program it starts, so the next option takes its place.

## Templates and copies that must stay identical

`template/` (C++) and `template-lua/` (Lua) are published as the template repos
[vicehook-plugin-template](https://github.com/0x000NULL/vicehook-plugin-template) and
[vicehook-lua-template](https://github.com/0x000NULL/vicehook-lua-template). `tools/release.ps1 -Publish` does it, one
commit per release. Change them here, never in their repos. These files are copies, and `tools/release.ps1` stops if
they differ:

- `sdk/inc/*.h` and `template/SDK/inc/*.h`
- `tools/natives.lua`, `template-lua/tools/natives.lua` and `examples/garage/tools/natives.lua`
- `template-lua/tools/fake-game.lua` and `examples/garage/tools/fake-game.lua`
- `data/LICENSE-nativedb` and `template/SDK/LICENSE-nativedb`

A new export means copying two files. Copy `sdk/inc/main.h` into `template/SDK/inc`, and `build\Release\ViceHook.lib`
into `template/SDK/lib`. release.ps1 also checks that every `VH_API` export in `main.h` is in that `.lib`.

## The natives page

`tools/nativedb_page.py` builds `build/natives.html` from `data/natives-*.json`. It has all natives, searchable by
name or hash. The CMake target `nativedb_page` runs it, so building needs Python 3. It goes on the site as
`natives.html` with each release.

## Pull requests

I use an AI coding agent for a lot of this project. Pull requests made with one are fine. Say
so in the PR, and test it in the game first.

- One topic per pull request. A layer's support, an input change and an overlay change are three pull requests,
  even if you wrote them together. That way each one can be reviewed and reverted on its own.
- A new layer gets a row in the "Other layers" table in [docs/INSTALL.md](docs/INSTALL.md#other-layers), with its
  mods folder and whether it's tested.
- New exports in `sdk/inc/main.h` say which thread they may be called from. Most are script thread only. They also
  say since which version, so plugins for older builds can look them up with `GetProcAddress`.
- Don't make a call from the script thread that can wait on a lock the layer holds. SDL's joystick lock is one. The
  game's watchdog ends the game when its frame waits on the script thread.
- Menu texts go through `tr()` / `notifyf()` as whole sentences, not pieces glued together. Each one gets an entry
  in `menu/lang_zh.h`, and `tools/langcheck.py` checks it. Log lines stay English.
- Hotkeys name an item by its English label (`Item::id`). Renaming a toggle or action breaks the hotkeys users gave
  it. Items whose page is built again with other items get no id. That's the garage and the missions on offer.
- No fixed addresses. An engine function or global that isn't a native goes in the table in `src/patterns.cpp`.
  That's a byte pattern (`?` for call targets and rip displacements) with a comment. The comment names what it
  finds, the build it was taken from and its address there. Add a check to `tests/selftest.cpp` that it matches
  exactly once in that exe, at that address. Have the features that use it ask `patternNeed()` first, so they turn
  off when it isn't found. Make TLS loads (`mov reg, gs:[0x58]`, 9 bytes) wildcards. VIctory rewrites them in memory
  as a call to its thunk. So a pattern that spans one matches the exe on disk but not the running game (0.7's
  `script_call`, fixed in 0.8.0).
- Angles are radians in the rotation and heading natives (`SET_ENTITY_ROTATION` 45 read back 1.02). Show degrees and
  convert at the call.
- Logic that needs no game goes in `menu/settings.h`, or in `menu/places.h` for saved positions, prop sets and typed
  names. It gets a check in `tests/settingstest.cpp` (keys, routing, hotkeys, the ini, the file formats). What needs
  the game gets a step in ViceMenu's self-test.
- Pages are never rebuilt inside an item's own callback. Set a flag and rebuild at the start of the next input pass
  (`refreshPages()` in `menu/menu.cpp`).
- The Lua API (`menu/luahost.cpp`) has no game in it. What it needs from the game goes through `lh::Game`
  (ViceMenu's `MenuGame`, the stand-in in `tests/luatest.cpp`). A new `vh.` function gets:
  - a line in `docs/lua-api.md`
  - a stub with the same checks in `template-lua/tools/fake-game.lua`, copied to `examples/garage/tools/`
  - a check in `tests/luatest.cpp`

  Mods get nothing written for one mod alone. What Garage needed went in as a general function.
- Don't load a system DLL by bare name to probe it on Windows. A game-folder proxy (ReShade, DXVK, Streamline) would
  load early.
- Generated files are committed. That's `menu/spawnlist.h`, `menu/storylist.h`, `menu/landmarks.h`,
  `menu/perflist.h`, `menu/luanatives.h`, the three `tools/natives.lua`, `src/native_table.inc` and
  `sdk/inc/natives.h`. Change their generator in `tools/` and say what it was run on.

## Issues

Use the bug report template. The ViceHook version, the layer and its version, the game build and the whole
`ViceHook.log` answer most questions before they are asked.

## Licence

Contributions are under the repository's MIT licence. NativeDB data is CC BY 4.0 (see NOTICE.md).
