# Mod packages

One zip for a mod that has a plugin, a Lua part and changed game data, or any one of them. `install.bat -Mod
<zip>` installs it into every mods folder, and `install.bat -RemoveMod <id>` takes it out again.

## The zip

```
vicemod.json
asi/            plugins: .asi and .dll files, copied beside ViceHook
scripts/<id>/   a Lua mod, the same layout as today's Lua zips (main.lua and the rest)
data/           a vicerpf mod folder (vicerpf-mod.json and the files it lists)
```

The three folders are optional, but a package has at least one. Nothing else may be in the zip.

`vicemod.json`:

```json
{
  "id": "phone-app-example",
  "name": "Phone app example",
  "version": "1.0.0",
  "author": "you",
  "game_build": "1.0.2.1",
  "needs": { "vicehook": "0.10.0", "vicerpf": "0.3.4" }
}
```

`id`, `name` and `version` are required. The id is letters, digits, `-` and `_`, and it names `scripts/<id>/`.
`author`, `game_build` and `needs` are for people reading the zip. The installer does not check them yet.

A package never carries `ViceHook.dll`, `ViceMenu.asi`, the ViceHook loader (`xinput1_4.dll`) or vicerpf's loader
(`vicerpf_mods.dll`). They come from their own releases, and the installer refuses a package that has one.

Today's Lua zips (only `scripts/<id>/`) and vicerpf mod folders keep working as they are.

## Make one

```
powershell -ExecutionPolicy Bypass -File tools\vicemod.ps1 -Manifest vicemod.json -Asi build\Release\MyMod.asi ^
    -Scripts lua -Data mod -Out my-mod-1.0.0.zip
```

`-Scripts` is your Lua mod's folder. `-Data` is a folder `vicerpf mod init` made. Give only the parts you have.
`data/` must not hold game files you didn't change: `vicerpf mod pack` and `mod check` say which ones are unchanged.

## What install.bat does with it

1. It refuses the package while the game runs, and changes nothing.
2. `asi/`: each file is copied into the mods folder. ViceHook does not check these files, so the installer prints
   each one's SHA-256. A file turned off in VODKA's launcher (`<file>.disabled` or `<file>.off`) stays off. A
   different file of the same name is copied to `ViceHook-backup` beside the mods folder first.
3. `scripts/<id>/`: as for a Lua mod. Files the mod saved there stay.
4. `data/`: `vicerpf mod install <game folder> <data> --mods <mods folder>`, with `vicerpf_mods.dll` put in the mods
   folder when it isn't there. It needs:
   - vicerpf: `-Vicerpf <vicerpf.exe>`, else on PATH, else beside install.bat. With none, it offers to download
     vicerpf 0.3.4 from GitHub and checks the zip's SHA-256 before using it (`-GetVicerpf` downloads without asking).
   - the game folder: `-GameDir <folder>`, asked once and remembered in `%LOCALAPPDATA%\ViceHook\installer.json`.
   - 40 GB free on the mods folder's drive (`-MinFreeGB`), since a rebuild of a big archive can write tens of GB.
5. It writes what it put there to `ViceHook-mods\<id>.json` in the mods folder.

`-RemoveMod <id>` reads that file. It removes the `asi/` files that are still the ones it put there, the
`scripts\<id>` folder with what the mod saved in it, and the data through `vicerpf mod uninstall`.

`-DryRun` says what either would do, and changes nothing.

## Limits

- The installer doesn't check `needs` or `game_build` yet.
- A plugin in `asi/` runs with the game's rights, as every `.asi` does. Install packages from people you trust.

## Other formats

`install.bat -Mod` also takes two other launchers' packages, for the plugins in them:

- **Keystone's `mod.json`** (at the top of the zip, or in one folder): a `plugin` mod for `vicehook`, `scripthook-vi`
  or `vise`. Its `entry` goes into the mods folder, since ViceHook runs all three kinds of plugin.
- **VISE's `mods.json`** (`"schema": "vise.mod_package.v1"`): the `.asi` files its `files` list names.
- **VISE's `.vmod`** (`vmod.json` on top, `"schema": "vise.vmod.v1"`): the `.asi` and `.dll` files in its
  `plugins/` folder. Every file's SHA-256 must be the one `vmod.json` lists. Since 0.15.0.

The installer refuses, and says why: a Keystone `script`, `framework` or `data` mod, a `native` plugin (that needs
Keystone's own loader), a VISE Luau mod (that needs VISE's Luau runtime), a `.vmod` with Luau scripts, files for
VISE's file overlay, menu translations or other mods it depends on, and a package with other files beside the
plugin (this installer places only the plugin). A README, LICENSE or `.md` and `.txt` files are fine. The install is
recorded under `ViceHook-mods` like any package, so `-RemoveMod <id>` takes it out. A Keystone id's dot becomes `_`
there (`someone.horn` is `someone_horn`).

VISE's `vise.mod.json` and Nerr's `.vmod` are not read yet. Neither format is published anywhere this installer could
be checked against. A `.vmod` without VISE's `vmod.json` is taken as Nerr's and refused.
