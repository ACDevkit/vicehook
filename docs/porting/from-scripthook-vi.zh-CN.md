# 从 ScriptHook VI 迁移

如何把 ScriptHook VI 插件改用 ViceHook 自己的 API，附带一个完整的移植示例。[English](from-scripthook-vi.md)

你可能不需要迁移。从 0.13.0 起，ViceHook 可以原样运行 ScriptHook VI 插件：导出 `shvi_plugin_load` 的 `.asi`
放进 mods 文件夹即可。哪些能用见 [PLUGINS.md](../PLUGINS.md#scripthook-vi-plugins)（英文）。

需要函数表在这里给不了的东西时再迁移。`global_ptr`、`world_get_all`、`entity_ptr`、`static_ptr`、present 回调、
调用游戏自己的脚本，以及字幕和帮助框，都返回 `SHVI_E_UNSUPPORTED`。ViceHook 对其中大多数有自己的做法：`worldGetAll`、
`hudSubtitle`、`hudHint` 和覆盖层。迁移后还能用 ViceMenu 页面、生成实体、地图标记，以及 [PLUGINS.md](../PLUGINS.md)
中的其他功能。

## 移植示例

[before/shvi-hop.c](../../examples/ports/before/shvi-hop.c) 是一个 ScriptHook VI 插件。
[after/hop.cpp](../../examples/ports/after/hop.cpp) 是同一个插件的 ViceHook 版本。按 Page Up 把玩家抬高 3 米，并显示
一条提示。CI 会构建这两个。

1. `cd examples\ports`
2. `cmake -S . -B build -G "Visual Studio 17 2022" -A x64`
3. `cmake --build build --config Release`
4. 把 `build\Release\hop.asi` 复制到 mods 文件夹。

## 变化

ViceHook 的 SDK 和 ScriptHook V 的形状相同，所以 ScriptHook VI 插件的大多数调用都能一对一替换。

| ScriptHook VI | ViceHook |
|---|---|
| `shvi_plugin_load(api)`，检查 `abi_major` | `DllMain`：`scriptRegister(module, scriptMain)` |
| `shvi_plugin_unload`：`module_unregister` | `DLL_PROCESS_DETACH`：`scriptUnregister(module)` |
| `script_register(module, fn, user)` | `scriptRegister(module, fn)`，更多脚本用 `scriptRegisterAdditionalThread` |
| `script_wait(ms)` | `WAIT(ms)` |
| `tick_register` | 一个用 `WAIT(0)` 循环的脚本 |
| `keyboard_register(fn, user)` | `keyboardHandlerRegister(handler)` |
| `native_init`、`native_push64`、`native_call` | 一样：`nativeInit`、`nativePush64`、`nativeCall`。或用 `natives.h` 中带类型的原生函数 |
| `shvi_engine_hash("GET_ENTITY_COORDS")` | `ENTITY::GET_ENTITY_COORDS`，或它的 64 位 id |
| `native_exists` | `nativeExists` |
| `log` | `logLine` |
| `notify(text, ms)` | `showNotification(text)`，游戏自己的提示用 `hudNotice` |
| `input_block` | `blockGameInput`、`blockGameKey` |
| `texture_load`、`draw_image` | `createTexture`、`drawImage` |
| `ped_create` | `spawnPed` |
| `game_image`、`game_find` | `getGameImage`、`patternFind` |
| `game_hook`、`game_unhook` | `hookInstall`、`hookRemove` |

原生函数调用是代码变短的地方。在 ScriptHook VI 中你要自己压入单元格：

```c
uint64_t get[3] = {me[0], me[1], 1};
r = call("GET_ENTITY_COORDS", get, 3);
float at[4];  // x and y in the first cell, z in the second
memcpy(at, r, sizeof at);
```

在 ViceHook 中由 `natives.h` 完成：

```cpp
Vector3 at = ENTITY::GET_ENTITY_COORDS(me, TRUE);
```

底层的单元格是一样的。句柄占两个单元格，向量也是，所以 `Ped` 和 `Vector3` 都是 16 字节。手动压入单元格的代码用
`nativePush64` 仍然可以工作。

ScriptHook VI 插件用 `0x5649 << 48 | joaat(name)` 命名原生函数。ViceHook 用真正的 64 位 id，`natives.h` 中都有。
如果只有名称，可以在控制台中用 `find` 查，或在[原生函数列表](https://projects.ethanaldrich.net/vicehook/natives.html)
（英文）中查。
