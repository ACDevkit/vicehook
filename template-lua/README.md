# ViceMenu Lua mod template

A starting point for a Lua mod for ViceMenu (ViceHook 0.9.0 or newer, GTA VI). On GitHub it is the template repo
[vicehook-lua-template](https://github.com/0x000NULL/vicehook-lua-template): **Use this template** makes your own
copy. It is copied from `template-lua/` in [ViceHook](https://github.com/0x000NULL/vicehook) at each release, so
send changes to ViceHook. It has:

- `mod/`: the mod as it installs, which is:
  - `manifest.ini`;
  - `main.lua`, with one menu page, one hotkey (F12) and one saved value.
- `tests/`: its tests, run offline with stock Lua 5.4.
- `tools/`:
  - `fake-game.lua`, a stand-in for the whole Lua API;
  - `natives.lua`, the natives a mod can call;
  - `test.lua`, the test runner;
  - `package.ps1`, which makes the zip.

The API is in ViceHook's [docs/lua-api.md](https://github.com/0x000NULL/vicehook/blob/main/docs/lua-api.md), which is also in the ViceHook zip (at its root). A complete mod made from this template
is ViceHook's [examples/garage/](https://github.com/0x000NULL/vicehook/tree/main/examples/garage).

## Start a new mod in 5 steps

1. Press **Use this template** on GitHub, or copy this folder. In `mod/manifest.ini`, set `id` (the folder it installs to),
   `name`, `version` and `author`.
2. Write the mod in `mod/main.lua`. Pages, hotkeys, saved files and natives are all `vh.` functions
   ([docs/lua-api.md](https://github.com/0x000NULL/vicehook/blob/main/docs/lua-api.md)).
3. Write tests in `tests/` and run them, without the game: `lua tools/test.lua`.
   - Any Lua 5.4 works. ViceHook's build makes one, `build/Release/lua.exe`.
   - `fake-game.lua` checks native names against `tools/natives.lua` and rejects bad file names, as ViceHook does.
4. Make the zip: `powershell -ExecutionPolicy Bypass -File tools\package.ps1`. It runs the tests first, then writes
   `dist/<id>-<version>.zip`. If `lua` is not on PATH, add `-Lua <path>`.
5. Install it with ViceHook's installer, `install.bat -Mod dist\<id>-<version>.zip`. Then start the game, or use
   **ViceMenu > Lua mods > Reload Lua mods**. The mod is under **ViceMenu > Lua mods**.

## Notes

- **When it runs:** ViceHook runs `main.lua` once at start. The functions it hands to pages, hotkeys and
  `vh.on_frame` run later.
- **Errors:** an error turns off this mod alone. `ViceHook.log` has the file, the line and a traceback.
- **Saved files:** `vh.read_file` and `vh.write_file` reach only the mod's own folder. Installing a new version keeps
  them.
- **The sandbox:** the mod has no `io`, no `os.execute`, no `require` and no `debug`, so mods are safe to share. For
  several files, keep them in one `main.lua`, or `load` text you read with `vh.read_file`.
- **`tools/natives.lua`** comes from ViceHook's `tools/luanatives.py`. Copy in a newer one when ViceHook adds natives.
- **Publishing:** the zip `package.ps1` makes holds only `scripts\<id>\`, not ViceHook: say which ViceHook your mod
  needs (`min_vicehook` in `manifest.ini`) and link its releases. Tag your repository `vicehook` to be listed on
  [github.com/topics/vicehook](https://github.com/topics/vicehook).

MIT licence (LICENSE). Replace it with your own if you like. `tools/natives.lua` carries the NativeDB's terms: see
`NOTICE.md`.
