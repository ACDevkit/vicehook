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

Any toggle or action can have a hotkey that works while the menu is closed. For example god mode on Page Up, "Repair
and clean" on Page Down, or a spawn on F13.

1. Select the item.
2. Press Num / (or Home).
3. Press the key.

Delete removes the item's hotkey and Esc cancels. After that the item shows its key, like `[Page Up]`. A hotkey does
the same as selecting the item in the menu. It turns a toggle on or off, with a notice, or it runs the action. Keys
that are already menu keys or another item's hotkey are refused.

While the menu is open, hotkeys don't fire and their keys go to the game. While it's closed, the game and your layer
also get the key. So pick a key nothing else uses.

Keys that are already taken: VIctory's F1 to F3 and F7 to F9, larp's and VODKA's F5 to F10 (larp's F10 opens its
Controls menu), darner's F1, ViceMenu's F4, the Garage mod's F11 and the templates' F12. ViceHook's Insert reloads
plugins and its `` ` `` opens the console, unless [`ViceHook.ini`](INSTALL.md#vicehookini) moves them.

Keys that are free: Page Up, Page Down, and F13 to F24 on keyboards that have them.

Keys → Hotkeys lists the hotkeys. Select one to remove it. The garage's entries and the missions on offer can't have
a hotkey, because those pages change as you use them.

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

A save made as a model might load as the other lead. So since 0.9.1 the game's autosave waits while you're a model.
ViceMenu takes you back to your own character first, and then the game saves. If you're in a vehicle, that happens
once you get out. A save from the pause menu isn't held. So go back before you save there.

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

It has every base vehicle (325, by class), props (about 13,500, by category and pack) and peds (about 1,000:
ambient, service, gangs, story characters and the two leads). They spawn 5 m in front of you. A spawned vehicle seats
you in it unless you turn that off.

Search goes across all of them. Type part of a name (letters, digits, `-` for `_`). Words separated by a space all
have to match. You get up to 200 results.

Num * or Y on any spawn entry adds it to Favourites or removes it. A favourite is marked with `*`. Recently spawned
has the last 20.

### Previews

Optional preview pictures show next to the highlighted vehicle or prop. They also show next to the highlighted
item in Give weapons. Put a `VicePreviews` folder next to `ViceMenu.asi` in the mods folder. Put
`vehicles/<model>.webp`, `props/<model>.webp` or `weapons/<key>.webp` in it.

Model names come from the spawn list. Item keys are the eight lowercase hexadecimal digits in `menu/weaponlist.h`,
without `0x`. A 400 × 225 image works well. WebP needs a compatible Windows image decoder. PNG works too when the
WebP file isn't there. If an image is missing, the menu looks the way it did before. Garage shows the base model.
Restart the game after changing the files.

The images aren't part of ViceHook. afkarxyz made a pack,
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

- Time: hour ±1, presets, freeze clock, follow the PC clock, game speed (slow motion).
- Weather: eleven weather types, keep the weather, back to normal, rain, wind speed.
- World: traffic and pedestrian density, no random police / trains / boats, pedestrians flee, gravity, clear the
  area, explosion ahead.
- Misc: show position, speedometer, clear screen effects, next radio track, stop camera shake, log position, language
  (automatic, English, Simplified Chinese), check for a new version at start.

### Lua mods

Added in 0.9.0. It lists the mods in `scripts\` next to ViceMenu.asi, each with its pages. It also has Reload Lua
mods. See [Lua mods in the README](../README.md#lua-mods).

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
```

The `;` notes in that example are only there for reading. In the real file a comment has to be a whole line starting
with `;` or `#`. So leave them out. The Keys page writes `[keys]` and the hotkeys for you.

A `ViceMenu.ini` from 0.6 works without changes. Its keys stay the way they were, and the second keys get the
defaults above. The pad's buttons are fixed. A `ViceMenu.ini` from 0.7 works too. Its three `[positions]` slots
`p1`..`p3` become the saved positions "Position 1".."Position 3". Its hotkeys on "Go to position N" and "Save
position N" move to those positions and to "Save this position now".

## Language

ViceMenu follows the Windows display language. It's Simplified Chinese if Windows is in Chinese, and English
otherwise. Misc → Language or `language=` changes it. The Chinese texts in [menu/lang_zh.h](../menu/lang_zh.h) are
machine-made. Corrections from native speakers are welcome. YorangSama's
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
