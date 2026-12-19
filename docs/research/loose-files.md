# Loose files

Status (2026-12-18): **loose files load with the archive signature check left on.** A file in
`mods\loose\<mod>\<mount>\<path>` is read in place of the game's own, and nothing is rebuilt. This is done by
[vicerpf-modloader](https://github.com/0x000NULL/vicerpf-modloader) (`vicerpf_mods.dll`), not by ViceHook. It was run in
game on 2026-12-18 under larp (see "In game"). Addresses are RVAs in the Xbox Series build 1.0.2.1
(`game_scarlett_master.exe`, PE timestamp `1794606036`), image-relative. The loader finds each one by pattern.

## How the game finds a file

The game opens a file by a path with a mount in front: `common:/data/version.txt`. It asks
`fiDevice::GetDevice(path, readOnly)` (thunk 0x968480, body 0x968490) which device holds it. GetDevice checks a few fixed
prefixes and then the mount table (0x28C8EC0). Each mount has a prefix and a list of devices. With one device it
returns that one. With several it asks each, the last added first, for the file's attributes (vtable +0x168) and
returns the first that has it.

`fiDeviceRelative` is the game's own device for a folder mounted under another name. It is 0x118 bytes: its vtable, the
device below it (+0x8), a name of 256 bytes (+0x10) and a prefix length (+0x110). Its FixName (0x643C10) builds
`name + (path + prefix length)` and every path call goes to the device below with that. The game keeps two of them in
its data 0x118 apart (0x78F6020 and 0x78F6138), which is how the size was read.

## What the loader does

- For a read whose path a mod has (`common:/data/version.txt` when `loose\<mod>\common\data\version.txt` exists), its
  hook on GetDevice returns a `fiDeviceRelative` of its own over the game's local disk device, named for the mod's
  `common` folder. Every other path, and every write, goes to the game as before.
- Mount `g` is the game folder: `loose\<mod>\g\common.rpf` is a whole file, opened in place of the game's by the same
  CreateFileW redirect that serves rebuilt archives.
- The loose folder is watched while the game runs and read again a second after it changes.

## The signature check

Mounting an archive checks its signature unless the switch is patched (README of vicerpf-modloader). A loose file
that is not an archive never meets that check: the local disk device reads it from disk, outside any archive. So the
loader leaves the check on unless a rebuilt archive or a loose `.rpf` needs it, and logs which path it took
(`signature check left on` and `loose files need no signature switch`, or the file that needed the switch). A loose
`.rpf` that turns up while the game runs with the check on waits for the next start.

## Mounts seen

The loader logs each mount the first time the game asks for it, with the device's own name. Under larp, at start:

| Mount | Device |
|---|---|
| `common:` | common.rpf |
| `platform:` | data.rpf |
| `audio:` | audio.rpf |
| `packcache:` | appdata0.rpf |
| `bvhpack:` | core_bvh4.rpf |
| `core_licenses:` | core_licenses_data.rpf |
| `story000:` | story000_script.rpf |
| `story000_bvh:` | story000_bvh4.rpf |
| `commoncrc:`, `platformcrc:` | `common:` and `platform:` |
| `packroot:` | the game folder |

The game also asks for `COMMON:` in capitals; the loader compares mounts without case.

## In game

docs/compat/larp-20261218-c1.txt: two fresh boots under larp, a control run and a run with a loose `version.txt`
(its version text changed) and a loose texture store. The game asked GetDevice for `common:/data/version.txt` and got
the loose file's device, its version text was in the game's memory (6 times in 23 GB), and the signature check stayed
on. The store's replaced filter icon was on screen on the map tab, and the loader logged 199 reads of the loose store.
