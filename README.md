# ViceHook: GTA VI script hook, .asi loader and trainer

![ViceHook: script hook and .asi loader for GTA VI story mode, with a full cheat menu](assets/social-preview.png)

[![Release](https://img.shields.io/github/v/release/0x000NULL/vicehook?color=ff3e9a)](https://github.com/0x000NULL/vicehook/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/0x000NULL/vicehook/total?color=2ee6d6)](https://github.com/0x000NULL/vicehook/releases)
[![Build](https://github.com/0x000NULL/vicehook/actions/workflows/build.yml/badge.svg)](https://github.com/0x000NULL/vicehook/actions/workflows/build.yml)

<p>
<img src="assets/menu.png" width="49%" alt="ViceMenu open in the game">
<img src="assets/spawn.png" width="49%" alt="ViceMenu's Spawn page">
<img src="assets/lua.png" width="49%" alt="The Lua mods page, with Garage listed">
<img src="assets/console.png" width="49%" alt="The ViceHook console">
</p>

[中文说明](README.zh-CN.md)

ViceHook is a script hook for GTA VI. It does what Script Hook V does for GTA V. It loads `.asi` plugins and Lua mods
into the game and gives plugin writers the game's natives. It also comes with ViceMenu, a mod menu.
[Kerosene](https://github.com/ACDevkit/Kerosene) is built on it, and it runs plugins and scripts made for VISE.

**Play:** [install](#install) (download, run `install.bat`, press F4). **Write a mod:** [Lua, no compiler](#lua-mods) or
[a plugin](#writing-plugins). **What runs on it:** [docs/COMPAT.md](docs/COMPAT.md).

It works on offline story mode only. The game build is Xbox Series v1.0.2.1 (`game_scarlett_master.exe`, PE timestamp
`1794606036`). You run that build on a PC under an Xbox compatibility layer. Nothing in it touches online play.

Only download it from this repo's [Releases](https://github.com/0x000NULL/vicehook/releases) or the mirror at
[projects.ethanaldrich.net/vicehook](https://projects.ethanaldrich.net/vicehook/). Every zip has a `.sha256` next to
it ([how to check a download](docs/INSTALL.md#verify-your-download)). I don't make or check copies posted anywhere
else. I also don't check menus built on ViceHook. Problems with those go to whoever published them.

Antivirus warning? ViceHook hooks the game's code and loads other DLLs into it, as malware also does, and it isn't
code-signed yet. Check the file's hash first. [docs/INSTALL.md](docs/INSTALL.md#why-does-my-antivirus-complain) says
what to do after that.

## Install

1. Run the game once under your layer (larp, VODKA, darner or another VIctory-family layer), then close it.
2. Download the [latest release](https://github.com/0x000NULL/vicehook/releases/latest) and unzip it.
3. Run `install.bat`. It finds the mods folder for each layer on the PC and copies `ViceHook.dll` there. It asks
   which menu you want: Kerosene (press Enter), ViceMenu or none. Kerosene is downloaded from
   [its latest release](https://github.com/ACDevkit/Kerosene/releases/latest) and checked first.
4. Start the game and press F4 to open the menu.

Lua mods run with Kerosene too, through `ViceLua.asi`, but their pages only show in ViceMenu. An update of a
folder that already has ViceMenu keeps ViceMenu.

To install by hand, copy `ViceHook.dll` and `ViceMenu.asi` into the layer's mods folder. For VIctory that's
`%LOCALAPPDATA%\victory\mods`. Make the folder if it isn't there.

On Linux, run `sh install.sh` in place of step 3. It finds the Wine and Proton prefixes.

On a Mac, ViceHook runs under [WinMac](https://github.com/sahib453/WinMac) (preview, untested on a Mac). Run `sh install.sh`
too, then start the game with `WINMAC_MODS=1`. [docs/INSTALL.md](docs/INSTALL.md#mac-winmac-preview) has the steps.

To uninstall, run `install.bat -Uninstall`. If something doesn't work, look at `ViceHook.log` in the same folder first. After a crash, `ViceHook-crash.txt` there names the mod it happened in.

[docs/INSTALL.md](docs/INSTALL.md) has the mods folder for every layer and the installer's options. It also says
what the installer does when another mod already put a `ViceHook.dll` there. [docs/COMPAT.md](docs/COMPAT.md) lists
what's been run under each layer. For a later game build, see [docs/NEW-BUILD.md](docs/NEW-BUILD.md).

## ViceMenu

ViceMenu is the mod menu that comes with ViceHook. It works with a keyboard or an Xbox pad. The keyboard doesn't
need a numpad. It's in English and Simplified Chinese.

| Keyboard | Without a numpad | Xbox pad | |
|---|---|---|---|
| F4 | F4 | RB + d-pad right | open / close |
| Num 8 / Num 2 | Up / Down | d-pad up / down | move |
| Num 4 / Num 6 | Left / Right | d-pad left / right | change a value |
| Num 5 | Enter | A | select |
| Num 0 | Backspace | B | back |
| Num * | End | Y | add or remove a spawn favourite |
| Num / | Home | | give the item a hotkey |

What's in it:

- Player: god mode, heal, wanted level, heat, no ragdoll, invisible, fast run, super jump, walk on water, add cash,
  health regeneration, focus, stamina, wallet, stash and bank, switching character, changing your player model, and
  1,212 animations (the game's scenarios) and 37,525 animation clips
- Weapons: 117 weapons by category, saved loadouts and presets, infinite ammo, explosive bullets
- Vehicle: paint, window tint, neon, wheels and 475 rim styles, repair, engine power and performance parts, flying, auto drive, siren stages
- Spawn: 325 vehicles, 26,566 objects and 2,715 peds (260 animals), with search, favourites, a prop editor and bodyguards
- A garage, saved positions, 149 landmarks, the map's 1,086 regions, 2,190 activity spots (stunt jumps, shops, gas stations ...) and about 2,590 interiors to teleport to
- Story: pass a mission that's on offer
- Time, weather (all 167 types, 4,591 time-cycle presets, thermal and night vision) and world settings
- A hotkey for any toggle or action, and every menu key can be changed
- Pictures of every prop and vehicle, drawn from your own game files by `tools/previews.py` (with Blender)

[docs/VICEMENU.md](docs/VICEMENU.md) has all of it: every page, the hotkeys, the settings file and the optional
preview pictures. [docs/TEST-LOG.md](docs/TEST-LOG.md) has what was run in game for each version.

## Lua mods

Since 0.9.0 ViceMenu runs Lua 5.4 mods. Most mods don't need a compiler. A mod is a folder `scripts\<mod>\` next to
`ViceMenu.asi` with a `main.lua` in it. Since 0.16.0 `ViceLua.asi` runs them when ViceMenu isn't there, so they also
work with Kerosene or no menu. Their pages only show in ViceMenu ([docs/lua-api.md](docs/lua-api.md#without-vicemenu)).

A mod can:

- call natives by name
- add menu pages and items
- bind hotkeys, and read keys, the pad and the mouse (0.12.0)
- run code every frame, after a delay or on a timer, and wait inside a step-by-step job (0.12.0)
- react to game events (player died, got in a car, wanted level, mission started) and talk to other mods and
  plugins through events (0.12.0)
- keep files in its own folder, and settings in a store that lasts between sessions (0.12.0)
- spawn things
- read and change vehicle parts
- draw on the screen: boxes, lines, shapes, text and pictures from its own folder (0.12.0)
- play sound files from its own folder, also at a place in the world, quieter further away (0.14.0)
- play the game's animation clips on the player or anyone, and draw with fonts and pictures of its own (0.16.0)

It's sandboxed. It can't reach files outside its folder. It has no `os.execute`, and `require` only loads modules
from its own folder or the shared `scripts\lib` (0.12.0). Mods can call each other's functions (0.12.0). If a mod fails,
only that mod gets turned off. Its file and line are in `ViceHook.log`.

To install one, run `install.bat -Mod <mod.zip>` or unzip it into the mods folder. ViceMenu > Lua mods lists them.
`install.bat -ListMods` shows the [mod list](https://projects.ethanaldrich.net/vicehook/mods/), and
`install.bat -FromList <id>` installs one of its mods from its author's own release, after checking its SHA-256.
A mod with a plugin or changed game data too can come as one package zip, which `install.bat -Mod` also takes and
`install.bat -RemoveMod <id>` removes. The changed game data can also be loose files, which vicerpf's mod loader reads in
place of the game's, with nothing rebuilt. [docs/PACKAGE.md](docs/PACKAGE.md) says how to make one.
Reload Lua mods loads them all again without restarting the game. Since 0.12.0 a mod also reloads by itself when you
save one of its `.lua` files, and an edit with a mistake leaves the old version running.

To write one, start from [template-lua/](template-lua/). It's also on GitHub as
[vicehook-lua-template](https://github.com/0x000NULL/vicehook-lua-template). It has offline tests that run against a
stand-in game. The API is in [docs/lua-api.md](docs/lua-api.md).
[docs/cookbook.md](docs/cookbook.md) has 61 short mods to copy from. `vh.bat` in the release zip makes, tests,
packages and deploys a mod from the command line ([docs/vh.md](docs/vh.md)). In VS Code, the ViceHook extension
(`vicehook-<version>.vsix` in each release, [vscode/README.md](vscode/README.md)) completes native names, shows the
game's log beside your code and runs Lua in the game.

[examples/](examples/) has 20 Lua mods, each with tests. [examples/garage/](examples/garage/) is a full mod. It
saves vehicles with every part they have. It has a favourite on F11 and "Keep my last car".
[examples/position-recorder/](examples/position-recorder/) is a small one. It records your position to a file.

Since 0.17.0 `ViceLuau.asi` also runs the `.luau` scripts written for VISE, unchanged: put them in `scripts\` too.
[docs/luau.md](docs/luau.md) says what works and what doesn't yet.

## Writing plugins

A C++ plugin is for what Lua can't get to. That's the overlay, raw engine access or your own threads. The SDK is
`sdk/inc` plus `ViceHook.lib`. Both are in the release zip under `SDK/`.

Start by copying [template/](template/). It's also on GitHub as
[vicehook-plugin-template](https://github.com/0x000NULL/vicehook-plugin-template). It's a CMake project. It builds
`MyPlugin.asi` and opens a one-item menu on F12.

```cpp
#include "natives.h"   // includes main.h, types.h, nativecaller.h

void scriptMain() {
    for (;;) {
        Ped me = PLAYER::PLAYER_PED_ID();
        Vector3 p = ENTITY::GET_ENTITY_COORDS(me, FALSE);
        char text[64];
        snprintf(text, sizeof(text), "%.1f %.1f %.1f", p.x, p.y, p.z);
        drawRect(0.40f, 0.01f, 0.20f, 0.03f, 0x101418E0);
        drawText(text, 0.50f, 0.014f, 0.018f, 0xFFFFFFFF, 1);
        WAIT(0);
    }
}

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) scriptRegister(module, scriptMain);
    if (reason == DLL_PROCESS_DETACH) scriptUnregister(module);
    return TRUE;
}
```

Build it as an x64 DLL named `*.asi`. Link it against `ViceHook.lib`. [docs/PLUGINS.md](docs/PLUGINS.md) has every
SDK function. It also covers how GTA VI's script VM is different from GTA V's.

Coming from VISE, ScriptHook VI or Menyoo DX12? [docs/porting/](docs/porting/) has a guide for each, with a worked
port that CI builds: [from VISE](docs/porting/from-vise.md) (C and Luau),
[from ScriptHook VI](docs/porting/from-scripthook-vi.md) and [from a Menyoo plugin](docs/porting/from-menyoo.md).

Every export is listed in [sdk/abi/exports.txt](sdk/abi/exports.txt) with its first release. A listed export is never
removed or changed, and CI checks that. `main.h` is plain C too: [docs/rust.md](docs/rust.md) has a Rust crate and template, and C and Zig examples.
`getHookFeature(name)` says whether an export works in the running game, not only whether it is there. The conformance plugin checks any ViceHook.dll against that list in the game
([sdk/conformance/README.md](sdk/conformance/README.md)).

## Hot reload

Press Insert, or type `reload` in the console. Every plugin gets unloaded and loaded again. Plugins load from copies
in `%TEMP%\ViceHook`. So you can rebuild an `.asi` straight into the mods folder while the game runs. There's more in
[docs/PLUGINS.md](docs/PLUGINS.md#hot-reload).

## Native console

Press `` ` `` in game. It's the key left of 1. Type a native's name and its arguments. The result shows up below it.
Every call and result also goes to `ViceConsole.log`. That helps with working out the 4,700 natives that don't have a
name yet.

```
SET_CLOCK_TIME 12 0 0
GET_ENTITY_COORDS me false          -> $1 = (123.40, -456.70, 21.03)
SET_ENTITY_COORDS me $1 false false false false -1.0
GET_ENTITY_MODEL veh                -> $2 = 0x6B13B6B43F959856   (model keys are 64-bit)
```

It also has `flow` commands that read and drive the story. They work on build 1.0.2.1 only.
[docs/CONSOLE.md](docs/CONSOLE.md) has all the commands.

## Native call tracer

In the console, `trace NAME` logs the calls the game's own scripts make to a native. It logs each distinct call
with the arguments and the result. The log is `ViceTrace.log`. `trace count 10` counts calls to every native for 10
seconds. So you can do something in game and see which natives it uses. The rest is in
[docs/CONSOLE.md](docs/CONSOLE.md#native-call-tracer).

## ViceHook.ini

`ViceHook.ini` next to `ViceHook.dll` is optional. It was added in 0.9.1. It moves ViceHook's two keys. It can also
turn on the timing log.

```ini
; ViceHook.ini, beside ViceHook.dll
[keys]
console_key=`
reload_key=Insert
[debug]
perf_log=1
```

Those keys are the defaults. The key names and the rest are in [docs/INSTALL.md](docs/INSTALL.md#vicehookini).

## Shipping ViceHook with your mod

ViceHook is MIT, so your mod can ship it. I think the best thing is to not ship it. A mods folder only has one
`ViceHook.dll`, and every plugin in it uses that one. Say which version your mod needs and link the
[releases page](https://github.com/0x000NULL/vicehook/releases).

If you do ship it:

1. Use the official `bin\ViceHook.dll` unchanged.
2. Keep `LICENSE` and `NOTICE.md` with it.
3. Don't install over a newer one.

[docs/SHIPPING.md](docs/SHIPPING.md) covers installers, modified builds and plugins. Lua mods don't need any of this.
Launchers can use `vicehook-bundle.json` from each release. [docs/LAUNCHERS.md](docs/LAUNCHERS.md) says how.

If you tag your repo `vicehook` on GitHub, it shows up on [github.com/topics/vicehook](https://github.com/topics/vicehook).

## Building

You need Visual Studio 2022 (MSVC, x64), CMake 3.21+ and Python 3. MinHook and Lua 5.4.7 get fetched at configure
time.

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
cmake --install build --config Release --prefix dist
```

[docs/BUILDING.md](docs/BUILDING.md) has the offline tests, the release script and the generators. The tests don't
need the game. [CONTRIBUTING.md](CONTRIBUTING.md) has what a pull request needs.

## How it works

1. The layer loads `ViceHook.dll` from its `mods` folder before the game starts.
2. ViceHook waits for the layer to map the game. It looks for the largest module whose debug record names
   `game_scarlett_master.pdb`. A module named `victory-image-*`, `darner-image-*` or `larp-image-*` also counts.
   Then it scans that module's exception table for native handlers and reads each one's id.
3. It detours the handler of `PLAYER_PED_ID`. Nearly every game script calls that native every frame. There are
   about 100,000 call sites in 722 programs. Once per game frame it ticks the plugin scripts from inside that call.
   So they run on the game's update path with a game script thread current.
4. It loads every `.asi` next to it. It loads them from copies in `%TEMP%\ViceHook` so hot reload works. Each one
   registers its scripts from `DllMain`.

Every native call is guarded. If one faults, it's caught and logged once for that native. It returns zeros. A native
that faults on 3 plugin calls in a row doesn't get called again until the game restarts.

The code has no addresses from the game build. Natives are bound by an id each handler has. 6,820 of the 6,829 known
ids bind on 1.0.2.1. The engine functions that aren't natives are found by byte pattern. There's a longer version on
my blog: [How a GTA VI script hook works](https://ethanaldrich.org/blog/vicehook-script-hook).

## Links

- Project page, changelog and a mirror with checksums:
  [projects.ethanaldrich.net/vicehook](https://projects.ethanaldrich.net/vicehook/)
- Where it's going: [ROADMAP.md](ROADMAP.md)
- All 6,829 natives, searchable by name or hash:
  [natives page](https://projects.ethanaldrich.net/vicehook/natives.html)
- Every plugin export and Lua function, one page each, and the Lua cookbook:
  [API reference](https://projects.ethanaldrich.net/vicehook/api.html)
- How the GTA VI script VM works: [NATIVES.txt](https://projects.ethanaldrich.net/vicehook/NATIVES.txt.html)
- Mods and tools tagged `vicehook`: [github.com/topics/vicehook](https://github.com/topics/vicehook). I don't check
  these. Some of them ship their own `ViceHook.dll`.
- [Kerosene](https://github.com/ACDevkit/Kerosene) ([kerosene.gg](https://kerosene.gg)), a story-mode mod menu and
  trainer built on the ViceHook SDK
- Questions, ideas, or to show your mod: [Discussions](https://github.com/0x000NULL/vicehook/discussions)
- Help, chat and release pings: the [Discord server](https://discord.gg/JMUHz5CDF3)
- If you want to help:
  [good first issues](https://github.com/0x000NULL/vicehook/issues?q=is%3Aissue+is%3Aopen+label%3A%22good+first+issue%22)
  and [CONTRIBUTING.md](CONTRIBUTING.md)

## Also for GTA VI

- [GTA 6 modding tools](https://projects.ethanaldrich.net/gta6-modding/) says which tool does what. It has an
  install guide for each layer.
- [vicerpf](https://github.com/0x000NULL/vicerpf) is an OpenIV-style tool for GTA VI's RPF9 archives. It can list,
  extract, search, mount, convert and repack. [Project page](https://projects.ethanaldrich.net/vicerpf/)
- The [GTA VI save editor](https://projects.ethanaldrich.net/gta6-save-editor/) edits GTA VI story saves in your
  browser. There's nothing to install.
- Format write-ups: [NATIVES.txt](https://projects.ethanaldrich.net/vicehook/NATIVES.txt.html) (GTA VI's natives and
  script VM), [RPF9 archives](https://projects.ethanaldrich.net/vicerpf/FORMAT.txt.html) and
  [save files](https://projects.ethanaldrich.net/gta6-save-editor/FORMAT.txt.html)

If ViceHook is useful to you, a [star](https://github.com/0x000NULL/vicehook/stargazers) helps other players find it.

## Credits

- letilav0: VISE's plugin header and its header for ScriptHook VI plugins, which ViceHook's hosts for those plugins
  are built from (MIT).
- ACDevkit: darner support (#3); reading larp's SDL 3 pads and `getPadState` (#6, brought in for 0.6.0);
  `getHookKey`, `setHookKey`, `requestPluginReload`, `setPerfLog` and the `ViceHook.ini` format, ported from
  Kerosene's ViceHook build for 0.9.1; the overlay work from the same build (no owner window, the game in plain view,
  per-monitor DPI, out of scalers' capture, partial repaints), the XInput retry spread and the version info (#51 to
  #54, 0.10.0); the optional `xinput1_4.dll` loader (0.11.0).
- XandarNull: the overlay above a borderless-fullscreen game under Wine's X11 driver (#60, 0.10.1).
- DeVerino-DVR: found why the game greyed out as "not responding" under the menu (Kerosene issue #47).
- NicolaiVdS: `getFlowState`, `setFlowRunning`, `getFlowActiveNodes`, `keyToText`, `unloadHandlerRegister`,
  `getTextWidth`, `nativeWatch`, the phone tiles and examples/phone-app, the map markers, visible spawned peds, the
  tracer's pointer cells and research notes (#24 to #30, #45 to #47, #49, #50; 0.10.0).
- Kabosune: the `flow jump` warnings (#21), Give every weapon's cause and fix (#43), examples/position-recorder (#44);
  0.10.0.
- afkarxyz: the optional preview pictures and their pack (#19, 0.10.0), and the #18 report.
- M-Rocchinotti: walk on water (#32, 0.10.0).
- ItsMK1: the surrender and arrest research notes (#22, 0.10.0).
- acuteflower: VODKA as a tested layer (#14), `pluginsReload`, `getPluginCount`, `getPluginInfo` (#16) and
  ViceMenu.ini read live (#17); 0.9.0.
- Cosatal (Leonida Undead): the name and timing of `ViceHookOnLoad` (ssyst3mfr/leonida-undead#4, 0.9.1).
- Woovie: drawing in software where Direct2D has no DC target, for Wine (#8, brought in for 0.6.0).
- Geckomacabre: the money, vehicle looks and movement research notes (#10).
- YorangSama: the first zh-CN translation (#2), continued in vicehook-zh.
- sdelectron: the waypoint crash report under larp (#9).

## How it's built

Most of this code is written by an AI coding agent. I set the goals and the rules, write some
of the code myself and review the rest. I test releases in the game before they ship.

## Licence

MIT for ViceHook's code ([LICENSE](LICENSE)). The native database and `natives.h` are CC BY
4.0. The preview reader comes from [Kerosene](https://github.com/ACDevkit/Kerosene) and uses
[bcpack-rs](https://github.com/Ahmet-Dedeler/bcpack-rs) by Ahmet Dedeler. See [NOTICE.md](NOTICE.md). Not affiliated with Rockstar Games, Take-Two, VIctory or
Script Hook V.
