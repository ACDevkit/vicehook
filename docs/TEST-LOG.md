# What was run in game

This is the record of what was run in the game for each version, and what wasn't. It's kept as it was written at
the time. The self-test it mentions is described in [BUILDING.md](BUILDING.md#vicemenus-self-test).

## 0.2.0 to 0.5.0

The menu as 0.2.0 had it (the toggles and actions of Player, Weapons, Vehicle, Teleport, Time, Weather, World and
Misc) was tried in game on 2026-11-30, as were the console, tracer, hot reload and notifications; what later
versions added was tried as the sections below say.
ViceMenu's self-test (an empty `ViceMenu.selftest` file beside it) passed under larp on 2026-12-10, waypoint teleport
included: there the ground check faults while the area loads, and the cutoff for a native that faults 3 calls in a row stops it.
Spawning was tried in game on 2026-12-01: objects and vehicles through `spawnObject`/`spawnVehicle` and the
console, and peds with the same calls `spawnPed` makes, from a test plugin. Spawn, Looks and cash (0.5.0) were tried
in game under VIctory on 2026-12-10: the self-test spawned a prop, a ped and a banshee from the lists, the banshee's
paint changed with each Looks option (orange, green, blue), and the cash cheat took the carried cash from $146 to
$20,000. Under larp the same self-test passed in full (cash $5,919 to $20,000, the paint changing too).

## 0.5.1

0.5.1 (2026-12-10) only adds those paint names: built and checked with `selftest.exe` against the exe, not run in
game. The names come from the game's vehicle_metadata (premix, paint, albedo palette; colour keys are joaat of the
name), found by the [save editor](https://projects.ethanaldrich.net/gta6-save-editor/)'s research; two are whole strings of the game's English text, seven were matched by
hash with a colour family and shade that agree.

## 0.6.0

0.6.0 was run in game on 2026-12-10 under VIctory and under larp dd35cab, with ViceMenu's self-test: settings
written and read back (and restored after a restart), search, favourites' and the garage's pages, the garage spawning a
saved, painted banshee, giving one weapon (the Duke 1922, `HAS_PED_GOT_WEAPON` true and in the HUD), the story flow's
status, the zh-CN pages, and the waypoint teleport landing on the ground (under larp in 0.15 s with no native fault,
where 0.3.2 crashed: issue #9; under VIctory a point the old 800 m wait never loaded now lands). The cheat weapon sets
gave no RPG or grenade in that test, and their names are in no game file, so 0.6.1 gives whole categories through
`giveWeapon` instead. SDL pads and Wine drawing were not run here (the contributors who sent them tested them: [INSTALL.md](INSTALL.md#other-layers)).

## 0.6.1

0.6.1 (rims, weapon categories) was run in game on 2026-12-11 under VIctory and under larp dd35cab: the self-test gave
all 8 pistols, and with the console's `call`, three rims put on a spawned banshee each showed as their name says
(Flower Donk Rims a flower-shaped dish, Mil-Spec Off-Road Rims a bolted steel wheel, Davis Straight Wire Rims a wire
wheel). The rims are
the 586 recipes of the wheel data's `rims` slot (`wheels.zmt`, slot joaat `5fbd8e4d`); 475 of them are the part of a
shop item, and the item's name is the option's name (the same link that names the window tints). Which vehicles take
which rims was not checked.

## 0.7.0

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

## 0.8.0

0.8.0 was run in game on 2026-12-11 under VIctory and under larp dd35cab, starting from a 0.7 `ViceMenu.ini` with a
`[positions]` slot. ViceMenu's self-test passed in full under VIctory (under larp all but the cash cheat, whose
carried cash was already at its $20,000 cap): the 0.7 slot read as "Position 1"; a position saved by name, gone back
to, and in the ini; a teleport to a landmark landing on its ground; a spawned prop moved up 1 m and turned 15 degrees,
saved as a set, deleted (through `DELETE_ENTITY`: `DOES_ENTITY_EXIST` false after) and loaded back at the
same place and turn; an engine part added to a car without a fault. All 6 engine patterns resolved under both. What
the performance parts change in the car, and typing a name with real key presses, were not tried.

## 0.9.0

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

## 0.9.1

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

## 0.10.0

0.10.0's code was run in game on 2026-12-15, in a window, on copies of a save, as a dev build of main: ViceMenu's full
self-test passed under VIctory and under larp (59 PASS, 0 FAIL each), with ACDevkit's overlay (it stayed hidden while
another program covered the game). The new `phone` part (a tile on the phone, opened, focused, selected, removed)
passed under VIctory, and the new `marker` part (markers placed, moved, following a ped that moved 30 m, named,
removed) under both, 6 of 6 each. Not tried by us: a second monitor, a scaling other than 100%, Lossless Scaling or
Magpie.

## 0.11.0

0.11.0 was run in game on 2026-12-16, in a window, on copies of a save. The full self-test passed under VIctory on
the release commit's code (59 PASS, 0 FAIL). The files of the release draft, built and attested by the release
workflow, then passed the full self-test under larp (59 of 59) and the new `draw` part under VIctory and larp (6 of 6
each: `drawTextFont` in six fonts, `drawPoly`, `drawLine`, a mask, `drawImageAdd`, `preloadTextures` and
`releaseTexture`). The evidence is in [compat/](compat/), the files dated 20261216.

The loader was run under GIMZZY's build and under Nerr with its mods option off. Each time it loaded `ViceHook.dll`
from the mods folder, which found the game, bound its natives and loaded ViceMenu. No full self-test ran there:
GIMZZY's build ran out of memory in its own shader compiler on this PC, also with no ViceHook at all, and Nerr reached
its menu only after the scripted presses that start the save had run out. `loadertest` checks the loader offline.
