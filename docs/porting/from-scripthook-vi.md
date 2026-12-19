# Moving from ScriptHook VI

How to move a ScriptHook VI plugin to ViceHook's own API, with a worked port. [中文](from-scripthook-vi.zh-CN.md)

You may not need to. Since 0.13.0 ViceHook runs ScriptHook VI plugins as they are: an `.asi` that exports
`shvi_plugin_load` goes in the mods folder. [PLUGINS.md](../PLUGINS.md#scripthook-vi-plugins) says what works.

Port when you need what the table doesn't give you here. `global_ptr`, `world_get_all`, `entity_ptr`, `static_ptr`,
the present callbacks, calls into the game's own scripts, and the subtitle and help box answer `SHVI_E_UNSUPPORTED`.
ViceHook has its own ways to do most of these: `worldGetAll`, `hudSubtitle`, `hudHint` and the overlay. A port also
gets ViceMenu pages, spawning, map markers and the rest of [PLUGINS.md](../PLUGINS.md).

## The worked port

[before/shvi-hop.c](../../examples/ports/before/shvi-hop.c) is a ScriptHook VI plugin.
[after/hop.cpp](../../examples/ports/after/hop.cpp) is the same plugin on ViceHook. Page Up lifts the player 3 m and
says so. CI builds both.

1. `cd examples\ports`
2. `cmake -S . -B build -G "Visual Studio 17 2022" -A x64`
3. `cmake --build build --config Release`
4. Copy `build\Release\hop.asi` to the mods folder.

## What changes

ViceHook's SDK is shaped like ScriptHook V's, so most of a ScriptHook VI plugin maps one call to one call.

| ScriptHook VI | ViceHook |
|---|---|
| `shvi_plugin_load(api)`, check `abi_major` | `DllMain`: `scriptRegister(module, scriptMain)` |
| `shvi_plugin_unload`: `module_unregister` | `DLL_PROCESS_DETACH`: `scriptUnregister(module)` |
| `script_register(module, fn, user)` | `scriptRegister(module, fn)`, `scriptRegisterAdditionalThread` for more |
| `script_wait(ms)` | `WAIT(ms)` |
| `tick_register` | a script that loops with `WAIT(0)` |
| `keyboard_register(fn, user)` | `keyboardHandlerRegister(handler)` |
| `native_init`, `native_push64`, `native_call` | the same: `nativeInit`, `nativePush64`, `nativeCall`. Or the typed natives in `natives.h` |
| `shvi_engine_hash("GET_ENTITY_COORDS")` | `ENTITY::GET_ENTITY_COORDS`, or its 64-bit id |
| `native_exists` | `nativeExists` |
| `log` | `logLine` |
| `notify(text, ms)` | `showNotification(text)`, or `hudNotice` for the game's own |
| `input_block` | `blockGameInput`, `blockGameKey` |
| `texture_load`, `draw_image` | `createTexture`, `drawImage` |
| `ped_create` | `spawnPed` |
| `game_image`, `game_find` | `getGameImage`, `patternFind` |
| `game_hook`, `game_unhook` | `hookInstall`, `hookRemove` |

The native call is where the code gets shorter. In ScriptHook VI you push the cells yourself:

```c
uint64_t get[3] = {me[0], me[1], 1};
r = call("GET_ENTITY_COORDS", get, 3);
float at[4];  // x and y in the first cell, z in the second
memcpy(at, r, sizeof at);
```

On ViceHook `natives.h` does it:

```cpp
Vector3 at = ENTITY::GET_ENTITY_COORDS(me, TRUE);
```

The cells are the same underneath. A handle is two cells and so is a vector, so `Ped` and `Vector3` are 16 bytes.
Code that pushes cells by hand still works with `nativePush64`.

A ScriptHook VI plugin names natives by `0x5649 << 48 | joaat(name)`. ViceHook names them by their real 64-bit ids,
which `natives.h` has. If you only have a name, look it up in the console with `find` or on the
[native list](https://projects.ethanaldrich.net/vicehook/natives.html).
