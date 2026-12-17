# Stability

This is what ViceHook promises plugin and Lua mod authors for all of 1.x.

1. No export in [sdk/abi/exports.txt](sdk/abi/exports.txt) is removed, renamed or changed. Its arguments, its
   return type and what it does on a game build it supports stay the same.
2. The structs in the SDK keep their size and their fields. `VhPad` is 12 bytes and `VhFlow` is 16. A struct added
   later starts with a size field, so it can grow.
3. Constants keep their values. `VH_BLOCK_KEYBOARD` is always 1.
4. A native name in [sdk/abi/natives.txt](sdk/abi/natives.txt) is never removed. When a native gets a better name, the
   old one stays as an alias.
5. Lua's `vh.*` only grows. A function keeps its name, its arguments and its results. `vh.api` goes up when something
   is added, and `vh.has(name)` says whether a function is there.
6. Anything retired keeps working for at least 12 months after the release that retires it. It is marked
   `VH_DEPRECATED` in `main.h`, or in docs/lua-api.md for Lua, and the CHANGELOG says what to use instead.

CI checks 1 and 4 on every push (`python tools/abi.py check`). It also loads plugins built against the 0.1.0 and
0.6.0 SDKs on the current ViceHook.dll.

## What is not promised

- Which game builds work. A new Xbox update or a PC release can move what ViceHook needs. An export that can't work
  on a build still exists, and `getHookFeature(name)` returns 0 for it. [docs/NEW-BUILD.md](docs/NEW-BUILD.md) says
  what happens then.
- Native names from the NativeDB that are not checked in the game. Their confidence is in `natives.h`.
- ViceMenu's own menus, texts and keys, and the console's output.
- Anything not in `main.h`, `types.h`, `natives.h`, `nativecaller.h` or docs/lua-api.md.

## Before 1.0

Releases before 1.0 already follow 1 to 4. Nothing exported since 0.1.0 has been removed or changed.
