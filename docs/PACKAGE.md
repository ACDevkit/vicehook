# Mod packages

One zip for a mod that has a plugin, a Lua part and changed game data, or any one of them. `install.bat -Mod
<zip>` installs it into every mods folder, and `install.bat -RemoveMod <id>` takes it out again.

## The zip

```
vicemod.json
asi/            plugins: .asi and .dll files, copied beside ViceHook
scripts/<id>/   a Lua mod, the same layout as today's Lua zips (main.lua and the rest)
data/           a vicerpf mod folder (vicerpf-mod.json and the files it lists), or loose files (see below)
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

### Loose files

`data/` can also hold plain files instead of a vicerpf mod folder: `data/<mount>/<path>`, with no
`vicerpf-mod.json`. `data/common/data/version.txt` is read in place of `common:/data/version.txt`. Mount `g` is the game
folder, so `data/g/common.rpf` is a whole archive in place of the game's `common.rpf`. The installer copies them to
`loose\<id>\` in the mods folder, and `vicerpf_mods.dll` (vicerpf-modloader 0.2.0 or newer) reads them there. Nothing
is rebuilt, so this needs no vicerpf, no game folder and no free space for a rebuild. The same mod can ship either way.

Streamed files (models, map files, clip dictionaries, archetype files) go in `data/stream/<name>`, as
`vicerpf mod pack --loose` writes them; they need vicerpf-modloader 0.2.1 or newer. A file with the name of one of the
game's replaces it, and a new name is added. Seen in the game: a replaced prop, a new prop with its archetype, a map
file that moves a billboard, and a walk clip made with vicerpf's clip import playing in place of the game's. A clip
dictionary under a new name loads, but its clips don't play yet, so for now a clip has to replace one of the game's
dictionaries.

`-RemoveMod` takes out the loose files that are still the ones it put there. A file you changed since stays. An update
takes out the old version's files that the new one doesn't have.

`-RemoveMod <id>` reads that file. It removes the `asi/` files that are still the ones it put there, the
`scripts\<id>` folder with what the mod saved in it, and the data through `vicerpf mod uninstall`.

`-DryRun` says what either would do, and changes nothing.

## From the mod list

The mod list at [projects.ethanaldrich.net/vicehook/mods/](https://projects.ethanaldrich.net/vicehook/mods/) links to
mods made for ViceHook. It holds no files: each entry is its author's own GitHub release, with the size and SHA-256 of
the file when the entry was approved. Every entry is looked at by hand before it goes on the list, but the mods
themselves are not checked by ViceHook.

- `install.bat -ListMods` shows the list.
- `install.bat -FromList <id>` downloads that entry's file and installs it. `-FromList a,b` installs two.
- The download has to be a GitHub release file and match the list's size and SHA-256, or nothing changes.
- A Lua mod zip or a mod package goes in as `-Mod` would install it.
- Most mods are a plain zip with an `.asi`. For those, the entry has copy rules, and only the files they name go into
  the mods folder. A rule never puts `ViceHook.dll`, `ViceMenu.asi`, `xinput1_4.dll`, `vicerpf_mods.dll` or
  `Kerosene.asi` there.
- `install.bat -RemoveMod <id>` takes it out again. A file you changed since is kept.

`list.json`, schema 1:

```json
{
  "schema": 1,
  "updated": "2026-12-18",
  "mods": [
    {
      "id": "radio-wheel", "name": "Radio Wheel", "author": "someone", "repo": "someone/radio-wheel",
      "version": "0.11.0", "summary": "One line on what it does",
      "url": "https://github.com/someone/radio-wheel/releases/download/v0.11.0/RadioWheel-v0.11.0.zip",
      "size": 123456, "sha256": "...",
      "copy": [{"from": "mods/RadioWheel.asi", "to": "RadioWheel.asi"}, {"from": "mods/RadioWheel/", "to": "RadioWheel/"}]
    }
  ]
}
```

A `from` ending in `/` copies that folder of the zip, and `to` is a path in the mods folder. A new release of a mod is
a new entry, approved again, since its hash changes. `-ListUrl` reads another list: a list on your PC can name zips
beside it.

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
