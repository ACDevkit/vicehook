# The ViceHook loader (xinput1_4.dll)

An optional part of ViceHook, shipped on its own, beside the main zip. Most players don't need it.

Put beside a layer's program, `xinput1_4.dll` is loaded by Windows instead of the system's copy, because the program
imports it and Windows looks in the program's folder first. It does two things:

- it passes the XInput functions programs use on to the system's `xinput1_4.dll`, unchanged: the seven named ones
  and ordinals 100 to 104 and 108. Ordinals 1 and 109 of the system's file are not passed on, so a program that imports
  one of them by number does not start beside it;
- it loads `ViceHook.dll` from `<program folder>\..\mods` if one is there, else from `<program folder>\mods` (beside
  `vodka.exe`, only that one), and writes one line to `ViceHookLoader.log` there. With no `ViceHook.dll` it does
  nothing else and writes no log.

ACDevkit wrote it for Kerosene, which ships the same file.

## Who needs it

Only a layer that imports `xinput1_4.dll` and has no mods loader of its own. Today that is GIMZZY's larp build.
larp (LarpCity), VODKA, Nerr (with its mods option on), VIctory and darner load their mods themselves: don't add it
there. Under VODKA and Nerr it can load a different `ViceHook.dll` before the layer loads the one it would choose.

## Placing it

With the installer: unzip this zip into a new folder named `loader`, beside `install.bat` in the ViceHook folder. Then:

```
install.bat -Loader "<the folder larp.exe is in>"
install.bat -ModsFolder "<the folder larp.exe is in>\mods"
```

The first puts the loader beside `larp.exe`; the second installs ViceHook where the loader finds it (skip it if
`ViceHook.dll` is already in one of the two mods folders). `-LoaderFrom <folder>` takes the loader from another
folder, and `-DryRun` only says what would happen. An older ViceHook loader there (Kerosene's, for one) is replaced
after a backup to `ViceHook-backup`, beside the program's folder. Another mod's `xinput1_4.dll` is kept, since only one
can sit beside the program: add `-Replace` to put this one there anyway, after a backup.

By hand: copy `xinput1_4.dll` into the folder `larp.exe` is in (GIMZZY's build: `bin\`), and `ViceHook.dll` and
`ViceMenu.asi` into a `mods` folder beside it.

## Removing it

`install.bat -RemoveLoader "<the folder larp.exe is in>"` removes it, only if it is a ViceHook loader. Or delete
`xinput1_4.dll` from that folder: the program then uses the system's again.

## Antivirus

A DLL named like a system DLL beside a program is a trick some malware uses, so antivirus tools may flag this file.
Its version info names ViceHook, its SHA-256 is on the release page, and its source is `loader/xinput1_4.cpp` in
[the repository](https://github.com/0x000NULL/vicehook).
