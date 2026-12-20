# ViceMenu Lua API

ViceMenu (0.9.0 and newer) runs Lua mods, and since 0.16.0 `ViceLua.asi` runs them without ViceMenu
([below](#without-vicemenu)). Each mod is a folder `scripts\<mod>\` in the mods folder, next to `ViceMenu.asi`, with a
`main.lua` and an optional `manifest.ini`. To start one, use the template repo
[vicehook-lua-template](https://github.com/0x000NULL/vicehook-lua-template). Its README has the steps. Or copy
`template-lua/` from ViceHook's repo. [cookbook.md](cookbook.md) has 61 short mods to copy from. For a complete mod,
look at `examples/garage/` in [ViceHook's repo](https://github.com/0x000NULL/vicehook/tree/main/examples/garage).

For editors, `tools/vh.d.lua` in the template has the whole `vh` API and every native name as type stubs for the
Lua language server (LuaLS). ViceHook's `tools/luanatives.py` makes it.

The Lua is 5.4.7. It's built into ViceMenu.asi and ViceLua.asi, so there's nothing else to install. I went with Lua 5.4 over LuaJIT
because model keys and entity references are 64-bit, and Lua 5.4 has 64-bit integers. LuaJIT numbers are doubles,
and a double can't hold every 64-bit key. Lua 5.4 also builds from its C source with the project's own compiler. A
menu mod doesn't need the speed.

When the game starts, ViceMenu loads every `scripts\<mod>\main.lua` in folder-name order. ViceMenu > Lua mods >
Reload Lua mods closes every mod and loads them all again. The game doesn't restart. You give it a hotkey the same
way as any other item, with the hotkey key.

Each mod runs in its own Lua state. `main.lua` runs once, when the mod loads. It sets up pages, hotkeys and frame
functions, and those run later.

An error only turns off the mod that had it. Its pages leave the menu, and its hotkeys and frame functions stop.
`ViceHook.log` gets the message with its file and line (`garage/main.lua:12: ...`) and a traceback. The player sees
the first line. ViceMenu > Lua mods shows the mod as off, with the reason.

The limits:

- Each call into a mod can run 50 million Lua instructions. Past that it's stopped as an endless loop, and the mod is
  turned off.
- A mod can use 64 MB of memory. `memory_mb = 128` under `[lua]` in ViceMenu.ini changes that for every mod (8 to
  1024), from the next load.
- Since 0.12.0 ViceMenu times each mod. One that takes more than 5 ms a frame, on average, is named once in
  ViceHook.log and in a notification. ViceMenu > Lua mods > Time per frame shows each mod's time.
  `vh.perf() -> avg, most` gives a mod its own (`vh.perf("reset")` starts both again, since 0.16.0): the average in ms per frame over about a second, and the most in one
  frame in the last 2 seconds.
- A mod can have 100 pages, and a page can have 2,000 items.

## Without ViceMenu

Since 0.16.0 the zip also has `ViceLua.asi`. It runs the same mods from the same `scripts\` folder, with the same Lua
and the same `vh` functions, when ViceMenu isn't loaded. That's for Kerosene, or for no menu at all. When ViceMenu is
loaded, ViceLua stands aside and ViceMenu runs the mods, so a mod never runs twice. `ViceHook.log` says which one runs
them: `ViceLua: Lua mods: 3 of 3 running`, or `ViceLua: ViceMenu is loaded and runs the Lua mods; ViceLua stands
aside`.

Without ViceMenu some things have nowhere to go:

- Pages (`vh.page`, `vh.settings`) aren't shown. A settings page's values stay at what was saved last, or the
  defaults.
- `vh.ask_text` never calls back.
- `vh.change_model` and `vh.back_to_own` return false. That's ViceMenu's Change model.
- There's no Reload Lua mods item. A mod still reloads by itself when you save one of its `.lua` files.

Mods you switched off on ViceMenu's Lua mods page stay off, and `[lua] memory_mb` in `ViceMenu.ini` still counts.

## The sandbox

A mod has: the base functions, `string`, `table`, `math`, `utf8`, `coroutine`, and `os.time`, `os.clock`, `os.date`
and `os.difftime`.

It does not have:

- `io`, the rest of `os` (`os.execute`, `os.remove`, `os.getenv`...), `package`, `debug`, `dofile` or `loadfile`;
- `load` with Lua bytecode. A text chunk loads. Bytecode can break a sandbox.

Files are only reached through `vh.read_file` and `vh.write_file`, and only in the mod's own folder.

`print(...)` writes to `ViceHook.log`, as `vh.log` does.

## manifest.ini

```ini
id = garage            # the folder it installs to (tools/package.ps1); letters, digits, - and _
name = Garage          # shown in ViceMenu > Lua mods; default: the folder name
version = 1.0.0
author = Your name
min_vicehook = 0.9.0   # an older ViceHook does not run the mod, and says why
min_api = 2            # the vh.api level the mod needs (since 0.12.0); a ViceMenu with less does not run it
repo = you/my-mod      # since 0.12.0: its GitHub repo; Mods > Check for newer versions compares its latest release
```

A mod without `min_api` loads everywhere, as before.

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
- **Pointer arguments:** a native that takes a pointer, typed `Any`, gets a `vh.buffer` (below). The game writes into
  it, and the mod reads it back.

### `vh.native(id, ...)`

Since 0.12.0. The same call by the native's 64-bit id, as in natives.h (`vh.native(0x6471F11FF69D8A77)` is
`PLAYER::PLAYER_PED_ID`). An id natives.h has gets its types from there. Any other id gets each argument as it is: an
integer, a number as a float, a boolean as 0 or 1, an entity, a vector, a buffer's address, nil as 0. Its result is
the raw first cell, an integer.

### `vh.buffer(size) -> buffer`

Since 0.12.0. Memory of `size` bytes (1 to 65,536), zeroed, for a native's pointer argument.

| Method | What it does |
|---|---|
| `buf:i32(offset)`, `buf:u32(offset)`, `buf:i64(offset)`, `buf:f32(offset)`, `buf:u8(offset)` | Reads a number at the byte offset. |
| `buf:set_i32(offset, v)`, `set_u32`, `set_i64`, `set_f32`, `set_u8` | Writes one. |
| `buf:entity(offset)`, `buf:vector(offset)` | Reads an entity (16 bytes) or a vector (three floats). |
| `buf:string(offset)` | The text from the offset up to a 0 byte. |
| `buf:size()` | Its size. |

An offset past the end is an error. Natives that write more than the buffer holds overwrite memory and can crash the
game: make it as big as the native needs.

### The API level and hashes

| Value or function | What it is |
|---|---|
| `vh.api` | The Lua API's level: 1 for ViceMenu 0.9.0 to 0.11.x, 2 since 0.12.0. It only grows. |
| `vh.has(name) -> bool` | The function or value is there: `vh.has("draw.rect")`, `vh.has("store")`. For a mod that runs on older versions too. |
| `vh.joaat(text, exact) -> hash` | The game's hash of a text (lowercased first), as natives take it: `vh.joaat("banshee")` is `0xC1E908D2`. With `exact` true (since 0.16.0) the case is kept, for the few names the game hashes as written. |
| `vh.native_id(name) -> id or nil` | Since 0.16.0. A native's id by its name, for `vh.native(id, ...)`. nil when natives.h has no such name. |
| `vh.model_hash(name) -> hash` | The same, for a model name. |

How much each native was checked is in natives.h, on the comment above it: verified in game, inferred, or a guide
name. Natives that crash the game crash it from Lua too.

## Menu

### `vh.page(title, kind) -> page`

A new page. The mod's first page is linked from **ViceMenu > Lua mods**, and its other pages are reached through links.
Item labels are shown as they are. With `kind` `"settings"` (since 0.12.0) the page is also linked on the Lua mods
page, as `<mod>: settings`; `vh.settings` makes such a page.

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

- `key` is a name as in ViceMenu.ini: `F11`, `K`, `5`, `NUMPAD7`, `HOME`, `PAGEUP`, `MULTIPLY`, and so on.
- Some keys are taken. F1 to F3 and F7 to F9 are VIctory's. F5 to F10 are larp's and VODKA's (larp's F10 is its
  Controls menu). F11 is the Garage mod's and F12 is both templates'. F4 opens ViceMenu. Insert reloads plugins.
  That's ViceHook's key, and `ViceHook.ini` can move it (README, "ViceHook.ini").
- Free keys are `PAGEUP`, `PAGEDOWN`, or `F13` to `F24` on a keyboard that has them.
- An unknown name is an error.
- ViceMenu's own keys and hotkeys come first.
- `fn = nil` removes the key.

### `vh.on_frame(fn)`

Calls `fn()` every frame, after the menu's input. Keep it short. For work that need not run each frame, check
`vh.ticks()` and return early.

### `vh.on_unload(fn)`

Since 0.16.0. Calls `fn(reason)` just before the mod closes: `"reload"` when its files changed or Reload Lua mods
runs, `"shutdown"` when ViceLua stands aside for ViceMenu. On an edit it runs before the new `main.lua` does, unless
the edit has a syntax mistake: then nothing changes. Natives work in it. Several run newest first. Use it to
put back what the mod changed in the game, like a weather it set. Nothing runs when the game itself closes.

## Drawing

Since 0.12.0. A mod draws on ViceHook's overlay, the layer the menu is drawn on. Coordinates are 0 to 1 of the
game window, from the top left. Draw in a `vh.on_frame` function: what is drawn shows for one frame. Colours are
integers `0xRRGGBBAA`, and alpha 0 draws nothing.

| Function | What it draws |
|---|---|
| `vh.draw.rect(x, y, w, h, color)` | A filled box. |
| `vh.draw.line(x1, y1, x2, y2, width, color)` | A line with flat ends. `width` is a fraction of the window's height. 0 is the thinnest line. |
| `vh.draw.poly(points, color)` | A filled shape. `points` is a list `{x1, y1, x2, y2, ...}` of 3 to 64 points. |
| `vh.draw.text(text, x, y, size, color, align, font)` | Text. `size` is its height as a fraction of the window's height. `align` is 0 left (the default), 1 centre or 2 right of `x`. `font` is 0 Segoe UI SemiBold (the default), 1 Impact, 2 to 4 Bahnschrift (bold condensed, semibold semicondensed, light) or 5 Georgia, or a number from `vh.font`. |
| `vh.text_style(fields) -> style` or nil, why | Newer than 0.20.0. A style for `vh.draw.text_styled` and `vh.draw.game_text`, made once and kept: `size` (0.025), `font`, `color` (white), `gradient` (the bottom colour of a top to bottom gradient), `outline` and `outline_color`, `shadow_x`, `shadow_y`, `shadow_blur` and `shadow_color`, `tracking` (extra space after each letter, a fraction of the size), `kerning` (false turns it off), `align` (0, 1, 2), `fit` (`"line"`, `"wrap"` at the box's width, or `"shrink"` to fit the box) and `line_spacing`. Sizes and offsets are fractions of the window's height, colours `0xRRGGBBAA`. A field it doesn't know is an error. The same fields give the same number. nil and why after 256 styles. |
| `vh.draw.text_styled(text, x, y, w, h, style)`, `vh.draw.game_text(font, text, x, y, w, h, style)` | Newer than 0.20.0. Text in a style, in the box `x, y, w, h`: from its top, aligned in its width. `w` 0: no box, so `x` is where it starts, its middle or its end, as for `vh.draw.text`. `h` 0: no limit on its height. `vh.draw.game_text` draws it in one of the game's own fonts by name (`"pricedown"`) from `vh.game_atlas_sdf(font)`, so nothing shows until that atlas is made. Each text is made into a picture once and kept, so the same text costs little after the first frame; text that changes every frame is cheaper with `vh.draw.text`. |
| `vh.layer_begin([layer]) -> layer` or nil, why, `vh.layer_end()`, `vh.draw.layer(layer, dx, dy)`, `vh.layer_free(layer) -> bool` | Newer than 0.20.0. A layer keeps a group of drawing calls: between `vh.layer_begin()` and `vh.layer_end()` the mod's drawing goes into the layer, and `vh.draw.layer` adds all of it to the frame in one call, moved `dx, dy`. Record a panel when it changes, not every frame: drawing it from the layer costs the mod much less. `vh.layer_begin(layer)` records one of the mod's own again. A layer left recording ends when the function that began it returns. `vh.layer_free` lets one go; the mod's layers go when it closes or reloads. |
| `vh.draw.blur(x, y, w, h, strength [, tint])` | Newer than 0.20.0. The game's picture blurred in the rectangle, `strength` a fraction of the window's height (0 to 1), then `tint` (`0xRRGGBBAA`) over it. Draw your panel after it. Only the game's picture is blurred, not other drawing. It needs the overlay drawn in the game's frame (`ViceHook.ini` `[overlay]` `in_frame=1`); in the overlay's own window only the tint shows. |
| `vh.draw.image(texture, x, y, w, h, opacity)` | A picture from `vh.texture`. `h` 0 or left out keeps the picture's shape. `opacity` is 0 to 1, 1 by default. |
| `vh.draw.image_part(texture, sx, sy, sw, sh, x, y, w, h, opacity)` | Newer than 0.19.0. Part of a picture: the rectangle `sx, sy, sw, sh` in its own pixels (from its top left, kept inside the picture), drawn into `x, y, w, h` as `vh.draw.image` draws. Nothing for a part of no size. For the game atlas's glyphs and icons. |
| `vh.draw.outline(x, y, w, h, thick, color)` | Since 0.16.0. A box's outline. `thick` is a fraction of the window's height; the sides are as thick in pixels. |
| `vh.draw.clip(x, y, w, h)` | Since 0.16.0. What is drawn after it shows only inside that box. `vh.draw.clip()` ends it. Boxes nest, and one the function leaves open is ended when it returns, so it never clips another mod. Since 0.24.0 the edge is exact (ViceHook's `clipBegin`); before, it was soft by about a 512th of the window. |
| `vh.draw.gradient(x, y, w, h, from, to [, across [, radius [, line]]])` | Newer than 0.23.0. A rectangle filled with a fade from `from` to `to` (`0xRRGGBBAA`), top to bottom, or left to right when `across` is true. `radius` rounds its corners and `line`, when over 0, draws only its outline that wide (both fractions of the window's height). |

| Function | What it does |
|---|---|
| `vh.texture(name) -> id or nil` | Loads a PNG, JPEG, BMP or GIF from the mod's folder. The name follows the same rules as `vh.read_file`. Call it once, when the mod loads, and keep the id. nil when the file isn't there. Newer than 0.16.0: `vh.texture("game-picture:<name>")` loads a picture of the game's UI store by its texture name instead (`game-picture:#<key>` by its 16-digit key), at its own size: nil and `"pending"` while the store opens (ask again on a later frame), nil and `"no such picture"` when it isn't there. |
| `vh.thumb(kind, key, size) -> id, or nil and a reason` | Newer than 0.21.1. A small square picture of a vehicle or a weapon, for a menu or a shop. `kind` is `"vehicle"` or `"weapon"`, `key` is the one `catalogGet` gives (8 or 16 lower-case hex digits), `size` is 16 to 1024 pixels and 256 if left out. vicerpf writes the model from the player's own game files and ViceHook draws it, so the first call for a picture starts it and gives nil and `"pending"`: call again on a later frame (it takes a few seconds the first time; the picture is then kept on disk). The id goes to `vh.draw.image`, and 0 is a real id. nil and the reason for another kind, a bad key or a size out of range, or when making it failed; nil and `"needs a newer ViceHook"` on an older one. Needs a vicerpf newer than 0.7.0 (`[vicerpf] exe=` in ViceHook.ini). |
| `vh.phone.show(layer) -> true, or nil and a reason` | Newer than 0.23.0. Puts a layer of the mod's own (from `vh.layer_begin`) on the in-game phone's own screen. It is drawn while the phone is open, over what the game draws there, in the game's frame. The screen is 512 x 1024 pixels: the layer's `x` and `y` run 0 to 1 across and down it, and a text size of 0.03 is 30 pixels. A colour that isn't opaque lets the game's screen show through. Record the layer again and the screen changes a few milliseconds later. One at a time: the last mod to show wins, and the mod that lost it gets `false` from its own `vh.phone.hide()`. nil and a reason for a layer that isn't the mod's own, when the game's phone can't be drawn on here, or `"needs a newer ViceHook"`. |
| `vh.phone.hide() -> bool` | Newer than 0.23.0. Gives the game's own screen back. `false` when this mod's layer isn't the phone's screen. A layer freed with `vh.layer_free`, or a mod that closes, reloads or is turned off, comes off the phone first. |
| `vh.phone.is_open() -> bool` | Newer than 0.23.0. Whether the phone is open now (its screen was drawn in the last moments). The first call, or `vh.phone.show`, starts the looking, so it says `false` until the phone has been seen. `false` on a ViceHook without it. |
| `vh.phone.home_apps() -> {ids}` | Newer than 0.25.0. The ids of the game's own tiles on the phone's home screen, as the list was last seen (the game builds it each time the phone opens): the joaat of names such as `"camera"` and `"settings"`. Tiles a mod added with `vh.phone_app_add` are left out. `{}` until the phone has been opened, and in a game build whose phone ViceHook doesn't know. The first call starts the looking. The first call puts two watchers on the game's UI natives (the one that tells the UI a field changed, and the UI's event poll). They run until the mods reload; each look costs a few reads of the game's memory, and most calls of those natives cost one read. nil and `"needs a newer ViceHook"` without it. |
| `vh.phone.home_status() -> {{id, badge}}` | Newer than 0.26.0. The game's tiles on the phone's home screen as last seen, in the order of `home_apps`, each `{id = n, badge = bool}`. `badge` is the red notification dot on the tile (a new text, fitness or social media notice); it is bit 0 of the tile's flags word, and the other bits are not named, so `badge` is all Lua sees. `{}` until the phone has been opened. The first call starts the looking, with the cost `home_apps` says. nil and `"needs a newer ViceHook"` without it. |
| `vh.phone.wallpaper_set(dictionary, texture) -> true, or nil and a reason` | Newer than 0.26.0. Answers the phone's wallpaper with a picture of the mod's, as `vh.ui_picture_swap` does for the UI picture with key `c58e8a5d46542b25` (build 1.0.2.1; the home screen asks for it each time the phone opens, so set it before the phone is opened). `false` when the picture can't be found. One mod holds it at a time, and a mod's close, reload or turn-off gives it back. How the picture is sized on the screen was not measured: with a small test texture it showed in the middle of a plain grey wallpaper. |
| `vh.phone.wallpaper_restore() -> bool` | Newer than 0.26.0. Gives the phone's own wallpaper back. `false` when this mod doesn't hold the swap (another mod swapped it since, or it never did). |
| `vh.phone.selected_app() -> id or nil` | Newer than 0.25.0. The app id of the tile that last had focus on the phone's home screen (it stays on that tile while the phone is in one of its apps), nil when none has been seen. The first call starts the looking (the same as `vh.phone.home_apps`, and the same cost: it puts two watchers on the game's UI natives (the one that tells the UI a field changed, and the UI's event poll). They run until the mods reload; each look costs a few reads of the game's memory, and most calls of those natives cost one read), and from then on `vh.on("phone_select", fn)` gets `{focused = id, item = n, home = bool}` each time the player chooses an item of the phone (`home` is true when the last item focused was a home tile). nil and `"needs a newer ViceHook"` without it. |
| `vh.phone.screen() -> {w, h}` | Newer than 0.23.0. The screen's size in pixels: `{w = 512, h = 1024}`. |
| `vh.text_width(text, size) -> w` | How wide `vh.draw.text` draws that text in font 0, as a fraction of the window's width. 0 until ViceHook has found the game window. Measure again after the window changes size. |
| `vh.font(name, weight, italic) -> font or nil` | Since 0.16.0. A font for `vh.draw.text`: a `.ttf`, `.otf` or `.ttc` file from the mod's folder, or a font installed in Windows by its name (`"Arial Black"`). `weight` 1 to 999 (400 regular, 700 bold; 0 or left out: the font's own). The same name gives the same number again. nil when there is no such font. |
| `vh.pixels(data, w, h, texture) -> texture or nil` | Since 0.16.0. A picture from pixels for `vh.draw.image`: `w` x `h` of them in a string or a `vh.buffer` of `w * h * 4` bytes, each a premultiplied `0xAARRGGBB` stored little-endian (`string.pack("<I4", c)`). Give it the texture it gave you to change that picture's pixels. A mod makes at most 64; reuse them. |
| `vh.screen() -> w, h` | Since 0.16.0. The game window's size in pixels. nil when ViceHook can't find it. |

- A wrong argument is an error: a colour that isn't an integer, a shape with fewer than 3 or more than 64 points, an
  `align` or `font` out of range.
- Lines, shapes and fonts 1 to 5 need ViceHook 0.11.0 or newer. Under an older `ViceHook.dll` they draw nothing.
- [examples/hud](../examples/hud) draws a small HUD with a picture.

## Input

Since 0.12.0. Key names are the ones `vh.hotkey` takes (as in ViceMenu.ini): `W`, `F7`, `NUMPAD5`, `SPACE`, `0x10`
for Shift, and so on. An unknown name is an error.

| Function | What it does |
|---|---|
| `vh.key_down(key) -> bool` | The key is held now. It sees every key, also while the menu is open. |
| `vh.key_pressed(key) -> bool` | The key went down since the frame before. True in one frame for each press. |
| `vh.on_key(fn)` | `fn(key, down)` for every key that goes down (`down` true) or up, by its name, at the start of the next frame. Keys the menu is using (while it is open, or while the player types) are not passed on. Pad buttons come too, as `0xC3` and so on (winuser.h's `VK_GAMEPAD_*`). |
| `vh.pad() -> table or nil` | The pad: `a`, `b`, `x`, `y`, `lb`, `rb`, `up`, `down`, `left`, `right`, `start`, `back`, `ls`, `rs` as booleans, the sticks `lx`, `ly`, `rx`, `ry` from -1 to 1 (up and right positive), the triggers `lt`, `rt` from 0 to 1, and `buttons`, the raw bits. Since 0.16.0 also `kind`: `"xbox"`, `"playstation"` or `"other"`, the pad used last, for button prompts. Xbox pads, and PlayStation pads under larp. nil without a pad. |
| `vh.mouse() -> table or nil` | The cursor: `x`, `y` in 0 to 1 of the game window (outside it they go past), `inside`, and `left`, `right`, `middle` held. nil while the game window is not in front. |
| `vh.block_input(what)` | Keeps input from the game for this frame: `"keyboard"` (every key), `"pad"` (the d-pad, A and B), `"mouse"` (clicks and the wheel over the game's window; since 0.12.0) or one key by name. Call it every frame you need it. |

- The game still gets a key a mod reads, unless the mod blocks it.
- `vh.mouse()` still sees clicks kept from the game with `"mouse"`. A `vh.ui` window keeps clicks over it from the
  game by itself.

## Widgets

Since 0.12.0. `vh.ui` draws a window of widgets with `vh.draw` and reads the mouse, the keys and the pad for it. Call
`vh.ui.window` from `vh.on_frame`, every frame the window is shown, and the widgets inside its function. Each widget
takes its value and returns the new one, so a mod keeps the values itself.

```lua
local s = {hud = true, speed = 1.0, name = "Player", weather = 1}
vh.on_frame(function()
  vh.ui.window("Settings", 0.05, 0.15, 0.30, function()
    s.hud = vh.ui.checkbox("Show the HUD", s.hud)
    s.speed = vh.ui.slider("Speed", s.speed, 0.5, 2.0, 0.1)
    s.name = vh.ui.text_input("Name", s.name)
    s.weather = vh.ui.list("Weather", {"Sunny", "Rain"}, s.weather)
    if vh.ui.button("Reset") then s.speed = 1.0 end
  end)
end)
```

| Function | What it does |
|---|---|
| `vh.ui.window(title, x, y, width, fn) -> open` | A window with its top left at `x`, `y` (0 to 1 of the screen); `fn` draws its widgets. Dragging the title bar moves it. Returns false in the frame the player backs out (Escape, Backspace or B). |
| `vh.ui.focus(title)` | Which window the keys and the pad steer; nil gives them back to the game. A click on a window gives it them too. The first window shown takes them when no window has them. |
| `vh.ui.label(text, color)` | A line of text. It can't be highlighted. |
| `vh.ui.button(text) -> used` | True in the frame it is used. |
| `vh.ui.checkbox(text, on) -> on` | On and off. |
| `vh.ui.slider(text, value, min, max, step) -> value` | A number from `min` to `max` in steps of `step` (a twentieth of the range when left out). Left and right move it a step; the mouse drags its bar. |
| `vh.ui.text_input(text, value) -> value` | Opens ViceMenu's name page (`vh.ask_text`) to type a new value. The new value comes back a frame after the player saves it. |
| `vh.ui.list(text, options, index) -> index` | `options` as rows under `text`; returns the index of the one picked. |
| `vh.ui.separator()` | Since 0.16.0. A line across the window, in a row of its own. |
| `vh.ui.same_line()` | Since 0.16.0. The next widget goes in the right half of the row before it. Best after a short label or a button. |
| `vh.ui.push_color(name, color)`, `vh.ui.pop_color(count)` | Since 0.16.0. Changes one of the colours (`bg`, `bar`, `hot`, `accent`, `text`, `dim`, `box`) for what is drawn after it, until `pop_color` puts back the last `count` (1 by default). |

- Keys: Up and Down move the highlight, Enter uses it, Left and Right move a slider, Escape or Backspace backs out.
  The pad: the d-pad, A and B. The mouse: a widget under it is highlighted and a click uses it.
- While a window has the keys, the arrow keys, Enter, Escape, Backspace and the pad's d-pad, A and B don't reach the
  game. Call `vh.ui.focus(nil)` when you hide it, so they do again.
- [examples/settings-window](../examples/settings-window) is a whole settings window, with offline tests for all three
  ways to use it. The Lua template's stand-in game draws the widgets into `fake.draws`.

## Settings

Since 0.12.0. `vh.settings(list, on_change)` makes the mod's settings page from one table, keeps the values with
`vh.store` (its `settings` key) and returns them by key. ViceMenu lists the page on the Lua mods page as
`<mod>: settings`.

```lua
local cfg = vh.settings({
  {key = "hud", label = "Show the HUD", default = true},
  {key = "speed", label = "Speed", default = 1.0, min = 0.5, max = 2.0, step = 0.5},
  {key = "colour", label = "Colour", default = "Blue", options = {"Red", "Blue", "Green"}},
  {key = "name", label = "Name", default = "Player"},
}, function(key, value) vh.log(key .. " is now " .. tostring(value)) end)
if cfg.hud then ... end
```

| Default | Item on the page |
|---|---|
| a boolean | ON/OFF |
| a number, with `min`, `max` and `step` (a tenth of the range when left out) | a choice of every step |
| any value, with `options` | a choice of the options |
| a string | an item that opens the name page to type it |

- A saved value that no longer fits (the wrong type, out of range, not an option) gives way to the default.
- `on_change(key, value)` is called after each change, and the table returned has the new value by then.
- A bad entry is an error, and no page is made.

## Timers and waiting

Since 0.12.0. Times are in milliseconds of real time (`vh.ticks()`), checked once a frame, so a timer runs in the
first frame after it is due.

| Function | What it does |
|---|---|
| `vh.after(ms, fn) -> id` | Runs `fn()` once, `ms` from now. 0 runs it in the next frame. |
| `vh.every(ms, fn) -> id` | Runs `fn()` every `ms` (more than 0) until it is cancelled. A frame that comes late runs it once, not once for each time it missed. |
| `vh.cancel(id) -> bool` | Stops a timer. false when there is no such timer, or it already ran. |
| `vh.cancel_all() -> n` | Since 0.16.0. Stops every timer of the mod; gives how many. |
| `vh.wait(ms)` | Pauses the function a timer runs, and goes on `ms` later (0 or left out: in the next frame). The rest of the mod and the game run meanwhile. Only inside a function `vh.after` or `vh.every` runs; anywhere else it is an error. A mod's code holds up the whole frame until it returns or waits, so do long work (a loop over thousands of items) in a `vh.after` function with a `vh.wait(0)` every few hundred items. After about 25 s without one, the game's own hang watchdog ends the game. ViceHook.log names ViceLua.asi (or ViceMenu.asi) when its script hasn't waited for 2 s. |
| `vh.game_time() -> ms` | The game's own clock (`GET_GAME_TIMER`), which stops while the game is paused. |

A step-by-step job with `vh.wait`:

```lua
vh.page("Show"):action("Count down", function()
  vh.after(0, function()
    for i = 3, 1, -1 do
      vh.notify(tostring(i))
      vh.wait(1000)
    end
    vh.notify("Go!")
  end)
end)
```

- A mod has at most 1,000 timers.
- An error in a timer's function turns the mod off, as an error anywhere else does. So does an endless loop: each
  stretch between two waits counts as one call.
- Reload Lua mods drops every timer and every waiting function.

## Events

Since 0.12.0. Mods, plugins and ViceHook share one event bus. An event has a name and a value.

| Function | What it does |
|---|---|
| `vh.on(name, fn) -> id` | Calls `fn(name, value)` for each event of that name, or for every event with `"*"`. Events come at the start of the next frame. |
| `vh.off(id) -> bool` | Stops one `vh.on`. false when there is no such id. |
| `vh.emit(name, value) -> bool` | Sends an event to every mod and plugin. `value` goes as JSON (see `vh.json`), at most 32 KiB. A name is 1 to 128 letters, digits and `_ : . -`. |

The game's events, from ViceHook:

| Event | When | Value |
|---|---|---|
| `player_spawned` | a new player ped, or the player alive again | `{}` |
| `player_died` | the player dies | `{}` |
| `entered_vehicle`, `left_vehicle` | the player gets in or out of a vehicle | `{}` |
| `wanted_changed` | the wanted level changes | `{level = 2, was = 0}` |
| `mission_started`, `mission_ended` | a story mission starts or ends (the story flow is held while one runs). Game build 1.0.2.1 only | `{}` |
| `save_started`, `save_done` | the free-roam autosave is written. A save from the pause menu is not seen | `{}` |
| `menu_opened`, `menu_closed` | ViceMenu opens or closes | `{}` |
| `mod_loaded` | a Lua mod loaded | `{mod = "<folder>"}` |
| `mods_reloading` | Reload Lua mods starts. The mods that get it are plugins and the mods loaded after it | `{}` |

- `ped_spawned` and `vehicle_spawned` are not there yet. They need a reliable way to see the game make a ped or a
  vehicle.
- A value that isn't JSON (a plugin may send any text) comes as the text.
- An error in a handler turns the mod off, as anywhere else.

```lua
vh.on("wanted_changed", function(_, v)
  if v.level > v.was then vh.notify("Wanted level " .. v.level) end
end)
vh.emit("mymod:ready", {version = 2})
```

## JSON

Since 0.12.0.

| Function | What it does |
|---|---|
| `vh.json.encode(value) -> text` | A Lua value as JSON. A table with keys 1 to n is a list, one with only string keys an object, and an empty table `[]`. Integers stay integers and other numbers keep a decimal point. It is an error for a function, a table with other keys or holes, nan or inf, or tables nested deeper than 64. |
| `vh.json.decode(text) -> value` or `nil, why` | JSON as a Lua value. `null` becomes nil, so a list with a null in it has a hole. Bad JSON gives nil and the reason, never an error. |

## Storage

Since 0.12.0. `vh.store` keeps values for a mod between game sessions, in `store.json` in its folder.

| Function | What it does |
|---|---|
| `vh.store.get(key, default) -> value` | The value kept under `key`, or `default` (nil if left out) when there is none. |
| `vh.store.set(key, value)` | Keeps `value` (anything `vh.json.encode` takes) under `key` and writes the file. A copy is kept, so changing the table later doesn't change what is kept. |
| `vh.store.delete(key)` | Removes the key and writes the file. |
| `vh.store.keys() -> {keys}` | Since 0.16.0. Every key, sorted. |
| `vh.store.clear()` | Since 0.16.0. Removes every key and writes the file. |

- A key is a string of 1 to 256 bytes. The whole store is at most 4 MB as JSON.
- Each `set` and `delete` writes the file, through a temp file, so a crash leaves the old one. Don't call them every
  frame.
- A `store.json` that isn't a JSON object is renamed to `store.json.bad`, ViceHook.log says why, and the store starts
  empty. The mod still loads.
- Installing a newer version of the mod keeps `store.json`, as it keeps the mod's other files.

## Game features

Since 0.12.0. Each one is ViceHook's plugin function of the same idea (docs/PLUGINS.md says more about each).

| Function | What it does |
|---|---|
| `vh.marker_add(pos, style) -> id or nil` | A marker of the mod's own on the map and minimap. `style` is `"waypoint"` (the default), `"friendly"`, `"objective"`, `"safehouse"` or a style hash. |
| `vh.marker_add_for(entity, style) -> id or nil` | One that follows an entity. |
| `vh.marker_move(id, pos)`, `vh.marker_remove(id)`, `vh.marker_name(id, label)` | Move, remove, or name one with a text label (its key, or its hash). A mod's markers go when it reloads or is turned off. |
| `vh.marker_sprite(id, sprite)`, `vh.marker_colour(id, colour)`, `vh.marker_scale(id, scale)` | A marker's icon (a sprite hash, or its name such as `"BLIP_BANK"`), its colour (`"red"`, `"green"`, `"light_blue"`, `"yellow"`, `"gold"`, `"orange"`, `"purple"`, `"pink"`, `"white"`, `"grey"`, a blip modifier hash, or `nil` for the style's own) and its size (above 0, up to 10). Each gives `false` for an id it doesn't know. |
| `vh.marker_info(id) -> {style, sprite, category, scale} or nil` | What the game holds for a marker now. `category` is the pause map filter row it shows under. `nil` when it can't read it. |
| `vh.phone_app_add(id, icon)`, `vh.phone_app_remove(id)`, `vh.phone_app_shown(id)` | A tile on the phone's home screen (up to six), as `phoneAppAdd`. A mod's tiles go when it reloads or is turned off. |
| `vh.flow_state() -> table or nil` | The story flow: `running`, `ticking` (false while a mission holds it), `busy`, `active` (how many nodes). nil when it can't be read. Game build 1.0.2.1. |
| `vh.flow_active() -> {ids} or nil` | The active nodes' ids. |
| `vh.flow(line) -> ok, text` | The console's `flow` command: `""` for the status, `"pass 0x1234ABCD"`, `"arm 0x1234ABCD"`, `"active 300"`. Build 1.0.2.1 only. |
| `vh.missions() -> {missions}` | Since 0.16.0. The story's missions in story order: `node` (its flow node, for `vh.flow`), `title` (empty where it isn't known), `id`, `kind`, `chapter`, `order`, and `self_start` (it starts by itself once its node comes on). |
| `vh.hold_saves(ms) -> bits or nil` | Holds the game's own saves `ms` longer (call it every frame while they must wait). The bits say which saves wait. nil when ViceHook can't hold them. |
| `vh.autosave_running() -> bool or nil` | The free-roam autosave is being written. nil when ViceHook can't tell. |
| `vh.give_weapon(ped, weapon)` | Gives a weapon by name (`"weapon_pistol"`) or hash. |
| `vh.mem_read(address, size) -> bytes or nil` | Up to 4,096 bytes of the game's memory as a string (unpack it with `string.unpack`). nil, never a crash, for an address that can't be read. |
| `vh.text_label(label, text) -> bool` | Since 0.16.0. The text the game shows for a label, given by its hash or name (`vh.joaat`'d), up to 511 bytes. The game's own labels too, and it changes while it shows. Given back when the mod closes or reloads. |
| `vh.timecycle_var(var) -> number or nil` | Newer than 0.18.0. One of the game's time-cycle values this frame, by name (`"postfx_exposure"`, as in the game's timecycle files) or its hash. nil for a name the game doesn't have. While the mod holds it, this reads the held value. |
| `vh.timecycle_var_set(var, value) -> bool`, `vh.timecycle_var_clear(var) -> bool` | Newer than 0.18.0. Holds a time-cycle value every frame, over the weather and the game's modifiers, until you clear it. `false` for a name the game doesn't have. `vh.timecycle_var_clear` gives back only the mod's own: `false` for one it doesn't hold. With no name it gives back all of them. Given back when the mod closes or reloads. The game eases exposure in over 1 to 2 s. |
| `vh.game_field(entity, name) -> value or nil, why` | Newer than 0.19.0. A field of the game's by name (`"vehicle.top_speed_modifier"`), read out of this build's code, so it keeps working when offsets move. nil and the reason when this build's code differs, the name isn't a field, or the entity isn't the kind the field belongs to. The list is in docs/PLUGINS.md, "Game functions and fields by name". |
| `vh.game_field_set(entity, name, value) -> bool` | Newer than 0.19.0. Writes the field. It's the raw value, so the game's own checks for it don't run. |
| `vh.game_field_info(name) -> confirmed, text` | Newer than 0.19.0. true and what the field is, or false and why it's unavailable on this build. |
| `vh.input_claim(keys, label) -> id or nil, conflicts` | Newer than 0.19.0. Says the mod uses `keys`, 1 to 3 virtual-key codes held together (`{0x12, 0x50}` is Alt+P, `{0x76}` is F7). `conflicts` names whatever else has the same keys: another mod, a plugin, ViceMenu, ViceHook or the runner ("" when nothing does). It takes no key from anyone. The mod's claims go when it reloads or closes. |
| `vh.input_release(id) -> bool` | Newer than 0.19.0. Takes back one of the mod's own claims. |
| `vh.input_claims() -> text` | Newer than 0.19.0. Every claim, then ViceHook's and this runner's keys, then the other runners', one a line, with a `--` line between them. ViceMenu's Keys in use page shows the same. |
| `vh.input_owner(name [, block]) -> owner` or nil, why, `vh.input_owner_close(owner) -> bool`, `vh.input_is_top(owner) -> bool` | Newer than 0.20.0. One stack of who has input, so two menus or windows open at once don't both take a key. Push an owner when your window opens and close it when it closes: only the owner on top gets input. While a mod's owners are all under another, its `vh.on_key` gets no presses (releases still come), and `vh.key_down`, `vh.key_pressed`, `vh.pad` and `vh.mouse` read nothing pressed. A mod with no owner is left alone. `block` is what the game loses while it is on top: `"keyboard"`, `"pad"` and `"mouse"` with commas between. `vh.input_owner_close` takes out only the mod's own; the mod's owners go when it closes or reloads. |
| `vh.entity_owner(entity [, owner]) -> bool` or `-> owner or nil`, `vh.entities_owned([owner]) -> entities` | Newer than 0.20.0. Tags an entity as yours (a name up to 64 bytes), so cleanup tools and other menus can leave it alone or ask first. With an owner it tags the entity (`""` takes the tag off) and says whether it could: false for an entity that's gone. Without one it reads the tag, nil for none. A tag stays while the entity exists, also after your mod closes. `vh.entities_owned` lists the entities an owner tagged, or every tagged one. Tagging doesn't stop anyone deleting the entity. |
| `vh.item_count(ped, item) -> count or nil` | Newer than 0.18.0. How many of an inventory item a ped has, by the item's name or its hash (not its text label's). A clothing piece the player owns counts 1 or more. nil when it can't be read. |
| `vh.item_award(award) -> id or nil` | Newer than 0.18.0. Grants one of the game's awards, by name or hash, the way the game's scripts do: its items come into the player's inventory and its unlocks open. The game's clothing comes this way. It gives the transaction id, or nil when the game refuses it (given already, or closed). It stays with the save, and a reload or uninstall doesn't take it back. |
| `vh.shop_items(shop) -> {{item, category}, ...} or nil` | Newer than 0.18.0. A shop's item list, as the game answers whether the shop offers an item. `shop` is a shop's name in the game's shop catalogue (`catalog_shop_sp`) or its hash: the gun counter is `0x15812A9B`. nil for no such shop. |
| `vh.shop_item_add(shop, item, category) -> bool`, `vh.shop_item_remove(shop, item, category) -> bool` | Newer than 0.18.0. Puts an item in a shop's list under one of its categories, or takes it out (no category: under any). Names or hashes. `false` when the shop or the item isn't there. A mod's own changes are undone when it reloads or closes; a pair another mod changed since is left alone. |
| `vh.shop_clear() -> bool` | Newer than 0.18.0. Undoes this mod's shop changes now. `false` when it had none. |
| `vh.stream_files(type, from, count) -> files, total` or nil | Newer than 0.18.0. The loose streamed files vicerpf's mod loader registered (its `vicerpf_mods.dll` 0.2.2 or newer), each `{name, hash, type, key, index, replaced, added}`: `replaced` when it took a game file's place, `added` when it's new. `type` is `"clip_dictionary"` (custom animations), a number, or nil for every type. A page at a time: `from` (1 up, 1 by default) and `count` (up to 256, the default); `total` says how many there are. An empty list before the game has registered them; nil without that loader. |
| `vh.game_atlas([font, size]) -> atlas` or nil, why | Newer than 0.19.0. The game's font glyphs and button icons as one picture, drawn from the player's own game files (ViceHook needs vicerpf.exe and the game folder for it, as for mod packages): `{texture, width, height, em, fonts = {{name, ascent, descent}, ...}, icons = {names}}`. The glyphs are white, `em` pixels to the em. The first call starts making it: nil and `"making"` until it's ready a few seconds later, or nil and the reason it failed. Each call builds the table again: call it until it's ready, then keep the table. With a `size` (a whole number of 8 to 512 pixels to the em) it makes one at that size instead, for text that has to stay sharp large: `vh.game_atlas(nil, 64)` of every font and the icons, or `vh.game_atlas("pricedown", 180)` of one font alone (no icons). Each one is made once and kept. Its table also has `font` (`""` for every font) and `size`, and its `ascent` and `descent` are scaled to it. |
| `vh.game_atlas_sdf([font]) -> atlas` or nil, why | Newer than 0.19.0. The game's fonts as a distance field picture, which stays sharp at any size and in any colour when drawn with `vh.draw.image_part_sdf`: every font at 32 px to the em (no font, or `""`), or one font alone at 48 (`vh.game_atlas_sdf("pricedown")`). The table is `{texture, width, height, em, font, sdf = true, spread, fonts, icons = {}}`, with no icons; `spread` is the field's reach in pixels and `ascent` and `descent` are scaled to `em`. Made once on the first call, like `vh.game_atlas`: nil and `"making"` until it is ready, or nil and the reason it failed. Each call builds the table again: call it until it's ready, then keep the table. |
| `vh.draw.image_part_sdf(texture, sx, sy, sw, sh, x, y, w, h, rgba, spread)` | Newer than 0.19.0. Draws part of a distance field picture from `vh.game_atlas_sdf` at `x, y, w, h` (0 to 1 of the window), in the colour `rgba` (`0xRRGGBBAA`). Use the table's own `spread`, and a glyph's place from `vh.game_atlas_glyph(font, char, atlas)`, which includes the reach on every side. The part is kept inside the picture as in `vh.draw.image_part`; `w` and `h` must be above 0 (unlike `vh.draw.image`, 0 does not keep the part's shape): nothing is drawn for a part of no size, a `w` or `h` of 0 or less, or a NaN. A spread over 64 counts as 64. |
| `vh.game_atlas_glyph(font, char [, atlas]) -> place or nil`, `vh.game_atlas_icon(name [, atlas]) -> place or nil` | Newer than 0.19.0. Where a glyph (by its font's name, such as `"pricedown"`, and a character or its code) or a button icon (`"Main_Button_23"`) sits in the atlas: `{x, y, w, h, origin_x, origin_y, advance}` in the picture's pixels. `origin_x, origin_y` is the pen point on the baseline inside the place, and `advance` how far the pen moves on, both at the atlas's size: scale them by the size you draw at over `em`. nil when the font lacks the character. Pass the table you got from `vh.game_atlas(font, size)` as `atlas` and the place is in that atlas's picture; with none it is in the default one. A table from `vh.game_atlas_sdf` reads in its picture, and has no icons. A table that isn't from one of these is an error. |
| `vh.bone_rotation(ped, bone, x, y, z) -> bool`, `vh.bone_rotation_clear(ped, bone) -> bool` | Newer than 0.19.0. Turns one of a ped's bones on top of its animation, `x` then `y` then `z` degrees about its own axes, every frame, until you clear it. `bone` is the game's bone tag (0 to 0xFFFF) or its name, like `"SKEL_L_FOREARM"` (tag 0xD1AB). `false` for a bone the ped hasn't; nil and `"needs a newer ViceHook"` on an older one. `vh.bone_rotation_clear` gives back only the mod's own: `false` for one it didn't turn. With no bone it gives back all of its own on that ped. Given back when the mod closes or reloads, unless the ped is gone. |
| `vh.picture_dictionary(dictionary) -> true` or nil, why | Newer than 0.19.0. Loads a texture dictionary the mod streams as a loose file (`loose\<mod>\stream\<dictionary>.ztd` in the mods folder, `docs/PACKAGE.md`; it needs vicerpf's mod loader). Call it until it gives `true`, then stop: nil and `"loading"` while the game loads it (ask again on a later frame), nil and `"no such dictionary"` when the game has none by that name, or nil and `"needs a newer ViceHook"`. It stays loaded until the plugins reload. |
| `vh.map_sprite(dictionary, texture) -> sprite` or nil, why | Newer than 0.19.0. A map sprite of the mod's own from one picture of a loaded dictionary, for `vh.marker_sprite(marker, sprite)`. The map tints a sprite with its marker's colour, so use a white picture. nil and the reason when the dictionary isn't loaded yet or has no such picture. Given back when the mod closes or reloads. |
| `vh.map_sprite_swap(sprite, dictionary, texture) -> bool`, `vh.map_sprite_restore([sprite]) -> bool` | Newer than 0.19.0. Answers one of the game's map sprites with a picture of the mod's, wherever the game uses it. `sprite` is the game's blip name (`"blip_safehouse"`) or its hash. `vh.map_sprite_restore` gives back one of the mod's own, or with no sprite all of its own map sprites (never another mod's). `false` for one it didn't swap, or that another mod swapped after it: that one is theirs now. A whole number only: a fraction or 0 is an error. Given back when the mod closes or reloads. |
| `vh.ui_picture_swap(key, dictionary, texture) -> bool`, `vh.ui_picture_restore([key]) -> bool` | Newer than 0.19.0. The same for a picture of the game's UI store, such as a stock phone icon or a radio tile: `key` is the picture's name (`"app_icon_default"`) or its 16-digit name64 key as a number. The UI keeps a picture it has made, so one on screen changes when its screen is made again (the phone opened again, the map). |
| `vh.text_label_clear(label)`, `vh.text_label_get(label) -> text or nil` | Since 0.16.0. Gives the game's text back; reads what the game would show now (yours or its own), nil when it has no such label. |
| `vh.mem_string(address) -> text or nil` | Since 0.16.0. Text in the game's memory up to its first 0 byte, at most 4,096 bytes. nil when it can't be read. |
| `vh.game_base() -> address` | Where the game's image starts in memory. |

## The phone: its pictures, and opening an app

The phone's home screen asks the UI store for 14 pictures each time it opens. `vh.ui_picture_swap(key, dictionary, texture)` answers
any of them with a picture of your own, so set the swap before the phone is opened. These are the keys on build 1.0.2.1 (found by logging
what the home screen asks for; the app ids are the same ones `vh.phone.home_apps()` gives):

| Key | What it is |
|---|---|
| `c58e8a5d46542b25` | The wallpaper (`vh.phone.wallpaper_set` does this one) |
| `6f2f359f5d2f6df1` | The icon in the Reminders widget |
| `5c0dc10e0ab7fd04` | The weather icon in the corner (by elimination, not seen) |
| `f152f2fbae7e30ce` | The round background of a tile, asked for once for each tile |
| `cd6d915afe40b53a` | Text messenger (app id `DE4C1007`) |
| `904f71e17be02ffc` | Contacts (`DAAF4950`) |
| `c25d6a6b7ca1e49f` | Camera (`25584DB6`) |
| `69daf42e4bec0869` | Fitness (`00945AD8`) |
| `fbc21c2fec307055` | Gallery (`1A7E17BC`) |
| `2f76ee0de2c140a5` | Social media (`590C3B27`) |
| `7b83e24910c3369e` | News (`6EAF6B7D`) |
| `45259314ed0862b0` | Weather (`5E18DE2B`) |
| `f697bdd61881d527` | The tile with app id `C55F9698` (not named yet) |
| `6fc7906f07ce87ba` | Settings (`A4FEB6F7`) |

A picture is answered when the UI asks for it, which for these is as the phone opens. How a picture is sized was measured only for the
wallpaper, where a small texture showed in the middle of a plain grey.

There is no call that opens an app. The game opens the tile that has focus when the player chooses it, so a mod moves the focus and chooses.
This is what the part `phoneread` does with the controls, as a function of your own (the phone has to be open at its home screen):

```lua
local function press(control)
  for _ = 1, 3 do
    for pad = 0, 2 do vh.native("PAD::SET_CONTROL_VALUE_NEXT_FRAME", pad, vh.joaat(control), 1.0) end
    vh.wait(0)
  end
  vh.wait(400)
end

-- Moves the focus right until the tile with app id ID has it (at most 16 moves), then chooses it. false when it never gets focus.
local function open_app(id)
  for _ = 1, 16 do
    if vh.phone.selected_app() == id then return press("INPUT_GAME_MENU_ACCEPT") or true end
    press("INPUT_GAME_MENU_RIGHT")
  end
  return false
end
```

`vh.on("phone_select", fn)` says when the choice has gone through: `{focused = id, item = n, home = true}`, with `item` `E15DE0A1` on the home
screen. The first call of `vh.phone.selected_app()` starts the looking, so call it before the phone is opened.

## Animations

Since 0.16.0. A clip of one of the game's animation dictionaries, as ViceMenu's Animations > Clips plays it. Names
are hashed with `vh.joaat`, or give the hashes. Animations > Clips in ViceMenu shows the dictionaries and their clips by name.

| Function | What it does |
|---|---|
| `vh.anim.request(dict) -> loaded` | Asks the game to load the dictionary. True once it has. |
| `vh.anim.loaded(dict) -> bool` | It has loaded. |
| `vh.anim.exists(dict) -> bool` | The game has a dictionary of that name. |
| `vh.anim.release(dict)` | Lets the game unload it when you're done. |
| `vh.anim.play(ped, dict, clip, opts) -> ok, why` | Plays the clip on a ped, after clearing its tasks. `opts`: `loop`, `blend_in` and `blend_out` (0.125 by default), `duration` in ms (-1, the default: the whole clip). Until the dictionary has loaded it asks for it and gives false and `"loading"`: call it again in a later frame. |
| `vh.anim.stop(ped, dict, clip, blend_out)` | Stops that clip. With no dictionary, stops every task of the ped. |
| `vh.anim.playing(ped, dict, clip) -> bool` | The ped is playing that clip. |

## Sound

Since 0.14.0. A mod plays sound files from its own folder.

| Function | What it does |
|---|---|
| `vh.audio.play(name, opts) -> id or nil, why` | Plays the file `name`. `opts` is optional: `volume` 0 to 1 (1 by default), `loop` true to play it again and again. |
| `vh.audio.play_at(name, pos, range, opts) -> id or nil, why` | Plays it at a place in the world. Heard from the game camera: full volume there, quieter further away, silent at `range` metres (30 by default) and beyond. |
| `vh.audio.stop(id) -> bool` | Stops it. False when it isn't one of this mod's sounds. |
| `vh.audio.volume(id, volume) -> bool` | Sets its volume, 0 to 1. For a `play_at` sound it is the volume at the spot itself. |
| `vh.audio.playing(id) -> bool` | Since 0.16.0. It is still playing (or still loading). |
| `vh.audio.move(id, pos) -> bool` | Since 0.16.0. Moves a `play_at` sound to `pos`, heard from there from the next frame. Follow a car with it. False for a sound from `play`. |

- **Files:** WAV and MP3, and what else Windows can read (AAC, FLAC, WMA). The name follows the same rule as
  `vh.read_file`. A file plays once it is decoded, which can take a moment for a long one. Up to about 12 minutes.
- **Distance:** the volume falls in a straight line from the spot to `range`. At half the range it is half as loud.
- **Up to 16 sounds** at once per mod. A sound that has finished doesn't count. One more is an error.
- **When the mod stops:** its sounds stop when it reloads, is turned off or fails.
- **nil and why:** a file that isn't there, or a Windows without sound (an N edition needs the Media Feature Pack). A
  file that isn't a sound plays nothing, and `ViceHook.log` says why.
- It is ViceHook's `audioPlay` and `audioPlayAt` (docs/PLUGINS.md), which plugins use too.
- The sound comes through Windows, not the game's own mixer, so the game's volume settings don't change it.

## The game's HUD

Since 0.14.0. The game's own HUD with your words: ViceHook's `hud*` functions (docs/PLUGINS.md).

| Function | What it does |
|---|---|
| `vh.hud.objective(text, seconds) -> bool` | The objective line at the bottom. `seconds` 0 (the default) keeps it up. False when the game shows an objective of its own, which is never replaced. |
| `vh.hud.objective_clear()`, `vh.hud.objective_text() -> text` | Take your words away; what the objective line holds now. |
| `vh.hud.hint(body, title, seconds) -> id or nil` | The hint box. `title` may be nil. 8 s by default. |
| `vh.hud.subtitle(text, seconds) -> id or nil` | A subtitle line, up to 511 bytes. 4 s by default. |
| `vh.hud.tip(text, seconds)`, `vh.hud.toast(text, seconds) -> id or nil` | A tip (7.5 s) or a toast (5 s). |
| `vh.hud.prompt(text) -> id or nil`, `vh.hud.pressed(id) -> bool` | A button prompt (A, or E on the keyboard) with your label, and whether it was pressed this frame. |
| `vh.hud.choices(choices, title) -> id or nil`, `vh.hud.chosen(id) -> n or nil` | Since 0.16.0. Up to 4 prompts at once, the first on A (E on the keyboard), then B, X and Y, with `title` above them as a hint if you give one. `chosen` gives the place in the list of the one pressed this frame. |
| `vh.hud.clear(id, kind)` | Takes one down: `kind` is `"hint"`, `"subtitle"`, `"tip"`, `"toast"`, `"prompt"` or `"choices"`. |

- Texts are UTF-8, 1 to 255 bytes (subtitles 511), with no control characters; times are above 0 and up to 60 s.
  Anything else is an error.
- A mod's prompts are deleted when it reloads, is turned off or fails. The other messages end by themselves.

## Editing a mod while the game runs

Since 0.12.0. ViceMenu looks at each mod's `.lua` files twice a second. When one changes, that mod alone loads again
from its files. The others keep running.

- When the edited files don't load (a syntax error, or an error while `main.lua` runs), the version that was running
  keeps running. ViceHook.log and a notification say why. Nothing is tried again until the files change again.
- `vh.keep(name, value)` keeps a value through a reload of the mod, also through Reload Lua mods, but not after the
  game restarts. `vh.kept(name)` gives it back, or nil. The value is copied as `vh.json` would copy it.

```lua
local laps = vh.kept("laps") or 0
vh.page("Laps"):action("Add a lap", function() laps = laps + 1 vh.keep("laps", laps) end)
```

## Modules and other mods

Since 0.12.0.

`require(name)` loads a module, once per mod, and gives what it returned (true when it returned nothing). It looks
for `<name>.lua` in the mod's own folder, then in `scripts\lib\` beside the mods, which every mod can use. Dots
are folders: `require("ui.list")` loads `ui\list.lua`. A name is letters, digits, `_` and `-` in parts joined by
dots, so a module can't be loaded from outside those two folders. The module gets its name as `...`.

A mod offers functions to other mods with `vh.exports`, and calls another mod's with `vh.import`:

```lua
-- in scripts\bank\main.lua
vh.exports.deposit = function(amount) balance = balance + amount return balance end

-- in scripts\shop\main.lua
local bank = vh.import("bank")   -- nil when there is no such mod
local now = bank.deposit(500)
```

- A call runs in the other mod's own Lua. Its arguments and results are copied as `vh.json` would copy them: a table
  arrives as a copy, and a function can't be passed (that is an error).
- An error in the other mod's function comes back as an error to the caller, with its message. The other mod stays
  on.
- Calling a mod that is off, or a name it doesn't export, is an error. `vh.exports.name = nil` takes one back.
- `vh.imports()` (since 0.16.0) lists every running mod that exports something, by folder, with the names:
  `vh.imports().bank` is `{"deposit"}`.
- [examples/exports](../examples/exports) has two mods that call each other.

## Messages and time

| Function | What it does |
|---|---|
| `vh.notify(text)` | Shows `text` in the corner of the screen, and writes it to ViceHook.log. |
| `vh.log(...)` | Writes a line to ViceHook.log: `ViceMenu: Lua <folder>: ...`. |
| `vh.ticks() -> ms` | Milliseconds since Windows started (an integer). |
| `vh.version() -> "0.9.0"` | ViceHook's version. |
| `vh.platform() -> "windows" or "linux"` | Since 0.16.0. `"linux"` under Wine or Proton. |
| `vh.stats() -> table` | Since 0.16.0. `mods` and `running` (how many mods, how many on), and this mod's `frame_fns`, `timers`, `handlers` (`vh.on`), `memory` and `memory_cap` in bytes. |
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
| `vh.vehicle_plate(vehicle) -> string or nil` | Newer than 0.20.0. The 8 characters on a car's license plate, like `"AH3  76Y"`. The two blanks in the middle sit under the plate's logo and are kept. nil and `"no plate yet"` for a car that was made a moment ago; nil and `"needs a newer ViceHook"` on an older one. |
| `vh.vehicle_plate_set(vehicle, text) -> bool` | Newer than 0.20.0. Gives a car's plate this text: 1 to 8 of A to Z, 0 to 9 and space. Lower case is made upper, and short text is padded with spaces on the right. It only works right after `vh.spawn_vehicle`: the game draws the plate about a second later, and on a plate that is drawn it returns `false` and the plate stays as it was. Also `false` for text that isn't valid. nil and `"needs a newer ViceHook"` on an older one. The style of the plate can't be set. |
| `vh.paint_nearest(slot, rgb) -> part, colour, distance` | Newer than 0.26.0. The paint part of Paint SLOT (1 to 5) whose colour is nearest to RGB (a number `0xRRGGBB` or `"#rrggbb"`), without touching a car: its part id, the colour it stands for (`0xRRGGBB`) and how far that is from RGB as CIE76 delta E (0 the same colour, about 2 the least an eye tells apart, 100 black against white). The game has no custom RGB, only its palette's named colours (250 in each of slots 1 to 3, 59 in slot 4, 21 in slot 5); `docs/PAINT.md` has the route to a colour of your own. nil and `"slot is 1 to 5 (Paint 1 to Paint 5)"` for another slot, nil and `"needs a newer ViceHook"` without it. |
| `vh.vehicle_paint_nearest(vehicle, slot, rgb) -> part, colour, distance` | Newer than 0.26.0. As `vh.paint_nearest`, and puts that part on the car, as `vh.add_part` does. Slot 1 colours the body; what the other slots colour is not named. nil and `"the game would not put that part on this vehicle"` when it won't. |
| `vh.spawn_ped(model, at, heading) -> entity or nil` | The same for a ped. |
| `vh.spawn_object(model, at) -> entity or nil` | The same for an object. |
| `vh.model_key(entity) -> key` | The entity's 64-bit model key. natives.h types `GET_ENTITY_MODEL` as a 32-bit Hash; this gives the whole key. |
| `vh.model_name(key) -> name, kind` | The name in ViceMenu's spawn lists and `"vehicle"`, `"ped"` or `"object"`. nil when the key is in no list. |
| `vh.find_model(name) -> key, kind` | The reverse: a spawn-list name such as `"banshee"` to its key. |
| `vh.change_model(key) -> ok` | ViceMenu's Change model: the player becomes a new ped of ped model `key` (one of the spawn lists' peds). On foot only. Their own character waits, hidden, where they changed. Since 0.9.1. |
| `vh.back_to_own() -> ok` | The player is their own character again. false when they already are. Since 0.9.1. |

The spawn functions return nil when the game refused the model. ViceHook.log says why. `vh.change_model` and
`vh.back_to_own` return false when they can't. ViceMenu says why in a notification. Save first, because missions
expect the player's own character. While the player is a model, the game's autosave waits. ViceMenu takes them back
to their own character first, then the game saves, then puts them back in the model. That guard covers `vh.change_model` only. A mod that calls
`CHANGE_PLAYER_PED` (`_UNNAMED::_0x0AB768C90340657C`) itself gets no guard. A save made then may load as the other
lead.

To make a spawned ped drive or fly, see [DRIVING.md](DRIVING.md): the driving-style flags and pilot task arguments.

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
