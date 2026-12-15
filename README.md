# ViceHook: GTA VI script hook, .asi loader and trainer

![ViceHook: script hook and .asi loader for GTA VI story mode under VIctory, with a full cheat menu](assets/social-preview.png)

[![Release](https://img.shields.io/github/v/release/0x000NULL/vicehook?color=ff3e9a)](https://github.com/0x000NULL/vicehook/releases/latest)
[![Downloads](https://img.shields.io/github/downloads/0x000NULL/vicehook/total?color=2ee6d6)](https://github.com/0x000NULL/vicehook/releases)
[![License: MIT](https://img.shields.io/badge/license-MIT-30363d)](LICENSE)

**[Download the latest release](https://github.com/0x000NULL/vicehook/releases/latest)** · unzip it and run
`install.bat` (or drop two files into `%LOCALAPPDATA%\victory\mods`) · press **F4** (or RB + d-pad right) in game.

Project page, changelog and a checksummed mirror of every release: **[projects.ethanaldrich.net/vicehook](https://projects.ethanaldrich.net/vicehook/)** · how the GTA VI script VM works: [NATIVES.txt](https://projects.ethanaldrich.net/vicehook/NATIVES.txt.html) · all 6,829 natives, search by name or hash: [natives page](https://projects.ethanaldrich.net/vicehook/natives.html)

**Official downloads** come only from this repository's [Releases](https://github.com/0x000NULL/vicehook/releases) and the mirror at [projects.ethanaldrich.net/vicehook](https://projects.ethanaldrich.net/vicehook/), each zip with its `.sha256`. Copies posted anywhere else, and menus built on ViceHook, are not made or checked here: report their problems to whoever published them. Mod authors: [Shipping ViceHook with your mod](#shipping-vicehook-with-your-mod).

Mods and tools on GitHub tagged `vicehook`: **[github.com/topics/vicehook](https://github.com/topics/vicehook)** (their authors add the tag; nothing there is checked here, and some ship their own copy of `ViceHook.dll`) · built on the ViceHook SDK: **[Kerosene](https://github.com/ACDevkit/Kerosene)** ([kerosene.gg](https://kerosene.gg)), a GTA VI story-mode mod menu and trainer

[中文说明](README.zh-CN.md)

**Also for GTA VI**, by the same author:

- [vicerpf](https://github.com/0x000NULL/vicerpf): an OpenIV-style tool for GTA VI's RPF9 archives: list, extract, search, mount, convert and repack. [Project page](https://projects.ethanaldrich.net/vicerpf/)
- [GTA VI save editor](https://projects.ethanaldrich.net/gta6-save-editor/): edit GTA VI story saves in your browser, nothing to install.
- [GTA VI natives](https://projects.ethanaldrich.net/vicehook/natives.html): all 6,829, search by name or hash.
- Formats, decoded: [NATIVES.txt](https://projects.ethanaldrich.net/vicehook/NATIVES.txt.html) (GTA VI's natives and script VM), [RPF9 archives](https://projects.ethanaldrich.net/vicerpf/FORMAT.txt.html), [save files](https://projects.ethanaldrich.net/gta6-save-editor/FORMAT.txt.html)

A script hook, `.asi` plugin loader and trainer (mod menu) for GTA VI story mode running under
any Xbox compatibility layer (VIctory, darner, larp and their forks: [docs/COMPAT.md](docs/COMPAT.md)), in the spirit of
Script Hook V for GTA V. Plugins register a script, loop with `WAIT`, and call the game's
natives. **ViceMenu**, a full cheat menu, ships with it and runs **Lua mods** (since 0.9.0; [docs/lua-api.md](docs/lua-api.md)).
For plugin authors and researchers, it also has an in-game native console, a tracer for the game's own native calls,
and hot reload.

Target: the Xbox Series build v1.0.2.1 (`game_scarlett_master.exe`, PE timestamp
`1794606036`) under every Xbox compatibility layer ([docs/COMPAT.md](docs/COMPAT.md)); for a later build, an Xbox update or a PC release,
see [docs/NEW-BUILD.md](docs/NEW-BUILD.md). Offline story mode only; nothing here touches online play.

## Install

1. Run the game under your layer (VIctory, darner, larp or VODKA) once.
2. Unzip the release and double-click **`install.bat`** (since 0.7.0). It finds the mods folder of each layer on
   the PC, copies `ViceHook.dll` and `ViceMenu.asi` there over any older ViceHook, keeps `ViceMenu.ini` (your
   settings) and every other mod, skips the layers that aren't installed, and lists the folders it changed. Close the
   game first: a ViceHook in use can't be replaced (it says so). Where it looks:

   | Layer | Mods folder |
   |---|---|
   | VIctory and its forks | `%LOCALAPPDATA%\victory\mods` (made if missing) |
   | darner | `%DARNER_HOME%\mods`, else `%LOCALAPPDATA%\darner\mods` |
   | larp | `%LOCALAPPDATA%\larp\mods`, `%LARP_MODS_DIR%`, and the `mods` folders beside each `larp.exe` and beside its `bin` folder |
   | VODKA | `%LARP_MODS_DIR%`, `%LOCALAPPDATA%\VODKA\mods`, the extra mods folder set in VODKA's launcher, and the `mods` folder beside each `vodka.exe` |

   `larp.exe` and `vodka.exe` are looked for on every fixed drive and in your user folder, up to 5 folders deep (it
   can take a minute). A copy with no `mods` folder beside it, such as a backup, is skipped and named. larp and VODKA
   run the first `ViceHook.dll` in their folders, so of one larp's or VODKA's folders only those that already hold
   ViceHook (or a `ViceMenu.ini`) are updated: a new copy in a folder loaded earlier would run instead, without your
   settings and mods. With none, a new install goes to the first folder larp loads, or beside `vodka.exe`. Options,
   from a command prompt: `install.bat -DryRun` says what it would do and changes nothing; `install.bat -ModsFolder
   D:\x\mods` adds a folder; `-SearchRoot D:\Games` looks there instead; `-Depth 7` looks deeper.

   Since 0.9.1 it reads the `ViceHook.dll` already in a mods folder, without loading it, and knows each official
   release by its SHA-256. A newer ViceHook is kept, with its `ViceMenu.asi`. A `ViceHook.dll` another mod put there,
   such as the one Kerosene ships (a build of ACDevkit's fork), is replaced, and the installer names that mod: if the
   mod's installer or updater puts its copy back, ViceMenu says so in game; run `install.bat` again. A replaced file
   that isn't an official build is first copied to a `ViceHook-backup` folder beside the mods folder. A folder is left
   as it is when its `ViceHook.dll` isn't ViceHook at all (another mod with that file name), or when Leonida Undead's
   `ZombieMode.asi` is beside another project's `ViceHook.dll`: it needs that one, which ViceMenu can't run on.
   `install.bat -Replace` installs over these, and over a newer ViceHook. A file turned off in VODKA's launcher
   stays off, and while `ViceHook.dll` is off there, `ViceMenu.asi` isn't updated either.

   Or by hand: copy `ViceHook.dll` and `ViceMenu.asi` (and any other `.asi` plugins) into the layer's mods folder
   (for VIctory `%LOCALAPPDATA%\victory\mods`; make the `mods` folder if it isn't there). VIctory loads every DLL
   in that folder at start; ViceHook then loads the `.asi` files beside it.
3. Start the game as usual. Press **F4** in game.

To uninstall, delete the two files (leave `ViceHook.dll` if another mod in the folder still uses it). ViceHook writes
`ViceHook.log` in the same folder:
look there first if something doesn't work.

### Other layers

ViceHook works with every Xbox compatibility layer: VIctory and its forks, darner, and larp and its forks. Copy the
same files into the layer's `mods` folder. ViceHook finds the game by its own debug record
(`game_scarlett_master.pdb`), whatever the layer names the module, and `ViceHook.log` says which module it found.
What was run under each layer, and when: [docs/COMPAT.md](docs/COMPAT.md).

| Layer | Mods folder |
|---|---|
| VIctory, VIctory-NVIDIA | `%LOCALAPPDATA%\victory\mods` |
| foxhound and other VIctory forks | `%LOCALAPPDATA%\victory\mods` |
| darner | `%DARNER_HOME%\mods`, else `%LOCALAPPDATA%\darner\mods` |
| [larp](https://github.com/larpcity/larp) (LarpCity) | `<larp folder>\mods`, `<larp.exe folder>\mods` or `%LOCALAPPDATA%\larp\mods` |
| GIMZZY's larp build and Nerr (builds of larp) | the same as larp |
| [VODKA](https://github.com/skuza-oss/vodka) (a fork of larp) | `<vodka.exe folder>\mods`, or the folder in `LARP_MODS_DIR` |

larp loads every `.dll` and `.asi` in its mods folders itself, but leaves the `.asi` files beside
`ViceHook.dll` to ViceHook, so they load once. Builds of larp from before that change load them twice.
Where the layer loads `SDL3.dll` and reads its controllers through it (larp builds that ship `bin\SDL3.dll`, such
as 57b0877, and Nerr), ViceHook reads the pads the layer reads since 0.6.0, from the layer's own reads (PlayStation
pads included), so pad buttons reach ViceMenu and plugins and the menu keeps the d-pad, A and B from the game as with
Xbox pads (from ACDevkit's PR #6, tested by them with a DualSense under larp 57b0877). larp dd35cab, tested here,
loads no `SDL3.dll` but the system's XInput, which ViceHook reads anyway.

VODKA loads mods as larp does, the `.asi` files beside `ViceHook.dll` left to ViceHook, and ships `SDL3.dll`, whose
pads ViceHook reads. ViceMenu's self-test passed in full under VODKA v0.5.5 (8c65543) on 2026-12-11, waypoint teleport
included (ViceHook 0.6.0, build 1.0.2.1, NVIDIA RTX 3090 Ti).

Under darner, the **Gamepad** input mode's Sony fallback and **DualSense (Native)** read the controller
directly, not through XInput: ViceMenu's pad buttons and its input blocking don't see that controller
there. The keyboard works. darner uses F1 for its own settings menu.

## ViceMenu

| Keyboard | Without a numpad (since 0.7.0) | Xbox pad | |
|---|---|---|---|
| F4 | F4 | RB + d-pad right | open / close |
| Num 8 / Num 2 | Up / Down | d-pad up / down | move |
| Num 4 / Num 6 | Left / Right | d-pad left / right | change a value |
| Num 5 | Enter | A | select |
| Num 0 | Backspace | B | back |
| Num * | End | Y | add or remove a spawn favourite |
| Num / | Home | | give the item a hotkey (below) |

Both sets of keys work at once, and while the menu is open its keys don't reach the game: the numpad keys, the
arrows, Enter, Backspace, End and Home are kept from the game, every other key still reaches it. Once the menu is
closed the game gets them all again (a key held while the menu closes is kept from the game until you let go). On the
Search page, letters and digits type into the search field (and don't reach the game).

With NumLock off the numpad sends the arrow keys (and Num 0 sends Insert, ViceHook's plugin reload unless
[`ViceHook.ini`](#vicehookini) moves it), so the menu
shows a reminder while NumLock is off and a numpad key is a menu key: turn NumLock on, or use the arrows, Enter and
Backspace. While the menu is open, the pad's d-pad, A and B don't reach the game (the sticks still do). That works
for Xbox pads, which VIctory reads through XInput, and under larp for every pad larp reads through SDL 3, but not for
PlayStation or other HID pads under VIctory.

### Keys page

**Keys** (on the main page, since 0.7.0) lists every menu key with its two keys. Select one, then press the new key:
it is used at once and written to `ViceMenu.ini`. Esc cancels; Delete clears a second key. A key that is already
another menu key or a hotkey is refused, with the reason, and the page waits for another. Esc, ViceHook's console and
plugin reload keys (`` ` `` and Insert, unless [`ViceHook.ini`](#vicehookini) or a plugin moves them), the mouse,
Shift, Ctrl, Alt, the Windows keys, the context-menu key, the lock keys, Pause and Print Screen can't be bound. A menu
key or hotkey that one of ViceHook's keys moves onto does nothing while ViceHook has that key, and works again once it
moves away; for the open key ViceMenu says so, and RB + d-pad right still opens it. **Put the menu keys back to the
defaults** does what it says. The pad's buttons are fixed.

### Hotkeys

Any toggle or action can have a hotkey that works while the menu is closed: god mode on Page Up, **Repair and clean**
on Page Down, a spawn on F13. Select the item, press **Num /** (or **Home**), then press the key: Delete removes the
item's hotkey, Esc cancels. The item then shows its key, as `[Page Up]`. A hotkey turns a toggle on or off (with a
notice) or runs the action, exactly as selecting it would. Keys that are already menu keys or another item's hotkey
are refused. While the menu is open, hotkeys wait (their keys go to the game); while it is closed the game and your
layer also get the key, so pick a key nothing else uses. Taken already: VIctory's F1 to F3 and F7 to F9, larp's and
VODKA's F5 to F10 (larp's F10 opens its Controls menu), darner's F1, ViceMenu's F4, the Garage mod's F11 and the
templates' F12; ViceHook's Insert reloads plugins and its `` ` `` opens the console (unless
[`ViceHook.ini`](#vicehookini) moves them). Free: Page Up, Page Down, and F13 to F24 on keyboards that have them.
**Keys → Hotkeys** lists them; select one to remove it.
The garage's entries and the missions on offer can't have one, as those pages change as you use them.

### About

**About** shows the ViceHook version, the game build, the layer ViceHook found the game under, how many natives it
bound, which engine patterns resolved (see below) and where `ViceHook.log` is. **Copy for bug report** copies those lines to the clipboard as plain text, for an
issue (attach `ViceHook.log` too).

Engine patterns: spawning, the console's `pin`, the flow commands and story cash call engine functions that aren't
natives. ViceHook finds them by byte pattern when the game starts (`src/patterns.cpp`), not at fixed addresses. If one
isn't found exactly once, its features are off and `ViceHook.log` says which; nothing else changes.

- **Player**: god mode, heal (health and all six vitals), never wanted, clear or set the
  wanted level, police ignore you, everyone ignores you, no ragdoll, invisible, unlimited
  stamina, fast run with a speed choice, freeze, super jump, walk on water (on foot: nine invisible
  blocks follow you at the calm water level), launch up, bring the other
  protagonist to you, show cash, add cash (the game's own `playercash` cheat: +$250,000, but the carried cash
  stops at $20,000). **Change model** (since 0.9.0): the Peds groups of Spawn → Peds; pick a model and you are that
  model. **Back to my own character** (it can take a hotkey) goes back. On foot only. Your own character waits where
  you changed, hidden, not solid, frozen and unhurt; changing again deletes the last model's ped. Save first: missions
  expect your own character. Run in game on 2026-12-12 under VIctory and larp, with either lead: there and back. Dying
  as the model shows "Wasted" and respawns you as the same model, and Back still works after. A mission that switches
  leads takes you out of the model as usual. A save made as a model may load as the other lead, so since 0.9.1 the
  game's autosave waits while you are one: ViceMenu takes you back to your own character first, then the game saves
  (in a vehicle, once you get out). A save from the pause menu is not held: go back before you save there.
- **Weapons**: explosive bullets and one-shot kills (on the target you aim at), infinite ammo
  (no reload), and **give weapons**: 117 weapons by category (pistols to golf clubs), named as the game names them,
  given the way the game's own weapon cheats give them (`giveWeapon` below): one at a time, a whole category, or
  every weapon at once (since 0.6.1, in place of the cheat weapon sets, whose names are in no game file). Give every
  weapon gives the weapon wheel's 96 (pistols to melee); the tools, sports items and Other come one at a time or by
  category.
- **Vehicle**: **Looks** (paint 1-5, window tint, neon, wheels, rims; options named where the game's data names
  them: 9 of 11 colours in each paint slot, such as Harbor Grey and Mahogany, all 20 window tints such as Limo Tint
  and Murdered Out, the 4 neon colours, and 475 rim styles by first letter, such as Davis Straight Wire Rims, named
  as the game's shop names them (since 0.6.1); the wheel options stay numbered, as they are sets of wheel positions),
  repair and clean, indestructible, auto repair, engine power (up to x50), speed
  boost, stop, jump, flip upright, fix tyres, open / close all doors, lock / unlock, lights,
  engine on, seatbelt, invisible vehicle, explode. **Performance parts** (since 0.8.0): engine (44 parts),
  transmission (3), brakes (8) and suspension (60), the slots of the game's part catalogue that hold them, put on
  the way Looks are. They are numbered: no part has a known name, and what each one does has not been tried in game
  yet ([docs/research/performance-parts.md](docs/research/performance-parts.md)).
- **Spawn**: every base vehicle (325, by class), props (about 13,500, by category and pack) and peds (about
  1,000: ambient, service, gangs, story characters, the two leads), 5 m in front of you; spawned vehicles seat you
  in them unless you turn that off. **Search** across all of them: type part of a name (letters, digits, `-` for
  `_`; words separated by a space must all match), up to 200 results. **Favourites** (Num * or Y on any spawn
  entry adds or removes it, marked `*`) and **Recently spawned** (the last 20).
- **Optional previews** appear beside the highlighted vehicle, prop or item in Give weapons. Place a
  `VicePreviews` folder beside `ViceMenu.asi` in the mods folder. Use `vehicles/<model>.webp`, `props/<model>.webp`
  or `weapons/<key>.webp` inside it. Model names come from the spawn list. Item keys are the eight lowercase
  hexadecimal digits in `menu/weaponlist.h`, without `0x`. A 400 × 225 image works well. WebP needs a compatible
  Windows image decoder. PNG also works when the WebP file is absent. Missing images leave the menu unchanged.
  Garage shows the base model. Restart the game after changing files. Images are supplied separately: afkarxyz's
  [VicePreviews.zip](https://github.com/afkarxyz/vicehook/releases/tag/VicePreviews) (121 MB, made by them, not part
  of ViceHook) has 13,948 of them (every vehicle, prop and weapon); unzip it into the mods folder.
- **Prop editor** (Spawn → Prop editor, since 0.8.0): every prop spawned through ViceMenu (from the Props list or a
  loaded set). Pick one, then Left / Right moves it east / west, north / south or up / down (steps of 0.05, 0.25, 1 or
  5 m) and turns it, tilts it or rolls it (steps of 1, 5, 15 or 45 degrees); a moved prop is frozen where you put
  it. Level it, delete it, or delete them all. **Save these props as a set** writes every one, where it is now, to
  `ViceMenu props\<name>.txt` beside the .asi; **Load a set** spawns a set's props back where they were. A set only
  holds props from the spawn list, by model key: one line each, `0xMODEL x y z pitch roll yaw`.
- **Garage**: save the vehicle you sit in with the Looks you set on it here (only those), up to 10; spawn one again
  with its looks, or forget it. For the whole car, every part it has, use the Garage Lua mod
  ([examples/garage/](examples/garage/)).
- **Story** (build 1.0.2.1): the flow status; the named missions on offer now, each with "Pass" (as the console's
  `flow pass`: for a mission on offer, never one in progress; save first); arm a mission that starts by itself (as
  `flow arm`: it is passed the moment it comes on, before it can start), show or clear the armed ones. 220 of the
  story's 266 missions are named, from the save editor's story data; `flow jump` stays in the console (a live jump
  loses story data the save editor's offline skip keeps).
- **Teleport**: to the map waypoint (waits up to 8 s 150 m above it, where the game streams the ground in, else
  uses the waypoint's height), into the nearest vehicle,
  to the other protagonist, forward / up / down, no-clip (W/S along the camera, Space/Ctrl up and down, Shift
  faster). **Saved positions** (since 0.8.0): as many as you like, each with a name you type (letters, digits,
  space, `-` and `_`; Shift for capitals), or saved at once as "Position N"; go to one, or forget it. A hotkey can
  go to one ("Go to <name>"). **Landmarks**: 149 places by name, the start points of the story's missions as the
  game's script data gives them (build 1.0.2.1, `tools/landmarks.py`), reached like the waypoint.
- **Time**: hour ±1, presets, freeze clock, follow the PC clock, game speed (slow motion).
- **Weather**: eleven weather types, keep the weather, back to normal, rain, wind speed.
- **World**: traffic and pedestrian density, no random police / trains / boats, pedestrians
  flee, gravity, clear the area, explosion ahead.
- **Misc**: show position, speedometer, clear screen effects, next radio track, stop camera
  shake, log position, language (automatic, English, Simplified Chinese), check for a new version at start.
- **Lua mods** (since 0.9.0): the mods in `scripts\` beside ViceMenu.asi, each with its pages, and **Reload Lua mods**
  (below, "Lua mods").

### Settings (ViceMenu.ini)

ViceMenu keeps its settings in `ViceMenu.ini` beside `ViceMenu.asi`: every toggle and choice (but freeze and no-clip,
which always start off), the saved positions, the keys and hotkeys, favourites, recently spawned, the garage,
the language and the update check. It is written within 2 s of a change and when the menu closes (to a temporary file, then
renamed over the old one), and read at start; restored toggles act once you are in the world. Changed by something
else while the game runs (a mod manager, or by hand), it is read again within a second, and what changed acts as if
set in the menu. A value ViceMenu can't read keeps its default, and ViceMenu says how many it skipped. Delete the file
to start over.

```ini
[menu]
language=auto            ; auto (the Windows display language), en or zh-CN
checkUpdates=0           ; 1: ask GitHub for the latest release at start (below); no line: the menu asks once
god=1
runRate=2                ; choices are the option's index, 0 = the first
[keys]                   ; F1..F24, NUMPAD0..NUMPAD9, A..Z, 0..9, RETURN, ESCAPE, SPACE, TAB, BACK, INSERT,
open=F4                  ; DELETE, HOME, END, PRIOR, NEXT, UP, DOWN, LEFT, RIGHT, MULTIPLY, ADD, SUBTRACT,
up=NUMPAD8               ; DIVIDE, DECIMAL, or 0xNN (a Windows virtual-key code)
down=NUMPAD2
left=NUMPAD4
right=NUMPAD6
select=NUMPAD5
back=NUMPAD0
favourite=MULTIPLY
hotkey=DIVIDE            ; give the selected item a hotkey
up2=UP                   ; since 0.7.0 each menu key has a second key (none: no second key)
down2=DOWN
left2=LEFT
right2=RIGHT
select2=RETURN
back2=BACK
favourite2=END
hotkey2=HOME
[hotkeys]                ; since 0.7.0: key=the item's English label
PRIOR=God mode           ; Page Up (PAGEUP also reads)
NEXT=Repair and clean    ; Page Down (PAGEDOWN also reads)
F13=Go to Home           ; a saved position named Home
[teleports]              ; since 0.8.0: N=x y z heading name, in order; no limit
1=-2349.900 -5538.300 6.950 1.571 Home   ; heading in radians, as the game gives it
2=-2950.000 -6374.394 3.631 0.000 Lab Fees parking
```

The `;` notes above are for reading only: in the file a comment is a whole line starting with `;` or `#`, so
leave them out. The Keys page writes `[keys]` and the hotkeys for you. A `ViceMenu.ini` from 0.6 works unchanged: its keys stay as
they were and the second keys take the defaults above. The pad's buttons are fixed. A `ViceMenu.ini` from 0.7 works
too: its three `[positions]` slots `p1`..`p3` become the saved positions "Position 1".."Position 3", and its hotkeys on
"Go to position N" and "Save position N" move to those positions and to "Save this position now".

### Language

ViceMenu follows the Windows display language: Simplified Chinese where it is Chinese, else English (Misc → Language
or `language=` changes it). The Chinese texts in [menu/lang_zh.h](menu/lang_zh.h) are machine-made: corrections from
native speakers are welcome. YorangSama's [vicehook-zh](https://github.com/YorangSama/vicehook-zh) fork has its own
translation. Model and colour names stay as the game names them; log lines stay English.

### Update check

Off unless you say yes. The first time you open the menu (when `ViceMenu.ini` has no `checkUpdates` line), it asks
**Check for new versions at start?** with Yes and No; the answer goes into the ini and it doesn't ask again (Back
leaves it unanswered, and it asks at the next start). Misc changes the answer later. With yes, once per start,
ViceMenu asks GitHub's API for the
latest release (`GET https://api.github.com/repos/0x000NULL/vicehook/releases/latest`, User-Agent `ViceHook`; nothing
else is sent) and shows a notice when a newer ViceHook is out. A failed check stays quiet (one line in the log).

Toggles are re-applied while on, because the game's own scripts set the same state back.
The menu as 0.2.0 had it (the toggles and actions of Player, Weapons, Vehicle, Teleport, Time, Weather, World and
Misc) was tried in game on 2026-11-30, as were the console, tracer, hot reload and notifications below; what later
versions added was tried as the paragraphs below say.
ViceMenu's self-test (an empty `ViceMenu.selftest` file beside it) passed under larp on 2026-12-10, waypoint teleport
included: there the ground check faults while the area loads, and the cutoff below stops it after 3 calls.
Spawning was tried in game on 2026-12-01: objects and vehicles through `spawnObject`/`spawnVehicle` and the
console, and peds with the same calls `spawnPed` makes, from a test plugin. Spawn, Looks and cash (0.5.0) were tried
in game under VIctory on 2026-12-10: the self-test spawned a prop, a ped and a banshee from the lists, the banshee's
paint changed with each Looks option (orange, green, blue), and the cash cheat took the carried cash from $146 to
$20,000. Under larp the same self-test passed in full (cash $5,919 to $20,000, the paint changing too).

0.5.1 (2026-12-10) only adds those paint names: built and checked with `selftest.exe` against the exe, not run in
game. The names come from the game's vehicle_metadata (premix, paint, albedo palette; colour keys are joaat of the
name), found by the [save editor](https://projects.ethanaldrich.net/gta6-save-editor/)'s research; two are whole strings of the game's English text, seven were matched by
hash with a colour family and shade that agree.

0.6.0 was run in game on 2026-12-10 under VIctory and under larp dd35cab, with ViceMenu's self-test: settings
written and read back (and restored after a restart), search, favourites' and the garage's pages, the garage spawning a
saved, painted banshee, giving one weapon (the Duke 1922, `HAS_PED_GOT_WEAPON` true and in the HUD), the story flow's
status, the zh-CN pages, and the waypoint teleport landing on the ground (under larp in 0.15 s with no native fault,
where 0.3.2 crashed: issue #9; under VIctory a point the old 800 m wait never loaded now lands). The cheat weapon sets
gave no RPG or grenade in that test, and their names are in no game file, so 0.6.1 gives whole categories through
`giveWeapon` instead. SDL pads and Wine drawing were not run here (see above).

0.6.1 (rims, weapon categories) was run in game on 2026-12-11 under VIctory and under larp dd35cab: the self-test gave
all 8 pistols, and with the console's `call`, three rims put on a spawned banshee each showed as their name says
(Flower Donk Rims a flower-shaped dish, Mil-Spec Off-Road Rims a bolted steel wheel, Davis Straight Wire Rims a wire
wheel). The rims are
the 586 recipes of the wheel data's `rims` slot (`wheels.zmt`, slot joaat `5fbd8e4d`); 475 of them are the part of a
shop item, and the item's name is the option's name (the same link that names the window tints). Which vehicles take
which rims was not checked.

0.7.0 was run in game on 2026-12-11 under VIctory and under larp dd35cab, installed by its own `install.ps1` (which
found exactly the two mods folders on the test PC and skipped three stray copies of larp.exe). ViceMenu's self-test
passed in full under both: a key set on the Keys page written to `ViceMenu.ini`; F5 given to God mode turning it on
with the menu closed, and refused for a second item; the update question asked once, its answer kept; About showing
the layer ("larp (larp.exe; ...)" / "VIctory (or a fork)") and 6,820 natives bound; **Copy for bug report** selected
from the About page leaving those lines on the clipboard; and the keys the open menu keeps from the game (the arrows,
Enter, Backspace, the numpad keys, End, Home, F4). `selftest.exe` checks that blocking through the real
`GetAsyncKeyState` hook with a stand-in key reader holding Up. A picture of the Keys page with the menu's NumLock state
set to off shows the reminder. Not run with real key presses: a key held while the menu is open, and a real NumLock
change.

0.8.0 was run in game on 2026-12-11 under VIctory and under larp dd35cab, starting from a 0.7 `ViceMenu.ini` with a
`[positions]` slot. ViceMenu's self-test passed in full under VIctory (under larp all but the cash cheat, whose
carried cash was already at its $20,000 cap): the 0.7 slot read as "Position 1"; a position saved by name, gone back
to, and in the ini; a teleport to a landmark landing on its ground; a spawned prop moved up 1 m and turned 15 degrees,
saved as a set, deleted (through `DELETE_ENTITY`: `DOES_ENTITY_EXIST` false after) and loaded back at the
same place and turn; an engine part added to a car without a fault. All 6 engine patterns resolved under both. What
the performance parts change in the car, and typing a name with real key presses, were not tried.

0.9.0's Lua mods were run in game on 2026-12-11 under VIctory and under larp: the Lua plugin loaded Garage, and
ViceMenu's self-test drove Garage's own menu items (part read-back, every look, a trim changed by remove and add,
Garage's exact copy, F11, "Keep my last car" across a real game restart and from far away, and Reload Lua mods bringing
no second copy of the last car), all PASS under both. Offline, `luatest.exe` drives the plugin with a stand-in game,
and the template's and Garage's tests run against `fake-game.lua`. The Lua template's own mod (its F12 hello) was not
run in game.

The rest of 0.9.0 was run in game on 2026-12-12 under VIctory and larp, with the screen locked: ViceMenu's full
self-test again, now with Change model there and back (each layer's save plays a different lead), the #18 check (a
press made while an action runs doesn't run it again) and ViceMenu.ini written by something else being read again with
the garage kept, all PASS under both. Under VIctory a second run changed the model, let the model die (Wasted, then a
respawn still as the model, alive again within 10 s) and went back to the own character: PASS. The checks that did not
pass were known ones: the cash cheat (the carried cash was already at its $20,000 cap), Copy for bug report (an empty
clipboard, likely the locked session; it passed on 2026-12-11), and under VIctory the saved position, which came back
1.1 m above where it was saved in a car that had just been spawned (the check allows 1 m).

0.9.1 was run in game on 2026-12-13, in a window, on copies of a save. ViceMenu's full self-test passed under VIctory
and under larp (55 PASS, 0 FAIL each). Under VODKA every check that ran passed, but in both runs VODKA's own renderer
lost the GPU before the end, at different steps, with no driver reset in Windows' log. Also under VIctory: Kerosene
0.11.1 beside ViceMenu (its own self test passed 28 of 28; it read `ViceHook.ini`, with the reload key moved to F10,
and came back after a plugin reload); `ZombieMode.asi` and a renamed second copy in the mods folder (ViceHook named the
four functions ZombieMode needs, the copy stayed off with its own log, the running copy warned, and their toasts were
on screen at the first frame); and ViceMenu under the `ViceHook.dll` Kerosene ships (ACDevkit's fork, 0.3.4), where it
loaded and showed its notice instead of the menu. Three things were checked offline only: Kerosene's Hotkeys page
moving ViceHook's keys and ViceMenu's open key showing its notice again (they need real key presses with the game in
front), and a toast waiting while the player is in another window.

GTA VI creates entities through async natives that return a task object. How that was worked out is in
[docs/SPAWNING.md](docs/SPAWNING.md). A model key is the low 64 bits of MurmurHash3 x64_128 (seed 0) of the
lowercase model name; `tools/spawnlist.py` builds the menu's lists from the game's file index with it.

## Native console

Press **`** (the key left of 1, unless [`ViceHook.ini`](#vicehookini) moves it) in game. Type a native's name and its
arguments; the result shows below, and every call and result also goes to `ViceConsole.log`. That leaves a record you
can use to name the 4,700 natives that are still unnamed. While the console is open, keys don't reach the game or
plugins.

```
SET_CLOCK_TIME 12 0 0
GET_ENTITY_COORDS me false          -> $1 = (123.40, -456.70, 21.03)
SET_ENTITY_COORDS me $1 false false false false -1.0
GET_ENTITY_MODEL veh                -> $2 = 0x6B13B6B43F959856   (model keys are 64-bit)
GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD here &0 &1
```

Arguments can be numbers, `true`/`false`, `"text"` (its hash), `me`, `veh` (your vehicle), `here` (your
position), `x y z` for a vector, `$1 $2 ...` for earlier results, and `&0`…`&7` for zeroed buffers, which
are shown after the call (for natives that write through a pointer). Tab completes a name, and the
native's parameter types and confidence show as you type. Also: `find TEXT`, `info NAME`,
`call 0xID cells...` (any id, raw cells), `peek ADDR|$n [bytes]`, `# note`, `help`.
`overlayshot` saves the overlay's next frame (menus, notifications) as `ViceOverlay.png` beside `ViceHook.dll`, also
while the game is not in front (since 0.6.0): a capture of the game window doesn't show the overlay.
`spawn object|vehicle|ped KEY` creates one 3 m in front of you (`KEY` is a 64-bit model key, such as one from
`GET_ENTITY_MODEL veh`). `tasktypes [token]`, `pin` and `unpin` are for the spawning research.
`cash` runs the story cheat `playercash` (since 0.5.0; build 1.0.2.1 only), as ViceMenu's "Add cash" does.

`flow` reads and drives the story flow (since 0.4.0). Build 1.0.2.1 only: on any other build it answers
`flow only knows build 1.0.2.1` and does nothing. Node ids and ports are written `0x%08X`; a NODE is read as hex
with or without `0x`, as the listings print it; the other numbers (N, PORT, KIND, CODE, the `jump` and `arm`
options) are decimal, or hex with `0x`.

- `flow` status, `flow active [N]` and `flow finished [N]` list node ids (300 by default; a cut list ends in
  `(listed N of M: give a larger N)`), `flow node NODE` shows an active node's entry (its object, the object's
  type, its first 8 qwords). Every `flow` command first prints the program and runner it found; when it finds more
  than one runner, it uses the one with the most active nodes.
- `flow post NODE PORT [KIND]` posts a node event to the runner, as a node does when it completes (KIND 0, the
  default, completes the node; PORT is the joaat of an output name, such as `completed` 0x362E5B2F). It applies on
  the runner's next tick. Refused when the node is not active, while a `flow jump` is watched, while the runner is
  paused (below), and when the current script thread doesn't run the story program (try again).
- `flow guid NODE` shows an active content node's content GUID (32 hex digits, file order), its content name hash
  (known for the story chain to chapter 2 only), node type and the codes it takes, its stored result and whether
  it waits for one.
- `flow pass NODE [CODE]` gives an active content node the content result `CODE` (default 0: `completed`, or
  `option1`; 1..4: `option2`..`option5` where the node type has them), as a mission end does: the content's own
  result handler switches the content off, stores the result, adds its tokens and queues the port, and the
  completion listeners run. For the chain nodes it then sends the pass's Discovery bit and stats-bus messages
  (one of them a frame later). It refuses, changing nothing, unless the node is a content node waiting for its
  result, the code is valid for its type, exactly one flow runner is found, no `flow jump` is watched, the flow
  controller is not busy, the runner is not paused and the console runs on the story script thread. Use it only
  while that mission has not been started (an idle offer): a mission in progress pauses the runner, which is
  refused, but beyond that nothing checks this, and on a running mission it switches the content off under the
  mission's script. The port applies on the runner's next tick (check with `flow active`).
- `flow arm NODE [NODE...] [code=N]` gives each node the pass `flow pass NODE N` gives (code 0 by default), on the
  first frame it is active and waiting for its result while the runner ticks, no `flow jump` is watched and the
  controller is idle; until then it waits, and is checked again on every frame. That is the way to pass a mission
  that starts by itself the moment its node comes on: arm it before the pass that leads to it. A node that turns
  out not to take such a pass (not a content node, or a code its type doesn't take) is dropped with the reason.
  `flow arm` lists the armed nodes and `flow arm clear` drops them. The runner found when arming is re-checked
  every frame (no heap scan): arm again after loading a save.
- The runner is paused (runner object +0x20 = 0) while the game holds it. In the live tests of 2026-12-02 that was
  for as long as a mission was in progress, also one that started by itself the moment its node came on; `pass`
  and `post` then answer `the runner is paused (a mission is probably in progress)`. Such a mission has to be
  passed before it starts. `flow start` would force the runner on under the running mission (the game then
  stopped autosaving): don't.
- Tested in game on 2026-12-02: `flow pass NODE 0` on the story chain's content nodes from Lab Fees up to and
  including `mtl_wake` (the first chapter 2 mission), with `flow post NODE 0xAA19692E` (the joaat of `received`)
  for texts the game did not deliver, took a Lab Fees save to the start of chapter 2; the game autosaved that
  state and loaded it again. The flow's timers only run once the player has control after a load (a key press
  ends the load-in camera).
- Tested in game on 2026-12-10 (0.4.0): under VIctory, from the 'Recalibration' autosave, `flow arm 9FD70CAD
  553AED00 A03CE927` then `flow pass 0xC86B8CD3` (Tourist Trap): the three missions that start by themselves (Home
  Sweet Home, Discharge Time, `mtl_wake`) were each passed on the frame they came on, none started, and the game
  autosaved the chapter 2 entry 4.7 minutes after the first pass. `flow jump 33EE17F7` then reached Girls' Trip in
  192 frames (the flow running again, its content on offer). Under larp: `flow`, `flow ctl` and `flow arm` on an
  offered mission.
- `flow jump` and the save after it (2026-12-10, 0.5.0 build, from the chapter 2 autosave to Girls' Trip): the game's
  autosave queued with `_QUEUE_SAVEGAME_OPERATION 0` afterwards loaded again cleanly. Compared with the [save editor](https://projects.ethanaldrich.net/gta6-save-editor/)'s
  offline skip to the same node, it has the same story %, completions and Discovery bits, but it also dropped 22
  older finished flow ids, reset 22 per-mission stat rows (`6c7628d0`) to 0, and the carried cash was $0 (it may be the story step the
  jump lands on that takes it). The editor's
  offline skip keeps all of those, so it stays the way to skip the story.
- If a script call made by `flow` faults or does not return, or the VM allocator faults, every later `flow` script
  call is refused until the game is restarted: the game's script thread is left mid-call and can't be repaired
  from outside.
- `flow ctl` shows the flow controller (busy byte, IsRunning, current context); `flow stop` and `flow start`
  stop and start the flow. Neither is refused while the runner is paused or a jump is watched.
- Tried in game on 2026-12-13 under VODKA (larp), from a plugin through `flowRun`: `flow stop` then `flow start`,
  several times in one run. IsRunning read false after each stop and true after each start; while the flow was
  stopped the missions stayed on the map and could still be started.
- `flow jump NODE [NODE...] [flags=30] [restart=1] [timeout=18000]` stops the flow and runs the game's own flow
  jump to those nodes. It runs over many frames; the outcome is printed when the controller is no longer busy
  (or after `timeout` frames); every 600 frames while it runs, a line shows what the job waits on (the
  applier's RequiresUpdate and the content service's lookup queue). A jump that ends with the flow stopped gets
  `StartFlow` when it ended at once or ran with restart=1. It refuses (and calls `StartFlow`) if a garbage
  collection runs while it builds the target set. It runs only on the story script thread, and is refused when
  the content store is not loaded (the job would stall), while an earlier jump is still watched, and while the
  controller is busy. Keep the game unpaused while it runs (its ticker most likely skips a paused game). Back up
  your saves first and jump from free roam, not during an active mission: jumping triggers real `SARC0015` autosaves
  of the jumped chapter state, and jumping mid-mission does not cleanly tear down the running mission script
  (verified live under VODKA 0.6.1, issue #20).

For scripted tests, put console lines in `ViceConsole.run` beside `ViceHook.dll`: they run each time the
file changes, even with the console closed, and `wait MS` pauses between them. The output goes to
`ViceConsole.log`.

## Native call tracer

From the console:

- `trace NAME`, `trace PREFIX*` or `trace 0xID` logs the game scripts' own calls to those natives to
  `ViceTrace.log`: each distinct call with its decoded arguments, its result and the calling script thread.
  For a pointer argument (`Any`) the line ends with the 4 cells it points to after the call (`*arg1 = ...`: a
  message a native filled in; newer than 0.9.1), and those cells, not the buffer's address, are what makes the call
  distinct. Calls from ViceHook and plugins are left out.
- `trace count 10` counts calls to every native for 10 seconds. Doing something in game during the
  count (opening a door, starting a car) shows which natives it uses.
- `trace find V1 V2 ...` (since 0.4.0; values are decimal or hex with `0x`) hooks every native
  and logs to `ViceTrace.log` each game script call that has one of these values in the low 32 bits of an
  argument or of the result, or in the u32 an argument points to after the call: each distinct argument list
  once per native, at most 6,000 lines. `@FILE` reads whitespace-separated values from a file beside
  `ViceHook.dll`. It replaces a running trace.
- `untrace` stops tracing.

This is the quickest way to work out what an unnamed native does.

## Lua mods

Since 0.9.0, ViceMenu runs Lua 5.4 mods: each mod is a folder `scripts\<mod>\` beside `ViceMenu.asi`, with a
`main.lua`.

- **Menu:** **ViceMenu > Lua mods** lists them and opens their pages. **Reload Lua mods** loads them all again
  without restarting the game. Give it a hotkey, like any item.
- **What a mod can do:**
  - call natives by their name in natives.h;
  - add pages and items;
  - bind hotkeys;
  - run code each frame;
  - keep files in its own folder;
  - spawn and look up models, and change the player's model (since 0.9.1);
  - read and put vehicle parts.
- **The sandbox:** a mod has no file access outside its folder, no `os.execute` and no `require`.
- **Errors:** a mod that fails is turned off alone, with its file and line in `ViceHook.log`.
- **The full API:** [docs/lua-api.md](docs/lua-api.md) (`lua-api.md` at the root of the release zip).

Install a mod with the installer, `install.bat -Mod <mod.zip>`, or unzip it into the mods folder: the zip has the
`scripts\<mod>\` folders. To write one, start from [template-lua/](template-lua/) (on GitHub as the template repo
[vicehook-lua-template](https://github.com/0x000NULL/vicehook-lua-template)), which comes with its own offline
tests against a stand-in game. [examples/garage/](examples/garage/) is a complete mod: saved vehicles with every part
they have (paint, rims, neon, body and trim, read from the game), a favourite on F11, and "Keep my last car".
[examples/position-recorder/](examples/position-recorder/) is a small one: it records your position on foot to a
tab-separated file, with `on_frame` and `write_file`.

## Hot reload

**Insert** (unless [`ViceHook.ini`](#vicehookini) moves it), or `reload` in the console, unloads every plugin and
loads them again. Plugins load from copies in `%TEMP%\ViceHook`, so you can rebuild an `.asi` straight into the mods
folder while the game runs, then press the reload key. `GetModuleFileName` still gives a plugin its path in the mods
folder. A plugin that starts its own threads must stop them in `DLL_PROCESS_DETACH`.
What it changed in the game it can put back in a handler given to `unloadHandlerRegister()`: it runs on the script
thread, where natives work, just before the reload unloads the plugin (not when the game exits).
A plugin can ask for the same reload with `pluginsReload()` (a mod manager that switched a plugin on or off), and
list the plugins of the last load, with the ones that failed and why, through `getPluginCount()` and `getPluginInfo()`.

## ViceHook.ini

`ViceHook.ini` beside `ViceHook.dll` (optional; since 0.9.1) moves ViceHook's own two keys and turns on its timings:

```ini
; ViceHook.ini, beside ViceHook.dll
[keys]
console_key=`
reload_key=Insert
[debug]
perf_log=1
```

`console_key` opens the native console and `reload_key` reloads the plugins. The keys above are the defaults, which
hold without the file or the line. A key is a name such as `` ` ``, `Insert`, `Home`, `Page Up`, `F12`, `Num 5` or
`Num *`, a virtual-key code such as `0x2D`, or `none` (or `0`) for no key; not a mouse or pad button. Pick keys you
never type: both are taken from the console and from every plugin, and each press of the reload key reloads every
plugin. A key ViceHook doesn't know keeps the default (`ViceHook.log` says so), and a key named on both lines stays
the console's. A comment is a whole line starting with `;`. Save the file as plain text: Windows reads a UTF-8 BOM
(which Windows PowerShell's `-Encoding UTF8` writes) as part of the first line, which hides the section there unless a
comment line comes first, as above; `ViceHook.log` warns about a BOM. `perf_log=1` writes the game thread's timings to
`ViceHook.log` every 10 s: keys and pads, plugins, and the end of the frame. ViceHook reads the file at start. A
plugin can move a key while the game runs (`setHookKey`; Kerosene's Settings > Hotkeys > Reload Plugins does, as
OptiScaler's overlay is on Insert too), and the new key is written into the file (the 0 key as `0x30`). Kerosene's
own ViceHook build reads the same file, so keys set there carry over.

## Writing plugins

For most mods a Lua mod is enough, and needs no compiler: see "Lua mods" above. A C++ plugin is for what Lua can't
reach (the overlay, raw engine access, your own threads).

The SDK is `sdk/inc` plus `ViceHook.lib` (both in the release zip under `SDK/`).

To start a plugin, copy [template/](template/) (on GitHub as the template repo
[vicehook-plugin-template](https://github.com/0x000NULL/vicehook-plugin-template)): a CMake project that builds `MyPlugin.asi` with its own copy of
the SDK, and opens a one-item menu on F12 ("Heal me"). ViceMenu has no menu API for C++ plugins, so the template draws
its own. [examples/phone-app/](examples/phone-app/) is an app of a plugin's own on the in-game phone: a plugin that adds
the tile with `phoneAppAdd`, and a script that makes the UI mod for its name and screen from your own game files.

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

Build it as a DLL named `*.asi`, x64, linked against `ViceHook.lib`.
Since 0.9.1 ViceHook also calls a plugin's exported `void ViceHookOnLoad()` (`extern "C"`), if it has one, right
after loading it: for work `DllMain` must not do, such as starting a process. No natives in it; `main.h` says on which
thread it runs.

| Export | |
|---|---|
| `scriptRegister(module, main)` / `scriptUnregister(module)` | a script's main runs as a fiber on the game's script update thread |
| `scriptWait(ms)` / `WAIT(ms)` | give the frame back; resume after `ms` (0 = next frame) |
| `nativeInit(id)`, `nativePush64(cell)`, `nativeCall()` | call a native by its 64-bit id; `natives.h` wraps all 6,829 |
| `nativeExists(id)` | whether the id was found in the running game |
| `keyboardHandlerRegister(h)` / `Unregister` | key transitions while the game has focus (Script Hook V's signature); pad buttons (also while the game is in plain view behind another program) (XInput, and SDL 3 under larp) arrive as `VK_GAMEPAD_*` |
| `flowRun(line, out, cap)` | the console's `flow` command (`line` is what follows `flow`); output lines in `out`; 1 when none is an error; build 1.0.2.1, script thread only; since 0.6.0 |
| `getFlowState(&flow)`, `setFlowRunning(run)`, `getFlowActiveNodes(out, cap)` | the story flow without reading `flowRun`'s text: IsRunning, whether the runner ticks (it doesn't while a mission is in progress), whether a jump is busy, the active nodes' count and ids (-1 when it can't tell); StopFlow / StartFlow, refused while a jump runs and, for a start, while the runner doesn't tick unless `setFlowRunning` itself stopped the flow; each call searches the script heaps, so not every frame; build 1.0.2.1, script thread only; newer than 0.9.1 |
| `getPadState(&pad)` | every pad merged (XInput, and the layer's SDL 3 gamepads under larp): buttons, sticks, triggers, in `XINPUT_GAMEPAD`'s layout; script thread only; since 0.6.0 |
| `blockGameInput(VH_BLOCK_KEYBOARD \| VH_BLOCK_PAD_NAV)` | keep keys, or the pad's d-pad, A and B, from the game this frame (call it every frame) |
| `blockGameKey(vk)` | keep one key from the game this frame, the others still reach it (call it every frame); since 0.7.0 |
| `keyToText(vk, buf, n)` | the UTF-8 text a key press types with the Shift, Ctrl and Alt keys held now (what the console inserts), 0 for a key that types nothing; any thread; newer than 0.9.1 |
| `getNativeCount()`, `getLayerName(buf, n)`, `getLogPath(buf, n)`, `getPatterns(buf, n)` | for a bug report: natives bound, the layer found, `ViceHook.log`'s path, which engine patterns resolved; since 0.7.0 |
| `pluginsReload()`, `getPluginCount()`, `getPluginInfo(i, buf, n, &error)` | reload every plugin as Insert does (any thread; the caller is reloaded too); the `.asi` files of the last load, each with 0 or the Windows error that stopped it; since 0.9.0 |
| `drawRect`, `drawText` | the 2D overlay: coordinates 0..1 of the window, colours `0xRRGGBBAA`; draw every frame |
| `getTextWidth(text, size)` | how wide `drawText` draws that text at that size, as a fraction of the window's width (0 until the game window is found); it changes with the window's size; any thread; newer than 0.9.1 |
| `createTexture(path)`, `drawImage(id, x, y, w, h, opacity)` | PNG/JPEG/BMP images on the overlay; `h <= 0` keeps the aspect ratio |
| `showNotification(text)` | a message in the corner for a few seconds |
| `spawnObject(key, pos, &out)`, `spawnVehicle(key, pos, heading, &out)`, `spawnPed(key, pos, heading, &out)` | create an object, vehicle or ped from a 64-bit model key; waits a few frames, so call it from a script fiber |
| `mapMarkerAdd(pos, style)`, `mapMarkerAddForEntity(entity, style)`, `mapMarkerMove(id, pos)`, `mapMarkerRemove(id)`, `mapMarkerName(id, label)` | a marker of the plugin's own on the map and the minimap, at a position or following an entity (ViceHook moves it every frame); returns the game's marker id, 0 when the game made none. `style` picks the look: `VH_MARKER_WAYPOINT` (a pin, also 0), `VH_MARKER_FRIENDLY` (a blue dot), `VH_MARKER_OBJECTIVE` (a pink dot), `VH_MARKER_SAFEHOUSE`, or the joaat of another blip style name, which may draw nothing. `mapMarkerName` gives one the text of a text label as its name on the map (`label` is the joaat of the label's key). A plugin reload removes them. Script thread only; newer than 0.9.1 (look them up with `GetProcAddress`) |
| `giveWeapon(ped, key)` | give one weapon (key = joaat of the `WEAPONSPEC_*` name), as the game's weapon cheats do; waits a few frames, script fiber only; since 0.6.0 |
| `unloadHandlerRegister(module, handler)` | `handler` runs on the script thread, where natives work, just before a reload unloads the plugin: it must return within the frame (`scriptWait` returns at once in it); not run when the game exits; newer than 0.9.1 |
| `getVehicleParts(vehicle, out, cap)`, `addVehiclePart(vehicle, part)`, `removeVehiclePart(vehicle, part)` | the parts a vehicle has now (32-bit ids of the game's part catalogue: paint, rims, neon, body and performance parts; -1 when it can't tell), and put one on or take one off, the ones the game's add and remove natives refuse too; a change shows a frame later; script thread only; since 0.9.0 |
| `holdGameSaves(ms)`, `dropHeldSaves(bits)`, `autosaveRunning()` | keep the game's own saves waiting for `ms` more milliseconds (the free-roam autosave and `_QUEUE_SAVEGAME_OPERATION` ops 0 and 1, not a pause-menu save; call it every frame); a save asked for meanwhile is made once the hold ends, unless dropped; whether the autosave is queued or being written (-1 when it can't tell). ViceMenu holds while its Change model is in use, so don't hold then; script thread only; since 0.9.1 |
| `nativeWatch(id, watcher)` | `watcher` is called after each call a game script makes to that native, with its arguments and result, on the game thread that made the call (several at once, beside the plugin's own script): it must return at once and call no natives; one that faults is dropped. What the tracer logs, for a plugin (newer than 0.9.1) |
| `phoneAppAdd(id, icon)`, `phoneAppRemove(id)`, `phoneAppShown(id)` | a tile of the plugin's own on the in-game phone's home screen, after the game's (up to six; `icon` is the name64 of a tiled texture's name), and how many times it has been put there. The game gives the tile focus and reports `id` in `ITEM_FOCUSED`, but names and opens only its own apps: the name and the screen behind the tile come from a UI mod (layout files loaded by vicerpf's mod loader), as [examples/phone-app/](examples/phone-app/) shows. Nothing is added when the game's app list is not as expected (`ViceHook.log` says so once; `phoneAppShown` stays 0); newer than 0.9.1 |
| `addStoryCash()` | run the story cheat `playercash` (since 0.5.0; build 1.0.2.1); from a script fiber |
| `getGameVersion()`, `getHookVersion()`, `getGameBase()`, `logLine()` | |
| `getGameBuildName(buf, n)`, `gameStoryKnown()` | the game build's name, such as `Xbox Series 1.0.2.1` (empty for a build ViceHook doesn't know), and whether ViceHook knows this build's story programs (the flow commands, story cash); since 0.9.1 |
| `getHookBuild(buf, n)` | this build: `0.9.1 release 1a2b3c4` when `tools/release.ps1` built it (any other build says `dev`), with the commit it was built from; only the SHA-256 on the release page proves a file official; since 0.9.1 |
| `getHookKey(which)`, `setHookKey(which, vk)` | ViceHook's own keys, `VH_KEY_CONSOLE` (`` ` `` by default) and `VH_KEY_RELOAD` (Insert by default): the virtual-key code (0: none; -1 for another `which`), and move one (0: no key; not a mouse or pad button, nor the other one's key), written into [`ViceHook.ini`](#vicehookini); `setHookKey` from the script thread; since 0.9.1 |
| `requestPluginReload()` | the same as `pluginsReload()`, under the name Kerosene's ViceHook build gave it; since 0.9.1 |
| `setPerfLog(on)` | the game thread's timings in `ViceHook.log` every 10 s, as `perf_log=1` in `ViceHook.ini` does; since 0.9.1 |
| `gameInView()` | TRUE while the game is in front (keys reach keyboard handlers only then), or in plain view behind another program (pad buttons still reach them); since 0.9.1, plain view since the next version |

### How the GTA VI script VM differs from GTA V

- Natives have no name hashes. Each native's handler carries its own 64-bit id, which it
  writes out when called with a negative argument count. ViceHook reads those ids from the
  game's code at start and binds natives by id, so no addresses are hard-coded: 6,820 of the
  6,829 known ids bind on 1.0.2.1.
- Arguments and results are 8-byte cells. An entity is a 16-byte reference (two cells, `Entity`
  in `types.h`), not an int handle. A `Vector3` is two cells (x and y in one, z in the next).
- Headings are radians. Model keys are 64-bit.
- `SET_PLAYER_MODEL` does nothing in build 1.0.2.1: it only queues a request in a ring no code reads, and no game
  script calls it. The game's own switch between the leads uses `CHANGE_PLAYER_PED` (`_0x0AB768C90340657C`, called
  as `(GET_PLAYER_INDEX(), ped, FALSE, TRUE, FALSE)`), so ViceMenu's Change model spawns a ped of the model and
  switches the player into it the same way ([docs/research/player-model.md](docs/research/player-model.md)).
- There is no global array; shared script state lives in module statics.
- There are no script drawing natives (the UI is data-bound), hence ViceHook's own overlay: a
  click-through layered window over the game, drawn with Direct2D. VIctory runs borderless, so
  it shows; it is hidden while nothing is drawn. Where Direct2D has no DC target (Wine; a DXVK `dxgi.dll` without
  `DXGID3D10CreateDevice`), the same picture is painted in software, text with GDI (since 0.6.0, from Woovie's
  PR #8, tested by them under Wine). The window has no owner (an owned one made the game greyed out as "not
  responding"), covers the game's window in front in physical pixels on any monitor, stays on the game while another
  program is in front but nothing of it covers the game (Discord on a second monitor), is kept out of Lossless
  Scaling's and Magpie's capture and drawn over their scaled picture, and repaints only the part that changed;
  `ViceHook.log` says where it went, and why while a menu is drawn but not shown (from ACDevkit's Kerosene build). An
  empty `overlay-legacy-dpi.txt` beside `ViceHook.dll` turns the per-monitor DPI handling off, if the menu lands in the
  wrong place.

Names in `natives.h` come from the GTA VI NativeDB (see [NOTICE.md](NOTICE.md)). Each wrapper
carries the entry's confidence: `verified-*` names are checked in game, `corroborated` ones
match the code layout, `guide` names are unchecked. Argument meanings marked `Any` are unknown.

## Shipping ViceHook with your mod

ViceHook is MIT, so a mod may ship it. A mods folder holds one `ViceHook.dll` that every plugin in it uses, so how a
mod ships it decides whether the other mods there keep working. Lua mods need none of this: they ship only their
`scripts\<mod>\` folder.

- **Best: don't ship it.** Say which ViceHook your mod needs ("ViceHook 0.9.0 or newer") and link the
  [releases page](https://github.com/0x000NULL/vicehook/releases): its `install.bat` finds the usual mods folders
  (see Install).
- **If you ship it:** the official `bin\ViceHook.dll` from a release you pin, unchanged and under that name. Check the
  zip against its `.sha256` and take the DLL from it (since 0.9.1 each release page also gives the SHA-256 of
  `bin\ViceHook.dll` itself). Put `LICENSE` and `NOTICE.md` beside it: MIT's one condition is
  that the licence goes with every copy, and `NOTICE.md` carries what MinHook's BSD licence and the NativeDB's CC BY
  4.0 ask for. Until 0.9.1 the `NOTICE.md` in the release zips lacks MinHook's licence text: take `NOTICE.md` from
  this repository, or ship MinHook's `LICENSE.txt` too.
- **One copy,** in the layer's mods folder, named `ViceHook.dll`. A renamed copy, or one in `bin\` or beside the
  game's `.exe`, can load as well, and plugins use the first module loaded as `ViceHook.dll`. Since 0.9.1 any other
  copy of 0.9.1 or newer stays off, and the plugins beside it don't load (both logs name them); a 0.9.1 that runs warns
  about any other copy. An older build or another project's build still runs in full, and plugins can then run twice.
  When such a build loaded first, the 0.9.1 copy is the one that stays off, and both logs say to remove or move the
  first (and to rename the 0.9.1 copy if it has another name, or, with `ZombieMode.asi` beside the first, that it
  needs that one). To count the ViceHooks that run, leave out the off ones: a module that exports `getHookBuild` and
  isn't the one `GetModuleHandleW(L"ViceHook.dll")` returns.
- **Your installer:** read the `ViceHook.dll` already there; don't load it (its `DllMain` starts ViceHook and empties
  the `ViceHook.log` beside it). Hash it and compare with the SHA-256 of `bin\ViceHook.dll` in the official zips
  (`installer/install.ps1` lists every one, and each release page since 0.9.1 gives its own). An official release at
  least as new as yours: keep it. An older official one: replace it. An unknown hash is another mod's build or not
  ViceHook at all: leave it and tell the player, or ask first and keep a backup. On uninstall, leave `ViceHook.dll`:
  other mods use it. Since 0.9.1, ViceHook's own `install.bat` reads and hashes it this way. As the player's own
  ViceHook install, it then keeps a ViceHook that reports a newer version, leaves a file that isn't ViceHook, and
  replaces another project's build only after copying it to `ViceHook-backup`, naming the mod that probably put it
  there (see Install). ViceMenu says in game when the `ViceHook.dll` beside it can't run it, so a copy your installer
  put over a newer one shows at once.
- **A modified build:** keep `getHookVersion` at the release you started from (a number ViceHook never released, such
  as 0.3.4, sends bug reports to the wrong place), and put your project's name in the first line of `ViceHook.log`,
  for example `ViceHook 0.9.0 (Kerosene build) in …`. From 0.9.1 on, put it beside the build, as in
  `ViceHook 0.9.1 (Kerosene build, dev 1a2b3c4) in …`, and leave it a dev build: don't configure with
  `-DVICEHOOK_RELEASE=ON` or run `tools/release.ps1` as it is. Say in your README that it replaces ViceHook's DLL.
  Better still, send the change here: [Credits](#credits) lists what came in that way.
- **Your plugin:** say which ViceHook it needs, from the "Since" notes in `main.h` (0.7.0 and 0.8.0 were never
  released on their own: they shipped in 0.9.0). Look up anything newer with
  `GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "name")`, so the plugin still loads under older builds and other
  projects' builds. A function it imports directly that the `ViceHook.dll` lacks stops it loading (Windows error 127):
  since 0.9.1 ViceHook then names the missing functions in `ViceHook.log`, and says on screen that it didn't load.
  Don't use `getHookVersion()` to tell what exists: other projects' builds report their own numbers. If you use
  `natives.h`, ship the template's `NOTICE.md` too: it credits the GTA VI NativeDB (CC BY 4.0).
- **Tag your repository `vicehook`** on GitHub to be listed on
  [github.com/topics/vicehook](https://github.com/topics/vicehook).

## Building

Visual Studio 2022 (MSVC, x64), CMake 3.21+ and Python 3 (since 0.9.0: the build makes the natives page). MinHook
and Lua 5.4.7 (source, from lua.org, checked by its SHA-256) are fetched at configure time.

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
cmake --install build --config Release --prefix dist
```

Offline tests, no game needed:

- `build\Release\selftest.exe [path to game_scarlett_master.exe]` tests the console's argument parser and the
  tracer's hook on a stand-in handler. Given the exe, it also checks the native scan against your dump and the
  natives, code and VM offsets `flow` relies on, and that each engine pattern (`src/patterns.cpp`) matches exactly
  once, at the address build 1.0.2.1 used (it only maps the file; no game code runs).
- `build\Release\reloadtest.exe build\Release\testplugin.asi` tests plugin loading from copies, the paths
  plugins see, and hot reload.
- `build\Release\overlaytest.exe <image> out.png` renders rectangles, text, images and notifications
  through the overlay's paint code into a PNG, and checks that repainting only the part that changed gives the same
  pixels as a whole repaint, for changes a menu makes.
- `build\Release\dirtytest.exe` checks the overlay's changed-part logic (`src/overlay_dirty.h`) on random draw
  lists against whole repaints.
- `build\Release\settingstest.exe` tests ViceMenu's ini reading and writing, key names and search matching.
- `build\Release\luatest.exe` tests Lua mods without the game: loading, reloading, a failing mod turned off alone,
  and the sandbox. `build\Release\lua.exe tools/test.lua` (run in `template-lua/` and `examples/garage/`) runs those
  mods' own tests.
- `powershell -NoProfile -ExecutionPolicy Bypass -File tests\installtest.ps1 build\Release` runs the installer as
  `install.bat` does (Windows PowerShell 5.1) against made-up mods folders, with stand-ins for other projects'
  `ViceHook.dll`.
- `build\Release\oldhost.exe` runs ViceMenu under a stand-in for ViceHook 0.2.0: it loads, logs what that DLL lacks,
  shows its notice instead of the menu, and leaves `ViceMenu.ini` alone. Under a DLL that isn't ViceHook, and with no
  `ViceHook.dll` at all, ViceMenu refuses to load, and nothing crashes. Last, the `ViceHook.dll` built here, loaded
  after the stand-in, stays off and says to remove or move the older one; a renamed copy says to rename it as well.
- `python tools/langcheck.py` checks that the zh-CN table has every menu text, with the same format specifiers.

CI (GitHub Actions, `.github/workflows/build.yml`) builds and runs all of these on every push and pull request, and
builds `template/`. `pwsh tools/release.ps1 X.Y.Z` builds, tests and packs a release. Each run also checks that every
older release zip in the repository's root has its two `bin` files' SHA-256 in `installer/install.ps1`'s table, that
the templates' copies match ViceHook's (`template/SDK/inc` and `sdk/inc`; `template/SDK/LICENSE-nativedb` and
`data/LICENSE-nativedb`; `natives.lua` and `fake-game.lua` in `template-lua/` and `examples/garage/`), that
`template/SDK/lib/ViceHook.lib` has every export of `main.h`, builds `template/`, and runs the Lua template's and
Garage's tests. `-Publish` also tags it, makes the GitHub release and pushes each template to its template repo as one
commit, "From ViceHook X.Y.Z" (the repos are made on first use). The originals live here: change the templates in
ViceHook, never in their repos. [CONTRIBUTING.md](CONTRIBUTING.md) has what a pull request needs.

`python tools/gen_natives.py` regenerates `sdk/inc/natives.h` and `src/native_table.inc` from `data/`.
`python tools/storylist.py STORYFLOW.json` regenerates `menu/storylist.h` from the save editor's story data.
`python tools/landmarks.py ZDATB MISSIONS.tsv SCRIPTS.md` regenerates `menu/landmarks.h` and `python tools/perflist.py
VEHPARTS.json` regenerates `menu/perflist.h` (each script says where its inputs come from). `python tools/luanatives.py`
regenerates `menu/luanatives.h` and the `natives.lua` lists the Lua template and Garage carry, from `sdk/inc/natives.h`.
`python tools/nativedb_page.py [OUT]` builds the site's [natives page](https://projects.ethanaldrich.net/vicehook/natives.html)
from `data/natives-1794606036.json`; the build runs it (the `nativedb_page` target writes `build/natives.html`, again
whenever the data or the script changes).

A file named `ViceMenu.selftest` beside `ViceMenu.asi` makes the menu check itself once you're
in the world: it first drives the Garage Lua mod's own menu items (with `garage` in the file, only those; with `model`, only Change model and what dying as the
other model does; with `phone`, only a tile of `phoneAppAdd` on the phone, which it opens itself; with
`marker`, only the map markers of `mapMarkerAdd`, which stay 20 s to look at), then reads
and writes the clock and position back, heals, teleports toward a point 300 m away,
spawns a prop, a ped and a vehicle, paints the vehicle, writes and reads `ViceMenu.ini`, searches, saves the vehicle
to the garage and spawns it again, gives a weapon and then every pistol, asks the story flow for its status, saves a
position and goes back to it, teleports to a landmark, moves and turns a prop, saves it as a set, deletes it and loads
the set back, adds a performance part, sets a menu key and a hotkey, asks the update question, reads About, checks
that a press made while an action runs doesn't run it again, reads ViceMenu.ini again after something else changed
it (the garage kept), changes the player's model and back, opens
the menu for a minute while it changes the paint and rims every 8 s, and logs
PASS/FAIL lines to `ViceHook.log`.

## How it works

1. VIctory loads `ViceHook.dll` from its `mods` folder before the game starts.
2. ViceHook waits for the layer to map the game (the largest module whose debug record names
   `game_scarlett_master.pdb`, or that is named `victory-image-*` / `darner-image-*` / `larp-image-*`), then scans its
   exception table for native handlers and reads each one's id. The game's TLS slot (the layer redirects the game's
   `gs:[0x58]` loads to it) is found the same way it is used, not assumed: it differs between runs.
3. It detours the handler of `PLAYER_PED_ID`, which nearly every game script calls every frame
   (about 100,000 call sites in 722 programs), and once per game frame (`GET_FRAME_COUNT`
   changes) ticks the plugin scripts there: on the game's update path, with a game script thread
   current. A tick polls the keyboard, switches to each script fiber whose wait is over, and
   publishes the frame's draw list to the overlay. Ticks always happen inside the same game
   script thread (the one calling on most frames, re-elected if it ends), because many ped and
   entity flags are owned by the script thread that set them: one set under another thread
   could not be cleared.
4. It loads every `.asi` beside it (from copies in `%TEMP%\ViceHook`, for hot reload). Each one
   registers its scripts from `DllMain`.

Every native call is guarded: a fault is caught, logged once per native, and returns zeros. A native that faults
3 plugin calls in a row is not called again until the game restarts (it returns zeros at once, and the log says
so): each fault leaves the game mid-call, and hundreds of them end the game (issue #9). Console calls are exempt.

## Credits

- ACDevkit: darner support (#3); reading larp's SDL 3 pads and `getPadState` (#6, brought in for 0.6.0);
  `getHookKey`, `setHookKey`, `requestPluginReload`, `setPerfLog` and the `ViceHook.ini` format, ported from
  Kerosene's ViceHook build for 0.9.1.
- Cosatal (Leonida Undead): the name and timing of `ViceHookOnLoad` (ssyst3mfr/leonida-undead#4, 0.9.1).
- Woovie: drawing in software where Direct2D has no DC target, for Wine (#8, brought in for 0.6.0).
- Geckomacabre: the money, vehicle looks and movement research notes (#10).
- YorangSama: the first zh-CN translation (#2), continued in vicehook-zh.
- sdelectron: the waypoint crash report under larp (#9).

## Licence

MIT for ViceHook's code ([LICENSE](LICENSE)). The native database and `natives.h` are CC BY
4.0. See [NOTICE.md](NOTICE.md). Not affiliated with Rockstar Games, Take-Two, VIctory or
Script Hook V.
