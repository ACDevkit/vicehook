# VISE's Luau scripts on ViceHook

Since 0.17.0 the zip has `ViceLuau.asi`. It runs the `.luau` scripts written for VISE, unchanged, on ViceHook. Each
script gets its own Luau VM and the same `vise` table it would get under VISE. The host is ViceHook's own code; only
Luau itself comes from outside (Roblox's, MIT, see [NOTICE.md](../NOTICE.md)).

## Installing a script

1. Put the `.luau` file in `scripts\` in the mods folder, next to `ViceLuau.asi`.
2. If it uses modules (`require("ui_kit")`), put them in `scripts\lib\`.
3. Start the game. `ViceHook.log` says `ViceLuau: Luau scripts: 3 of 3 running`, or why one didn't load.

Save the file while the game runs and it reloads by itself. An edit that doesn't load leaves the script off, and the
log says why. Lua mods (`scripts\<mod>\main.lua`) and Luau scripts (`scripts\*.luau`) share the folder and don't get
in each other's way.

## What works

- `vise.log`, `on_tick` with `vise.wait`/`WAIT`, `on_unload`, `joaat`, `joaat_lit`, `mm3_64`, `version`, `platform`,
  `stats`, `vise.time`, `vise.perf`, `vise.hot.keep` and `take` through a reload, `vise.exports` between scripts.
- `vise.native.call` with the signature strings (`"h,b->v3"` and the rest), by name, by `0x...` hash, `resolve`,
  `handle_valid`. Handles are 16-byte strings and a `v3` is three numbers, in and out.
- `vise.memory.read` and `read_string`, checked, so a bad address gives nil.
- `vise.input`: keys by code or name, the pad's buttons by Xbox or PlayStation names, sticks, triggers, pad type.
- `vise.events` (on ViceHook's event bus, so plugins and Lua mods hear them too; an emit with no payload sends `null`),
  `vise.timer`, `vise.storage` (kept in `scripts\.data\<script>.json`).
- `vise.audio`: `play`, `play_at`, `move`, `stop`, `playing`. ViceHook hears from the game camera, so `listener`
  does nothing.
- `vise.ui`: drawing in pixels with colours from 0 to 1 (`draw_rect`, `draw_text`, `draw_line`, `draw_image`,
  `draw_rect_outline`, clip boxes, `canvas_*`, `load_font`, `measure_text`, `viewport_size`), and simple windows
  of rows (`window`, `text`, `button`, `checkbox`, `slider_float`, `slider_int`, `separator`, colours) used with the
  mouse.
- `vise.gameui`: notices, the HUD message types, prompts, choices (`group` and a message's answers, up to four, on
  the A, B, X and Y buttons), phone tiles, the mission flag, text labels (`text_set`,
  `text_clear`, `text_key`), and the `VISE::_SET_TEXT_LABEL`, `_CLEAR_TEXT_LABEL` and `_GET_TEXT_LABEL` natives.
- `vise.story` (the flow and the mission list), `vise.subtitle`, and `vise.anim`'s clips by dictionary.

## What isn't here yet

These are there, so a script loads, but they answer false (or nil) and `"not in ViceHook yet"`: VISE's own menu
bridge (`vise.menu`), alert pages, game UI pictures, phone screens past the
tiles, pause and settings rows, radio stations, map styles, the wardrobe, the gun shop, spawn rules, AnimGraphs, bone
poses, custom animations, and VISE's other built-in `VISE::_...` natives. Most of them come with
ViceHook's own features as those land; a script that checks the answer keeps working. `native.interface_call`
isn't in ViceHook on purpose: a wrong slot crashes the game. Plugins can do that in C.

## Limits

- 16 MB of memory per script, and a call that runs too long (an endless loop) turns that script off alone.
- `require` loads only `scripts\lib\<name>.luau`.
- Up to 8 tick handlers, 8 unload handlers, 64 event listeners and 256 timers per script.
