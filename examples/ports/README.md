# Worked ports

The worked ports for the guides in [docs/porting/](../../docs/porting/). Each one is a small plugin or mod written for
another loader (`before/`) and the same thing on ViceHook (`after/`).

| Before | After | Guide |
|---|---|---|
| `before/vise-hop.c` (VISE plugin) | `after/hop.cpp` | [from-vise.md](../../docs/porting/from-vise.md) |
| `before/vise-hop.luau` (VISE Luau script) | `after/hop-lua/` (Lua mod) | [from-vise.md](../../docs/porting/from-vise.md) |
| `before/shvi-hop.c` (ScriptHook VI plugin) | `after/hop.cpp` | [from-scripthook-vi.md](../../docs/porting/from-scripthook-vi.md) |
| a Menyoo DX12 plugin (in the guide) | `after/menu-demo.cpp` | [from-menyoo.md](../../docs/porting/from-menyoo.md) |

The hops lift the player 3 m on Page Up. The menu demo adds a page under ViceMenu > Plugins.

To build every plugin, run this here:

```
cmake -S . -B build -G "Visual Studio 17 2022" -A x64
cmake --build build --config Release
```

The plugins land in `build\Release`. To test the Lua mod offline, run `..\..\build\Release\lua.exe test.lua`, or
`lua test.lua` with any Lua 5.4. CI does both.

The before plugins build against the MIT headers in `sdk/compat` and run on ViceHook as they are. The after ones
link `ViceHook.lib` from `template/SDK`.
