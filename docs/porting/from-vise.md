# Moving from VISE

How to move a VISE plugin (C or C++) or a VISE Luau script to ViceHook's own API, with a worked port of each. [中文](from-vise.zh-CN.md)

You may not need to. ViceHook runs both as they are: VISE plugins since 0.13.0 and Luau scripts since 0.17.0 (with
`ViceLuau.asi`). Put the `.asi` in the mods folder, or the `.luau` file in `scripts\`.
[PLUGINS.md](../PLUGINS.md#vise-plugins) and [luau.md](../luau.md) say what works and what doesn't yet.

Port when you want what the VISE table doesn't give you here. That's ViceMenu pages, the HUD's objective and hint
lines, spawning, map markers, outfits, phone apps and the offline tests for Lua mods. Also `register_ui` and the
pause menu entries answer `VISE_ERR_NOT_SUPPORTED` here, and Luau scripts don't have `vise.menu` or most of VISE's own
`VISE::_...` natives yet.

## The worked ports

[examples/ports/](../../examples/ports/) has them. CI builds every plugin there and runs the Lua test.

| VISE | ViceHook |
|---|---|
| [before/vise-hop.c](../../examples/ports/before/vise-hop.c) | [after/hop.cpp](../../examples/ports/after/hop.cpp) |
| [before/vise-hop.luau](../../examples/ports/before/vise-hop.luau) | [after/hop-lua/](../../examples/ports/after/hop-lua/) |

Each one does the same small thing: Page Up lifts the player 3 m and says so.

To build the plugins:

1. `cd examples\ports`
2. `cmake -S . -B build -G "Visual Studio 17 2022" -A x64`
3. `cmake --build build --config Release`
4. Copy `build\Release\hop.asi` to the mods folder.

To test the Lua mod, run `..\..\build\Release\lua.exe test.lua` in `examples\ports` (or `lua test.lua` with any
Lua 5.4). To install it, copy `after\hop-lua` to `scripts\hop`.

## A plugin

| VISE | ViceHook |
|---|---|
| `vise_plugin_init(host, info)`, check `vise_host_compatible` | `DllMain`: `scriptRegister(module, scriptMain)` |
| `vise_plugin_shutdown` | `DLL_PROCESS_DETACH`: `scriptUnregister(module)` |
| `register_tick(ctx, fn, user, &handle)` | `scriptMain` loops and calls `WAIT(0)` once a frame |
| `register_script`, `script_wait(ms)` | `scriptRegisterAdditionalThread(module, fn)`, `WAIT(ms)` |
| `register_key` | `keyboardHandlerRegister(handler)` |
| `invoke_native(ctx, hash, &cells)` | the typed natives in `natives.h`: `ENTITY::GET_ENTITY_COORDS(me, TRUE)` |
| `resolve_native_name` | not needed: `natives.h` has every name. `nativeExists(id)` checks one |
| `log` | `logLine(text)`, and `showNotification(text)` for the screen |
| `register_hud` (pixels) | `drawRect`, `drawText` and the rest, in 0 to 1 of the window, every frame |
| `subscribe_event`, `emit_event` | `eventSubscribe`, `eventEmit`: the same bus |
| `register_hook` | `hookInstall` |

The biggest change is the native call. In VISE you fill the cells yourself:

```c
c.arg_count = 3, c.args[0] = me[0], c.args[1] = me[1], c.args[2] = 1;
if (!call(GET_ENTITY_COORDS, &c)) return;
float at[4];  // x and y in the first cell, z in the second
memcpy(at, c.returns, sizeof at);
```

On ViceHook `natives.h` does it:

```cpp
Vector3 at = ENTITY::GET_ENTITY_COORDS(me, TRUE);
```

The cells are the same underneath. A handle is two cells and so is a vector, so `Ped` and `Vector3` are 16 bytes.

Some things stay the same. A key handler still can't call natives, so it leaves a note and the script does the work
in its next frame. Natives still run only in a script.

## A Luau script

A Luau script is one file in `scripts\`. A Lua mod is a folder, `scripts\<mod>\`, with `main.lua` and a
`manifest.ini` that names it.

| VISE Luau | ViceHook Lua |
|---|---|
| `vise.on_tick(fn)` | `vh.on_frame(fn)` |
| `vise.input.just_pressed("PAGEUP")` in a tick | `vh.hotkey("PAGEUP", fn)`, or `vh.key_pressed(key)` in a frame |
| `vise.native.call(name, "h,b->v3", ...)` | `vh.native(name, ...)` |
| a handle (a 16-byte string) | an entity value |
| a `v3` (three numbers) | a table `{x =, y =, z =}` |
| `vise.gameui.notice("tip", title, text)` | `vh.hud.tip(text, seconds)` |
| `vise.log` | `vh.log` |
| `vise.storage` | `vh.store` |
| `vise.hot.keep`, `take` | `vh.keep`, `vh.kept` |
| `vise.events` | `vh.on`, `vh.emit` |
| `vise.timer.after`, `every` | `vh.after`, `vh.every` |
| `vise.ui.draw_rect` (pixels, colours 0 to 1) | `vh.draw.rect` (0 to 1 of the window, `0xRRGGBBAA`) |
| `require` from `scripts\lib` | `require` from the mod's folder, then `scripts\lib` |

`vh.native` needs no signature string. It takes the types from ViceHook's native list, so this:

```lua
local x, y, z = vise.native.call("ENTITY::GET_ENTITY_COORDS", "h,b->v3", me, true)
vise.native.call("ENTITY::SET_ENTITY_COORDS", "h,v3,b,b,b,b,f32->", me, x, y, z + 3, false, false, false, false, -1)
```

becomes this:

```lua
local at = vh.native("ENTITY::GET_ENTITY_COORDS", me, true)
at.z = at.z + 3
vh.native("ENTITY::SET_ENTITY_COORDS", me, at, false, false, false, false, -1.0)
```

ViceHook's Lua is Lua 5.4, not Luau. So `+=`, `continue`, type annotations and backtick strings have to go. Write
`x = x + 1`, a `goto continue` with a `::continue::` label, and `string.format`.

[lua-api.md](../lua-api.md) has every `vh` function. [template-lua/](../../template-lua/) is the place to start a
new mod, with its tests.
