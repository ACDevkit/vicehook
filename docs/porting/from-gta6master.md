# Moving a gta6master Lua script

How to move a [gta6master](https://github.com/oakboat/gta6master) Lua 5.4 script to a ViceHook Lua mod, with a worked
port.

ViceHook doesn't run gta6master scripts as they are. Most of what they do goes through `gta6master.trainer`, which
switches that trainer's own 150 or so options and actions by name, so it only means something with the trainer
loaded. The rest (tabs, timers, natives) maps one to one onto `vh.*`, and the port is mostly renaming. Both are Lua
5.4, so the language itself doesn't change.

## The worked port

[after/quick-actions-lua](../../examples/ports/after/quick-actions-lua/main.lua) is gta6master's
`examples/quick_actions.lua` as a ViceHook mod: a window with buttons for invincibility, stamina and the wanted level,
a slider for the maximum wanted level, and a timer. Its test runs in CI on the Lua template's stand-in game.

1. Copy `examples\ports\after\quick-actions-lua` to `mods\scripts\quick-actions`.
2. Start the game and press F5.
3. To run its test: `cd examples\ports`, then `..\..\build\Release\lua.exe test.lua`.

## What maps to what

| gta6master | ViceHook |
| --- | --- |
| A `.lua` file in `%LOCALAPPDATA%\gta6master\scripts` | A folder in `mods\scripts\` with `main.lua` and `manifest.ini` |
| `gta6master.log(text)` | `vh.log(text)` |
| `gta6master.on_tick(ms, fn)` | `vh.every(ms, fn)`, or `vh.on_frame(fn)` for every frame |
| `gta6master.on_event("menu.open")` | Your own window opening (a hotkey sets it, so you know) |
| `gta6master.register_tab(name, function(ui) ... end)` | `vh.on_frame` with `vh.ui.window(name, x, y, width, function() ... end)` |
| `ui.text(s)` | `vh.ui.label(s)` |
| `ui.button(s)` | `vh.ui.button(s)` (true in the frame it is used) |
| `ui.checkbox(s, on)` returns `changed, on` | `vh.ui.checkbox(s, on)` returns `on`: compare it with the old value |
| `ui.slider_int(s, v, min, max)` returns `changed, v` | `vh.ui.slider(s, v, min, max, 1)` returns `v` |
| `ui.separator()` | `vh.ui.separator()` |
| `gta6master.native.invoke(hash, signature, args, callback)` | `vh.native("NAMESPACE::NAME", ...)` or `vh.native(0xHASH, ...)`: it runs at once and returns the result, with no signature and no callback |
| A Ped or Entity as `{ low, high }` | A plain handle (a number) |
| A Vector3 as `{ x, y, z }` | A table with `x`, `y`, `z` |
| `gta6master.memory.read(address, type, callback)` | `vh.mem_read(address, size)`, at once, as bytes: unpack them with `string.unpack` |
| `gta6master.memory.find_pattern`, `memory.write` | Not in Lua. A C++ plugin has `patternFind` and `memWrite` |
| `gta6master.trainer.set("never_wanted", true)` | The natives the option uses, held in `vh.on_frame`. For example `PLAYER::SET_MAX_WANTED_LEVEL` with 0 |
| `gta6master.trainer.run("teleport_to_waypoint")` | `HUD::IS_WAYPOINT_ACTIVE` and `MAP::_GET_WAYPOINT_COORDS`, then `ENTITY::SET_ENTITY_COORDS` |
| `gta6master.trainer.run("add_cash", n)` | `vh.native` can't do it. A C++ plugin has `moneyAdd` |

## Things to watch

- gta6master queues natives and calls you back later. ViceHook's `vh.native` runs on the game's script thread and
  answers at once, so code that chains callbacks becomes plain lines one after the other.
- gta6master's example clears the wanted level with `0x88C97E5E37D82C5F` and level 0. In ViceHook's names that is
  `PLAYER::VI_RAISE_PLAYER_WANTED_LEVEL`. The port uses `PLAYER::CLEAR_PLAYER_WANTED_LEVEL` instead.
- `vh.ui` windows take the arrow keys, Enter and Escape while they have the focus. Call `vh.ui.focus(nil)` when you
  hide yours, as the port does, so the game gets them back.
