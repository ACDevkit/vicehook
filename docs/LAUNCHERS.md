# ViceHook for launcher authors

How a launcher or mod manager installs ViceHook, from the file every release has for it: `vicehook-bundle.json`.

## Install it

1. Download the bundle of the latest release. This address never changes:
   `https://github.com/0x000NULL/vicehook/releases/latest/download/vicehook-bundle.json`
   For one version, use `https://github.com/0x000NULL/vicehook/releases/download/v0.12.0/vicehook-bundle.json`.
2. Check it if you can: `gh attestation verify vicehook-bundle.json --repo 0x000NULL/vicehook`. The release
   workflow attests it, as it attests the zip. `vicehook-bundle.json.sha256` is next to it too.
3. Download the zip from `zip.url`. Check that its SHA-256 is `zip.sha256` and its size is `zip.size`. Stop if
   either differs.
4. For each entry in `files`, take `path` from the zip, check its `sha256`, and copy it to `to` in the layer's mods
   folder (below). Today that's `bin/ViceHook.dll` and `bin/ViceMenu.asi`.

That's all ViceHook needs. The rest of the zip is the docs, the SDK and the installers.

## The bundle

```json
{
  "schema": 1,
  "name": "ViceHook",
  "version": "0.12.0",
  "game_builds": ["1.0.2.1"],
  "zip": {"name": "ViceHook-0.12.0-windows-x64.zip", "size": 1234567, "sha256": "…", "url": "https://github.com/…"},
  "files": [
    {"path": "bin/ViceHook.dll", "to": "mods/ViceHook.dll", "sha256": "…", "size": 456789},
    {"path": "bin/ViceMenu.asi", "to": "mods/ViceMenu.asi", "sha256": "…", "size": 345678}
  ],
  "verify": "gh attestation verify <file> --repo 0x000NULL/vicehook",
  "docs": "https://github.com/0x000NULL/vicehook/blob/v0.12.0/docs/LAUNCHERS.md"
}
```

- `schema` is 1. A change that would break a reader gets a new number, and the old fields keep their meaning.
- `game_builds` lists the game builds the release was tested on.
- Hashes are SHA-256 in lowercase hex.

## Where the mods folder is

| Layer | Mods folder |
|---|---|
| VIctory and its forks | `%LOCALAPPDATA%\victory\mods`, or `%VICTORY_HOME%\mods` when that is set |
| darner | `%DARNER_HOME%\mods`, else `%LOCALAPPDATA%\darner\mods` |
| larp, GIMZZY's and Nerr's | `mods` beside `larp.exe`'s folder, then beside `larp.exe`, then `%LOCALAPPDATA%\larp\mods`. larp runs the first `ViceHook.dll` it finds in that order |
| VODKA | `%LARP_MODS_DIR%`, `%LOCALAPPDATA%\VODKA\mods`, the launcher's extra mods folder, or `mods` beside `vodka.exe` |

## Rules

- Leave `ViceMenu.ini`, `ViceHook.ini` and `scripts\` alone. They are the player's settings and Lua mods.
- A file the player turned off is renamed `<file>.off` or `<file>.disabled`. Don't put it back.
- If the mods folder holds a newer ViceHook, or a `ViceHook.dll` that another mod depends on, ask the player
  first. `install.bat` names those cases. Its rules are in [INSTALL.md](INSTALL.md).
- Never copy the ViceHook loader (`xinput1_4.dll`) into a mods folder. It goes beside the layer's program, and only
  for a layer that has no mods loader of its own.
- `ViceHook.dll` and `ViceMenu.asi` come from the same release. Don't mix them.

On Linux the same files go into the mods folders inside the Wine or Proton prefix. `install.sh` in the zip finds
them.
