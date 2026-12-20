# Installing ViceHook

## With install.bat

1. Run the game under your layer once. That's VIctory, darner, larp or VODKA.
2. Close the game. A ViceHook that's in use can't be replaced. The installer tells you if that's what happened.
3. Unzip the release and double-click `install.bat`. It has been in the release since 0.7.0.
4. Start the game like normal and press F4.

The installer finds the mods folder for each layer on the PC. It copies `ViceHook.dll`, `ViceLua.asi` (Lua mods
without ViceMenu) and a menu there, over any older ViceHook. It keeps `ViceMenu.ini`, which holds your settings, and
every other mod. It skips layers that aren't installed. It lists the folders it changed.

Where it looks:

| Layer | Mods folder |
|---|---|
| VIctory and its forks | `%LOCALAPPDATA%\victory\mods` (made if missing) |
| darner | `%DARNER_HOME%\mods`, else `%LOCALAPPDATA%\darner\mods` |
| larp | `%LOCALAPPDATA%\larp\mods`, `%LARP_MODS_DIR%`, and the `mods` folders beside each `larp.exe` and beside its `bin` folder |
| VODKA | `%LARP_MODS_DIR%`, `%LOCALAPPDATA%\VODKA\mods`, the extra mods folder set in VODKA's launcher, and the `mods` folder beside each `vodka.exe` |

It looks for `larp.exe` and `vodka.exe` on every fixed drive and in your user folder. It goes up to 5 folders deep,
which can take a minute. A copy with no `mods` folder next to it gets skipped and named. A backup is an example.

larp and VODKA run the first `ViceHook.dll` they find in their folders. So out of one larp's or VODKA's folders, the
installer only updates the ones that already have ViceHook in them. A `ViceMenu.ini` counts too. A new copy in a
folder that loads earlier would run instead, and you'd be without your settings and mods. If none of the folders
have it yet, a new install goes to the first folder larp loads. For VODKA it goes next to `vodka.exe`.

### The menu

Since 0.15.0 the installer asks which menu you want: `Menu: Kerosene (default) / ViceMenu / none`. Enter picks
Kerosene. `-NoPrompt` picks it too, without asking. `install.bat -Menu Kerosene`, `-Menu ViceMenu` or `-Menu None`
picks for every folder.

- Kerosene is [ACDevkit's menu](https://github.com/ACDevkit/Kerosene). The installer takes its latest full release
  from GitHub and checks the zip against the release's `SHA256SUMS` file. Only `Kerosene.asi` and the `Kerosene`
  folder go into the mods folder. Kerosene's own `ViceHook.dll` and `xinput1_4.dll` never do.
- If Kerosene can't be downloaded or the check fails, the installer says so and installs ViceMenu instead.
- Lua mods run with Kerosene too, through `ViceLua.asi`, but their pages only show in ViceMenu.
- A folder that already has `ViceMenu.asi` keeps ViceMenu on a plain update, so you don't lose your Lua mods.
  A folder with `Kerosene.asi` gets the latest Kerosene.
- `-Menu Kerosene` in a folder with ViceMenu turns ViceMenu off. It becomes `ViceMenu.asi.off`. `ViceMenu.ini` and
  your Lua mods stay. `-Menu ViceMenu` turns it back on.
- `-Uninstall` removes the Kerosene files the installer put there. Files Kerosene saved there stay.

### Options

Run these from a command prompt:

- `install.bat -DryRun` says what it would do and changes nothing
- `install.bat -ModsFolder D:\x\mods` adds a folder
- `install.bat -Mod my-mod.zip` installs a Lua mod or a mod package (`-Mod a.zip,b.zip` installs two), and
  `install.bat -RemoveMod <id>` removes a package ([PACKAGE.md](PACKAGE.md))
- `install.bat -ListMods` shows the mod list, and `install.bat -FromList <id>` installs a mod from it: the author's own
  release, checked against the size and SHA-256 the list approved ([PACKAGE.md](PACKAGE.md#from-the-mod-list))
- `-SearchRoot D:\Games` looks there instead
- `-Depth 7` looks deeper
- `install.bat -Replace` installs over the cases below that it normally leaves alone, and over a newer ViceHook
- `install.bat -Update` downloads the latest release from GitHub. It checks the zip's SHA-256 against the release's
  `.sha256` file first, and installs nothing when they differ. Since 0.12.0
- `install.bat -Doctor` checks each mods folder and says what's wrong: a missing or foreign `ViceHook.dll`, a
  `ViceMenu.asi` from another release, a second ViceHook, the loader in a mods folder, files turned off. It changes
  nothing. Since 0.12.0
- `install.bat -Toggle Kerosene.asi` turns that file off in each mods folder (it becomes `Kerosene.asi.off`, as
  VODKA's launcher does it), or back on. Since 0.12.0
- `install.bat -Uninstall` removes what the installer put in each folder (below). Since 0.12.0

Since 0.12.0 an install writes `ViceHook-installed.json` in each mods folder, with what it put there and each file's
SHA-256. When a file can't be copied after another one was, say the game still holds `ViceMenu.asi`, the files
already copied are put back as they were. So a folder never ends up with a new `ViceHook.dll` and an old
`ViceMenu.asi`.

### When there's already a ViceHook.dll

Since 0.9.1 the installer reads the `ViceHook.dll` that's already in a mods folder. It doesn't load it. It knows
each official release by its SHA-256.

- A newer ViceHook is kept, along with its `ViceMenu.asi`.
- A `ViceHook.dll` that another mod put there gets replaced. The installer names the mod. The one Kerosene ships is
  an example. It's a build of ACDevkit's fork. If that mod's installer or updater puts its copy back, ViceMenu tells
  you in game. Then you run `install.bat` again.
- A replaced file that isn't an official build gets copied to a `ViceHook-backup` folder first. That folder is next
  to the mods folder.
- A folder is left alone when its `ViceHook.dll` isn't ViceHook at all. That's another mod with the same file name.
- A folder is also left alone when Leonida Undead's `ZombieMode.asi` is next to another project's `ViceHook.dll`.
  ZombieMode needs that one, and ViceMenu can't run on it.
- A folder is left alone when its `ViceHook.dll` is VISE's own. VISE runs its plugins on it. When VISE is installed
  next to a layer's program, the installer says so and leaves its files alone. Only one ViceHook runs in a layer, so
  if VISE's plugins or ViceHook's stop loading, keep one of the two.
- A file that's turned off in VODKA's launcher stays off. While `ViceHook.dll` is off there, `ViceMenu.asi` doesn't
  get updated either.

## By hand

Copy `ViceHook.dll`, `ViceMenu.asi` and `ViceLua.asi` into the layer's mods folder. Copy any other `.asi` plugins
there too. For
VIctory that's `%LOCALAPPDATA%\victory\mods`. Make the `mods` folder if it isn't there. VIctory loads every DLL in
that folder when it starts. Then ViceHook loads the `.asi` files next to it.

## Uninstalling

Run `install.bat -Uninstall`. It removes the files listed in each folder's `ViceHook-installed.json`. A file that
changed since then is kept, and so are `ViceMenu.ini`, `ViceHook.ini` and `scripts\`. A folder installed before
0.12.0 has no list, so it removes the official builds it finds there.

By hand: delete the two files. Leave `ViceHook.dll` if another mod in the folder still uses it.

ViceHook writes `ViceHook.log` in the same folder. Look there first if something doesn't work.

## Verify your download

Every release zip has a `.sha256` file next to it. In PowerShell, `Get-FileHash ViceHook-X.Y.Z-windows-x64.zip` has to
print the same hash (`certutil -hashfile <zip> SHA256` works too). The release page also lists the SHA-256 of
`bin\ViceHook.dll` and `bin\ViceMenu.asi`.

Releases after 0.10.0 are built by GitHub Actions from the release's tag, and every file is attested. With the
[GitHub CLI](https://cli.github.com/) you can check that:

```
gh attestation verify ViceHook-X.Y.Z-windows-x64.zip -R 0x000NULL/vicehook
```

It passes only for a file that this repository's release workflow built. It also works on a `ViceHook.dll`, a
`ViceMenu.asi` or the loader's `xinput1_4.dll` alone, which helps when another mod ships them.

## Why does my antivirus complain

ViceHook does things that malware also does, so a scanner can flag it even when the file is the real one:

- It changes code in the running game. It hooks some of the game's functions and the key and pad reads
  (`GetAsyncKeyState`, XInput) so plugins and the menu get them.
- It loads other DLLs into the game: every `.asi` in the mods folder.
- Its files are not code-signed yet.
- `install.bat` starts PowerShell with `-ExecutionPolicy Bypass`, because Windows blocks unsigned scripts otherwise.

What to do:

1. Check the file first, as in [Verify your download](#verify-your-download). If the SHA-256 or the attestation
   doesn't match, delete it. That copy isn't mine.
2. If it matches, it is a false positive. Add an exclusion for that one file or the mods folder, not for the whole
   drive, and don't turn the antivirus off.
3. Please report it to your antivirus as a false positive. For Microsoft Defender that is
   <https://www.microsoft.com/wdsi/filesubmission>. Then open an issue here with the detection's name, so others
   can find it.

## Linux (Wine and Proton)

Since 0.12.0 the release zip has `install.sh` for Linux. It finds the Wine and Proton prefixes the layers run in and
installs into the mods folders there, by the same rules as install.bat.

1. Unzip the release.
2. Run `sh install.sh --dry-run` to see which folders it found.
3. Run `sh install.sh`.

It looks in `$WINEPREFIX`, `~/.wine`, Steam's Proton prefixes (also the Flatpak's), Lutris's (`~/Games` and each
game's `prefix` in `~/.config/lutris/games`), Heroic's, Bottles' and umu's. In each prefix it takes VIctory's,
darner's and larp's mods folders under `AppData/Local`, and the mods folder beside a `larp.exe` or `vodka.exe`.
`--prefix <dir>` adds a prefix and `--mods-folder <dir>` adds a mods folder. A different `ViceHook.dll` is backed up
to `ViceHook-backup` first, and a file turned off (`.off` or `.disabled`) stays off. It only copies the two files:
mod packages and the other options need install.bat.

## Mac (WinMac, preview)

Untested on a Mac: we don't have one. This section is what should work, from WinMac's own docs. If you try it,
please open a **Compatibility report** issue with your `ViceHook.log`.

[WinMac](https://github.com/sahib453/WinMac) runs the game on Apple Silicon Macs under CrossOver Wine and Rosetta 2.
It loads mods from the `mods` folder beside its `winmac.exe` when `WINMAC_MODS=1` is set, and it already knows
ViceHook.

1. Set up WinMac as its README says and start the game once.
2. Unzip the ViceHook release and open Terminal in that folder.
3. Run `sh install.sh --dry-run` to see which folders it found, then `sh install.sh`. It looks for WinMac's folder in
   your home folder, `Downloads`, `Desktop` and `Applications`. If yours is somewhere else, add
   `--winmac <WinMac's folder>`. It copies the files into `mods` beside each `winmac.exe` under WinMac's `target`
   folder.
4. Start the game with `WINMAC_MODS=1` set, for example
   `WINMAC_MODS=1 ./tools/macos/play-main-mac.sh <the game's exe>` from WinMac's folder. We haven't checked how to
   set it when you start from WinMac.app.
5. `ViceHook.log` is in that `mods` folder. Its `WinMac` line says which GPU mode WinMac is in and how the overlay is
   drawn.

WinMac has two GPU modes, and the overlay depends on the mode:

- `WINMAC_GPU=metal`, WinMac's default: the game draws with Metal, so there's no D3D12 for the overlay. ViceHook
  draws through WinMac's overlay calls (`winmac_overlay_*`) when WinMac has them. The WinMac-flash fork has them;
  WinMac itself doesn't yet. Without them there's no overlay, but everything else works, and the log says so.
- `WINMAC_GPU=d3d12` (Apple's D3DMetal): the game draws through D3D12 as on Windows. The overlay uses its own
  window, or the game's frame with `[overlay] in_frame=1` in ViceHook.ini.

## Other layers

ViceHook works with every Xbox compatibility layer. That's VIctory and its forks, darner, and larp and its forks.
You copy the same files into the layer's `mods` folder. ViceHook finds the game by its debug record
(`game_scarlett_master.pdb`). It doesn't matter what the layer names the module. `ViceHook.log` says which module it
found. [COMPAT.md](COMPAT.md) has what was run under each layer, and when.

| Layer | Mods folder |
|---|---|
| VIctory, VIctory-NVIDIA | `%LOCALAPPDATA%\victory\mods` |
| foxhound and other VIctory forks | `%LOCALAPPDATA%\victory\mods` |
| darner | `%DARNER_HOME%\mods`, else `%LOCALAPPDATA%\darner\mods` |
| larp (LarpCity) | `<larp folder>\mods`, `<larp.exe folder>\mods` or `%LOCALAPPDATA%\larp\mods` |
| GIMZZY's larp build | `<larp folder>\mods` or `<larp.exe folder>\mods`, with the ViceHook loader beside `larp.exe`: this build has no mods loader of its own |
| Nerr (a build of larp) | the same as larp, but only while Nerr's **Load local DLL and ASI mods** is on (`LARP_LOAD_MODS=1`, off by default; its Mods page turns it on while an ASI or DLL mod is ticked) |
| [VODKA](https://github.com/skuza-oss/vodka) (a fork of larp) | `<vodka.exe folder>\mods`, or the folder in `LARP_MODS_DIR` |

The optional ViceHook loader (`xinput1_4.dll`, a zip of its own on the release page) is only for a layer with no
mods loader of its own. Today that's GIMZZY's larp build. [loader/LOADER.md](../loader/LOADER.md) says how to place
it and how to remove it.

larp loads every `.dll` and `.asi` in its mods folders itself. But it leaves the `.asi` files next to
`ViceHook.dll` for ViceHook, so they only load once. Builds of larp from before that change load them twice.

Some layers load `SDL3.dll` and read their controllers through it. That's Nerr and the larp builds that ship
`bin\SDL3.dll`, 57b0877 for example. Since 0.6.0 ViceHook reads the pads those layers read, from the layer's own
reads. That includes PlayStation pads. So pad buttons reach ViceMenu and plugins. The menu also keeps the d-pad, A
and B from the game, the same way it does with Xbox pads. This came from ACDevkit's PR #6. They tested it with a
DualSense under larp 57b0877. I tested larp dd35cab, which doesn't load `SDL3.dll`. It uses the system's XInput, and
ViceHook reads that anyway.

VODKA loads mods the same way larp does. It leaves the `.asi` files next to `ViceHook.dll` for ViceHook. It ships
`SDL3.dll`, and ViceHook reads its pads. ViceMenu's self-test passed in full under VODKA v0.5.5 (8c65543) on
2026-12-11. That included the waypoint teleport. It was ViceHook 0.6.0 on build 1.0.2.1 with an NVIDIA RTX 3090 Ti.

Under darner, the Gamepad input mode's Sony fallback and DualSense (Native) read the controller directly. They don't
go through XInput. So ViceMenu's pad buttons and its input blocking don't see that controller there. The keyboard
works. darner uses F1 for its own settings menu.

## ViceHook.ini

`ViceHook.ini` next to `ViceHook.dll` is optional. It was added in 0.9.1. It moves ViceHook's own two keys and
turns on its timings:

```ini
; ViceHook.ini, beside ViceHook.dll
[keys]
console_key=`
reload_key=Insert
[debug]
perf_log=1
[overlay]
in_frame=1
[updates]
check=1
```

`console_key` opens the native console. `reload_key` reloads the plugins. The keys above are the defaults. They
apply when the file or the line isn't there.

A key can be a name like `` ` ``, `Insert`, `Home`, `Page Up`, `F12`, `Num 5` or `Num *`. It can be a virtual-key
code like `0x2D`. It can be `none` (or `0`) for no key. It can't be a mouse or pad button.

Pick keys you never type. Both keys are taken away from the console and from every plugin. Also, every press of the
reload key reloads every plugin. If ViceHook doesn't know a key, it keeps the default and says so in `ViceHook.log`.
If the same key is on both lines, the console keeps it.

A comment is a whole line that starts with `;`. Save the file as plain text. Windows PowerShell's `-Encoding UTF8`
writes a UTF-8 BOM. Windows reads that BOM as part of the first line. That hides the section on that line unless a
comment line comes first, like in the example. `ViceHook.log` warns about a BOM.

`check=1` turns the update check on and `check=0` turns it off; with no line, a menu asks you. See Update check in
docs/PLUGINS.md for what it sends (one request to GitHub's releases API, nothing else).

`perf_log=1` writes the game thread's timings to `ViceHook.log` every 10 s. It covers keys and pads, plugins, and
the end of the frame.

`in_frame=1` draws the overlay (ViceMenu and every plugin's drawing) into the game's own picture, before it goes to
the screen, instead of in a window of its own over the game. So a game capture in OBS or a recording app shows the
menu. It is off by default. It needs the game's frames to go through `dxgi.dll`'s swap chain: when none is seen for
2 s, the overlay goes back to its window. HDR pictures (a 16-bit back buffer) show it too dark.

`[natives] file_bytes=0` turns off one step of how ViceHook finds the game's natives. When another program has
written a jump over a native's first bytes, ViceHook matches that native on the game file's own bytes instead
(added in 0.25.0). It is on by default. Turn it off only if ViceHook crashes at startup and `ViceHook.log` stops
before "natives bound". Natives that another program patched are then not found.

ViceHook reads the file at startup. A plugin can move a key while the game is running with `setHookKey`. The new key
gets written into the file. The 0 key is written as `0x30`. Kerosene's Settings > Hotkeys > Reload Plugins does
this, because OptiScaler's overlay is on Insert too. Kerosene's own ViceHook build reads the same file, so keys you
set there carry over.
