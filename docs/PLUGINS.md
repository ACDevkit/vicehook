# Writing plugins

For most mods a Lua mod is enough. You don't need a compiler for one. See
[Lua mods in the README](../README.md#lua-mods). A C++ plugin is for what Lua can't get to. That's the overlay, raw
engine access or your own threads.

The SDK is `sdk/inc` plus `ViceHook.lib`. Both are in the release zip under `SDK/`.

To start a plugin, copy [template/](../template/). It's also on GitHub as the template repo
[vicehook-plugin-template](https://github.com/0x000NULL/vicehook-plugin-template). It's a CMake project. It builds
`MyPlugin.asi` with its own copy of the SDK. It opens a one-item menu on F12 ("Heal me"). ViceMenu doesn't have a
menu API for C++ plugins, so the template draws its own menu.

[examples/phone-app/](../examples/phone-app/) puts an app of your own on the in-game phone. It has a plugin that adds
the tile with `phoneAppAdd`. It also has a script that makes the UI mod for the app's name and screen from your own
game files.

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

Build it as an x64 DLL named `*.asi`. Link it against `ViceHook.lib`.

Since 0.9.1, a plugin can export `void ViceHookOnLoad()` (`extern "C"`). ViceHook calls it right after loading the
plugin. It's for work that `DllMain` isn't allowed to do, like starting a process. Don't call natives in it.
`main.h` says which thread it runs on.

## Exports

An export marked "script thread only" runs from a script fiber or a keyboard handler. Called from another thread it
does nothing and returns FALSE, 0 or -1, as `main.h` says for each. The drawing calls take any thread.

| Export | |
|---|---|
| `scriptRegister(module, main)` / `scriptUnregister(module)` | a script's main runs as a fiber on the game's script update thread |
| `scriptRegisterAdditionalThread(module, main)` | another script for the same module, in its own fiber (Script Hook V's name); `scriptUnregister` ends them all; since 0.11.0 |
| `scriptWait(ms)` / `WAIT(ms)` | give the frame back; resume after `ms` (0 = next frame) |
| `nativeInit(id)`, `nativePush64(cell)`, `nativeCall()` | call a native by its 64-bit id; `natives.h` wraps all 6,829 |
| `nativeExists(id)` | whether the id was found in the running game |
| `keyboardHandlerRegister(h)` / `Unregister` | key transitions while the game has focus (Script Hook V's signature); pad buttons (also while the game is in plain view behind another program) (XInput, and SDL 3 under larp) arrive as `VK_GAMEPAD_*` |
| `flowRun(line, out, cap)` | the console's `flow` command (`line` is what follows `flow`); output lines in `out`; 1 when none is an error; build 1.0.2.1, script thread only; since 0.6.0 |
| `getFlowState(&flow)`, `setFlowRunning(run)`, `getFlowActiveNodes(out, cap)` | the story flow without reading `flowRun`'s text: IsRunning, whether the runner ticks (it doesn't while a mission is in progress), whether a jump is busy, the active nodes' count and ids (-1 when it can't tell); StopFlow / StartFlow, refused while a jump runs and, for a start, while the runner doesn't tick unless `setFlowRunning` itself stopped the flow; each call searches the script heaps, so not every frame; build 1.0.2.1, script thread only; since 0.10.0 |
| `getMouseState(&mouse)` | the cursor over the game's window (`x`, `y` 0 to 1, `inside`), the buttons held and a running wheel total; it counts clicks kept from the game too; set `mouse.size` first; any thread; since 0.12.0. `blockGameInput(VH_BLOCK_MOUSE)` keeps clicks and the wheel over the game's window from it for a frame (a release whose press the game got still reaches it); since 0.12.0. `VH_BLOCK_MOUSE_POINTER` does the same, and while a layer pins the hidden cursor for its camera (larp's keyboard and mouse) it keeps mouse moves from the game too and `x`, `y` follow the mouse from the window's centre, for a pointer you draw; since 1.0.0 |
| `getPadState(&pad)` | every pad merged (XInput, and the layer's SDL 3 gamepads under larp): buttons, sticks, triggers, in `XINPUT_GAMEPAD`'s layout; script thread only; since 0.6.0 |
| `getPadKind()` | the kind of pad used last, for button prompts: `VH_PAD_XBOX`, `VH_PAD_PLAYSTATION`, `VH_PAD_OTHER`, 0 before any pad; script thread only; since 0.12.0 |
| `blockGameInput(VH_BLOCK_KEYBOARD \| VH_BLOCK_PAD_NAV)` | keep keys, or the pad's d-pad, A and B, from the game this frame (call it every frame) |
| `blockGameKey(vk)` | keep one key from the game this frame, the others still reach it (call it every frame); since 0.9.0 |
| `keyToText(vk, buf, n)` | the UTF-8 text a key press types with the Shift, Ctrl and Alt keys held now (what the console inserts), 0 for a key that types nothing; any thread; since 0.10.0 |
| `getNativeCount()`, `getLayerName(buf, n)`, `getLogPath(buf, n)`, `getPatterns(buf, n)` | for a bug report: natives bound, the layer found, `ViceHook.log`'s path, which engine patterns resolved; since 0.9.0 |
| `pluginsReload()`, `getPluginCount()`, `getPluginInfo(i, buf, n, &error)` | reload every plugin as Insert does (any thread; the caller is reloaded too); the `.asi` files of the last load, each with 0 or the Windows error that stopped it; since 0.9.0 |
| `drawRect`, `drawText` | the 2D overlay: coordinates 0..1 of the window, colours `0xRRGGBBAA`; draw every frame |
| `getTextWidth(text, size)` | how wide `drawText` draws that text at that size, as a fraction of the window's width (0 until the game window is found); it changes with the window's size; any thread; since 0.10.0 |
| `createTexture(path)`, `drawImage(id, x, y, w, h, opacity)` | File images or game pictures (see below). Only ids >= 0 are valid. `h <= 0` keeps the aspect ratio. |
| `createTextureFromPixels(bgra, w, h)`, `setTexturePixels(id, bgra, w, h)` | a picture from pixels in memory (premultiplied BGRA, row after row), no file; `setTexturePixels` gives it new ones (any size) from the next frame; up to 8192 a side; any thread; newer than 0.14.2 |
| `drawTextFont(text, x, y, size, rgba, align, font)` | `drawText` in font 0 Segoe UI SemiBold (drawText's), 1 Impact, 2-4 Bahnschrift (bold condensed, semibold semicondensed, light) or 5 Georgia; any thread; since 0.11.0 |
| `drawPoly(xy, n, rgba)`, `drawLine(x1, y1, x2, y2, width, rgba)` | a filled polygon of 3 to 64 points (even-odd), and a line with flat ends, `width` a fraction of the window's height (0: the thinnest line, half a pixel, or one pixel in software); any thread; since 0.11.0 |
| `beginMask(grid, w, h)`, `endMask()` | what is drawn between them shows only where a `w` x `h` opacity grid (up to 512 x 512, 0 hidden, 255 shown) stretched over the window lets it through; masks nest; any thread; since 0.11.0 |
| `drawImageAdd(id, x, y, w, h, tint)` | adds an image's light to what is under it (a glow): times the tint `0xRRGGBBSS`, `SS` 128 as is; not inside a mask; any thread; since 0.11.0 |
| `createFont(pathOrFamily, weight, italic)`, `getTextWidthFont(text, size, font)` | a font for `drawTextFont`: a `.ttf`, `.otf` or `.ttc` file (relative to ViceHook's folder) or a family installed in Windows by its name, at a weight (100 to 900; 0: the file's own, else 400) and italic; its number is 64 or more (the same one again for the same font), or -1 (`ViceHook.log` says why); up to 64; the file's font is this process's alone. `getTextWidthFont` is `getTextWidth` in any of them. Any thread; newer than 0.14.2 |
| `getImageInfo(id, &w, &h, &frames, &ms)`, `drawImageFrame(id, frame, x, y, w, h, opacity)` | a GIF of several frames plays when drawn with `drawImage` (and `drawImageAdd`), as browsers play it, from the first time it is drawn; `getImageInfo` gives a picture's size, frames and the length of one play (reading the file's header if it isn't decoded yet); `drawImageFrame` draws one frame, for a plugin that plays it on its own clock. Up to 64 MB of frames are kept. Any thread; newer than 0.14.2 |
| `preloadTextures(ids, n)`, `releaseTexture(id)` | decode textures on a worker thread before they are first drawn (up to 64 waiting), and free one (its id stays valid: drawn again, it is decoded again); any thread; since 0.11.0 |
| `showNotification(text)` | a message in the corner for a few seconds |
| `spawnObject(key, pos, &out)`, `spawnVehicle(key, pos, heading, &out)`, `spawnPed(key, pos, heading, &out)` | create an object, vehicle or ped from a 64-bit model key; waits a few frames, so call it from a script fiber |
| `mapMarkerAdd(pos, style)`, `mapMarkerAddForEntity(entity, style)`, `mapMarkerMove(id, pos)`, `mapMarkerRemove(id)`, `mapMarkerName(id, label)` | a marker of the plugin's own on the map and the minimap, at a position or following an entity (ViceHook moves it every frame); returns the game's marker id, 0 when the game made none. `style` picks the look: `VH_MARKER_WAYPOINT` (a pin, also 0), `VH_MARKER_FRIENDLY` (a blue dot), `VH_MARKER_OBJECTIVE` (a pink dot), `VH_MARKER_SAFEHOUSE`, or the joaat of another blip style name, which may draw nothing. `mapMarkerName` gives one the text of a text label as its name on the map (`label` is the joaat of the label's key). A plugin reload removes them. Script thread only; since 0.10.0 (look them up with `GetProcAddress`) |
| `eventSubscribe(module, name, handler, ctx)`, `eventUnsubscribe(id)`, `eventEmit(name, json)` | the event bus that plugins and Lua mods share. `eventEmit` queues an event, from any thread: a name of 1 to 128 letters, digits and `_ : . -`, and a UTF-8 text up to 32 KiB, JSON by convention. At the start of the next frame, on the script thread, `handler(name, json, ctx)` gets it for every subscription to that name or to `"*"`. A handler may call natives but not wait; one that faults is unsubscribed and named in the log. A reload drops a plugin's subscriptions. ViceHook raises `player_spawned`, `player_died`, `entered_vehicle`, `left_vehicle`, `wanted_changed`, `mission_started`, `mission_ended`, `save_started` and `save_done`; ViceMenu raises `menu_opened`, `menu_closed`, `mod_loaded` and `mods_reloading` (main.h says what each means). Since 0.12.0 (look them up with `GetProcAddress`) |
| `menuPageAdd(module, title)`, `menuItemAdd(page, &item)`, `menuItemSet(page, item, value)`, `menuPageOpen(page)` | pages of the plugin's own in ViceMenu > Plugins, without drawing a menu: items that are actions, toggles, choices, sliders, links to the plugin's other pages, or lines to read (`VhMenuItem`, `VH_ITEM_*`). A callback gets the new value on the script thread, as the plugin's script. A reload removes the plugin's pages. The registry is read by `menuRegistryVersion`, `menuPageList`, `menuPageInfo`, `menuItemInfo`, `menuItemUse` and `menuTakeOpen`, so another menu (Kerosene) can show the same pages. Since 0.12.0 |
| `hookInstall(module, target, detour, &original, expected, expectedSize)`, `hookRemove(id)` | an inline detour on any function (MinHook), `original` calling it as it was. With `expected` bytes the hook is made only when the function starts with them, so a plugin can't patch a build it doesn't know. One hook a function; refused while ViceHook stands down; a reload removes a plugin's hooks before its DLL goes. Since 0.12.0 |
| `patternFind(pattern, &count)`, `getGameImage(&size)` | the first match of a byte pattern (`"48 8B 05 ? ? ? ?"`, at least 4 fixed bytes) in the game's code, and how many there are (up to 16); the game image's start and size. Since 0.12.0 |
| `getPluginTime(index, &most)` | how many ms of a frame the plugin at `index` (as `getPluginInfo`'s) takes: its scripts, keyboard handlers, event handlers and menu callbacks, averaged over about a second, and the most in one frame in the last 2 s. -1 for one that isn't loaded. One over 5 ms is named once in ViceHook.log; the console's `perf` lists them all. Any thread; since 0.12.0 |
| `memRead(address, out, size)`, `memWrite(address, in, size)` | copy memory without crashing on a bad address: FALSE, and nothing copied, when any byte isn't committed, readable memory (a guard or no-access page) or a fault happens anyway. `memWrite` writes only into data pages that are writable as they are, never code, and refuses while ViceHook stands down. At most 64 MB a call; any thread; since 0.12.0 |
| `giveWeapon(ped, key)` | give one weapon (key = joaat of the `WEAPONSPEC_*` name), as the game's weapon cheats do; waits a few frames, script fiber only; since 0.6.0 |
| `unloadHandlerRegister(module, handler)` | `handler` runs on the script thread, where natives work, just before a reload unloads the plugin: it must return within the frame (`scriptWait` returns at once in it); not run when the game exits; since 0.10.0 |
| `getVehicleParts(vehicle, out, cap)`, `addVehiclePart(vehicle, part)`, `removeVehiclePart(vehicle, part)` | the parts a vehicle has now (32-bit ids of the game's part catalogue: paint, rims, neon, body and performance parts; -1 when it can't tell), and put one on or take one off, the ones the game's add and remove natives refuse too; a change shows a frame later; script thread only; since 0.9.0 |
| `holdGameSaves(ms)`, `dropHeldSaves(bits)`, `autosaveRunning()` | keep the game's own saves waiting for `ms` more milliseconds (the free-roam autosave and `_QUEUE_SAVEGAME_OPERATION` ops 0 and 1, not a pause-menu save; call it every frame); a save asked for meanwhile is made once the hold ends, unless dropped; whether the autosave is queued or being written (-1 when it can't tell). ViceMenu holds while its Change model is in use, so don't hold then; script thread only; since 0.9.1 |
| `nativeWatch(id, watcher)` | `watcher` is called after each call a game script makes to that native, with its arguments and result, on the game thread that made the call (several at once, beside the plugin's own script): it must return at once and call no natives; one that faults is dropped. What the tracer logs, for a plugin (since 0.10.0) |
| `phoneAppAdd(id, icon)`, `phoneAppRemove(id)`, `phoneAppShown(id)` | a tile of the plugin's own on the in-game phone's home screen, after the game's (up to six; `icon` is the name64 of a tiled texture's name), and how many times it has been put there. The game gives the tile focus and reports `id` in `ITEM_FOCUSED`, but names and opens only its own apps: the name and the screen behind the tile come from a UI mod (layout files loaded by vicerpf's mod loader), as [examples/phone-app/](../examples/phone-app/) shows. Nothing is added when the game's app list is not as expected (`ViceHook.log` says so once; `phoneAppShown` stays 0); since 0.10.0 |
| `hudObjective(text, ms)`, `hudObjectiveClear()`, `hudObjectiveGet(buf, n)` | the game's own objective line with your words, never over one of the game's, and what the line holds now; script thread only; since 0.14.0 |
| `hudHint(title, body, seconds)`, `hudHintClear(id)`, `hudMessageStatus(id)` | the game's own hint box with your words; script thread only; since 0.14.0 |
| `hudSubtitle(text, ms)`, `hudSubtitleClear(handle)`, `hudSubtitleCount()` | a subtitle line through the game's own subtitle renderer; since 0.14.0 |
| `hudNotice(kind, text, seconds)`, `hudNoticeClear(kind, id)` | a tip or a toast of the game's own HUD with your words; script thread only; since 0.14.0 |
| `hudPrompt(text)`, `hudPromptPressed(h)`, `hudPromptShown(h)`, `hudPromptDelete(h)` | a prompt of the game's own (a button and your label) and whether it was pressed; script thread only; since 0.14.0 |
| `mapMarkerSprite(id, sprite)`, `mapMarkerColour(id, colour)`, `mapMarkerScale(id, scale)`, `mapMarkerInfo(id, &info)` | a marker's icon, colour and size, and what the game holds for it (style, sprite, filter row, size); the filter row comes with the style; since 0.14.0 |
| `worldGetAll(kind, out, cap)` | every ped, vehicle, object or pickup the game has now (`VH_WORLD_*`), from the game's own entity pools and pickup list, as handles natives take; returns how many (call with `cap` 0 to count). Script thread only; since 0.14.0 |
| `giveItem(ped, item, count)` | give a ped `count` of an inventory item by the joaat of its name, as `giveWeapon` gives a weapon; script fiber only; since 0.14.0 |
| `outfitSave(ped)`, `outfitApply(ped, outfit)`, `outfitRelease(outfit)`, `spawnPedOutfit(model, pos, heading, outfit, &ped)` | save what a ped wears, put it on any ped (the player too), and make a ped in it. `outfitApply` waits for the game to load the outfit (a few frames); `getHookFeature("outfitApply")` is 0 on a build where ViceHook can't find the game's outfit loader. Script fiber only; since 0.14.0 |
| `timecycleSet(modifier, strength)`, `timecycleClear()` | the game's time-cycle modifier (the look of a place or an effect, by the joaat of its name) at a strength, over the weather; since 0.14.0 |
| `moneyGet(which)`, `moneyAdd(which, amount)` | read the wallet, Jason's stash, BuckMe checking or Family Savings (`VH_MONEY_*`), -1 when it can't be read; pay money into the wallet the way the game pays it in, or take it out (a negative amount), or deposit it into the stash, each a transaction of the game's own (the bank, and taking out of the stash, are not done yet); build 1.0.2.1; since 0.14.0 |
| `presentRegister(fn, ctx)`, `presentUnregister(id)`, `presentSeen()` | draw with Direct3D 12 in the game's own frame: `fn(info, ctx)` runs once a frame, before the picture goes out, with an open command list whose render target is the back buffer (`VhPresent`: swap chain, queue, device, list, back buffer, its RTV, size, format). Record into the list and return; ViceHook runs it. A callback that faults is removed. 0 when the swap chain can't be hooked; `presentSeen` says whether frames went through the hook in the last 2 s. Called on the thread that presents; register from any thread; since 0.14.0 |
| `audioPlay(path, volume, loop)`, `audioPlayAt(path, pos, range, volume, loop)`, `audioStop(id)`, `audioVolume(id, volume)`, `audioPlaying(id)`, `audioState(id, &samples, &volume)`, `audioError(buf, n)` | play a sound file (WAV, MP3, and what else Windows reads: AAC, FLAC, WMA) through Windows, not the game's mixer. `audioPlayAt` plays it at a place in the world, heard from the game camera: full volume there, falling in a straight line to silence `range` metres away. An id, or 0 and `audioError` says why (no such file, no sound in this Windows). A reload stops every sound. Any thread; since 0.14.0 |
| `addStoryCash()` | run the story cheat `playercash` (since 0.5.0; build 1.0.2.1); from a script fiber |
| `getGameVersion()`, `getHookVersion()`, `getGameBase()`, `logLine()` | |
| `getGameBuildName(buf, n)`, `gameStoryKnown()` | the game build's name, such as `Xbox Series 1.0.2.1` (empty for a build ViceHook doesn't know), and whether ViceHook knows this build's story programs (the flow commands, story cash); since 0.9.1 |
| `getHookFeature(name)` | whether an export works in this game: 1 yes, 0 when this ViceHook has it but it can't work here (an engine function for spawning or the story programs' layout not found, or ViceHook stood down), -1 when `name` is not an export; ask from a script once the game started; any thread; since 0.12.0 |
| `getHookBuild(buf, n)` | this build: `0.9.1 release 1a2b3c4` when `tools/release.ps1` built it (any other build says `dev`), with the commit it was built from; only the SHA-256 on the release page, or the file's attestation ([Verify your download](INSTALL.md#verify-your-download)), proves a file official; since 0.9.1 |
| `getHookKey(which)`, `setHookKey(which, vk)` | ViceHook's own keys, `VH_KEY_CONSOLE` (`` ` `` by default) and `VH_KEY_RELOAD` (Insert by default): the virtual-key code (0: none; -1 for another `which`), and move one (0: no key; not a mouse or pad button, nor the other one's key), written into [`ViceHook.ini`](INSTALL.md#vicehookini); `setHookKey` from the script thread; since 0.9.1 |
| `requestPluginReload()` | the same as `pluginsReload()`; since 0.9.1 |
| `setPerfLog(on)` | the game thread's timings in `ViceHook.log` every 10 s, as `perf_log=1` in `ViceHook.ini` does; since 0.9.1 |
| `gameInView()` | TRUE while the game is in front (keys reach keyboard handlers only then), or in plain view behind another program (pad buttons still reach them); since 0.9.1, plain view since 0.10.0 |

For built-in pictures (target 0.12.0, unreleased), call `createTexture` with `game-preview:v/<key>` for a vehicle
or `game-preview:i/<key>` for an icon. Use the texture key from `menu/nativepictures.h` as 16 lowercase hex digits
without `0x`. A return value of `-2` means the store is opening. Retry on a later frame. Treat `-1` as unavailable
and cache only nonnegative ids, including zero. Ordinary file paths never return `-2`.

## When a plugin crashes

Since 0.12.0 a fault in a plugin's code stops only that piece: a script that faults ends, a keyboard handler, event
handler or native watcher that faults is dropped, and a menu callback that faults takes its page away. Each is named in
ViceHook.log. The third fault since the plugin loaded switches it off: its scripts end, and its handlers, event
subscriptions, menu pages and hooks go. ViceHook.log and a notification name it, and `getPluginInfo` reports
`VH_PLUGIN_SWITCHED_OFF` for it. The other plugins keep running. Reloading plugins (Insert) tries it again.

When the game itself dies of a crash nothing caught, ViceHook writes `ViceHook-crash.txt` beside `ViceHook.dll`: the
exception, the module it happened in with the offset (`MyPlugin.asi+0x1030`), the plugins that were loaded and the
last 16 natives plugins called, with which plugin called each. It stays on your PC; ViceHook sends nothing anywhere.
The layer's own crash handling runs after it.

## VISE plugins

Since 0.13.0, ViceHook runs plugins written for VISE too. A VISE plugin is an `.asi` that exports
`vise_plugin_init`. Put it in the mods folder like any other plugin. ViceHook gives it a `vise_host_api_v1` table at
ABI 1.8, built from VISE's MIT header (`sdk/compat/vise/vise.h`, with its licence beside it), and ViceHook.log names
the plugin, its version and author. Nothing of this runs when no such plugin is there.

What each function does here:

- `log`, `read_log`: ViceHook.log. `read_log` gives the last 512 lines, each as level info.
- `register_tick`, `register_hud`: each VISE plugin gets a script of its own, which runs its ticks and then its HUD
  callbacks every frame. A tick may call natives. The HUD's draw table is in pixels of the game window and draws with
  the overlay. Rounded corners are square, and every text weight draws in the overlay's one font.
- `invoke_native`, `resolve_native_name`: natives by id on the script thread, up to 32 argument cells and 4 results.
  A name may have its namespace (`PLAYER::PLAYER_PED_ID`) or not.
- `subscribe_event`, `unsubscribe_event`, `emit_event`: ViceHook's event bus, shared with C++ plugins and Lua mods.
  Events are always delivered at the next tick, as `VISE_EVENT_EMIT_DEFERRED` asks. `VISE_EVENT_EMIT_EXCLUDE_SELF`
  works.
- `register_script`, `unregister_script`, `script_wait`: ViceHook script fibers, up to 64.
- `register_key`, `unregister_key`: ViceHook's keyboard handlers.
- `register_hook`, `unregister_hook`: `hookInstall` on the game image, with the expected bytes checked first.
- `is_menu_open`: 1 while ViceMenu, or another plugin, holds the keyboard.
- `target_image`: the game image, its build stamp and ViceHook's name for the build.

Not here yet, and their capability is 0: `register_ui` (VISE's own ImGui tabs) and the pause menu entries. They answer
`VISE_ERR_NOT_SUPPORTED`. So does `invoke_interface`, which takes VISE's own type ids. A fault in a tick, a HUD, a key
handler or an event handler drops that callback and counts against the plugin, as for any plugin.

## ScriptHook VI plugins

Since 0.13.0, ViceHook also runs ScriptHook VI plugins: an `.asi` that exports `shvi_plugin_load`. It gets
a `shvi_api` table at ABI 1.14, from the MIT header VISE wrote for that interface (`sdk/compat/shvi/shvi.h`, with its
licence beside it).

- Scripts, ticks and keys run as ViceHook's scripts and keyboard handlers. Each module's ticks run in a script of its
  own, every frame.
- Natives go by id, or by name as these plugins write them (`0x5649 << 48 | joaat` of the lowercase name), through
  the names in ViceHook's table.
- `input_block`, `notify`, `texture_load` and `draw_image` use ViceHook's input block, notifications and overlay.
  `draw_image` takes the colour's alpha as the opacity.
- `ped_create` is `spawnPed`. `game_image`, `game_find`, `game_hook` and `game_unhook` are `getGameImage`,
  `patternFind`, `hookInstall` and `hookRemove`. `game_call` calls a function with up to 12 arguments.
- `is_blocked` is 1 once an anti-cheat module was seen.

Not here yet: `global_ptr`, `world_get_all`, `entity_ptr`, `static_ptr`, the present callbacks, calls into the game's
own scripts and their objects, contexts and tasks, and the subtitle and help box. They answer `SHVI_E_UNSUPPORTED`,
or null for a pointer. So does `game_call` with `SHVI_CALL_SCRIPT_HEAP`.

## vicerpf mods

Since 0.13.0 a plugin can install [vicerpf](https://github.com/0x000NULL/vicerpf) mods: textures, text labels, map
entities and the other game files vicerpf can rebuild. A vicerpf mod is a folder with `vicerpf-mod.json` (`vicerpf
mod init` writes it), or a zip of one. ViceHook runs vicerpf.exe for it. vicerpf rebuilds the archives and texture
stores the mod goes into, under `rpf\` of the mods folder. The first time, ViceHook also puts vicerpf's loader
(`vicerpf_mods.dll`) beside ViceHook.dll, and the layer loads it from the next start.

The game opens its archives and texture stores once, at boot. So a mod is used from the next start: tell the player
to restart when the job is done.

```cpp
int job = rpfModInstall("mods-in-my-menu\\neon-signs");  // a relative path is from ViceHook's folder
// later, from your script (each call returns at once):
switch (rpfModJobState(job)) {
case VH_RPFMOD_DONE:   showNotification("Neon signs installed: restart the game to see them"); break;
case VH_RPFMOD_FAILED: {
    char why[2048];
    rpfModJobOutput(job, why, sizeof(why));  // vicerpf's own message, and ViceHook's
    showNotification(why);
    break;
}
default: break;  // VH_RPFMOD_QUEUED or VH_RPFMOD_RUNNING: a rebuild can take minutes
}
```

- `rpfModInstall(path)` installs or upgrades. `rpfModUninstall(name)` removes a mod by its manifest's name.
  `rpfModList()` gives `vicerpf mod list --json` in its output, one JSON object per line.
- Jobs run one at a time, in the order asked, on a thread of ViceHook's own. vicerpf is all or nothing: a job that
  fails leaves the mods folder as it was.
- A job that can't start still gets an id and fails with the reason: no vicerpf.exe, no game folder, no such path.
- `rpfModInfo` says where ViceHook found vicerpf.exe and the game folder. The console's `rpfmod info`, `rpfmod list`,
  `rpfmod install PATH`, `rpfmod uninstall NAME` and `rpfmod job N` do the same by hand.

Where vicerpf.exe comes from: the release zip carries vicerpf and its loader in `vicerpf\`, and install.bat copies
them to `%LOCALAPPDATA%\ViceHook\vicerpf`. ViceHook looks there, then in `vicerpf\` beside ViceHook.dll, then on PATH.
`ViceHook.ini` can name both places:

```ini
[vicerpf]
exe=D:\tools\vicerpf\vicerpf.exe
game=D:\Games\GTA VI
```

The game folder is the one with `game_scarlett_master.exe`. Without `game=`, ViceHook uses `VICEHOOK_GAME_DIR`, then
the folder its game pictures come from (beside the game's executable, VODKA's launcher settings, or `LARP_GAME_DIR`,
which VODKA's Linux launcher sets), then the one install.bat asked for.

Limits:
- Replacing a file the game already has open fails. That happens when a mod changes an archive another mod already
  rebuilt. vicerpf leaves everything as it was. Install it again with the game closed (`install.bat -Mod`).
- A rebuild can write many GB. vicerpf rebuilds every archive a mod touches, from every installed mod.
- New models aren't there yet. vicerpf can't import a model, so a mod can replace textures but not add a new prop.
- Not run in the game yet in 0.13.0: the exports were tested against a stand-in vicerpf.exe (`tests/rpfmodtest.cpp`)
  and the real vicerpf 0.4.0 outside the game.

## The interface list and the conformance plugin

[sdk/abi/exports.txt](../sdk/abi/exports.txt) lists every export, one per line: its name, the first release that had
it, and its declaration. A line is never removed or changed, so a plugin built against any release still loads.
`python tools/abi.py check build\Release\ViceHook.dll` fails when a listed export is gone from `main.h` or the DLL,
when its declaration changed, or when `main.h` has an export the list lacks. CI and `tools/release.ps1` run it. For a
new export, run `python tools/abi.py write`: it adds the line with the next version.

The conformance plugin (`ViceHookConformance.asi`, a zip of its own on each release page from 0.12.0) checks a
ViceHook.dll in the game: every listed export is there and a set of them behave as this page says. Any build of the
interface can run it. See [sdk/conformance/README.md](../sdk/conformance/README.md). Results are in
[COMPAT.md](COMPAT.md#the-conformance-plugin).

## Hot reload

Press Insert, or type `reload` in the console. Every plugin gets unloaded and loaded again. Insert is the default,
unless [`ViceHook.ini`](INSTALL.md#vicehookini) moves it. Plugins load from copies in `%TEMP%\ViceHook`. So you can
rebuild an `.asi` straight into the mods folder while the game is running, and then press the reload key.
`GetModuleFileName` still gives a plugin its path in the mods folder.

A plugin that starts its own threads has to stop them in `DLL_PROCESS_DETACH`. If it changed something in the game,
it can put it back in a handler it gives to `unloadHandlerRegister()`. That handler runs on the script thread, where
natives work. It runs right before the reload unloads the plugin. It doesn't run when the game exits.

A plugin can ask for the same reload with `pluginsReload()`. A mod manager would do that after switching a plugin on
or off. `getPluginCount()` and `getPluginInfo()` list the plugins of the last load. That includes the ones that
failed, and why.

## How the GTA VI script VM differs from GTA V

- Natives don't have name hashes. Each native's handler has its own 64-bit id. It writes the id out when it's
  called with a negative argument count. ViceHook reads those ids from the game's code at startup and binds natives
  by id. So there are no hard-coded addresses. 6,820 of the 6,829 known ids bind on 1.0.2.1.
- Arguments and results are 8-byte cells. An entity is a 16-byte reference (two cells, `Entity` in `types.h`). GTA V
  had an int handle. A `Vector3` is two cells: x and y in one, z in the next.
- A native that writes through a pointer you pass (a float, a vector, an entity) can use 16-byte vector stores. Give
  each such buffer 16-byte alignment, for example `alignas(16) float normal[4];`. A buffer with less faults with
  0xC0000005 (access violation) or not, depending on where the compiler put it on the stack.
  `GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD` did that in ViceMenu on 2026-12-16.
- Headings are in radians. Model keys are 64-bit.
- `SET_PLAYER_MODEL` does nothing in build 1.0.2.1. It only queues a request in a ring that no code reads. No game
  script calls it. When the game switches between the leads it uses `CHANGE_PLAYER_PED`
  (`_0x0AB768C90340657C`, called as `(GET_PLAYER_INDEX(), ped, FALSE, TRUE, FALSE)`). So ViceMenu's Change model
  spawns a ped of the model and switches the player into it the same way
  ([research/player-model.md](research/player-model.md)).
- There's no global array. Shared script state is in module statics.
- There are no script drawing natives, because the UI is data-bound. That's why ViceHook has its own overlay. It's
  described below.

### The overlay

The overlay is a click-through layered window over the game, drawn with Direct2D. VIctory runs borderless, so it
shows. It's hidden when there's nothing to draw.

Some setups have no Direct2D DC target. That's Wine, or a DXVK `dxgi.dll` without `DXGID3D10CreateDevice`. There
the same picture is painted in software, with the text drawn by GDI. That's been there since 0.6.0. It came from
Woovie's PR #8, which they tested under Wine.

The rest of this came from ACDevkit's Kerosene build:

- The window has no owner. An owned window made the game grey out as "not responding".
- It covers the game's window in physical pixels, on any monitor.
- It stays on the game while another program is in front, as long as nothing of that program covers the game
  (Discord on a second monitor, for example).
- It's kept out of Lossless Scaling's and Magpie's capture and drawn over their scaled picture.
- It only repaints the part that changed.
- `ViceHook.log` says where the window went, and why when a menu is drawn but not shown.

If the menu shows up in the wrong place, make an empty file named `overlay-legacy-dpi.txt` next to `ViceHook.dll`.
That turns the per-monitor DPI handling off.

### Native names

The names in `natives.h` come from the GTA VI NativeDB (see [NOTICE.md](../NOTICE.md)). Each wrapper has the
entry's confidence. `verified-*` names are checked in game. `corroborated` ones match the code layout. `guide` names
are unchecked. Arguments marked `Any` are unknown.
