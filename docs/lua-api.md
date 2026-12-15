# ViceMenu Lua API

ViceMenu (0.9.0 and newer) runs Lua mods. Each mod is a folder `scripts\<mod>\` beside `ViceMenu.asi`, with a
`main.lua` and an optional `manifest.ini`. To start one, use the template repo
[vicehook-lua-template](https://github.com/0x000NULL/vicehook-lua-template) (its README has the steps), or copy `template-lua/` from ViceHook's repo. For a complete mod, see `examples/garage/` in
[ViceHook's repo](https://github.com/0x000NULL/vicehook/tree/main/examples/garage).

- **Lua:** Lua 5.4.7, built into ViceMenu.asi. There is nothing else to install.
  - Lua 5.4 rather than LuaJIT: model keys and entity references are 64-bit, and Lua 5.4 has 64-bit integers. LuaJIT
    numbers are doubles, which cannot hold every 64-bit key.
  - Lua 5.4 also builds from its C source with the project's own compiler, and speed is not what a menu mod needs.
- **When mods load:**
  - At start, ViceMenu loads every `scripts\<mod>\main.lua`, in folder-name order.
  - **ViceMenu > Lua mods > Reload Lua mods** closes every mod and loads them all again, with no game restart. Its
    hotkey is set like any other: the hotkey key on the item.
- **What a mod is given:**
  - Each mod runs in its own Lua state.
  - `main.lua` runs once, at load. It sets up pages, hotkeys and frame functions, and those run later.
- **Errors:** an error turns off that mod alone.
  - Its pages leave the menu, and its hotkeys and frame functions stop.
  - `ViceHook.log` gets the message with its file and line (`garage/main.lua:12: ...`) and a traceback. The player
    sees the first line.
  - **ViceMenu > Lua mods** shows the mod as off, with the reason.
- **Limits:**
  - Each call into a mod may run 50 million Lua instructions. Past that it is stopped as an endless loop, and the mod is
    turned off.
  - A mod may use 64 MB of memory.
  - A mod may have 100 pages, and a page 2,000 items.

## The sandbox

A mod has: the base functions, `string`, `table`, `math`, `utf8`, `coroutine`, and `os.time`, `os.clock`, `os.date`
and `os.difftime`.

It does not have:

- `io`, the rest of `os` (`os.execute`, `os.remove`, `os.getenv`...), `package`, `require`, `debug`, `dofile` or
  `loadfile`;
- `load` with Lua bytecode. A text chunk loads; bytecode can break a sandbox.

Files are only reached through `vh.read_file` and `vh.write_file`, and only in the mod's own folder.

`print(...)` writes to `ViceHook.log`, as `vh.log` does.

## manifest.ini

```ini
id = garage            # the folder it installs to (tools/package.ps1); letters, digits, - and _
name = Garage          # shown in ViceMenu > Lua mods; default: the folder name
version = 1.0.0
author = Your name
min_vicehook = 0.9.0   # an older ViceHook does not run the mod, and says why
```

## Values

| Lua | What it is |
|---|---|
| entity | A ped, vehicle or object, as natives return it. Compare entities with `==`. `tostring` shows one. There is no "none" entity: natives return `nil`, and `nil` passes "none". |
| vector | A table `{x = , y = , z = }`. Numbers, in metres. |
| model key | An integer: the game's 64-bit model key, as `vh.model_key` returns it and the spawn lists use. Keys above 2^63 are negative in Lua. Write them with `string.format("0x%X", key)` and read them back with `math.tointeger(tonumber(text))`. |
| angles | Headings and rotations are in radians, as the game uses them. |

## Natives

### `vh.native(name, ...) -> result`

Calls a game native by its name in ViceHook's `natives.h`, as `NAMESPACE::NAME`. For example:

```lua
local me = vh.native("PLAYER::PLAYER_PED_ID")
local at = vh.native("ENTITY::GET_ENTITY_COORDS", me, true)
vh.native("ENTITY::SET_ENTITY_HEADING", me, 1.57)
```

- **Natives a mod can call:** only the 6,829 natives in natives.h. A name that is not there is an error. The list,
  with each native's types, is `tools/natives.lua` in the template.
- **Argument types:**
  - `Entity` takes an entity or nil;
  - `Vector3` takes a vector;
  - `float` takes a number;
  - `int` and `Hash` take an integer;
  - `BOOL` takes a boolean, or an integer where 0 is false;
  - `Any` takes an integer (a raw 64-bit cell) or a boolean.
- **Argument count:** it must be exact.
- **Results:**
  - an entity, or nil for none;
  - a vector;
  - a number;
  - an integer: `int`, an unsigned 32-bit `Hash`, or the raw cell for `Any`;
  - a boolean;
  - nothing for `void`.
- **When it is an error:** when the running game has no handler for the native.
- **Pointer arguments:** natives that take a pointer, typed `Any`, cannot be given one from Lua. Use the functions
  below where they exist.

How much each native was checked is in natives.h, on the comment above it: verified in game, inferred, or a guide
name. Natives that crash the game crash it from Lua too.

## Menu

### `vh.page(title) -> page`

A new page. The mod's first page is linked from **ViceMenu > Lua mods**, and its other pages are reached through links.
Item labels are shown as they are.

| Method | What it adds or does |
|---|---|
| `page:action(label, fn)` | An item. Enter runs `fn()`. A hotkey can be set on it, by the item's name `<mod name>: <label>`. |
| `page:toggle(label, on, fn)` | An ON/OFF item that starts at `on`. Each change calls `fn(on)`; `fn` may be nil. It can have a hotkey, like an action. |
| `page:choice(label, options, index, fn)` | An item with options (`{"Low", "High"}`) that starts at `index` (from 1). Left and Right change it and call `fn(index)`. |
| `page:link(label, other)` | Opens another page of this mod. |
| `page:info(text)` | A line to read. Enter does nothing. |
| `page:clear()` | Removes every item, to build the page again. |
| `page:title(text)` | Gives the page a new title. |
| `page:open()` | Shows the page. It opens the menu if it is closed. |

The menu shows changes from the next frame.

### `vh.back()`

Goes back one page, as Backspace does.

### `vh.ask_text(title, start, fn)`

Shows ViceMenu's name page with `title`, and with `start` already typed. When the player picks Save, `fn(text)` gets
what they typed.

- The name page takes letters, digits, space, `-` and `_` (Shift gives capitals), up to 40 characters.
- Backing out calls nothing.

## Hotkeys and frames

### `vh.hotkey(key, fn)`

Runs `fn()` when `key` is pressed while the menu is closed.

- `key` is a name as in ViceMenu.ini: `F11`, `K`, `5`, `NUMPAD7`, `HOME`, `PAGEUP`, `MULTIPLY`, and so on. F1 to
  F3 and F7 to F9 are taken by VIctory, F5 to F10 by larp and VODKA (larp's F10 is its Controls menu), F11 by the Garage
  mod, F12 by both templates, F4 opens ViceMenu and Insert reloads plugins (ViceHook's key, which `ViceHook.ini` can
  move: README, "ViceHook.ini"). Free: `PAGEUP`, `PAGEDOWN`, or `F13` to `F24` on a keyboard that has them.
- An unknown name is an error.
- ViceMenu's own keys and hotkeys come first.
- `fn = nil` removes the key.

### `vh.on_frame(fn)`

Calls `fn()` every frame, after the menu's input. Keep it short. For work that need not run each frame, check
`vh.ticks()` and return early.

## Messages and time

| Function | What it does |
|---|---|
| `vh.notify(text)` | Shows `text` in the corner of the screen, and writes it to ViceHook.log. |
| `vh.log(...)` | Writes a line to ViceHook.log: `ViceMenu: Lua <folder>: ...`. |
| `vh.ticks() -> ms` | Milliseconds since Windows started (an integer). |
| `vh.version() -> "0.9.0"` | ViceHook's version. |
| `vh.mod` | The mod's manifest: `vh.mod.folder`, `.name`, `.version`, `.author`. |

## Files

| Function | What it does |
|---|---|
| `vh.read_file(name) -> text or nil` | The file's text, or nil when it isn't there. |
| `vh.write_file(name, text)` | Writes the file, replacing it. |

- **Allowed names:** `name` must be a plain file name in the mod's folder: letters, digits, `-`, `_` and `.`. No
  folders, no `..`, no leading or trailing dot, and no Windows device names (`CON`, `NUL`...). Any other name is an
  error.
- **Size:** up to 4 MB.
- **How it writes:** to a temp file, then renamed over the old one. A crash midway leaves the old file.
- **Installing a newer version** of the mod replaces its own files and keeps the files it saved.

## Spawning and models

| Function | What it does |
|---|---|
| `vh.spawn_vehicle(model, at, heading) -> entity or nil` | Creates a vehicle at vector `at`, facing `heading` (radians). It waits a few frames for the game. |
| `vh.spawn_ped(model, at, heading) -> entity or nil` | The same for a ped. |
| `vh.spawn_object(model, at) -> entity or nil` | The same for an object. |
| `vh.model_key(entity) -> key` | The entity's 64-bit model key. natives.h types `GET_ENTITY_MODEL` as a 32-bit Hash; this gives the whole key. |
| `vh.model_name(key) -> name, kind` | The name in ViceMenu's spawn lists and `"vehicle"`, `"ped"` or `"object"`. nil when the key is in no list. |
| `vh.find_model(name) -> key, kind` | The reverse: a spawn-list name such as `"banshee"` to its key. |
| `vh.change_model(key) -> ok` | ViceMenu's Change model: the player becomes a new ped of ped model `key` (one of the spawn lists' peds). On foot only. Their own character waits, hidden, where they changed. Since 0.9.1. |
| `vh.back_to_own() -> ok` | The player is their own character again. false when they already are. Since 0.9.1. |

The spawn functions return nil when the game refused the model. ViceHook.log says why. `vh.change_model` and
`vh.back_to_own` return false when they can't, and ViceMenu says why in a notification. Save first: missions expect
the player's own character. While the player is a model, the game's autosave waits: ViceMenu takes them back to their
own character first, then the game saves. That guard covers `vh.change_model` only: a mod that calls
`CHANGE_PLAYER_PED` (`_UNNAMED::_0x0AB768C90340657C`) itself gets no guard, and a save made then may load as the other
lead.

## Vehicle parts

Every look in this game is a part: the paint, window tint, neon, rims, liveries and body parts, and the performance
parts too. Each part is a 32-bit id from the game's part catalogue, and each sits in a slot.

| Function | What it does |
|---|---|
| `vh.vehicle_parts(vehicle) -> {id, ...}, full` | The parts the vehicle has now, read from the game. That covers the parts it came with, the ones bought in the game's shops and the ones added since. `full` is true for a list read from the game. It is false, with only the parts set through ViceMenu, when ViceHook can't read this game build's list. |
| `vh.add_part(vehicle, id) -> ok` | Puts a part on, replacing the part in its slot. `ok` is false when `id` is not a part of the game. |
| `vh.remove_part(vehicle, id) -> ok` | Takes a part off. `ok` is false only for an id of 0 or no vehicle. |
| `vh.session() -> n` | A number for this run of the game. It stays the same through "Reload Lua mods" and changes when the game starts again. Use it to do something once per run. |

- **Presets:** some looks are presets that stand for several parts. The paints, window tints and neon kits from
  ViceMenu's Looks page are presets. Adding one puts on the parts it stands for, and the list shows those parts, not
  the preset's id.
- **Copying a vehicle exactly:** `vh.add_part` takes every id in the list, the parts of presets included. To make a
  new vehicle of the same model match a list, take off the parts the list doesn't have with `vh.remove_part`, then add
  the list. A freshly spawned vehicle starts with its model's own parts, and its paint may be random. Garage
  ([examples/garage](https://github.com/0x000NULL/vicehook/tree/main/examples/garage) in ViceHook's repo) does exactly this.
- **Timing:** a part added shows a frame later. `vh.vehicle_parts` already lists it.
- **How it works:** [docs/research/vehicle-parts.md](https://github.com/0x000NULL/vicehook/blob/main/docs/research/vehicle-parts.md).
