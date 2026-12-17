# ViceMenu

ViceMenu is the mod menu that comes with ViceHook. F4 opens it.

| Keyboard | Without a numpad (since 0.7.0) | Xbox pad | |
|---|---|---|---|
| F4 | F4 | RB + d-pad right | open / close |
| Num 8 / Num 2 | Up / Down | d-pad up / down | move |
| Num 4 / Num 6 | Left / Right | d-pad left / right | change a value |
| Num 5 | Enter | A | select |
| Num 0 | Backspace | B | back |
| Num * | End | Y | add or remove a spawn favourite |
| Num / | Home | | give the item a hotkey (below) |

Both sets of keys work at the same time. While the menu is open, its keys don't reach the game. That's the numpad
keys, the arrows, Enter, Backspace, End and Home. Every other key still reaches the game. When you close the menu,
the game gets all of them again. One exception: a key you're still holding when the menu closes is kept from the
game until you let go. On the Search page, letters and digits type into the search field. They don't reach the game.

With NumLock off, the numpad sends the arrow keys and Num 0 sends Insert. Insert is ViceHook's plugin reload unless
[`ViceHook.ini`](INSTALL.md#vicehookini) moves it. So the menu shows a reminder when NumLock is off and a numpad key
is a menu key. Turn NumLock on, or use the arrows, Enter and Backspace.

While the menu is open, the pad's d-pad, A and B don't reach the game. The sticks still do. That works for Xbox
pads, which VIctory reads through XInput. Under larp it works for every pad larp reads through SDL 3. It doesn't
work for PlayStation or other HID pads under VIctory.

Under the menu, a line or two says what the selected option does. The key hints below it name the pad's buttons
too. When the last pad used is a PlayStation pad under larp, they show its buttons (✕, ○, △). A NEW badge marks an
option added in the last release. EXPERIMENTAL marks one that can still go wrong in a story, such as the flow and
mission tools or Change model.

## The look

Misc has the accent colour (Pink, Orange, Teal, Green, Purple, Red) and the layout: Left, Right, Centre, Compact (more
rows, smaller) or Sidebar (full height at the left edge).

For your own colours, a banner picture or another font, put a `ViceMenu.theme` file beside `ViceMenu.asi`. ViceMenu
reads it again a second or two after you save it, so you see a change without restarting. While it is there, it
wins over Misc's accent and layout. Delete it to go back.

```
; ViceMenu.theme: key = value. Colours are RRGGBB or 0xRRGGBBAA.
accent = 3EC4B6
header = 0x0F2224F5
panel = 0x0E1118E8
text = F2F2F7
dim = 9AA0B4
on = 2EE6D6
on_accent = 0E1118
layout = Sidebar
font = 2
banner = banner.png
```

`font` is 0 Segoe UI SemiBold, 1 Impact, 2 to 4 Bahnschrift (bold condensed, semibold semicondensed, light) or 5
Georgia. `banner` is a picture beside `ViceMenu.asi` that fills the header instead of the word VICEMENU. A line it
doesn't know, or a bad value, is skipped and counted in ViceHook.log.

## The mouse

With the menu open, the mouse works on it too. The row under the cursor is highlighted, and a click uses it. On a
choice a click moves to the next option, and dragging left or right moves through them. The wheel scrolls, and a
right click goes back. Clicks and the wheel over the menu don't reach the game. The search page and the name page
take typing from the keyboard as before.

## Keys page

The Keys page is on the main page. It was added in 0.7.0. It lists every menu key with its two keys. Select one and
press the new key. It's used right away and written to `ViceMenu.ini`. Esc cancels. Delete clears a second key. If
the key is already another menu key or a hotkey, it's refused with the reason. The page then waits for a different
key.

These can't be bound: Esc, ViceHook's console and plugin reload keys (`` ` `` and Insert, unless
[`ViceHook.ini`](INSTALL.md#vicehookini) or a plugin moves them), the mouse, Shift, Ctrl, Alt, the Windows keys, the
context-menu key, the lock keys, Pause and Print Screen.

One of ViceHook's keys can get moved onto a menu key or a hotkey. That menu key or hotkey then does nothing while
ViceHook has the key. It works again when ViceHook's key moves off it. For the open key, ViceMenu tells you, and RB +
d-pad right still opens the menu. "Put the menu keys back to the defaults" resets them. The pad's buttons are fixed.

## Hotkeys

Any option can have a hotkey that works while the menu is closed. For example god mode on Page Up, "Repair and
clean" on Ctrl+R, a spawn on F13, or the Teleport page on LB+Y.

1. Select the item.
2. Press Num / (or Home).
3. Press the key. Hold Ctrl, Shift or Alt with it for a key combination. On a pad, hold two or more buttons together,
   such as LB and A.

Delete removes the item's hotkey and Esc cancels (B on the pad). After that the item shows its keys, like
`[Page Up]` or `[Ctrl+R]`. A hotkey does the same as selecting the item in the menu. It turns a toggle on or off, with
a notice, runs an action, moves a choice to its next option, or opens the menu on a page. Keys that are already menu
keys or another item's hotkey are refused. Ctrl+Up is free even though Up is a menu key. RB + d-pad right opens the
menu, so a pad combo can't hold both.

A plain key still works while you hold Shift, so F5 works while you sprint. Ctrl+F5 is its own hotkey when you set one.

Keys → Hotkeys lists the hotkeys. Under each one, Works sets where it works: anywhere, on foot or in a vehicle. Two
hotkeys can share keys when one works on foot and the other in a vehicle. In ViceMenu.ini they look like this:

```ini
[hotkeys]
F5=God mode
CTRL+R=Repair and clean
CTRL+F6 ON FOOT=Super jump
CTRL+F6 IN VEHICLE=Flip upright
PAD LB+Y=Teleport (page)
```

While the menu is open, hotkeys don't fire and their keys go to the game. While it's closed, the game and your layer
also get the key. So pick a key nothing else uses.

Keys that are already taken: VIctory's F1 to F3 and F7 to F9, larp's and VODKA's F5 to F10 (larp's F10 opens its
Controls menu), darner's F1, ViceMenu's F4, the Garage mod's F11 and the templates' F12. ViceHook's Insert reloads
plugins and its `` ` `` opens the console, unless [`ViceHook.ini`](INSTALL.md#vicehookini) moves them.

Keys that are free: Page Up, Page Down, and F13 to F24 on keyboards that have them.

Select a hotkey on Keys → Hotkeys to remove it. The garage's entries and the missions on offer can't have a hotkey,
because those pages change as you use them.

## About

The About page shows:

- the ViceHook version
- the game build
- the layer ViceHook found the game under
- how many natives it bound
- which engine patterns resolved
- where `ViceHook.log` is

"Copy for bug report" copies those lines to the clipboard as plain text. Paste them into an issue, and attach
`ViceHook.log` too.

About the engine patterns: spawning, the console's `pin`, the flow commands and story cash all call engine functions
that aren't natives. ViceHook finds them by byte pattern when the game starts (`src/patterns.cpp`). So there are no
fixed addresses. If a pattern isn't found exactly once, the features that need it are off. `ViceHook.log` says which
one. Nothing else changes.

## Pages

### Player

God mode, heal (health and all six vitals), never wanted, clear or set the wanted level, police ignore you, everyone
ignores you, no ragdoll, invisible, unlimited stamina, fast run with a speed choice, freeze, super jump, launch up,
bring the other protagonist to you, and show cash.

Walk on water works on foot. Nine invisible blocks follow you at the calm water level.

Add cash runs the game's own `playercash` cheat. It adds $250,000, but the carried cash stops at $20,000.

Change model was added in 0.9.0. It has the Peds groups from Spawn → Peds. Pick a model and you are that model.
"Back to my own character" goes back, and it can have a hotkey. It only works on foot. Your own character waits
where you changed. It's hidden, not solid, frozen and unhurt. Changing again deletes the last model's ped. Save
first, because missions expect your own character.

It was run in game on 2026-12-12 under VIctory and larp, with either lead, there and back. If you die as the model,
you get "Wasted" and respawn as the same model. Back still works after that. A mission that switches leads takes you
out of the model like it normally would.

Since 0.13.0 the Peds list is every character kit in the game's files: 2,715 models in 24 categories, 260 of them
animals (`tools/spawnlist.py` reads them from vicerpf's index). Kits with no known name are listed by their key. The
47 animal skeletons that have no kit (`a_c_alligator_01` and others) are not models: the game refuses them.
Change model also has:

- **Play as the nearest NPC**: you become the ped you aim at, or else the nearest one within 30 m, with its own
  look. Back to my own character puts you back and deletes that ped.
- **Wear the nearest NPC's look**: a new ped of that NPC's model. A model can pick other clothes each time it's made.
- **Saved looks**: up to 200 models, kept in ViceMenu.ini (`[looks] saved`). Pick one to become it again.
- **Animal abilities**, for when you are an animal: Jump (a hop), Attack the nearest ped (the game's own animal
  charge) and Fly ahead for birds. The game's jump task does nothing on an animal you control, so the hop moves you.

A save made as a model might load as the other lead. So since 0.9.1 the game's autosave waits while you're a model.
ViceMenu takes you back to your own character first, and then the game saves. If you're in a vehicle, that happens
once you get out. Then you're the model again a couple of seconds after the save is written (#72). A save from
the pause menu isn't held. So go back before you save there.

### Weapons

Explosive bullets and one-shot kills work on the target you're aiming at. There's also infinite ammo with no
reload.

Give weapons has 117 weapons by category (pistols to golf clubs), with the names the game uses. They're given the
same way the game's own weapon cheats give them (`giveWeapon` in [PLUGINS.md](PLUGINS.md#exports)). You can give one
at a time, a whole category, or every weapon at once. Since 0.6.1 that replaces the cheat weapon sets, whose names
aren't in any game file. Give every weapon gives the 96 on the weapon wheel (pistols to melee). The tools, sports
items and Other are given one at a time or by category.

### Vehicle

Repair and clean, indestructible, auto repair, engine power (up to x50), speed boost, stop, jump, flip upright, fix
tyres, open / close all doors, lock / unlock, lights, engine on, seatbelt, invisible vehicle and explode.

Looks covers paint 1-5, window tint, neon, wheels and rims. Options are named where the game's data names them:

- 9 of the 11 colours in each paint slot (Harbor Grey and Mahogany for example)
- all 20 window tints (like Limo Tint and Murdered Out)
- the 4 neon colours
- 475 rim styles sorted by first letter (like Davis Straight Wire Rims), with the names the game's shop uses (since
  0.6.1)

The wheel options are still numbered, because they're sets of wheel positions.

Performance parts was added in 0.8.0. It has engine (44 parts), transmission (3), brakes (8) and suspension (60).
Those are the slots of the game's part catalogue that hold them. They're put on the same way Looks are. They're
numbered, because no part has a known name. What each one does hasn't been tried in game yet
([research/performance-parts.md](research/performance-parts.md)).

### Spawn

It has every base vehicle (325, by class), props (about 13,500, by category and pack) and peds (2,715 in 24
categories: ambient, service, gangs, story and mission characters, the two leads and 260 animals). They spawn 5 m in front of you. A spawned vehicle seats
you in it unless you turn that off.

Search goes across all of them, and across every option on every page too. Type part of a name (letters, digits,
`-` for `_`). Words separated by a space all have to match, and an option's page title counts: `vehicle invisible`
finds Invisible vehicle on the Vehicle page, not Invisible on the Player page. Options come first, with their page in brackets, and they work right there: a toggle
switches, a choice changes. The English name of an option finds it in any language. You get up to 200 results.

Num * or Y on any spawn entry adds it to Favourites or removes it. A favourite is marked with `*`. Recently spawned
has the last 20.

Num * or Y on an option (a toggle, an action or a choice) makes it a favourite too. Favourites is the first line of
the main page, so it is a quick menu: your favourite options at the top, working right there, then your favourite
spawns. They are kept in ViceMenu.ini's `[favourites]`. An option that is gone (a Lua mod you removed) is left out.

### Previews

In Vehicle → Looks → Rims, open a letter and highlight a rim to see it before applying it.
ViceMenu also shows pictures for vehicles, props and entries in Give weapons. It uses the
game's own pictures where available. The overlay reads them from `data/ttdb/ui/ttdb_ui.ttpf` on demand.
The current catalog has built-in pictures for all 475 rims, 278 vehicles, 26 props and 113 inventory entries on
game build 1.0.2.1. These previews need no download and write no pictures to disk. Use the matching ViceHook.dll and ViceMenu.asi.
If the game is in a separate folder and the overlay cannot find it, set the `VICEHOOK_GAME_DIR`
environment variable to the game folder before starting the launcher.

For vehicles, props and inventory entries without pictures, you can still put a `VicePreviews` folder beside `ViceMenu.asi`. Put
`vehicles/<model>.webp`, `props/<model>.webp` or `weapons/<key>.webp` in it.

Model names come from the spawn list. Item keys are the eight lowercase hexadecimal digits in `menu/weaponlist.h`,
without `0x`. A 400 × 225 image works well. WebP needs a compatible Windows image decoder. PNG works too when the
WebP file isn't there. If an image is missing, the menu looks the way it did before. Garage shows the base model.
Restart the game after changing the files.

The optional files are available in a pack by afkarxyz,
[VicePreviews.zip](https://github.com/afkarxyz/vicehook/releases/tag/VicePreviews) (121 MB), with 13,948 of them
(every vehicle, prop and weapon). Unzip it into the mods folder.

### Prop editor

Spawn → Prop editor was added in 0.8.0. It lists every prop spawned through ViceMenu, from the Props list or from
a loaded set. Pick one, and Left / Right changes it. It can move east / west, north / south or up / down, in steps
of 0.05, 0.25, 1 or 5 m. It can turn, tilt or roll, in steps of 1, 5, 15 or 45 degrees. A prop you've moved is
frozen where you put it. You can level it, delete it, or delete all of them.

"Save these props as a set" writes every one, where it is now, to `ViceMenu props\<name>.txt` next to the .asi.
"Load a set" spawns a set's props back where they were. A set only holds props from the spawn list, by model key.
It's one line per prop: `0xMODEL x y z pitch roll yaw`.

### Garage

Save the vehicle you're sitting in, with the Looks you set on it here. It saves only those, for up to 10 vehicles.
You can spawn one again with its looks, or forget it. For the whole car with every part it has, use the Garage Lua
mod ([examples/garage/](../examples/garage/)).

### Story

Build 1.0.2.1 only. It shows the flow status and the named missions that are on offer now, each with "Pass". Pass
does what the console's `flow pass` does. It's for a mission on offer, never one in progress. Save first.

You can also arm a mission that starts by itself, like `flow arm`. That passes it the moment it comes on, before it
can start. You can show or clear the armed ones too. 220 of the story's 266 missions are named, from the save
editor's story data. `flow jump` is only in the console. A live jump loses story data that the save editor's offline
skip keeps.

### Teleport

To the map waypoint, into the nearest vehicle, to the other protagonist, forward / up / down, and no-clip. No-clip
uses W/S along the camera, Space/Ctrl for up and down, and Shift to go faster. The waypoint teleport waits up to 8 s
at 150 m above the waypoint, where the game streams the ground in. If the ground doesn't load, it uses the
waypoint's height.

Saved positions were added in 0.8.0. You can have as many as you want. Each one has a name you type (letters,
digits, space, `-` and `_`; Shift for capitals). Or you can save one right away as "Position N". You can go to one
or forget it. A hotkey can go to one (`Go to <name>`).

Landmarks: 149 places by name. They're the start points of the story's missions, from the game's script data (build
1.0.2.1, `tools/landmarks.py`). You get to them the same way as the waypoint.

### Time, Weather, World, Misc

- Time: hour ±1, presets, freeze clock, follow the PC clock, game speed (slow motion). Since 0.12.0 this page is a Lua mod built into
  ViceMenu (Lua mods lists it as Time). It keeps its three settings in `scripts\time\store.json`, and moves them there
  from ViceMenu.ini the first time. A `scripts\time\` folder with your own `main.lua` replaces it.
- Weather: eleven weather types, keep the weather, back to normal, rain, wind speed.
- World: traffic and pedestrian density, no random police / trains / boats, pedestrians flee, gravity, clear the
  area, explosion ahead.
- Misc: show position, speedometer, clear screen effects, next radio track, stop camera shake, log position, language
  (automatic, English, Simplified Chinese), check for a new version at start.

### Plugins

Added in 0.12.0. The pages C++ plugins add with ViceHook's menu functions (`menuPageAdd`), each with its items.
A page goes when its plugin is reloaded.

### Lua mods

Added in 0.9.0. It lists the mods in `scripts\` next to ViceMenu.asi, each with its pages. It also has Reload Lua
mods, and since 0.12.0 Time per frame, which shows how long each mod takes a frame. See [Lua mods in the README](../README.md#lua-mods).

## Settings (ViceMenu.ini)

ViceMenu keeps its settings in `ViceMenu.ini` next to `ViceMenu.asi`. That's every toggle and choice, the saved
positions, the keys and hotkeys, favourites, recently spawned, the garage, the language and the update check. Freeze
and no-clip aren't kept. They always start off.

It's written within 2 s of a change and when the menu closes. It goes to a temporary file first, which then gets
renamed over the old one. It's read at startup. Toggles that were on get applied once you're in the world.

Something else can change the file while the game is running, like a mod manager or you by hand. Then it's read
again within a second. Whatever changed takes effect as if you'd set it in the menu. If ViceMenu can't read a value,
that setting keeps its default and ViceMenu says how many it skipped. Delete the file to start over.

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
[profile: Driving]       ; since 0.12.0: a profile, with [menu]'s keys
god=0
vehGod=1
```

The `;` notes in that example are only there for reading. In the real file a comment has to be a whole line starting
with `;` or `#`. So leave them out. The Keys page writes `[keys]` and the hotkeys for you.

A `ViceMenu.ini` from 0.6 works without changes. Its keys stay the way they were, and the second keys get the
defaults above. The pad's buttons are fixed. A `ViceMenu.ini` from 0.7 works too. Its three `[positions]` slots
`p1`..`p3` become the saved positions "Position 1".."Position 3". Its hotkeys on "Go to position N" and "Save
position N" move to those positions and to "Save this position now".

## Mods

Main → Mods lists every Lua mod and every .asi plugin, each with its time per frame or its state. Select one for its
page:

- **On** switches it off or on without leaving the game. A Lua mod switched off stays off (ViceMenu.ini `[mods]
  off=`), and the Lua mods load again. A plugin is renamed to `<name>.asi.off`, the name install.bat also keeps off,
  and the plugins reload. That reloads ViceMenu too.
- Its version, its time per frame, and why it stopped when it did.
- **Open its page** and **Its settings** for a Lua mod.
- **Check for a newer version**, for a mod whose manifest.ini names its GitHub repo (`repo = owner/name`). Nothing is
  asked until you pick it. Then it's one request to GitHub, as ViceHook's own update check.
- **Remove** puts the mod's folder or the .asi in the Recycle Bin, so you can get it back.

**Install from a zip** lists the zips in your Downloads folder and beside ViceMenu.asi, newest first. Select one to
install it. ViceMenu checks every file in it first, with the same rules as install.bat. Then Windows' tar.exe takes it
apart. A Lua mod goes to `scripts\<id>\` (files the mod saved there are kept). A package's plugins go beside
ViceMenu.asi, and a file they replace is backed up in `ViceHook-backup` next to the mods folder. A package also gets
its record in `ViceHook-mods\<id>.json`, so `install.bat -RemoveMod <id>` takes it out again.

A package with game data (a `data/` folder) is not installed here. vicerpf rebuilds the game's files for it, and it
can't do that while the game has them open. Use `install.bat -Mod` with the game closed. Data mods put here by
install.bat are listed at the bottom of Mods.

## Profiles

Misc → Profiles keeps named sets of every setting: each toggle and choice that ViceMenu.ini keeps, the accent and
the layout too. Up to 8.

1. Set things up the way you want them.
2. Select "Save these settings as a profile" and type a name, such as Driving.
3. Later, select "Use Driving". Every setting changes at once, as if you'd set each one in the menu.

"Save these settings to Driving" updates it. "Turn everything off" turns off every saved toggle. Choices keep their
values. "Reset every setting" puts every saved setting back to how a first start has it. "Use Driving" can have a
hotkey like any other option.

## Language

ViceMenu follows the Windows display language, and Misc → Language or `language=` changes it. It has English,
Arabic, Chinese (Simplified and Traditional), French, German, Japanese, Korean, Polish, Portuguese (Brazil),
Russian, Spanish and Turkish. Every language but English is machine-made, and says so in the Language list.
Corrections from native speakers are welcome: each language is one file in [lang/](../lang), the English text, a
tab and the translation on each line.

To add a language, or to change one, put its file in a `ViceMenu-lang` folder beside `ViceMenu.asi`. ViceMenu reads
that folder when the game starts, so no rebuild is needed. A file there with the code of a built-in language
replaces it. Its first lines name it:

```
# language: Nederlands
# code: nl
# machine-made: no
Player	Speler
```

`python tools/langcheck.py --list` prints every English text to translate. YorangSama's
[vicehook-zh](https://github.com/YorangSama/vicehook-zh) fork has its own translation. Model and colour names stay
the way the game names them. Log lines stay in English.

## Update check

It's off unless you say yes. The first time you open the menu, it asks "Check for new versions at start?" with Yes
and No. That's when `ViceMenu.ini` has no `checkUpdates` line. The answer goes in the ini and it doesn't ask again.
If you press Back it stays unanswered, and it asks again at the next start. You can change the answer later in Misc.

If you said yes, ViceMenu asks GitHub's API for the latest release once per start. The request is
`GET https://api.github.com/repos/0x000NULL/vicehook/releases/latest` with User-Agent `ViceHook`. Nothing else is
sent. It shows a notice when there's a newer ViceHook. If the check fails it stays quiet, with one line in the log.

## Notes

Toggles get re-applied while they're on, because the game's own scripts set the same state back.

GTA VI creates entities through async natives that return a task object. [SPAWNING.md](SPAWNING.md) has how that
was worked out. A model key is the low 64 bits of MurmurHash3 x64_128 (seed 0) of the lowercase model name.
`tools/spawnlist.py` builds the menu's lists from the game's file index with it.

[TEST-LOG.md](TEST-LOG.md) has what was run in game for each version.
