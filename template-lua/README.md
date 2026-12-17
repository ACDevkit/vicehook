# ViceMenu Lua mod template

This is a starting point for a Lua mod for ViceMenu (ViceHook 0.9.0 or newer, GTA VI). On GitHub it's the template
repo [vicehook-lua-template](https://github.com/0x000NULL/vicehook-lua-template), and "Use this template" there
makes your own copy. It gets copied from `template-lua/` in [ViceHook](https://github.com/0x000NULL/vicehook) at
each release, so send changes to ViceHook.

What's in it:

- `mod/` is the mod as it installs. It has `manifest.ini`, and a `main.lua` with one menu page, one hotkey (F12)
  and one saved value.
- `tests/` has its tests, which run offline with stock Lua 5.4.
- `tools/` has five files. `fake-game.lua` is a stand-in for the whole Lua API. `natives.lua` has the natives a mod
  can call. `vh.d.lua` is the API for editors. `test.lua` is the test runner. `package.ps1` makes the zip.

The API is in ViceHook's [docs/lua-api.md](https://github.com/0x000NULL/vicehook/blob/main/docs/lua-api.md), which is
also in the ViceHook zip (at its root). ViceHook's
[examples/garage/](https://github.com/0x000NULL/vicehook/tree/main/examples/garage) is a complete mod made from this
template.

## Start a new mod

1. Press "Use this template" on GitHub, or copy this folder. In `mod/manifest.ini`, set `id` (the folder it installs
   to), `name`, `version` and `author`.
2. Write the mod in `mod/main.lua`. Pages, hotkeys, saved files and natives are all `vh.` functions
   ([docs/lua-api.md](https://github.com/0x000NULL/vicehook/blob/main/docs/lua-api.md)).
3. Write tests in `tests/` and run them with `lua tools/test.lua`. You don't need the game for this. Any Lua 5.4
   works, and ViceHook's build makes one at `build/Release/lua.exe`. `fake-game.lua` checks native names against
   `tools/natives.lua` and rejects bad file names, the same way ViceHook does.
4. Make the zip with `powershell -ExecutionPolicy Bypass -File tools\package.ps1`. It runs the tests first and then
   writes `dist/<id>-<version>.zip`. If `lua` isn't on PATH, add `-Lua <path>`.
5. Install it with ViceHook's installer, `install.bat -Mod dist\<id>-<version>.zip`. Then start the game, or use
   ViceMenu > Lua mods > Reload Lua mods. The mod shows up under ViceMenu > Lua mods.

## Notes

- ViceHook runs `main.lua` once at start. The functions it gives to pages, hotkeys and `vh.on_frame` run later.
- An error only turns off this mod. `ViceHook.log` has the file, the line and a traceback.
- `vh.read_file` and `vh.write_file` only reach the mod's own folder. Installing a new version keeps the saved
  files.
- The mod has no `io`, no `os.execute`, no `require` and no `debug`. So mods are safe to share. If you want several
  files, keep them in one `main.lua`, or `load` text you read with `vh.read_file`.
- `tools/natives.lua` comes from ViceHook's `tools/luanatives.py`. Copy in a newer one when ViceHook adds natives.
- `tools/vh.d.lua` gives editors with the Lua language server (LuaLS, as in VS Code's Lua extension) the whole `vh`
  API and every native name, for completion and checks. Add `tools` to the server's library setting. It comes from
  the same script.
- The zip that `package.ps1` makes only has `scripts\<id>\` in it, and ViceHook isn't included. Say which ViceHook
  your mod needs (`min_vicehook` in `manifest.ini`) and link its releases. If you tag your repository `vicehook`, it
  gets listed on [github.com/topics/vicehook](https://github.com/topics/vicehook).

MIT licence (LICENSE). Replace it with your own if you want. `tools/natives.lua` has the NativeDB's terms, see
`NOTICE.md`.
