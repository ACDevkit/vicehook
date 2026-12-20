# Changelog

## Unreleased

- **Fixed: a crash at startup under larp on Wine (#87).** Since 0.25.0, ViceHook could crash about a second after
  it loaded, before the game's first frame. The first scan for natives ran over larp's own exe, before larp had
  mapped the game. ViceHook kept that exe's file and then read the game's offsets in it. It now maps the game's own
  file for the game, and uses it only when its time stamp and size match the game in memory. `[natives]
  file_bytes=0` in ViceHook.ini turns that step off, if a setup still crashes there.

## 0.27.0 (2026-12-20)

- **Paint by RGB, to the nearest colour the game has.** `paintNearest(slot, rgb, ...)` finds the paint part whose colour is nearest to
  an RGB, and `vehiclePaintNearest(car, slot, rgb, ...)` puts it on a car, saying which colour it used and how far off it is.
  The game has no custom RGB, only its palette's 250 colours in each of Paint slots 1 to 3 (slot 1 colours the body), 59 in slot
  4 and 21 in slot 5. Lua has `vh.paint_nearest` and `vh.vehicle_paint_nearest`. docs/PAINT.md has the route to an exact colour
  of your own, through vicerpf's mod loader.

- **Badges on the phone's home screen, and its wallpaper.** `phoneHomeStatus` gives the game's tiles on the home screen with their
  flags: bit 0 is the red notification dot. Lua has `vh.phone.home_status()`. The wallpaper is the UI picture with key
  `c58e8a5d46542b25`, which `uiPictureSwap` replaces like any other; `vh.phone.wallpaper_set(dictionary, texture)` and
  `vh.phone.wallpaper_restore()` do that and give it back when the mod closes.
- **Fixed: switching the car radio on or off could crash the game after `radioStationTune`.** It put a request of
  ViceHook's own in the car radio's list, and the game hit a breakpoint on it when the car's menu switched the radio,
  with any station tuned. `radioStationTune` now retunes the car's own request in place, and `radioStationTune(0)` gives
  it back. Tested by switching the radio off and on from the car's menu after tuning, and by three tunes in a row (B13).
- **Fixed: a mod's radio station kept playing with the radio off.** A station from `radioStationAdd` played its files
  while it was the car radio's selected station, even with the radio switched off. It now plays only while the radio is
  on, and stops when the player switches it off (B13).
- **The installer brings vicerpf 0.8.0.** When no vicerpf is on the PC, install.bat now puts in 0.8.0, not 0.7.0.
  Texture swaps (`textureReplace`) need 0.8.0 or later, and vehicle and weapon pictures (`thumbGet`) need a vicerpf
  newer than 0.7.0.
- **ViceHook.log says what a covered game holds back.** When another program covers the game, the line now reads
  "a player's own pad waits until the game is in view; pipe presses still pass", and the console's `view` says
  "covered" in place of "held". The old wording made it look as if test scripts' presses waited too.
- **How fast a car can turn.** `vehicleHandlingSet(car, VH_HANDLING_TURN_CAP, radiansPerSecond)` caps one car's
  turning and leaves the others of its model alone. A banshee's is 6.28, one full turn a second. In tests, a banshee
  capped at 0.5 turned 25 to 30 degrees in a second with the stick held fully left, and the other one 68 to 86.
- **A held value lets go of a deleted car.** Each frame ViceHook checks the car still exists and is the same car
  before it writes a held mass, speed cap or turn cap again, so nothing is written to a car that took its place.
- **Known issue: `VH_HANDLING_MASS` may not hold.** In some situations the game puts its own mass back within a
  frame, so a set mass reads and acts as the car's own. Being fixed (W21).
- **tools/live.py only says the view now.** In 0.26.0 it failed a part when another program covered the game. But
  its own pad presses reach the game whatever covers it, so a terminal in front failed whole runs for nothing. It still
  says the view at each part's start, and what covers the game if that changes during the part.

## 0.26.0 (2026-12-20)

- **The console's `view` line says whether pads reach the game**: in front, in plain view behind another program, or
  held, with the program that covers it. It answers on the pipe's own thread. tools/live.py asks it at each part's start
  and fails a part at once, with that reason, when the pads are held.
- **`worldGetAll` works under VODKA 0.8.1.** The peds and objects pools failed there with "the pool's entities
  can't be read", because the pool isn't readable in one piece. ViceHook now reads it region by region when that
  happens and leaves out only slots it can't read (vicehook #83).
- **The console's `pad` holds the sticks too**, for test scripts: `pad LX=-1 RT 3000` steers fully left with the
  throttle down for 3 seconds. `LX=`, `LY=`, `RX=` and `RY=` take -1 to 1.
- **Reading the phone's home screen.** `phoneHomeApps` lists the ids of the game's tiles on it, `phoneFocusedApp` says which
  one has focus, and the event `phone_select` says when the player chooses an item. Lua has `vh.phone.home_apps()` and
  `vh.phone.selected_app()`. Tiles a plugin added with `phoneAppAdd` are not in the list.

## 0.25.0 (2026-12-20)

- **Fixed: ViceHook stayed off beside a mod that detours native handlers (#75).** A mod that writes a jump over the
  start of a game native, as bbc-mods does to four timer natives, hid that native from ViceHook. If it was one ViceHook
  needs for its tick, ViceHook stayed off. ViceHook now reads those natives from the game file's own bytes and binds
  them anyway. ViceHook.log says how many it bound that way. Tested in 10 launches under larp with four natives
  detoured first.
- **Texture swaps while the game runs.** `textureReplace` gives a store texture a PNG's picture with no rebuild or
  restart. It shows from the next time the game streams the texture in, and goes when the plugin removes it or
  reloads. `textureSwapAdd`, `textureSwapRemove` and `textureSwapReads` are the parts. docs/PLUGINS.md "Texture swaps".

## 0.24.0 (2026-12-19)

- **ViceHook.log says when it can't read a PlayStation pad.** A DualSense or DualShock 4 found but not opened for
  reading now gets one line with the error, and "another program holds it alone" when that's why.
- **A car's own top speed.** `vehicleHandlingSet(car, VH_HANDLING_SPEED_CAP, metresPerSecond)` caps one car's speed
  and leaves the others of its model alone. Every car read so far has a cap of 150 m/s. In a test a banshee capped at
  8 drove no faster than 8.00 m/s, and the other one reached 14.8. ViceHook holds the cap each frame, like the mass.
- **Gradients and clip rectangles.** `drawGradient` fills a rectangle with a fade between two colours, top to bottom
  or left to right, with rounded corners if you like, or draws just its outline. `clipBegin` and `clipEnd` keep what is
  drawn between them inside a rectangle, for a list that scrolls in a panel; clips nest and move with a layer. For a
  canvas you draw once and show each frame, use a layer. Lua has `vh.draw.gradient`, and `vh.draw.clip` now has an
  exact edge, and a clip a mod leaves open is ended when its function returns.
- **Radio stations of a plugin's own.** `radioStationAdd("radio_my_fm", "My FM", folder)` puts a station on the game's
  radio and plays the sound files in `folder` one after another while the player listens to it. `radioStationTune`
  puts the player's car radio on any station, ours or the game's, and `radioStationNow` says which one plays.
  `radioStationIcon` and `radioStationRemove` change or take it off. In a test the game counted the new station, the
  car's radio stayed on it and its three files played in order. Picking it on the radio wheel isn't checked yet.
- **Draw on the phone's screen.** `phoneScreenShow(layer)` puts a layer you recorded with `layerBegin` and `layerEnd` on
  the in-game phone's own screen, drawn over what the game shows there while the phone is open. The screen is 512 x 1024
  pixels, so `x` and `y` run 0 to 1 across and down it. A colour that isn't opaque lets the game's screen show through.
  `phoneScreenShow(0)` gives the game's screen back. `phoneScreenOpen()` says whether the phone is open now. Lua has
  `vh.phone.show(layer)`, `vh.phone.hide()`, `vh.phone.is_open()` and `vh.phone.screen()`. The console has `phone`.
- **A warning when a save starts with mods on.** When the game's autosave starts and a plugin or Lua mod is on, ViceMenu
  shows a short notice naming up to three of them: the save may not load without them. Misc has a toggle to turn it off
  (`saveWarning` in ViceMenu.ini). A save from the pause menu is not seen.
## 0.23.0 (2026-12-19)

- **Mac, through WinMac (preview, untested on a Mac).** WinMac runs the game on Apple Silicon Macs and loads
  ViceHook from the `mods` folder beside its `winmac.exe` (with `WINMAC_MODS=1`). `install.sh` now works on macOS and
  finds that folder. In WinMac's Metal mode ViceHook draws its overlay through WinMac's `winmac_overlay_*` calls when
  WinMac has them, and without them runs with no overlay. ViceHook.log says which GPU mode WinMac is in and how the
  overlay is drawn. docs/INSTALL.md has the steps.
- **The console's `pad` presses LT and RT too.**
- **`thumbGetError` says why `thumbGet` refused**: a kind with no pictures yet, a key that isn't one `catalogGet` gives,
  or a size outside 16 to 1024.
- **When the game dresses a ped.** `pedsDressed` lists the peds the game dressed itself in the last frame, as it
  makes them, streams them in or changes them in its scripts, and the event `ped_dressed` says how many. With
  `outfitSave` and `outfitApply` a plugin can keep a look on a ped. A saved look comes back piece for piece, pieces
  with no catalogue name included.

## 0.22.0 (2026-12-19)

- **Pictures of vehicles and weapons.** `thumbGet("vehicle", key, 256)` gives a texture of the car for `drawImage`, made
  on your PC from your own game files the first time (a few seconds) and kept after that. Weapons work the same way. It
  needs a vicerpf newer than 0.7.0. Peds and clothing come later. Lua has `vh.thumb(kind, key, size)`, which gives the
  texture, or nil and `"pending"` while it is made.
- **A car's own mass.** `vehicleHandlingSet(car, VH_HANDLING_MASS, kg)` makes one car heavier or lighter without
  touching the others of its model. A banshee at four times its 1565 kg covered about a sixth less road in 10 s than a
  normal one. The game puts its own mass back while a car drives, so ViceHook writes the set mass again each frame.
  The handling file's other values can be set per car by their hash too, but the game only uses them for its speed
  estimate and for where AI drivers aim, not for how the car drives. `vehicleHandlingReset` undoes both.
- **Fixed: `OBJECT::GET_CLOSEST_OBJECT_OF_TYPE` takes a position.** Its first argument was typed as an entity. The
  game reads it as x, y and z, like GTA V's, so it is now a `Vector3` in natives.h, the Lua and JavaScript types, the
  Rust crate and the console.
- **What a script owns against the game's limit.** `scriptSpawnCount` says how many vehicles, peds and objects the
  calling script owns and the most the game lets it own (98 vehicles, 120 peds), and `scriptSpawnCounts` lists every
  script thread's counts. `spawnVehicle` and `spawnPed` now refuse at the limit at once, with the count in ViceHook.log,
  instead of waiting about 18 seconds and failing. Letting one go or deleting it makes room.

## 0.21.1 (2026-12-19)

- **Luau scripts can emit with no payload.** A script that called `vise.events.emit(name)` with no second argument was
  turned off with "a no value can't be JSON". It now sends `null`, as an explicit `nil` already did, and the script goes
  on. Leonida Patrol v1.1.6 does this.

## 0.21.0 (2026-12-19)

- **The newest vicerpf wins.** When ViceHook finds more than one vicerpf.exe (in `%LOCALAPPDATA%\ViceHook\vicerpf`, beside
  ViceHook.dll and on PATH), it asks each for its version and uses the newest, and ViceHook.log says which. Before, the
  first one found won, so an old copy in `%LOCALAPPDATA%` hid a newer one. `exe=` in ViceHook.ini is still used as named.
- **vicerpf 0.7.0 in the release zip**, with its mod loader 0.2.2 (it was 0.4.0 and 0.1.0). `catalogGet` needs 0.7.0, so
  the catalogues now work with the bundled copy.
- **Which parts fit a car, and what a wheel step is worth.** `vehicleModFits` says whether a part suits a car (the car's
  own model names it, or no model does), so a roof siren is a 0 on a banshee, and `vehiclePartValue` gives a wheel
  step's rim size, wheel size or width as a number. Both read the catalogues of vicerpf 0.7.0 or newer.
- **Update check.** `updatesState`, `updatesAnswer`, `updatesCheck`, `updatesStatus` and `updatesList` are an opt-in
  check for a newer ViceHook and newer plugins. It's off until you say yes (`[updates] check` in ViceHook.ini, or `updates
  yes` in the console), and with it off ViceHook makes no request. With it on, ViceHook asks GitHub's releases API about
  itself and about each plugin whose manifest has `version` and `github`, once per start, and lists the new release
  files with their SHA-256. Nothing is downloaded. docs/PLUGINS.md says exactly what is sent. ViceMenu's question and
  its Misc toggle set it, and Misc > Updates lists what it found, each newer release with its file and SHA-256.
- **A plugin can say what it needs.** `MyPlugin.manifest.ini` beside `MyPlugin.asi` names the oldest ViceHook it runs
  on, the exports it calls and the tools it runs. When one is missing ViceHook doesn't load it, and says which one in
  ViceHook.log and a notification. `install.bat -Doctor` checks the same (docs/PLUGINS.md).
- **License plates.** `vehiclePlateGet` reads the text on a car's plate and `vehiclePlateSet` gives a car its own text.
  The game draws a plate once, about a second after the car is made, so call `vehiclePlateSet` right after
  `spawnVehicle`; a plate that is drawn already can't be changed. The console has `plate get` and `plate set`. Lua has
  `vh.vehicle_plate` and `vh.vehicle_plate_set`; the second one returns `false` for a plate that is drawn.
- **Who an entity belongs to.** `entityOwnerSet` tags an entity with a mod's name, and `entityOwnerGet` and
  `entitiesOwnedBy` read the tags, so cleanup tools and other menus can leave other mods' entities alone or ask first.
  A tag lasts as long as its entity. Lua has `vh.entity_owner` and `vh.entities_owned`.
- **One stack of who has input.** A menu or window pushes an input owner when it opens (`inputOwnerPush`) and pops it
  when it closes. Only the owner on top gets keys, the pad and the mouse, so two menus open at once no longer both
  move on one key press. ViceMenu uses it. Lua has `vh.input_owner`, `vh.input_owner_close` and `vh.input_is_top`.
- **Cached layers.** `layerBegin` and `layerEnd` record a group of drawing calls once. `layerDraw` draws them again
  with one call, moved where you like, so a panel that seldom changes costs the plugin almost nothing each frame. Lua
  has `vh.layer_begin`, `vh.layer_end` and `vh.draw.layer`.
- **Blur behind a panel.** `drawBlur` blurs the game's picture in a rectangle, with a tint over it, when the overlay
  draws in the game's frame (`in_frame=1`). Lua has `vh.draw.blur`.
- **Styled text.** `textStyleCreate` makes a style once: an outline, a shadow (soft or hard), a top to bottom
  gradient, letter spacing, kerning on or off, and a box to wrap in or shrink to fit. `drawTextStyled` draws text in
  it, and `drawGameText` draws it in one of the game's own fonts. Lua has the same in `vh.text_style`,
  `vh.draw.text_styled` and `vh.draw.game_text`.
- **Test a C++ plugin without the game.** vhsim, the plugin simulator (`SDK/sim`), runs a plugin against a stand-in
  ViceHook.dll. It picks menu items, presses keys, gives natives the values you set and writes down each native the
  plugin calls by name, so a test checks them with `--expect`. The C++ template builds it and runs its own test in it on
  every push (sdk/sim/README.md).
- **`vh`, a tool for mods.** `vh new lua|cpp|rust|js|cs NAME` makes a mod from the templates, `vh test` runs its tests
  (or builds it), `vh package` makes the zip `install.bat -Mod` takes, `vh deploy -Mods FOLDER` puts it in one mods
  folder, and `vh doctor` checks every one. It's `vh.bat` in the release zip, with the templates beside it. A mod's
  own repository can run `vh test` on GitHub with the `test-mod` action (docs/vh.md).
- **A VS Code extension.** `vicehook-<version>.vsix` in the release: native names inside `vh.native("...")` for Lua
  and JavaScript, the game's log in a panel beside your code, Lua and console lines run in the game, and new Lua mods
  and scripts from the templates. A saved Lua mod or script reloads by itself, so a mod is edited, reloaded and its log
  read without leaving the editor. It talks to the game through the control pipe (vscode/README.md).
- **Room left in the pools.** `poolCapacity` says how many peds, vehicles or objects the game has now and how many
  each pool holds. A script's own spawns stop sooner than a full pool (98 cars, 120 peds) until it lets each one go:
  `docs/PLUGINS.md` has the numbers.
- **Screenshots.** `captureScreen(path, overlay)` saves the game's frame as a PNG wherever you say, the game's
  picture alone or with the overlay in it, and `captureScreenState` tells when the file is written. The console's
  `frameshot` uses it.
- **The game's catalogues.** `catalogGet("weapon")` gives every weapon as JSON, and the same for vehicles, peds,
  clothing, kits, vehicle parts, paints and shop items. Each has a key that stays the same, and a name in the language
  the game shows. vicerpf (0.7.0 or newer) reads them from your own game files once per game build.
- **A support bundle.** The console's `bundle` (or `supportBundle` for a plugin) zips ViceHook.log, the other logs,
  the crash report, the settings files, the plugin list, the mods folder with each file's version, the layer, the
  runner and the game build into one file next to ViceHook.dll. Nothing is sent. Look through it before you post it:
  your Windows user name is written as %USERPROFILE%, but a log can still hold other personal text.
- **More of the game from scripts.** The MCP server has `player` (position and a teleport), `world` (clock and
  weather), `stats` (frame time, pools, memory), `log_stream`, `pad` sequences and `wait_until`. The console has
  `pools`, how full the ped, vehicle and object pools are.
- **Which test runs passed.** `tools/results.py` indexes a PC's in-game runs, one line each (job, commit, verdict,
  counts, parts, time, each check), and names the checks that passed and failed on the same build.
  `tools/status.py` writes a status page of both test PCs: queues, the running step, the last results, locks and
  memory.
- **Pictures of the map's index lists.** `selftest: legendpic NAME [tab=K]` pictures each tab's list, or one tab's list
  a page at a time, to be read.
- **Lua: your own pictures where the game shows its own.** `vh.picture_dictionary` loads a texture dictionary your mod
  streams, `vh.map_sprite` makes a map sprite from one of its pictures, and `vh.map_sprite_swap` and `vh.ui_picture_swap`
  answer a stock map sprite or UI picture (a phone icon, say) with yours. A mod gives back only what it swapped, when it
  closes or reloads.
- **Fixed (Lua):** an item, label, time-cycle variable, marker sprite or weapon given as a number that has a fraction,
  or is over 32 bits, is now an error. It used to be hashed as text (`65.5`) or cut to its low 32 bits.

## 0.20.0 (2026-12-18)

- **A script that doesn't wait is named in the log.** A plugin's script holds up the frame until it waits, and after
  about 25 s the game's own hang watchdog ends the game. ViceHook.log now names the plugin after 2 s and again after
  15 s, and writes the log out at once in case the game goes. The docs for `WAIT` and `vh.wait` say how to split long
  work.
- **Test fixtures.** A self-test part asks `tools/live.py` for a ready state by name (`onfoot`, `penthouse`, `keys`,
  `car`, `pausemap`) and gets it set up and checked first, in about 3 s; the MCP server has it as `fixture`.
- **`money` in the console.** It prints the wallet, stash, checking and savings on one line, and checking says "not open"
  for a save whose account the game hasn't opened yet, so a test can tell that from $0.
- **Keys in use.** A plugin says which keys or pad combo it uses with `inputClaim`, and a Lua mod with
  `vh.input_claim`. When two want the same keys, or one takes a key the runner (larp, VODKA, darner, VIctory,
  FoxHound) or ViceHook already has, ViceHook.log says so. ViceMenu's Keys > Keys in use page lists every claim, the
  ones that clash first, then the runners' own keys and the keys of the VISE mods we know. Claiming takes no key away,
  so nothing stops working when two mods want one.
- **A mod's pictures where the game shows its own.** `mapSpriteAdd` gives a map marker a sprite of the mod's own,
  `mapSpriteSwap` shows a mod's picture in place of one of the game's sprites, and `uiPictureSwap` does the same for a
  picture of the game's UI, such as a stock phone icon. The pictures come from a texture dictionary the mod ships as a
  loose file for vicerpf's mod loader. A plugin reload puts the game's own back.
- **`tools/jobcheck.py`** checks a job file for the second PC before it's queued, for the setup faults that
  cost whole runs (see docs/CONSOLE.md, "Jobs for a second PC").
- **Game font text that stays sharp at any size.** `gameAtlasSdf` gives the game's fonts as one distance field picture,
  and `drawImagePartSdf` draws from it at any size and colour without the edges going soft. ViceHook draws the field
  from the fonts' outlines itself, and the overlay turns it into sharp text on the CPU, so it works where the overlay
  draws in software too.
- **Game functions and fields by name.** `gameFn("uilog.objective.set")` gives an engine function or global by a name
  that stays the same from build to build. `gameFieldGet` and `gameFieldSet` read and write a field of a vehicle or a
  ped by name (`vehicle.top_speed_modifier`, `vehicle.siren.state`, `ped.knock_off_vehicle`). ViceHook reads where
  each field is out of the code of a native that uses it, so on a build whose code differs the field says
  "unavailable" and why, never a wrong address. Lua has `vh.game_field`, `vh.game_field_set` and
  `vh.game_field_info`. The list is in docs/PLUGINS.md.
- **The game's fonts at any size.** `gameAtlasAt` makes the font atlas at the size you ask for, of every font or one
  alone, so big text stays sharp: pricedown alone at 180 px is one picture of about 2000 x 1600.
- **Rust, C and Zig plugins.** `sdk/rust/vicehook` is a Rust crate for plugins: `vicehook::sys` has every export,
  made from `sdk/abi/exports.txt`, and `vicehook::natives` every native, typed. `vicehook::plugin!` sets up the script
  and the keys. `template-rust` builds a plugin with `cargo build`. `examples/c` and `examples/zig` do the same from
  the plain C header. All three put a Banshee in front of you on F7. See docs/rust.md.
- **Bone poses.** `pedBoneRotationSet` turns one of a ped's bones on top of its animation, every frame, and the bones
  under it follow, so a turned forearm carries the hand. `pedBoneRotationClear` gives it back, and a plugin reload
  clears them all.
- **giveItem tells you when the game gave nothing.** It returned TRUE once the game took the request, even when
  the game then turned the give down or the item never reached the ped. Now it is TRUE only when the ped got it (a
  weapon it hadn't had, or more of the item), and ViceHook.log says when it didn't.
- **Test runs: the map's index.** A self-test part can ask `tools/live.py` for pictures of the pause map's index, one
  per tab, with `selftest: pausemappic NAME`. ViceHookTest's `pausemap` part checks it. `live.py`'s window pictures
  also come out right with Windows scaling on: a game window that isn't DPI aware used to come with black around it.
- **Fixed: ViceHookTest's done line after a part reloads the plugins.** It counted only the checks after the reload.
- **Fixed: one line could block the control pipe while the game was paused.** The pause menu holds the game's
  scripts, and a pipe line that needs them (a native, say) waited for them with no limit, so not even `pad B` got
  through to close the menu. Now such a line gives up after 10 s with `ok` false, and the pipe takes the next line.
- **Lua: the game's own fonts and button icons.** `vh.game_atlas` gives the game atlas, with its fonts and icon
  names, and `vh.game_atlas_glyph` and `vh.game_atlas_icon` say where each glyph and icon sits in it. `vh.draw.image_part`
  draws part of a picture, so a mod can write in pricedown or show a button icon.
- **Lua: bone poses.** `vh.bone_rotation(ped, "SKEL_L_FOREARM", 0, 0, 80)` turns a bone, by its tag or its name,
  and `vh.bone_rotation_clear` gives it back. A mod's own turns are given back when it closes or reloads.
- **Lua: the game's fonts at another size.** `vh.game_atlas("pricedown", 180)` makes the atlas of one font at 180 px to the em,
  and `vh.game_atlas(nil, 64)` of every font at 64, so large text stays sharp. Pass that table to `vh.game_atlas_glyph` and
  `vh.game_atlas_icon` to find a glyph in it.
- **Lua: sharp game fonts at any size.** `vh.game_atlas_sdf("pricedown")` gives the font as a distance field, and
  `vh.draw.image_part_sdf` draws a part of it sharp at any size and in any colour.

## 0.19.0 (2026-12-18)

- **The game's fonts and button icons for your own UI.** `gameAtlas` gives one picture with the glyphs of the game's
  17 fonts and its 38 pad button icons, and `gameAtlasGlyph` and `gameAtlasIcon` give where each one is. ViceHook
  draws them itself from the outlines in your own game files (vicerpf copies the two files out). `drawImagePart`
  draws part of a picture, so a mod can write a word in pricedown or show the A button.
- **Where a plugin's script faulted.** The log line for a script that faults now says where, as
  `module+offset`, and for an access violation the address it read or wrote:
  `faulted (0xC0000005) at MyPlugin.asi+0x1A2B, writing 0x10`.
- **Fixed:** a plugin built for a newer ViceHook made Windows show an "Entry Point Not Found" box at start, which
  held the game until it was closed. Now only `ViceHook.log` says what the plugin needs, as it already did.
- **JavaScript and TypeScript scripts.** `ViceJS.asi` runs `.js` files from `mods\js\` on QuickJS, each on its own,
  and runs a file again when you save it. `vh.native` takes every native by name, and `SDK\js\vh.d.ts` types them
  all for TypeScript, so a wrong argument is an error before the game starts: `docs/javascript.md`.
- **The game's running scripts.** `scriptList` lists them with their name hashes, `scriptStatics` finds a running
  script's statics, `scriptNativeAs` runs a native as another script, and `scriptFunctionCall` calls a function of
  a program by its hash. The story flow calls now find their program the same way, so they no longer rely on a fixed
  address.
- **C# scripts.** `ViceHook.NET.asi` runs `.cs` files from `mods\dotnet\scripts\` on .NET 8, compiled when the game starts
  and again when you save one. A script derives from `Script` and gets every native by name, `Ped` and `Vehicle`
  classes, `World.CreateVehicle` and the keys. A compile error names the file and line. It ships in a zip of its own
  (`ViceHook-dotnet-<version>-x64.zip`) and needs the .NET 8 runtime: `docs/csharp.md`.
- **Lua: the mod loader's loose files.** `vh.stream_files` lists the loose streamed files vicerpf's mod loader
  registered, a page at a time, and `vh.stream_files("clip_dictionary")` just the custom animations. It needs
  `vicerpf_mods.dll` 0.2.2 or newer.
- **gta6-mod-sdk mods run unchanged.** `ViceModSdk.asi` loads the mods in `mods\gta6-mod-sdk\` (the DLLs that
  export `victory_mod_query`) and gives them that SDK's API on ViceHook, with its F5 menu. It stands aside when the
  SDK's own `gta6-mod-sdk.dll` is loaded. What works and what doesn't yet: `docs/porting/from-gta6-mod-sdk.md`.
- **Lua: shop lists.** `vh.shop_items` reads a shop's list, `vh.shop_item_add` and `vh.shop_item_remove` change
  what it offers, the gun counter included, and `vh.shop_clear` undoes a mod's changes. They're undone when the mod
  reloads too, and a change another mod made since is left alone.
- **Shop item lists.** `shopItemAdd` and `shopItemRemove` change which items a shop offers, the gun counter
  included, until the plugins reload. `shopItems` reads a shop's list. Each item goes under one of the shop's
  categories, as in the game's own catalogue.
- **The loose files a mod streamed.** `streamFiles` lists the models, map files and clip dictionaries the game
  registered through vicerpf's mod loader (0.2.2 or newer), each with whether it replaced a game file or was added.
  `VH_STREAM_CLIP_DICTIONARY` lists only the custom clip dictionaries.
- **Lua: clothing and awards.** `vh.item_count` reads how many of an inventory item a ped has, and `vh.item_award`
  grants one of the game's awards, the way the game gives its clothing. An award stays with the save, and a reload or
  uninstall doesn't take it back.
- **Money into BuckMe checking.** `moneyAdd(VH_MONEY_CHECKING, amount)` puts money into checking the way the game
  deposits it, read back with `moneyGet`. It needs a save where the account is open (from Buck Me, in chapter 1);
  before that it says no and nothing moves. Family Savings and taking money out of the bank aren't done yet.
- **Clothing that stays with the save.** `itemAwardGrant` grants one of the game's awards into the player's
  inventory the way its own scripts do, and an award is how the game gives clothing: 0xA7328FCC gives a set of 14
  pieces. `itemCount` reads how many of an item a ped has, so a piece in the wardrobe counts 1.
- **Lua: time-cycle values.** `vh.timecycle_var` reads one of the game's time-cycle values by name, such as
  `"postfx_exposure"`. `vh.timecycle_var_set` holds one over the weather and the game's modifiers, and
  `vh.timecycle_var_clear` gives it back. A mod's held values go back when it reloads.
- **ViceLuau runs nofilter.** VISE's `_SET_TIMECYCLE_VAR_OVERRIDE`, `_CLEAR_TIMECYCLE_VAR_OVERRIDE` and
  `_GET_TIMECYCLE_VAR` now work in `.luau` scripts. One difference: while a value is held, `_GET_TIMECYCLE_VAR`
  reads the held value, not the game's own from under it.

## 0.18.0 (2026-12-18)

- **Both MCP servers side by side.** `docs/CONSOLE.md` shows how to add vicerpf's server (0.6.0 and later) next to
  `tools/mcp.py`, so one client can read an archive, pack a mod and check it in the running game.
- **Fixed: Modmee's menu pages didn't show in ViceMenu.** Its menu code is in a second DLL, which looks for
  vise-menu.asi by walking the loaded modules. DLLs that a VISE plugin loads itself now find ViceHook's menu table
  too, so Modmee's "Look" and "Become someone" pages show under Plugins.
- **Streamed files in a mod package.** `data/stream/<name>` holds models, map files, clip dictionaries and archetype
  files as `vicerpf mod pack --loose` writes them, read by vicerpf-modloader 0.2.1 or newer. A file with one of the
  game's names replaces it, a new name is added. A clip dictionary under a new name doesn't play yet (docs/PACKAGE.md).
- **Lua: marker icons, colours and sizes.** `vh.marker_sprite`, `vh.marker_colour` and `vh.marker_scale` change a
  mod's marker, and `vh.marker_info` reads back its style, icon, filter row and size. Colours go by name, such as
  `"red"` or `"light_blue"`.
- **Fixed: `tools/live.py` passed a part whose pictures failed.** It printed PASS from the part's own checks, and
  the picture check ran after it. Now it checks the pictures before the verdict, so a failed picture fails the part.
- **`selftest: fixedpic NAME` for before and after pictures.** `tools/live.py` takes them from one fixed camera, with
  a pad press first so the HUD stays up and a wait for the change to show.
- **Single time-cycle variables.** `timecycleVarGet` reads one variable's value this frame (by the joaat of its name,
  `postfx_exposure` or `light_dir_mult` for example), and `timecycleVarSet` holds one at a value until
  `timecycleVarClear` or a reload. It goes through the game's own modifier list, so nothing else of the look changes.
- **Porting guides.** `docs/porting/` says how to move a VISE plugin or Luau script, a ScriptHook VI plugin or a
  Menyoo DX12 plugin to ViceHook's own API, in English and Chinese. Each has a worked port in `examples/ports/`, and CI
  builds them and runs the Lua port's test.

## 0.17.0 (2026-12-18)

- **ViceHook runs under Kelvaroq.** Kelvaroq maps the game itself and loads only "script hooks", so it gets an adapter,
  `ViceHookKelvaroq.dll`: put it beside `ViceHook.dll` and add it on Kelvaroq's Mods page with **Add a script hook…**
  (loader/LOADER.md). For a launcher of its own kind, `gameImageSet` tells ViceHook where the game is mapped.
- **Fixed: `mapMarkerColour` changed nothing.** The game's colour native only colours blips that have another object
  behind them, and a marker has none. It now puts on one of the game's blip modifiers that sets a colour:
  `VH_MARKER_COLOUR_RED`, `_GREEN`, `_LIGHT_BLUE`, `_YELLOW`, `_GOLD`, `_ORANGE`, `_PURPLE`, `_PINK`, `_WHITE` and
  `_GREY`, and 0 takes it off again.
- **Debugging a running mod.** The console line `lua @MOD CODE` runs code inside a running Lua mod, and `menu` prints
  the menu tree, both through the control pipe. The MCP server in `tools/mcp.py` gets a `menu` tool and a `mod`
  argument for `lua`.
- **ViceHook.log is written on a thread of its own.** A plugin or Lua mod that logs a lot no longer holds up the
  game's frame while the disk catches up. A crash report still writes out every line that was waiting.
- **Fixed: `giveItem` with a count other than 2 sent the game a request it doesn't take.** The count now goes where
  the game reads it, with "exactly this amount".
- **The mod list:** `install.bat -ListMods` shows the mods on
  [projects.ethanaldrich.net/vicehook/mods/](https://projects.ethanaldrich.net/vicehook/mods/), and
  `install.bat -FromList <id>` installs one. It downloads the author's own GitHub release and refuses it unless its size
  and SHA-256 are the ones the list approved. A plain `.asi` zip goes in by the entry's copy rules, and
  `-RemoveMod <id>` takes it out again. The list links only; it hosts no files.
- **VISE's Luau scripts run on ViceHook.** The new `ViceLuau.asi` runs the `.luau` scripts written for VISE,
  unchanged, from `scripts\`: each in its own Luau VM with the `vise` functions, reloaded when you save one. All 51 of
  VISE 0.8.0's example scripts load. What isn't there yet answers "not in ViceHook yet" ([docs/luau.md](docs/luau.md)).
- **Any UI picture of the game.** `createTexture("game-picture:<name>")` loads a picture from the game's UI texture
  store by its name (or `game-picture:#<key>` by its key), at its own size and with its transparency. A plugin draws
  it with `drawImage` and frees it with `releaseTexture`. Phone wallpapers, icons and vehicle pictures all work this
  way, except pictures stored with one compression ViceHook can't read yet. In a Lua mod it's
  `vh.texture("game-picture:<name>")`.

## 0.16.0 (2026-12-18)

- **ViceMenu answers `vicehook.menu.tree`** with its pages, their items and values, and the page open now, so a
  tool on the control pipe can show the whole menu.
- **Fixed: no game pictures under a larp started away from the game's folder.** larp is started as
  `larp run "<game folder>\game_scarlett_master.exe"`, and ViceHook didn't look there for the game's picture store. It
  now checks the folders named on the layer's command line too.
- **Fixed: Mods > Install from a zip did nothing under Wine and Proton.** It used Windows' `tar.exe`, which they don't
  have. ViceMenu now reads the zip itself (stored or deflated, each file's CRC-32 checked), and uses `tar.exe` only for
  a zip it can't read (#78).
- **Fixed: the self-test's cash check failed on a wallet already at $20,000,** the most the cash cheat tops it up to.
  It now takes the wallet down to $10,000 first (#78).
- **`moneyGet` reads the stash and the bank the way the game totals them**, from the accounts' cash, not the stats
  the game keeps of them. Those stats often lag behind.
- **Fixed: ViceHook sometimes stayed off under larp-more-better** with "PLAYER_PED_ID, GET_FRAME_COUNT or
  GET_ID_OF_THIS_THREAD missing". The layer can finish a few native handlers after the game is mapped. ViceHook now
  scans again for up to 30 s before it gives up (#75).
- **Teleports to the waypoint and to landmarks hold you on the ground until it loads.** In one test the player
  was put on the ground and then fell through it, 138 m down.
- **Removed from ViceMenu: rounds for the weapon in hand, and "Who plays it" on Animations.** Neither worked in the
  game: the ammo kind never changed, and a clip didn't start on the nearest person. Clips play on you.
- **Text labels from plugins.** `textLabelSet` changes the text the game shows for a label, its own labels included,
  with no file rebuilt, and can change it again while it shows. `textLabelClear` gives the game's text back and
  `textLabelGet` reads what the game would show. A plugin's labels go when it reloads.
- **Mod packages with loose files.** A package's `data/` can be plain files in `data/<mount>/<path>`, with no
  `vicerpf-mod.json`. `install.bat -Mod` copies them to `loose\<id>` in the mods folder, where vicerpf's mod loader
  reads them in place of the game's, and `-RemoveMod` takes them out again. Nothing is rebuilt.
- **Lua mods without ViceMenu.** The zip has a new `ViceLua.asi` that runs the Lua mods in `scripts\` on its own, so
  they work with Kerosene or with no menu at all. When ViceMenu is loaded it stands aside and ViceMenu runs them as
  before, so a mod never runs twice. Without ViceMenu a mod's pages and `vh.ask_text` don't show, and the mods you
  switched off in ViceMenu stay off ([docs/lua-api.md](docs/lua-api.md#without-vicemenu)).
- **More for Lua mods:** clips from the game's animation dictionaries (`vh.anim`), fonts from files or Windows
  (`vh.font`), pictures from pixels (`vh.pixels`), a clip box for drawing (`vh.draw.clip`) and box outlines, the
  game's text labels (`vh.text_label`), a choice of up to four buttons on the HUD (`vh.hud.choices`, and
  `hudPromptFor` for plugins), `vh.on_unload` before a reload, moving a sound placed in the world
  (`vh.audio.move`, and `audioMove` for plugins), the story's missions (`vh.missions`), the pad's kind, the window's
  size, and a few smaller ones: `vh.store.keys` and `clear`, `vh.cancel_all`, `vh.mem_string`, `vh.native_id`,
  `vh.imports`, `vh.platform`, `vh.stats`. Widgets get a separator, two on a row, and colours of your own. All in
  [docs/lua-api.md](docs/lua-api.md).
- **An MCP server for the running game:** `tools/mcp.py` lets an MCP client (Claude Code, an editor) run console lines,
  natives and Lua, read `ViceHook.log`, take pictures, reload plugins and run self-test parts, all through the
  control pipe. See docs/CONSOLE.md.
- **New console lines** `where` (the mods folder and the log's path), `log [N] [TEXT]` (the log's last lines) and
  `lua CODE` (run Lua in the game's Lua host).

## 0.15.0 (2026-12-18)

- **Kerosene is the default menu in the installer.** `install.bat` asks: Kerosene (Enter), ViceMenu or none.
  `-Menu Kerosene|ViceMenu|None` picks without asking. Kerosene comes from its latest release on GitHub, checked
  against the release's SHA256SUMS file. Only `Kerosene.asi` and the `Kerosene` folder are copied. If the download
  or the check fails, ViceMenu is installed instead. A folder that has ViceMenu keeps it on an update. Kerosene
  doesn't run Lua mods, so pick ViceMenu for those.
- **The installer leaves VISE's own ViceHook.dll alone.** A mods folder with VISE's `ViceHook.dll` is kept as it is
  unless you give `-Replace`. VISE installed next to a layer's program is named and left as it is.
- **ViceHook's self-test runs without ViceMenu.** Its checks of ViceHook's own exports moved out of ViceMenu into a
  test plugin, `ViceHookTest.asi`, built with the repo and never in the zip. ViceMenu's self-test keeps its own checks
  (Lua mods, Garage, pages, keys). See docs/BUILDING.md.
- **Checks in a running game:** `tools/live.py` reloads a test plugin through the control pipe and runs one of its
  parts, so a changed plugin is checked in the game in seconds, with no restart between checks. See docs/CONSOLE.md.
- **Fixed: native calls through the control pipe** were refused ("called outside a script fiber"). The pipe's lines now
  run in the console's script, the console open or closed, so `GET_ENTITY_COORDS me false` sent through the pipe
  answers with the coordinates.
- **An API reference on the site:** a page for each export and each Lua `vh` function, made from the SDK's header and
  the Lua stubs by `tools/apidocs.py`, and the Lua cookbook as a page. CI fails when one has no page. A link such as
  `natives.html#ENTITY::GET_ENTITY_COORDS` now shows just that native.
- **Pictures from memory:** `createTextureFromPixels` makes a texture from pixels a plugin has in memory, with no file,
  and `setTexturePixels` gives it new ones, drawn from the next frame. By ACDevkit (#79).
- **Animation clips:** Animations > Clips plays 37,525 of the game's animations one by one, in six groups
  (dances, gestures, faces, club, sports, scenario loops). They loop until you stop them.
- **Fixed: no PlayStation pad under larp builds without SDL.** LarpCity's larp reads the DualSense through Windows' HID
  driver, so ViceHook, which listened to XInput and SDL only, saw no pad there: ViceMenu didn't open with RB + d-pad
  right and Lua widgets got no pad. ViceHook now also reads DualSense, DualSense Edge and DualShock 4 pads from their HID
  reports, over USB or Bluetooth.
- **Fonts from files, and any installed font.** `createFont` makes a font for `drawTextFont` from a `.ttf`, `.otf` or
  `.ttc` file, or from a family installed in Windows by its name, at any weight and italic; nothing is installed, and
  the file's font is the game's alone. `getTextWidthFont` measures text in it. On the software path (Wine) too.
  By ACDevkit (#82).
- **Animated GIFs.** A GIF of several frames plays when drawn, as browsers play it: each frame drawn over the last
  with the file's delays, disposal and loop count. A new frame repaints only the picture's own box. `getImageInfo`
  gives a picture's size, frame count and length; `drawImageFrame` draws one frame, for plugins that play it on their
  own clock. Checked in `overlaytest` on both paint paths, and in the new `animtest`. By ACDevkit (#82).
- **Fixed: the mouse did nothing in ViceMenu under larp's keyboard and mouse controls.** larp hides the cursor and
  pins it to the window's centre for its camera. While the menu is open there, the mouse now moves a pointer the menu
  draws, and the camera stops until the menu closes. Plugins get the same with `VH_BLOCK_MOUSE_POINTER`.
- **Fixed: a bodyguard that fell behind** only walked back, and late. More than 8 m behind, it now runs to you.
- **Fixed: the mouse wheel did nothing on short pages** in ViceMenu. It only scrolled a page longer than the menu.
  On a page that fits, the wheel now moves the selection a row a notch.
- **Fixed: a place teleport could leave you in the water** where a place's point lies at the water's edge. When the
  ground there is under water, you now go to the nearest dry ground within 150 m.
- **Fixed: two places landed you in the sea:** Corsair Key, area 10 and Abismo Key, neighbourhood 1. Their points
  are off the shore, so they're out of Places now.
- **Fixed: an interior high up could drop you to your death** before its floor loaded. Going into an interior now holds
  you still until it has, and puts you back where you were if there is still no floor.
- **Fixed: going into a far interior** sometimes gave up before it loaded. It now waits up to 15 s.
- **Fixed: `install.bat -Mod` with two mods.** The installer's help showed `-Mod a.zip -Mod b.zip`, which stops with an
  error. `install.bat -Mod a.zip,b.zip` now installs both.

## 0.14.2 (2026-12-17)

The same fixes as the 0.14.1 tag, which has no release: its release build stopped on a stale version in the
plugin template's NOTICE.md.

- **Fixed: the game stuttered with ViceMenu loaded** (since 0.12.0). ViceMenu subscribes to every event for its Lua
  mods, and ViceHook then checked for a mission twice a second by searching the game's script heaps, which takes 100
  to 300 ms on a long session. The check now runs only while a plugin or Lua mod listens for `mission_started` or
  `mission_ended`, and then at most 5% of the time.
  Thanks to the three players who sent their logs.
- **Drawing in the game's frame:** with `[overlay] in_frame=1`, ViceHook now hooks the game's frames once its hooks
  are ready, and draws there whichever window is in front.

## 0.14.0 (2026-12-17)

- **Drawing in the game's frame.** With `[overlay] in_frame=1` in `ViceHook.ini` the overlay is drawn into the game's
  own picture, so a game capture records the menu. Plugins draw there with Direct3D 12 through `presentRegister`,
  which hands them an open command list each frame.

- **The game's HUD.** `hudObjective` writes the game's own objective line (never over one of the game's), and
  `hudHint` shows the game's hint box with your words, `hudSubtitle` a subtitle line, `hudNotice`
  a tip or a toast, and `hudPrompt` a button prompt with your label.
  Lua mods get them as `vh.hud`.
- **Map markers:** `mapMarkerSprite`, `mapMarkerColour` and `mapMarkerScale` change a marker's icon, colour and size,
  and `mapMarkerInfo` reads back what the game holds for it.
- **The world.** `worldGetAll` lists every ped, vehicle, object and pickup the game has now, from its own lists.
- **Helpers for menus.** `giveItem` gives any inventory item with a count. `outfitSave` and `outfitApply` save what
  a ped wears and put it on any ped, and `spawnPedOutfit` makes a ped in it. `timecycleSet` and `timecycleClear` put
  the game's time-cycle modifiers on and off, `moneyGet` reads the wallet, the stash and both bank accounts, and `moneyAdd` pays money into the wallet
  or takes it out, or deposits it into the stash, the way the game does.
- **Sound.** Plugins play a WAV or MP3 with `audioPlay`, or at a place in the world with `audioPlayAt`, quieter with
  distance from the camera, and `audioStop` and `audioVolume` it. Lua mods get the same as `vh.audio.play`, `play_at`,
  `stop` and `volume`, for files in the mod's folder ([docs/lua-api.md](docs/lua-api.md#sound)).
- **Other launchers' packages:** `install.bat -Mod` takes Keystone's `mod.json` and VISE's `mods.json` packages for
  their plugins, and says why when it can't run one (a Luau mod, a Keystone script or framework).
- **Loader under four more names:** the loader zip has `other-names\` with `version.dll`, `winmm.dll`, `dinput8.dll`
  and `dxgi.dll`, for a program that doesn't import `xinput1_4.dll`. One that finds `<name>.next.dll` beside it (a
  proxy that was there first, renamed) passes its calls on to that, so both keep working.
- **The unknown-build drill:** `pretend_build` under `[debug]` in ViceHook.ini makes ViceHook take the game for another
  build, and the self-test part `drill` checks that everything tied to the known build switches off and says why
  ([docs/NEW-BUILD.md](docs/NEW-BUILD.md)).
- **Console:** `pad BUTTON [ms]` and `key KEY [ms]` press pad buttons and keys for test scripts, through the control
  pipe too, where they answer at once, also under the pause menu.
- **Fix:** a plugin with both VISE's and ScriptHook VI's entry points was started twice. It now starts once, on the VISE
  host.
- **Fix:** a native that faulted while holding the game's natives lock left it held, and the game hung on its next
  native. ViceHook now gives back what that native took.
- **ViceMenu: places.** Teleport > Places has 3,278 places from the map's shapes: its own regions with ground to stand on (1,088, 94 named
  from the game's text, the rest by the region they lie in) and 2,190 activity spots in 15 kinds (stunt jumps, shops,
  gas stations, photo spots ...), plus Nearest places, Back to where I was, Go to coordinates, and
  the game's own interiors (about 2,590), read from the game and named from the game's files.
- **ViceMenu: weather.** Every weather type the game can set (167), its 4,591 time-cycle presets, a lightning flash,
  thermal and night vision, and waves. The weather types now take at once (the old ones often didn't).
- **ViceMenu: player.** Switch to the other character, health regeneration (Off to x10), fill and unlimited focus,
  refill stamina, wallet, stash and bank (checking and savings, from the game's own stats), and heat. The game gives no
  health back by itself on this build, so regeneration's x2, x5 and x10 are the menu's own. Jason and Lucia's relationship (1 to 4). Armour, training levels and criminal profile can't be read
  on this game build; [docs/VICEMENU.md](docs/VICEMENU.md) says why.
- **ViceMenu: animations.** Player > Animations has 1,212 of the game's scenarios in 20 categories, named after the
  anim scenes they play, from the game's scenario files.
- **ViceMenu: loadouts.** Weapons > Loadouts saves the weapons you have (up to 20 loadouts) and gives them back, with
  four presets.
- **ViceMenu: pictures from your own game.** `tools/previews.py` draws a picture of every prop and of each vehicle
  the game has none for, from your copy of the game's models (vicerpf and Blender), into `VicePreviews`. The menu
  shows them beside the row.
- **ViceMenu: siren stages.** Vehicle > Siren turns a car's siren off, to lights only, or to lights and sound.
- **ViceMenu: every object.** Spawn > Props has every model under the game's props and vegetation: 26,566 (was about
  13,500), with prefabs, plants, rocks, the props in the two packs the story loads, and the flat cards the game draws for plants far away.
- **ViceMenu: bodyguards.** Spawn > Bodyguards makes or recruits up to 7, with follow, stay, attack and dismiss.
- **ViceMenu: garage.** Vehicle > Garage keeps every part a car has, for up to 200 cars (was the looks set in
  ViceMenu, for 10).
- **ViceMenu: vehicle.** Fly, auto drive, and drive me to the waypoint.
- **ViceMenu: gun modes.** A shot can delete, push, freeze, set on fire or teleport you to its target.
- **ViceMenu: spawn by name or key.** Type any model name or key on the Spawn page.
- **ViceMenu self-test:** landing is judged by a separate height probe, each part puts the weather, heat and position
  back, and checks that could not fail are now INFO lines.

## 0.13.0 (2026-12-16)

- **vicerpf mods from plugins:** `rpfModInstall`, `rpfModUninstall`, `rpfModList`, `rpfModJobState`,
  `rpfModJobOutput` and `rpfModInfo` run vicerpf.exe to install texture, label and map mods, one job at a time on a
  thread of ViceHook's own. What a job builds is used from the next start. The console has `rpfmod`.
  [docs/PLUGINS.md](docs/PLUGINS.md) "vicerpf mods" has an example.
- **vicerpf in the zip:** `vicerpf\` holds vicerpf 0.4.0 and its loader (vicerpf_mods.dll 0.1.0). install.bat copies
  them to `%LOCALAPPDATA%\ViceHook\vicerpf` for the exports above, and uses them for a package's `data\` without a
  download. When it does download vicerpf, it now gets 0.4.0 and the loader, both checked against their SHA-256.
- **ViceMenu: every ped.** The Peds list and Change model have every character kit in the game's files: 2,715
  models in 24 categories, 260 of them animals (was about 1,000). New in Change model: play as the nearest NPC, wear
  its look, saved looks (200), and abilities for when you are an animal (jump, attack, fly for birds).
- **VISE plugins:** an `.asi` that exports `vise_plugin_init` now loads with a VISE host table (ABI 1.8): ticks, HUD
  drawing, natives, events, scripts, keys, hooks and the log. ViceHook's own pages and pause menu rows for them are not
  there yet. [docs/PLUGINS.md](docs/PLUGINS.md) says what each function does here.
- **ScriptHook VI plugins:** an `.asi` that exports `shvi_plugin_load` now loads with a table at ABI 1.14: scripts,
  ticks, keys, natives by id or name, notifications, pictures, input blocks, spawning a ped, and finding, calling and
  hooking game functions. The functions ViceHook has no part for yet say so.
- **New game builds:** `selftest.exe --report <exe>` and `tools/newbuild.ps1` say what a new build changed.
  Spawning, giving a weapon and phone tiles stay off on a build ViceHook doesn't know.

## 0.12.0 (2026-12-16)

From this release on, the plugin SDK's changes come under three headings. **SDK: added** is new exports, macros and
lists. **SDK: contract fixes** is where the header or docs said something the code didn't do. **SDK: behaviour
changes** is where an existing export now does something different.

### SDK: added

- 22 exports, each with its thread rule in `main.h`: `getMouseState` and `getPadKind`; the event bus
  (`eventSubscribe`, `eventUnsubscribe`, `eventEmit`); menu pages of a plugin's own (`menuPageAdd`, `menuItemAdd`,
  `menuItemSet`, `menuPageOpen`, and the calls a menu uses to show them); `memRead`, `memWrite`, `hookInstall`,
  `hookRemove`, `patternFind`, `getGameImage`; and `getPluginTime`. `VhMouse` (24 bytes) keeps its size for good.
- `getHookFeature(name)`: 1 when an export works in this game, 0 when this ViceHook has it but it can't work here, -1
  when it isn't an export.
- **The interface as a list:** `sdk/abi/exports.txt` has every export with its first release and declaration, and
  `sdk/abi/natives.txt` every native name. `tools/abi.py check` fails CI when a line is removed or changed. A renamed
  native keeps its old name as an alias. The conformance plugin (`ViceHookConformance.asi`, a zip of its own on the
  release page) checks any ViceHook.dll in the game against the export list.
- `main.h` and `types.h` compile as plain C11, for bindings in Rust, Zig or C#.
- `VH_DEPRECATED("why")` marks a retired export. It keeps working, and the compiler warns.

### SDK: contract fixes

- The "Since" notes in `main.h` and docs/PLUGINS.md now match the releases: `blockGameKey`, `getNativeCount`,
  `getLayerName`, `getLogPath` and `getPatterns` came in 0.9.0, not 0.7.0, and `addStoryCash` in 0.5.0.
- `VhPad` (12 bytes) and `VhFlow` (16 bytes) keep their sizes for good, and the header checks that at build time.
- Every export's thread rule is written in `main.h`, and the code now keeps it. The script thread's exports
  (`getPadState`, `nativeWatch`, `holdGameSaves`, `setHookKey`, the story, flow and vehicle part calls) refuse a call
  from another thread instead of racing the game's tick. The drawing calls, `blockGameInput` and `blockGameKey` are
  safe from any thread: before, a draw from another thread could corrupt the frame's list.

### Other

- **Change model after an autosave (#72):** the game's autosave still takes you back to your own character first, so
  the save loads as the right lead. Now ViceMenu puts you back in the model once the save is written. Choosing Back to
  my own character before then keeps you as yourself.
- The event bus: a poll that can't read the autosave's state no longer makes ViceHook miss the `save_done` after it,
  and Lua mods get the bus's events from the start, also during ViceMenu's self-test.
- **Lua: a cookbook.** [docs/cookbook.md](docs/cookbook.md) has 61 short mods, one job each, and 15 new example mods
  are in [examples/](examples) with their own tests. CI runs every recipe and every example offline.
- **Lua: drawing.** `vh.draw.rect`, `line`, `poly`, `text` (six fonts, three alignments) and `image` draw on the
  screen from a mod, as ViceHook's overlay calls do. `vh.texture(name)` loads a picture from the mod's own folder and
  `vh.text_width(text, size)` measures text. [examples/hud](examples/hud) is a small HUD with a picture. The Lua
  template's stand-in game records the drawing in `fake.draws`.
- **ViceMenu: 13 languages.** English, Arabic, Chinese (Simplified and Traditional), French, German, Japanese,
  Korean, Polish, Portuguese (Brazil), Russian, Spanish and Turkish, each a file in `lang/`. All but English are
  machine-made and marked so. A file in `ViceMenu-lang` beside ViceMenu.asi adds a language without a rebuild.
- **ViceMenu: the look.** Six accent colours and five layouts (Left, Right, Centre, Compact, Sidebar) on Misc, and
  `ViceMenu.theme` for your own colours, banner and font, read again when you save it. overlaytest renders each
  layout.
- **ViceMenu: the mouse.** Hover, click, drag through a choice's options, scroll with the wheel, right click to go
  back. Clicks over the menu are kept from the game. For plugins: `getMouseState` and `blockGameInput(VH_BLOCK_MOUSE)`;
  for Lua: `vh.block_input("mouse")`, and a `vh.ui` window keeps clicks over it from the game.
- **For launchers:** every release has `vicehook-bundle.json`, with the zip's and each file's SHA-256 and where
  each file goes. The latest one is always at `releases/latest/download/vicehook-bundle.json`.
  [docs/LAUNCHERS.md](docs/LAUNCHERS.md) says how to use it.
- **Installer for Linux:** `install.sh` finds the Wine and Proton prefixes (Steam, Lutris, Heroic, Bottles, umu)
  and installs into the layers' mods folders there. CI runs it against made-up prefixes.
- **Installer: -Update, -Doctor, -Toggle, -Uninstall.** `-Update` downloads the latest release and checks its
  SHA-256 first. `-Doctor` says what's wrong in each mods folder. `-Toggle` turns a file off or on. `-Uninstall`
  removes what the installer put there, from `ViceHook-installed.json`. A file that can't be copied puts the ones
  copied before it back, so a folder keeps a pair that runs together. Also fixed: `Expand-Archive` failed when
  install.bat was started from PowerShell 7.
- **ViceMenu: Mods.** Every Lua mod and plugin on one page, each with a switch, its version, time per frame and
  errors, its settings, a check for a newer version and Remove (to the Recycle Bin). Install a Lua mod zip or a
  package without game data from Downloads, without leaving the game. Lua mods: `repo = owner/name` in manifest.ini.
- **ViceMenu: the Time page is a Lua mod now**, built into ViceMenu.asi. It works and saves as before, and
  hotkeys and favourites on its options still work. Its three settings move from ViceMenu.ini to
  `scripts\time\store.json` the first time. A `scripts\time\` folder of your own replaces it. For contributors:
  each page has a file in `menu/pages/`.
- **ViceMenu: profiles.** Misc → Profiles saves every setting under a name and switches to it at once. Also "Turn
  everything off" and "Reset every setting".
- **ViceMenu: key bindings.** Any option can have a hotkey now, choices and pages too. Hold Ctrl, Shift or Alt for a
  key combination, or two pad buttons for a pad combo. Keys → Hotkeys sets where each one works: anywhere, on foot or
  in a vehicle. Old `[hotkeys]` lines read as before.
- **ViceMenu: help on every line.** The selected option says what it does in a line or two under the menu, in your
  language. New options carry a NEW badge, risky ones EXPERIMENTAL. The key hints show PlayStation buttons when a
  PlayStation pad was used last. For plugins: `getPadKind`.
- **ViceMenu: favourite options.** Num * or Y on any toggle, action or choice adds it to Favourites, now the first
  line of the main page. Kept in ViceMenu.ini.
- **ViceMenu: search finds options too.** Every option on every page, by its name, its page's title or its English
  name, and it works from the search page.
- **Lua: settings.** `vh.settings{...}` makes a mod's settings page from one table and keeps the values with
  `vh.store`. ViceMenu > Lua mods lists it under the mod. `vh.page(title, "settings")` marks any page so. Garage 1.2.0
  has its two options there.
- **Lua: widgets.** `vh.ui.window` with `label`, `button`, `checkbox`, `slider`, `text_input` and `list`, used with
  the mouse, the keys or a pad. [examples/settings-window](examples/settings-window) is a settings window with tests
  for all three. The stand-in game has the same widgets (`tools/vh.lua`).
- **Lua: input.** `vh.key_down`, `vh.key_pressed`, `vh.on_key(fn)`, `vh.pad()`, `vh.mouse()` and
  `vh.block_input("keyboard" / "pad" / key)`. In the stand-in game: `fake.key`, `fake.pad_state`, `fake.mouse_state`,
  `fake.blocked`.
- **Lua: timers.** `vh.after(ms, fn)`, `vh.every(ms, fn)`, `vh.cancel(id)`, `vh.wait(ms)` inside a timer's function
  (it runs as a coroutine), and `vh.game_time()`. The stand-in game runs them in `fake.frame`.
- **For plugins: an event bus.** `eventSubscribe`, `eventUnsubscribe` and `eventEmit`: a name and a UTF-8 text (JSON by
  convention) up to 32 KiB, queued from any thread and handed to each subscriber on the script thread in the next
  frame. A handler that faults is unsubscribed; a reload drops a plugin's subscriptions. ViceHook raises the game's
  events itself: `player_spawned`, `player_died`, `entered_vehicle`, `left_vehicle`, `wanted_changed`,
  `mission_started`, `mission_ended`, `save_started`, `save_done`. ViceMenu adds `menu_opened`, `menu_closed`,
  `mod_loaded` and `mods_reloading`.
- **For plugins: menu pages.** `menuPageAdd` and `menuItemAdd` (action, toggle, choice, slider, link, info),
  `menuItemSet` and `menuPageOpen` put a plugin's pages in ViceMenu > Plugins, so a plugin needs no menu of its own.
  The registry is in ViceHook.dll and any menu can read it. A reload removes a plugin's pages. The C++ template uses it
  now instead of drawing its own menu, and needs ViceHook 0.12.0.
- **For plugins: hooks and patterns.** `hookInstall` (with the bytes the plugin expects at the target) and
  `hookRemove`, removed for a plugin when it is unloaded and refused while ViceHook stands down; `patternFind` in the
  game's code and `getGameImage`.
- **A control pipe**, off unless ViceHook.ini has `[pipe] on = 1`: `\\.\pipe\ViceHook` takes console lines from
  programs of the same Windows user on this PC and answers each with one line of JSON. For editors, macro pads and
  scripts. The console also has `perf`.
- **A crash report.** When the game dies of a crash nothing caught, `ViceHook-crash.txt` beside ViceHook.dll names
  the module it happened in (with the offset), the loaded plugins and the last natives plugins called. Written
  locally, never sent. `crashtest` checks it in CI.
- **Time per plugin.** ViceHook times each plugin's scripts and handlers. `getPluginTime` gives a plugin's ms per frame,
  the console's `perf` lists them, and one over 5 ms is named once in ViceHook.log.
- **A plugin that keeps crashing is switched off.** A fault in a plugin's script, keyboard handler, event handler,
  menu callback or native watcher stops that piece only; the third switches the plugin off (named in the log and a
  notification, `VH_PLUGIN_SWITCHED_OFF` in `getPluginInfo`) and the others keep running. Keyboard handlers were not
  guarded before.
- **For plugins: guarded memory.** `memRead` and `memWrite` return FALSE instead of crashing on an address that isn't
  readable or writable memory. `memWrite` never writes code pages and refuses while ViceHook stands down.
- **Lua: events and JSON.** `vh.on(name, fn)`, `vh.off(id)`, `vh.emit(name, value)` on the same bus, so Lua mods and
  plugins talk to each other; `vh.json.encode` and `vh.json.decode`. The stand-in game: `fake.event`, `fake.emitted`.
- The Lua instruction limit's error names the looping function's own line.
- **Lua: storage.** `vh.store.get(key, default)`, `vh.store.set(key, value)` and `vh.store.delete(key)` keep values in
  the mod's `store.json` across reloads and restarts. A broken file is set aside as `store.json.bad` and the mod still
  loads. The stand-in game keeps it in `fake.files["store.json"]`.
- **Lua: modules and calls between mods.** `require(name)` loads a module from the mod's folder or a shared
  `scripts\lib`, and refuses any name that could reach outside them. `vh.exports.<name> = fn` offers a function and
  `vh.import(mod)` calls another mod's, with arguments and results copied. [examples/exports](examples/exports) has a
  bank and a shop. The stand-in game: `require` and `fake.imports`.
- **Lua: natives by id and pointer arguments.** `vh.native(0x...)` calls a native by its id; one natives.h doesn't
  name gets its arguments as they are and gives its raw result. `vh.buffer(size)` is memory for a pointer argument,
  read back with `buf:i32`, `f32`, `entity`, `vector`, `string` and the rest. `vh.api` (2), `vh.has(name)`, a
  `min_api` line in manifest.ini, `vh.joaat` and `vh.model_hash`. The stand-in game: `fake.natives_by_id`.
- **Lua: edit a mod while the game runs.** ViceMenu reloads a mod by itself when its `.lua` files change, that mod
  alone. An edit that doesn't load leaves the running version on, and says why. `vh.keep(name, value)` and
  `vh.kept(name)` carry values through a reload.
- **Lua: game features.** Map markers (`vh.marker_add`, `marker_add_for`, `marker_move`, `marker_remove`,
  `marker_name`), phone tiles (`vh.phone_app_add`, `remove`, `shown`), the story flow (`vh.flow_state`, `flow_active`,
  `vh.flow("pass ...")`), save holds (`vh.hold_saves`, `vh.autosave_running`), `vh.give_weapon`, `vh.mem_read` and
  `vh.game_base`, each as ViceHook's plugin function. The stand-in game has them all.
- **Lua: editor stubs.** `tools/vh.d.lua` in the Lua template and Garage: the whole `vh` API and all 6,829 native
  names as type stubs for the Lua language server, made by `tools/luanatives.py`. luatest checks it names every
  function the host has; the template's tests check the stand-in game has each one.
- **Lua: time and memory per mod.** ViceMenu times each mod; one over 5 ms a frame is named once in the log and a
  notification, ViceMenu > Lua mods > Time per frame lists them, and `vh.perf()` gives a mod its own. ViceMenu.ini
  `[lua] memory_mb` sets each mod's memory cap (64 MB by default).
- `vh.write_file` and `vh.store` try the final rename a few more times when another program (a virus scanner) holds
  the old file for a moment.
- **Mod packages:** one zip with `vicemod.json` and up to three parts: plugins (`asi/`), a Lua mod (`scripts/<id>/`)
  and changed game data (`data/`, installed through vicerpf). `install.bat -Mod` installs it and `-RemoveMod <id>`
  removes it. `tools/vicemod.ps1` makes one. See docs/PACKAGE.md.
- The installer uses `VICTORY_HOME` when it is set, as VIctory does.
- ViceMenu shows the game's own pictures for vehicles, rims, props and inventory items where available, with optional local images as a fallback (#66).
- CI loads plugins built against the 0.1.0 and 0.6.0 SDKs on today's ViceHook.dll.

## 0.11.0 (2026-12-16)

- **For plugins: nine drawing and script calls:** `drawTextFont` (six fonts), `drawPoly`, `drawLine`, `beginMask` and
  `endMask` (an opacity grid over what is drawn between them), `drawImageAdd` (an additive glow), `preloadTextures`,
  `releaseTexture` and `scriptRegisterAdditionalThread`. Each refuses a NaN, an infinity or a number past 1e6. ViceMenu's self-test has a `draw` part for them.
- **The optional loader** (`xinput1_4.dll`, a zip of its own on the release page) loads ViceHook under a layer with
  no mods loader of its own. Today that is GIMZZY's larp build. It passes XInput on to the system's DLL. ACDevkit
  wrote it for Kerosene. `install.bat -Loader <folder>` places it after a backup of anything there, and
  `-RemoveLoader <folder>` takes it out again. See [loader/LOADER.md](loader/LOADER.md).
- **Releases are built by GitHub Actions from the tag** and every file is attested. `gh attestation verify <file> -R
  0x000NULL/vicehook` shows a file came from this repo's release workflow. Both READMEs say how to check a download.
- `scriptRegister` ignores a null main function instead of starting a script that crashes.
- MinHook is fetched by commit, not by its tag, which can be moved.
- Software drawing (Wine): a line is at least one pixel wide.

## 0.10.1 (2026-12-15)

- **Fix: under Wine's X11 driver the menu was hidden behind a borderless-fullscreen game.** There the overlay window
  has the game's window as its owner, so the window manager keeps it above the game (native X11, XWayland,
  Gamescope); on Windows, and under Proton's Wayland driver, it still has none (see 0.10.0). By XandarNull (#60).
- Docs: a shorter README, with the manual moved to docs/ (INSTALL, VICEMENU, CONSOLE, PLUGINS, SHIPPING, BUILDING,
  TEST-LOG); the release zip carries docs/.

## 0.10.0 (2026-12-15)

- **For plugins: map markers.** `mapMarkerAdd(pos, style)` puts a marker of the plugin's own on the map and the
  minimap, `mapMarkerAddForEntity(entity, style)` one that follows an entity (ViceHook moves it every frame),
  `mapMarkerMove(id, pos)` moves one and `mapMarkerRemove(id)` takes it off; a plugin reload removes them all.
  `style` picks the look: `VH_MARKER_WAYPOINT` (a pin), `VH_MARKER_FRIENDLY` (a blue dot), `VH_MARKER_OBJECTIVE` (a
  pink dot) and `VH_MARKER_SAFEHOUSE` were seen drawn in game under VODKA (larp) on 2026-12-15. They use
  `BLIP_ADD_FOR_COORDS`, `SET_BLIP_COORDS` and `REMOVE_BLIP` (which takes a pointer to the id). What was tried is in
  [docs/research/peds-blips-mission-flag.md](docs/research/peds-blips-mission-flag.md). ViceMenu's self-test has a
  `marker` part for them. `mapMarkerName(id, label)` names one on the map with the text of one of the game's text
  labels. No colour of the plugin's own: the native for it changed nothing.
- Docs: [docs/research/peds-blips-mission-flag.md](docs/research/peds-blips-mission-flag.md), what
  `TASK_GO_TO_COORD_ANY_MEANS`, `SET_BLOCKING_OF_NON_TEMPORARY_EVENTS`, `SET_ENTITY_COORDS` on a ped,
  `_BLIP_ADD_FOR_STYLE` and `SET_MISSION_FLAG` did in game under VODKA (larp) on 2026-12-13, from a plugin; the README
  notes `flow stop` / `flow start` tried the same day.
- **Console: `flow jump` warns** in its help and output that it triggers real autosaves of the jumped chapter state
  and that a jump from inside a mission does not end the mission's script cleanly: back up the saves and jump from
  free roam (seen under VODKA, issue #20).
- **For plugins: `getTextWidth(text, size)`**, how wide `drawText` draws a text, in the same 0..1 window units, measured
  with the text path in use (DirectWrite, or GDI where the overlay draws in software), to lay out text beside text.
- **Fix: a ped from `spawnPed` was hidden.** The game creates it with `IS_ENTITY_VISIBLE` false (seen under larp on
  2026-12-13: the console's `spawn ped`, a plugin's `spawnPed`), so `spawnPed` now calls `SET_ENTITY_VISIBLE` on it;
  that covers the console, ViceMenu's Peds and Change model, and Lua's `vh.spawn_ped`. The self-test's ped and prop
  checks only looked at whether the entity exists: they now ask `IS_ENTITY_VISIBLE` too (a vehicle reads not visible
  for its first seconds, so its check still asks only that it exists).
- **Tracer: what a pointer argument points to.** A `trace` line now ends with the 4 cells behind each `Any` argument
  after the call (`*arg1 = ...`), so a buffer a native fills (a message, a vector) shows in `ViceTrace.log`; a call
  is distinct by those cells rather than by the buffer's address.
- **For plugins: `keyToText(vk, buf, n)`**, the text a key press types with the modifiers held now, as the console
  works it out (the console now calls it), for a plugin's own text input.
- **For plugins: `unloadHandlerRegister(module, handler)`**: the handler runs on the script thread, where natives
  work, just before a reload (Insert, `reload`, `pluginsReload()`) unloads the plugin, so it can put the game back as
  it found it. It can't wait, and it is not run when the game exits.
- **For plugins: `getFlowState(&flow)`, `setFlowRunning(run)` and `getFlowActiveNodes(out, cap)`**: the story flow's
  state as values (IsRunning, whether the runner ticks, the controller's busy byte, the active nodes), and StopFlow /
  StartFlow with a start refused while a mission holds the runner (unless `setFlowRunning` itself stopped a flow
  that was ticking), so a plugin no longer searches `flowRun`'s English lines. ViceMenu's "Missions on offer" page reads the active nodes with it: it looked for `0x` before each id in
  `flow active`'s lines, which print ids without it.
- **For plugins: `nativeWatch(id, watcher)`**: the plugin's `watcher` is called after each call a game script makes to
  that native, with the arguments as passed and the result, through the tracer's hook (calls by ViceHook and plugins
  are not shown). Until now a plugin could only read that from `ViceTrace.log`. A reload forgets every watcher.
- **#18, still open after 0.9.0 and 0.9.1: "Give every weapon" gives the weapon wheel's 96 weapons**, no longer the tools
  (binoculars, camera, gas can...), sports items (balls, golf clubs, fishing rod...) and the uncategorised Other
  items. afkarxyz's 0.9.0 log shows the 117 gives ran once, so repeated presses weren't the cause; with those items
  given too, picking unarmed kept switching weapons. Each is still given alone or with "Give all of these". Run in
  game on 1.0.2.1 under VODKA: "Gave 96 of 96 weapons", and the player stayed unarmed.
- **ViceMenu: Walk on water** (Player page, on foot): nine invisible blocks follow you at the calm water level, so
  you walk on the surface; switched off, they are deleted. By M-Rocchinotti.
- **Example Lua mod: [examples/position-recorder/](examples/position-recorder/)** records your position on foot to a
  tab-separated file, with its own offline test (run in CI). By Kabosune.
- **ViceMenu: optional pictures** beside the highlighted vehicle, prop or weapon (spawn lists, Search, Favourites,
  Garage, Give weapons), from a `VicePreviews` folder beside `ViceMenu.asi`; none ship with ViceHook (the README links
  afkarxyz's pack). By afkarxyz.
- **Overlay: images** keep their id when a plugin registers the same file again (a reload), and at most 64 stay
  decoded: the one drawn longest ago is let go and decoded again when next drawn, so a menu that shows thousands no
  longer holds them all in memory.
- **For plugins: `phoneAppAdd(id, icon)` and `phoneAppRemove(id)`**: a tile of the plugin's own on the in-game phone's
  home screen, after the game's, each time the phone opens. The game gives it focus and reports its id in
  `ITEM_FOCUSED` like any other tile; it shows no name for it and opens nothing when it is selected, so the plugin (or
  a UI mod) reacts to the events itself. `icon` is the name64 of a tiled texture's name. Up to six; a reload removes
  them. Nothing is added when the game's app list is not as ViceHook expects (ViceHook.log says so once), or when a
  garbage collection ran while the tile was made; `phoneAppShown(id)` says how many times the tile was put there.
  The name and the screen behind a tile come from a UI mod. ViceMenu's self-test has a `phone` part for it, which opens the phone, moves to the tile and selects it by itself.
  With `perf_log` the cost of the tile code goes to `ViceHook.log` every 10 s.
- **Example: [examples/phone-app/](examples/phone-app/)**, an app of a plugin's own on the phone, end to end: the
  plugin adds the tile and tells the UI when it has focus, and `tools/make_mod.py` makes the UI mod (the tile's name,
  select opens a screen, Back returns to the home screen) from stock layout files converted with vicerpf.
- **Pads: no 4 ms hitch every 2 s without an Xbox pad.** Empty XInput slots are asked again half a second apart
  instead of all in one frame (Kerosene issue #119). By ACDevkit.
- **Version info on ViceHook.dll and ViceMenu.asi** (Properties > Details: product, version, publisher, licence,
  source), read from `kHookVersion` in `src/core.cpp` when CMake configures (CMake reconfigures when it changes). By ACDevkit.
- **Fix: the game greyed out as "not responding" while a menu was open.** The overlay window had the game's window
  as its owner, which tied the overlay thread's input to the game's; it now has none (found by DeVerino-DVR,
  [Kerosene issue #47](https://github.com/ACDevkit/Kerosene/issues/47)). By ACDevkit.
- **Overlay: on the game in front, or in plain view.** Which window it covers is decided on every pass; with another
  program in front (Discord on a second monitor) and nothing of it over the game, the overlay stays, toasts count as
  seen and pad buttons reach plugins (keyboard keys only with the game in front); `gameInView()` says so. Physical
  pixels (per-monitor DPI) on any monitor (an `overlay-legacy-dpi.txt` file beside `ViceHook.dll` turns that off);
  `ViceHook.log` says where it went and why a drawn menu isn't shown. By ACDevkit.
- **Overlay: not shown twice under Lossless Scaling or Magpie.** Kept out of their capture (Windows 10 2004 and
  later) and drawn over their scaled picture (Kerosene issue #61); raised to the top only when another window covers
  it. By ACDevkit.
- **Overlay: repainted only where it changed** (`src/overlay_dirty.h`, `dirtytest`), into a software Direct2D target;
  `perf_log` times the repaints. By ACDevkit.

## 0.9.1 (2026-12-13)

- **Every Xbox compatibility layer.** [docs/COMPAT.md](docs/COMPAT.md) says which layers ViceHook works with and lists
  the runs, with evidence; a **Compatibility report** issue form adds one. The new rule for a PC build (below) skips a
  layer's own exe of 64 MB or more (VODKA's is): ViceHook waits for the layer to map the title. The README's
  layer table names GIMZZY's larp and Nerr and links larp's own home; the VIctory-NVIDIA link is gone (taken down
  2026-12-01).
- **Ready for a PC build** ([docs/NEW-BUILD.md](docs/NEW-BUILD.md), the steps for any new build). The game is found by
  a `game_<platform>_master.pdb` PDB name (any platform, not only Xbox's `game_scarlett_master.pdb`), or as the
  process's own exe when it holds the game's native handlers, and the log says which rule matched. The builds ViceHook knows are one table
  in src/core.cpp; About and the log name the build ("Xbox Series 1.0.2.1"), and SDK `getGameBuildName` and
  `gameStoryKnown` give it to plugins. Loaded by an ASI loader, ViceHook does not load an `.asi` the loader already
  loaded. With BattlEye or EasyAntiCheat in the process ViceHook stays off (or stands down if one loads
  later): it is for offline story mode only. None of this has met a PC build yet.
- **Self-test: a last line to quote.** `selftest: done: N PASS, M FAIL; ViceHook x.y.z release|dev <commit>; game
  build ...; layer ...`, for docs/COMPAT.md and the new compatibility report form (GitHub issues).
- **Story: 38 more missions named** (220 of 266). Their titles come from the game's offer definitions, where the
  save editor now reads them. `menu/storylist.h` now lists all 266 missions, with each one's story `order`; a
  mission without a known title has an empty title, and ViceMenu's Story pages leave those out.
- **Lua: `vh.change_model(key)` and `vh.back_to_own()`**, ViceMenu's Change model for Lua mods (a ped model key from
  `vh.find_model`; on foot only; false when it can't, and ViceMenu says why). `fake-game.lua` has them too, so a
  mod's offline tests can use them: the stand-in player becomes a new ped and `fake.own` keeps their own.
- Self-test: the saved-position check allows 1.5 m (a car just spawned is still settling; it was 1.1 m off once).
- **Change model, tried further in game (2026-12-12, VIctory):** a mission that starts while changed runs normally and
  its lead switch takes the player out of the model. A save made as a model (the game autosaves in free roam) loaded as
  the other lead: Lucia instead of Jason. The page now says so in a second line, and Back to my own character, or a new
  change, deletes the model's ped when the game has switched the player away from it.
- **Save guard: the game's saves wait while you are a model.** A save made as a model can load as the other lead, so
  while you are one, ViceMenu holds the game's free-roam autosave and its `_QUEUE_SAVEGAME_OPERATION` saves (ops 0 and
  1). When one waits, ViceMenu takes you back to your own character ("The game is saving: you are your own character
  again") and the save goes through. Tried in game on 2026-12-13 under VIctory, on a copy of the "What's in the Bag?"
  autosave (Lucia): the autosave came 50 s after the change, waited, and was written once Lucia was back, with her as
  the lead. A first build that held only `_QUEUE_SAVEGAME_OPERATION` let it through, and that save had no lead.
  Change model says "The game is saving: try again in a moment" while the game is saving. Not held: a save from the
  pause menu (go back before you save there). In a vehicle, the save waits until you get out. A held save the game
  still refuses after 10 s is dropped, and the game asks again later; so is an autosave held when the game itself
  switches the player (a mission start, a load). `CHANGE_PLAYER_PED` called by a Lua mod or plugin itself is not
  guarded; `vh.change_model` is.
- **SDK: `holdGameSaves(ms)`, `dropHeldSaves(bits)` and `autosaveRunning()`**, the save guard's parts, for a plugin that
  changes the player itself (ViceMenu holds only while its Change model is in use). A new engine pattern,
  `autosave_job`, finds the autosave (7 patterns now).
- Self-test: `guard` in `ViceMenu.selftest` changes to a model, waits for the game's own autosave, and checks that it
  waited for Back to my own character and then went through.
- Self-test: `edge` in `ViceMenu.selftest` runs Change model, a story autosave while changed, then 20 minutes of
  logging while the story is driven from the console (a `ViceMenu.back` file asks for Back). The Change model checks
  take a seated player out of the vehicle first (moving the ped when getting out doesn't work).
- Retest: Copy for bug report passes with the screen unlocked (it failed only with the session locked).
- **ViceMenu says when its ViceHook.dll can't run it.** Under an older `ViceHook.dll`, or another project's build
  (several mods ship one, and a mod's installer may put it over ViceHook's), Windows refused ViceMenu with error 127
  and nothing showed in game. ViceMenu now loads anyway (it delay-loads `ViceHook.dll`), logs which `ViceHook.dll` it
  got and what that one lacks, and shows "ViceHook x.y.z can't run this ViceMenu: see ViceHook.log" and where to get
  ViceHook, at start and on each press of its open key (under 0.1.0, which has no toasts, it only logs). The menu stays
  off and `ViceMenu.ini` is left alone.
- **Installer: it checks the `ViceHook.dll` it replaces.** `install.bat` reads the one already in each mods folder,
  never loading it, and knows every official build by its SHA-256. An older official ViceHook is replaced as before; a
  newer one is kept, with its ViceMenu. A `ViceHook.dll` another mod put there (a build of ACDevkit's fork, as
  Kerosene, Riptide, SunBurn and others ship; VISE's shim; a rebuild) is replaced, and the installer names the mod that
  probably put it there: that mod's installer or updater may put its copy back, and ViceMenu then says so in game. A
  folder is left as it is when its `ViceHook.dll` isn't ViceHook at all (mimilopa's VIceHook has the same file name),
  or when Leonida Undead's `ZombieMode.asi` needs the build beside it. `install.bat -Replace` installs there anyway,
  and over a newer ViceHook.
- **Installer: backups.** Every replaced file that isn't an official build, `ViceMenu.asi` included, is first copied
  to `ViceHook-backup` beside the mods folder, never over an earlier backup (a name already taken gets the time, then
  -2, -3). A file that can't be backed up is not replaced. When `ViceHook.dll` can't be replaced (the game is running
  it, it can't be backed up, or it is turned off in VODKA's launcher), the new `ViceMenu.asi` isn't copied there
  either: it can't run on the old one.
- **Installer: a dry run gives the same answer.** A file the game holds is found before anything is copied, in
  `-DryRun` too, so a dry run prints the same lines and exit code as a real run, unless a write then fails for a
  reason it can't see without writing (no write access, a full disk, a read-only file the game holds); the last line
  counts the files not installed. A second ViceHook in a folder (a renamed copy) is named, and a file turned off in
  VODKA's launcher (`.disabled`, `.off`) stays off. Started from a PowerShell 7 prompt, the installer no longer stops
  at the first folder that already has ViceHook (`Get-FileHash` is missing there).
- **Installer: larp's and VODKA's other mods folders.** larp and VODKA run the first `ViceHook.dll` in their mods
  folders, so of one larp's or VODKA's folders the installer updates only those that already hold ViceHook or a
  `ViceMenu.ini`: a new copy in a folder loaded earlier would run instead, without the settings and mods beside yours.
  With none, a new install goes to the first folder larp loads (beside `bin` for a `larp.exe` in `bin`), or beside
  `vodka.exe`. The installer says when the `xinput1_4.dll` loader that Kerosene and others ship sits beside `larp.exe`
  or `vodka.exe` (it starts this ViceHook too). It warns about a `ViceHook.dll` beside `larp.exe`
  (Riptide's layout), about a folder larp loads first that holds another one, and, when that folder is kept as it is,
  that the `ViceMenu.asi` after it can't run on its `ViceHook.dll`. When it finds no `larp.exe`, it says where else to
  look. VODKA: `%LOCALAPPDATA%\VODKA\mods` (where its setup installs) and the extra mods folder set in its launcher.
- **ViceHook names its build.** SDK `getHookBuild` gives the build as text: `0.9.1 release 1a2b3c4` when
  `tools/release.ps1` built it, `0.9.1 dev 1a2b3c4` for any other build (`-dirty` with uncommitted changes; `unknown`
  for the commit outside ViceHook's own git checkout, such as a copy vendored into another project). `ViceHook.log`'s
  first line reads `ViceHook 0.9.1 (release 1a2b3c4) in <folder>`, and ViceMenu's About page, Copy for bug report and
  the self-test's last line show the build. "release" only says how a file was built: the SHA-256 on the release page
  proves it official. The bug report form asks where `ViceHook.dll` came from.
- **One ViceHook per process.** Plugins use the first module loaded as `ViceHook.dll`, so a renamed copy of 0.9.1 or
  newer, or a second such `ViceHook.dll` from another folder, now stays off: it hooks nothing, loads no plugins and says
  why in a log of its own beside it (`ViceHook.dll.log`, or `<name>.log` for a renamed copy; never `ViceHook.log`), and
  in the running copy's log. The plugins beside a copy in another folder don't load (before 0.9.1 that copy loaded
  them): both logs name them and the folder to move them to. An older build or another project's build still runs in
  full. When one of those loaded first, the 0.9.1 copy is the one that stays off, and both logs say to remove or move
  the first (and to rename the 0.9.1 copy `ViceHook.dll` if it has another name, or, with Leonida Undead's
  `ZombieMode.asi` beside the first, that it needs that one); the plugins beside the 0.9.1 copy load once it runs. A
  running 0.9.1 reports any other ViceHook in the process, under any name and of any build (a module exporting
  `scriptRegister` and `getHookVersion`), once: "A second ViceHook (<path>) is loaded: remove it" in the log (about a
  newer copy, which stays off, it says to put that one in its place), and "A second ViceHook is loaded: see
  ViceHook.log" on screen.
- **A plugin that needs a function this ViceHook lacks says which.** When an `.asi` fails to load with Windows error
  127, ViceHook reads its imports (nothing in it runs) and names the ViceHook functions it needs that this build
  doesn't have in `ViceHook.log`, and says on screen that it didn't load. Before, the log gave only the error number,
  read after another call that could change it. `getPluginInfo` gives the same errors as before.
- **Toasts wait until they can be seen.** A toast's few seconds now start when it can first be seen, not when it is
  sent. Plugins load about 45 s before the game draws, so a toast from a plugin's `DllMain` at the first load, or from
  ViceHook at that point, used to run out unseen; so did one sent while the player was in another window, where
  ViceHook's overlay hides. Five show at a time. A toast sent while others still wait queues behind them, up to 16;
  before, a sixth pushed out the oldest even if it had not been shown.
- **Five functions Kerosene looks up.** `getHookKey`, `setHookKey`, `requestPluginReload` and
  `setPerfLog` are ported from ACDevkit's `larp-support` branch, with ACDevkit as author. `getHookKey` and `setHookKey`
  read and move ViceHook's own two keys, the console's `` ` `` and the plugin reload's Insert, which stay the defaults
  (`VH_KEY_CONSOLE`, `VH_KEY_RELOAD`; 0 is no key); `requestPluginReload` is `pluginsReload` under Kerosene's name;
  `setPerfLog` logs the game thread's timings every 10 s (keys and pads, plugins, the end of the frame). `gameInView`,
  written here, is TRUE while the game is in front; Kerosene's build also counts the game in plain view behind another
  program, which comes with its overlay changes, not in 0.9.1. Kerosene looks all five up by name at run time.
- **`ViceHook.ini`** beside `ViceHook.dll` (optional): `[keys] console_key` and `reload_key` take a key name such as
  `F12` or `Page Up`, `0x2D`, or `none` (`off` and `0` also mean no key), and
  `[debug] perf_log=1` turns the timings on. Kerosene reads and writes this file too, so keys set there
  carry over, and a key a plugin moves is written into it (the 0 key as `0x30`). Pick keys you never type: neither of ViceHook's keys can be typed in the console or reaches any plugin,
  and each press of the reload key reloads every plugin. The log's ready line and the console's help and title name the
  keys as they are set. Windows reads a UTF-8 BOM (Windows PowerShell's `-Encoding UTF8` writes one) as part of the
  file's first line, which hides the section there: `ViceHook.log` warns about one, and a comment line first avoids it.
- **ViceMenu follows ViceHook's keys.** A key ViceHook no longer uses can be a menu key or a hotkey; the Keys page
  refuses the ones it uses now, wherever they are (they never reach the menu). ViceMenu reads them every frame, because
  a plugin can move them at any time. A `ViceMenu.ini` hotkey or menu key that one of them moves onto is kept and does
  nothing until that key moves away, and if the open key has become one of them ViceMenu says so once (RB + d-pad
  right still opens it).
- **For plugins: `ViceHookOnLoad`.** A plugin that exports `void ViceHookOnLoad()` (`extern "C"`) has it called right
  after it loads, outside the loader lock, for work `DllMain` must not do, such as starting a process. On the first
  load it runs on ViceHook's start thread; on a reload it runs on the script thread at the end of a frame. No natives
  in it. A fault in it is caught and logged, and the plugin stays loaded. It isn't called for an `.asi` that the layer
  or an ASI loader loaded. Thanks to Cosatal for the idea (ssyst3mfr/leonida-undead#4).
- **`ViceHook.log`: paths in UTF-8.** A path with a character outside ASCII (a Chinese user name in `%LOCALAPPDATA%`,
  say) cut its log line short there, the first line's folder included. Such paths are now written whole.
- **Release pages give the files' own SHA-256.** Before the shared footer, each release page lists the SHA-256 of
  `bin/ViceHook.dll` and `bin/ViceMenu.asi`, so a mod that ships `ViceHook.dll` can check its copy against the release,
  not only the zip.
- **`tools/release.ps1`** builds with `-DVICEHOOK_RELEASE=ON`, then configures `build/` again with it off, even when a
  step fails, so a later dev build doesn't call itself a release. Before it builds, it stops if a `ViceHook-*.zip` in
  the repository root (other than this version's) has a `bin` file whose SHA-256 isn't in `installer/install.ps1`'s
  table, or if `template/NOTICE.md` doesn't name this release. Every run, a dry run too, prints the build's two
  release-page hash lines; after `-Publish` it prints the two lines that add the new release to the table. It also
  runs `oldhost.exe` and `tests/installtest.ps1`, as CI does, and its printed site steps deploy only the ViceHook
  folder and the root pages.
- **Licence files and a guide for mod authors.** `NOTICE.md` opens with what the binaries contain and now reproduces
  MinHook's licence in full (MinHook and the Hacker Disassembler Engine, BSD 2-Clause), as binary releases must: ship
  it with `LICENSE`. `LICENSE` is the plain MIT text in ViceHook and both templates, and the Lua template gets a
  `NOTICE.md` for its NativeDB names. The README's new "Shipping ViceHook with your mod" says how a mod should ship
  ViceHook, if at all, and its mods link points to the GitHub `vicehook` topic (gta6mods.sh is closed).
- Tests: `oldhost.exe` runs ViceMenu against a stand-in for ViceHook 0.2.0 and a DLL that isn't ViceHook, then loads
  the `ViceHook.dll` built with it after that stand-in;
  `tests/installtest.ps1` runs the installer as `install.bat` does (Windows PowerShell 5.1), on made-up mods folders
  with stand-ins for other projects' `ViceHook.dll` (`tests/fakehook.c`); `selftest.exe` loads copies of `ViceHook.dll`
  side by side, reads a `ViceHook.ini` as Kerosene's build writes it, and walks a plugin's imports. CI runs them all.

## 0.9.0 (2026-12-12)

The first release since 0.6.1: it ships 0.7.0 and 0.8.0 as well. Lua mods, Change model, template repos, a natives
page, and Garage, the first mod made from the template.

- **Change model.** Player > Change model lists the Peds shelf groups (the same as Spawn > Peds). Pick a model and
  you play as it. **Back to my own character** (it can take a hotkey) goes back. On foot only ("Get out of the
  vehicle first"). Your own character is parked where you changed (hidden, not solid, frozen, unhurt); changing again
  deletes the previous model's ped. The page's first line warns: "Save first: missions expect your own character".
  - `SET_PLAYER_MODEL` does nothing in build 1.0.2.1: it only queues a request in a ring no code reads, and no game
    script calls it (its one script call is in a library wrapper nothing calls). So ViceMenu does what the game's own
    lead switch does: it spawns a ped of the model and switches the player into it with `CHANGE_PLAYER_PED`
    (`_0x0AB768C90340657C`, called by the game as `(GET_PLAYER_INDEX(), ped, FALSE, TRUE, FALSE)`).
  - Run in game 2026-12-12 under VIctory and larp, with either lead. Dying as the model shows "Wasted" and respawns
    the player as the same model; Back to my own character still works after.
- **Fixed: #18, unarmed kept switching weapons** after "Give every weapon" (reported against 0.6.1 under VODKA by
  afkarxyz). Actions run on the script fiber, so a long one (117 gives) hides the menu and frees the pad, yet presses
  made meanwhile were still counted and ran the action again. Presses made while an action runs no longer count. The
  self-test covers it.
- **ViceMenu.ini read live** (#17, acuteflower). Changed by something else while the game runs (a mod manager, or by
  hand), it is read again within a second and what changed acts as if set in the menu; ViceMenu's own writes are
  skipped. The file is read once its write time has held for half a second, so a file still being written is left
  alone, and a file that can't be read, or reads empty, is tried again rather than applied.
- **For plugins** (#16, acuteflower): `pluginsReload()` reloads every plugin as Insert does, from any thread;
  `getPluginCount()` and `getPluginInfo()` list the `.asi` files of the last load, each with 0 or the Windows error that
  kept it from loading. Each reload now also clears the old plugin copies in `%TEMP%\ViceHook`.
- **Natives page:** https://projects.ethanaldrich.net/vicehook/natives.html lists all 6,829 GTA VI natives, with search
  by name or hash. `tools/nativedb_page.py` builds it from `data/natives-1794606036.json` (the ScriptHook VI NativeDB,
  CC BY 4.0). The CMake target `nativedb_page` (built by default) writes `build/natives.html` and runs again when the
  data or the script changes. **Python 3 is now needed to build ViceHook** (`find_package(Python3 REQUIRED)`).
- **Template repos.** Both templates are published as GitHub template repos:
  - `template/` (C++): https://github.com/0x000NULL/vicehook-plugin-template. A minimal .asi that builds as it is
    (CMake, `/W4 /WX`, its own copy of the SDK in `template/SDK`: the `sdk/inc` headers and `ViceHook.lib`). It draws a
    one-item menu on F12 ("Heal me"), because ViceMenu has no menu API for C++ plugins. It has its own CI build
    workflow.
  - `template-lua/` (Lua): https://github.com/0x000NULL/vicehook-lua-template, with an offline test workflow on Linux
    (`lua5.4 tools/test.lua`).
  - The originals live in ViceHook: change them here, never in their repos.
- **`tools/release.ps1 -Publish`** makes both template repos: created on first use (public, marked as templates), then
  one commit per release ("From ViceHook X.Y.Z"). Every `release.ps1` run (with or without `-Publish`) checks that
  `sdk/inc/*.h` equal `template/SDK/inc/*.h`; that `tools/natives.lua` is the same in `template-lua/tools` and
  `examples/garage/tools`; that `template-lua/tools/fake-game.lua` equals Garage's; and that every `VH_API` export in
  `sdk/inc/main.h` is in `template/SDK/lib/ViceHook.lib`; and that `template/SDK/LICENSE-nativedb` equals
  `data/LICENSE-nativedb`. It then builds `template/` and runs the template-lua and
  `examples/garage` Lua tests with `build\Release\lua.exe`. CI (`.github/workflows/build.yml`) also builds
  `template/`.
- **Lua mods.** ViceMenu runs Lua 5.4 mods: each `scripts\<mod>\main.lua` beside ViceMenu.asi, loaded at start.
  - **Menu:** ViceMenu > Lua mods lists them and opens their pages. **Reload Lua mods** (an item, and so a hotkey)
    loads them all again without a restart.
  - **What a mod can do:** call natives by their natives.h name (only those), add pages and items, bind hotkeys, run
    code each frame, read and write files in its own folder, spawn vehicles, peds and objects, look up models, and
    read, put on and take off vehicle parts.
  - **The full API** is in `docs/lua-api.md` (`lua-api.md` at the root of the release zip).
- **Sandbox.**
  - A mod has no `io`, no `os.execute`, `package`, `require` or `debug`, and no bytecode `load`.
  - Its files must be plain names in its own folder.
  - A mod that errors, loops endlessly (50 million instructions per call) or passes 64 MB is turned off alone. The
    log gets the file, the line and a traceback.
  - A manifest's `min_vicehook` keeps a mod from an older ViceHook.
- **Lua 5.4.7 rather than LuaJIT:** model keys are 64-bit, and LuaJIT's numbers can't hold them.
  - It is built from source into ViceMenu.asi, and there is nothing to install.
  - The build also makes a stock `lua.exe`, for testing mods offline.
- **`template-lua/`:** a mod to start from, ready to be its own repo. It has:
  - a manifest;
  - one page, one hotkey and one saved value;
  - `tools/fake-game.lua`, the whole API without the game, for tests with stock Lua;
  - a test runner;
  - `tools/package.ps1`, which makes a zip the installer takes.
- **Vehicle parts, read back.** Every look in this game is a part: paint and tint, rims, neon, body parts and trim,
  stripes, performance parts. ViceHook now reads the whole list a vehicle has, factory and shop parts included, and
  can put any part on or take it off (docs/research/vehicle-parts.md).
  - SDK: `getVehicleParts`, `addVehiclePart`, `removeVehiclePart` (sdk/inc/main.h). They are found through the
    add/remove-a-part natives' own code, so no address of this build is written in; the self-test checks that
    against the exe.
  - The parts a preset stands for (a paint's layers, a neon kit's lights, a trim's panels), which the game's add and
    remove natives refuse, are taken too.
  - Lua: `vh.vehicle_parts` returns the whole list (and whether it is), `vh.remove_part`, and `vh.session()`, a number
    for this run of the game.
- **`examples/garage/`: Garage 1.1.0**, made from the template with only the public API.
  - Save the vehicle you are in by name: the whole car, every part it has. No limit.
  - The Garage page spawns (the copy is exactly the saved car), renames, deletes and marks a favourite. F11 spawns
    the favourite (F1-F3 and F5-F10 are the layers' keys).
  - **Keep my last car:** the vehicle you last got out of comes back where you left it after a restart, once you are
    near it and the world around you has loaded; if it falls through a floor that hadn't loaded, it is put back.
    Once per game run: "Reload Lua mods" doesn't bring a second copy.
  - A missing model is skipped with a message and kept.
  - The save file has a version (3), and older formats load.
- **Installer:** `install.bat -Mod <zip>` installs a Lua mod zip into every mods folder. Files the mod saved are kept.
- **ViceMenu:** parts put on through the Performance page are now remembered for the vehicle, as Looks are. This is
  what `vh.vehicle_parts` returns.
- **ViceMenu.ini:** unchanged. 0.6 to 0.8 files work as they are.
- **Templates:** both have their hotkey on F12. Keys already taken: VIctory F1-F3 and F7-F9; larp and VODKA F5-F10
  (larp's F10 is its Controls menu); ViceMenu F4 to open, and Num keys, arrows, Enter, Backspace, Home and End while
  it is open; Garage F11; Insert reloads plugins. Free: Page Up, Page Down,
  or F13-F24 (on keyboards that have them).
- **Tests:**
  - The in-game self-test's hotkey check uses F13 instead of F5 (F5 is a layer key).
  - `luatest` covers the plugin without the game: load, reload, a failing mod turned off alone, the sandbox and the
    limits.
  - The template's and Garage's own tests run in CI with the built `lua.exe`.
  - `selftest <exe>` checks the vehicle-part code is found in the 1.0.2.1 exe.
  - In game (2026-12-11, VIctory and larp): ViceMenu's self-test has a Garage section that drives Garage's own menu
    items. Part read-back, every look, a trim changed by remove + add, Garage's exact copy, F11, keep my last car
    across a real game restart and from far away, and the reload case: all PASS on both layers.
  - In game (2026-12-12, VIctory and larp, screen locked): the full self-test again, with Change model there and back,
    #18 and the live ViceMenu.ini read, all PASS; a "model" run (in `ViceMenu.selftest`) under VIctory: change, die as
    the model, go back, PASS. Known non-passes: the cash cheat at the $20,000 cap, Copy for bug report (an empty
    clipboard, likely the locked session), and under VIctory the saved position 1.1 m off in a just-spawned car.

## 0.8.0 (released in 0.9.0, 2026-12-12)

Teleport lists, a prop editor, performance parts.

- **Saved positions.** Teleport → Saved positions: as many as you like, each with a name you type (or saved at once as
  "Position N"); go to one or forget it. They are kept in `ViceMenu.ini` under `[teleports]` (`N=x y z heading name`)
  and read at start. A 0.7 ini's three `[positions]` slots become "Position 1".."Position 3", and hotkeys on the old
  slot items follow them.
- **Landmarks.** Teleport → Landmarks: 149 places by name, the start points of the story's missions, read from the
  game's script data (build 1.0.2.1; `tools/landmarks.py` writes `menu/landmarks.h`). They are reached the way the
  waypoint is: held above, then lowered onto the ground once it loads.
- **Prop editor.** Spawn → Prop editor lists the props spawned through ViceMenu. Pick one and move it along the map's
  axes or turn, tilt and roll it in steps you choose; it is frozen where you put it. Level it, delete it, or delete
  them all. Save every prop as a named set (`ViceMenu props\<name>.txt`, `0xMODEL x y z pitch roll yaw` per line) and
  load a set back; only props in the spawn list are loaded.
- **Performance parts.** Vehicle → Performance parts: engine, transmission, brakes and suspension, the slots of the
  game's part catalogue that hold them (`tools/perflist.py` writes `menu/perflist.h`), numbered. What each part does
  has not been tried in game yet: `docs/research/performance-parts.md`.
- **Player model: research only.** `SET_PLAYER_MODEL` is the native for it, and its handler takes a full 64-bit
  model key, but it has not been called in game, so there is no Change model page yet (0.9.0 adds it):
  `docs/research/player-model.md` lists what is still unknown and how to confirm it.
- Menu steppers: an item that Left / Right acts on (shown `< >`).
- **Fixed: the story flow, Story page and cash were off under VIctory** with 0.7.0's byte patterns: VIctory rewrites
  the `mov rcx, gs:[0x58]` in `script_call`'s first bytes, so that pattern found nothing. Those 9 bytes are wildcards
  now; all 6 patterns resolve under VIctory and larp (seen in game 2026-12-11).
- The rotation natives take radians: the prop editor turns in degrees on screen and in set files, and converts.
- Run in game 2026-12-11 under VIctory and larp: the self-test's 0.8 steps all pass.
- Tests: `settingstest` checks the `[teleports]` and prop set formats (written and read back, damaged lines, a 0.7
  ini's positions, 500 positions, names). The in-game self-test saves and goes to a position, teleports to a landmark,
  and moves, saves, deletes and reloads a prop.
- `settingstest` reports its clipboard check as skipped, not failed, when Windows refuses the clipboard (a locked
  desktop does this); it still runs everywhere else.

## 0.7.0 (released in 0.9.0, 2026-12-12)

Easier to use: no numpad needed, an installer, hotkeys, and a page for bug reports.

- **No numpad needed.** Every menu key now has a second key: the arrows move and change values, Enter selects,
  Backspace goes back, End adds a favourite, Home sets a hotkey. The numpad keys work as before. While the menu is
  open its keys are kept from the game (the numpad keys, the arrows, Enter, Backspace, End, Home: through
  ViceHook's new `blockGameKey`); every other key still reaches the game, and once the menu is closed the game gets
  them all again.
- **Keys page.** Change any menu key in game: select it, press the new key. Keys already in use are refused with the
  reason. The change is written to `ViceMenu.ini`.
- **NumLock reminder.** While NumLock is off and a numpad key is a menu key, the menu says so (with NumLock off the
  numpad sends the arrows, and Num 0 sends Insert, ViceHook's plugin reload).
- **Hotkeys.** Give any toggle or action a key that works while the menu is closed (Num / or Home on the item, then
  the key): god mode on Page Up, Repair and clean on Page Down, a spawn on F13. Kept in `ViceMenu.ini` under
  `[hotkeys]`; a key that is a menu key or another hotkey is refused. Keys → Hotkeys lists and removes them.
- **install.bat** in the release zip. It finds the mods folder of each installed layer (VIctory, darner, larp,
  VODKA), copies `ViceHook.dll` and `ViceMenu.asi` there over an older ViceHook, keeps `ViceMenu.ini` and other mods,
  skips layers that aren't installed, and lists the folders it changed. `-DryRun` only says what it would do.
- **Update check asked once.** With no `checkUpdates` line in `ViceMenu.ini`, opening the menu asks "Check for new
  versions at start?" (Yes / No) once; the answer is kept. Checks stay off until you say yes. A 0.6 ini's
  `checkUpdates=0` counts as an answer, so it isn't asked.
- **About page.** The ViceHook version, game build, the layer found, natives bound and the log's path, and **Copy for
  bug report**, which puts them on the clipboard as plain text.
- For plugins: `blockGameKey(vk)`, `getNativeCount()`, `getLayerName()`, `getLogPath()`.
- Old `ViceMenu.ini` files work unchanged: the 0.6 keys stay as they were and the new second keys take their defaults.
- About's long lines (the layer, the log's path) wrap to the menu's panel.
- **No fixed addresses.** The engine functions and globals that aren't natives (pin, unpin, script_call, newobj and
  the GC heap pointers, used by spawning, console pin, the flow commands and story cash) are found by byte pattern
  when the game is found, instead of at addresses of build 1.0.2.1. A pattern that doesn't match exactly once turns
  its features off with the reason in `ViceHook.log`; About shows how many resolved. Each was checked against the
  1.0.2.1 exe: one match, at the old address. The flow commands still need build 1.0.2.1 for the script programs'
  layout. For plugins: `getPatterns()`.

Tested: run in game on 2026-12-11 under VIctory and larp dd35cab, installed by `install.ps1`; ViceMenu's self-test
passed in full under both (Keys page to the ini, F5 hotkey with the menu closed, update question once, About, Copy
for bug report to the clipboard, the keys kept from the game). Not run with real key presses: a key held while the
menu is open, and a real NumLock change.

## Earlier versions

- 0.6.1 (2026-12-11): 475 named rims; give a whole weapon category or every weapon. [Notes](docs/release-notes/0.6.1.md)
- 0.6.0 (2026-12-10): saved settings, spawn search, favourites, garage, Story page, single weapons, zh-CN, the
  update check, SDL pads under larp, and the waypoint crash under larp (#9) fixed. [Notes](docs/release-notes/0.6.0.md)
- Before 0.6.0: [GitHub releases](https://github.com/0x000NULL/vicehook/releases) and the
  [project page's changelog](https://projects.ethanaldrich.net/vicehook/).
