# Shipping ViceHook with your mod

ViceHook is MIT, so a mod can ship it. A mods folder has one `ViceHook.dll`, and every plugin in it uses that one.
So how your mod ships it decides if the other mods in the folder keep working. Lua mods don't need any of this. They
only ship their `scripts\<mod>\` folder.

## Don't ship it if you can

The best option is to not ship it. Say which ViceHook your mod needs ("ViceHook 0.9.0 or newer") and link the
[releases page](https://github.com/0x000NULL/vicehook/releases). Its `install.bat` finds the usual mods folders
([INSTALL.md](INSTALL.md)).

## If you ship it

Ship the official `bin\ViceHook.dll` from a release you pin. Ship it unchanged and under that name. Check the zip
against its `.sha256` and take the DLL from it. Since 0.9.1 each release page also gives the SHA-256 of
`bin\ViceHook.dll` itself.

Put `LICENSE` and `NOTICE.md` next to it. MIT's one condition is that the licence goes with every copy. `NOTICE.md`
has what MinHook's BSD licence and the NativeDB's CC BY 4.0 ask for. Until 0.9.1 the `NOTICE.md` in the release zips
is missing MinHook's licence text. So take `NOTICE.md` from this repository, or ship MinHook's `LICENSE.txt` too.

## One copy

There should be one copy, in the layer's mods folder, named `ViceHook.dll`. A renamed copy can load as well. So can
one in `bin\` or next to the game's `.exe`. Plugins use the first module that was loaded as `ViceHook.dll`.

Since 0.9.1, any other copy of 0.9.1 or newer stays off, and the plugins next to it don't load. Both logs name them.
A 0.9.1 that runs warns about any other copy. An older build or another project's build still runs in full, and then
plugins can run twice. If a build like that loaded first, the 0.9.1 copy is the one that stays off. Both logs say to
remove or move the first one. They also say to rename the 0.9.1 copy if it has another name. If `ZombieMode.asi` is
next to the first one, they say that ZombieMode needs that one.

To count the ViceHooks that are running, leave out the ones that are off. An off one is a module that exports
`getHookBuild` and isn't the one `GetModuleHandleW(L"ViceHook.dll")` returns.

## Your installer

Read the `ViceHook.dll` that's already there, but don't load it. Its `DllMain` starts ViceHook and empties the
`ViceHook.log` next to it. Hash it. Compare the hash with the SHA-256 of `bin\ViceHook.dll` in the official zips.
`installer/install.ps1` lists every one, and each release page since 0.9.1 gives its own.

- If it's an official release at least as new as yours, keep it.
- If it's an older official one, replace it.
- If the hash is unknown, it's another mod's build or it isn't ViceHook at all. Leave it and tell the player, or ask
  first and keep a backup.

On uninstall, leave `ViceHook.dll` there, because other mods use it.

Since 0.9.1, ViceHook's own `install.bat` reads and hashes the file this way. It's the player's own ViceHook
install, so it keeps a ViceHook that reports a newer version. It leaves a file that isn't ViceHook alone. It replaces
another project's build only after copying it to `ViceHook-backup`. It names the mod that probably put it there
([INSTALL.md](INSTALL.md#when-theres-already-a-vicehookdll)). ViceMenu says in game when the `ViceHook.dll` next to
it can't run it. So if your installer put a copy over a newer one, the player sees it right away.

## A modified build

Keep `getHookVersion` at the release you started from. A number ViceHook never released, like 0.3.4, sends bug
reports to the wrong place. Put your project's name in the first line of `ViceHook.log`, for example
`ViceHook 0.9.0 (Kerosene build) in …`. From 0.9.1 on, put it next to the build, like
`ViceHook 0.9.1 (Kerosene build, dev 1a2b3c4) in …`. Leave it as a dev build. That means don't configure with
`-DVICEHOOK_RELEASE=ON` and don't run `tools/release.ps1` as it is. Say in your README that it replaces ViceHook's
DLL.

Better yet, send the change here. [Credits](../README.md#credits) lists what came in that way.

## Your plugin

Say which ViceHook it needs. The "Since" notes in `main.h` tell you. 0.7.0 and 0.8.0 were never released on their
own. They shipped in 0.9.0. Look up anything newer with `GetProcAddress(GetModuleHandleW(L"ViceHook.dll"), "name")`.
That way the plugin still loads under older builds and other projects' builds.

If a plugin imports a function directly and the `ViceHook.dll` doesn't have it, the plugin won't load (Windows error
127). Since 0.9.1 ViceHook names the missing functions in `ViceHook.log` when that happens. It also says on screen
that the plugin didn't load.

Don't use `getHookVersion()` to tell what exists, because other projects' builds report their own numbers. If you use
`natives.h`, ship the template's `NOTICE.md` too. It credits the GTA VI NativeDB (CC BY 4.0).

## Getting listed

Tag your repository `vicehook` on GitHub and it gets listed on
[github.com/topics/vicehook](https://github.com/topics/vicehook).
