# ViceHook for VS Code

Write GTA VI mods for [ViceHook](https://github.com/0x000NULL/vicehook) without leaving the editor. It completes
native names, shows the game's log beside your code, and runs Lua and console lines in the running game.

## Install

1. Download `vicehook-<version>.vsix` from ViceHook's release.
2. In VS Code, run **Extensions: Install from VSIX...** and pick it.
3. Turn on ViceHook's control pipe: add these lines to `ViceHook.ini` beside `ViceHook.dll`, then start the game.

       [pipe]
       on = 1

## What it does

- **Native names.** Inside `vh.native("...")` in a `.lua`, `.js` or `.ts` file, it lists the natives that match what
  you've typed, with what each returns and takes. Every native ViceHook knows is there, and each one says how far its
  name was checked.
- **ViceHook: Show the game's log.** The game's `ViceHook.log` follows along in the ViceHook panel.
- **Save to reload.** A Lua mod or a `.js` script reloads by itself when you save it. The log in the panel says when.
- **ViceHook: Run this Lua in the game.** Runs the selection, or the whole file, in a fresh sandbox or in a loaded
  mod's environment, and prints what it printed and returned.
- **ViceHook: Console line.** Any line for ViceHook's console: a native, `where`, `money`, `help`.
- **ViceHook: Reload the plugins.** The same as Insert in game.
- **ViceHook: New Lua mod** and **New JavaScript script.** Makes one in the game's mods folder from ViceHook's
  templates and opens it.

## Limits

It talks to the game through ViceHook's control pipe, so it works on the PC the game runs on. The pipe is off until
`ViceHook.ini` turns it on. Plugins in C++, Rust or C# still need a build and a reload, so for those use
**Reload the plugins** after you build.

## Licence

MIT, as ViceHook.
