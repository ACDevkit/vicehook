# ViceHook conformance plugin

`ViceHookConformance.asi` checks a ViceHook.dll against ViceHook's interface. That is the official build, a fork, or
another project's copy of the interface.

1. Put `ViceHookConformance.asi` in the mods folder, beside `ViceHook.dll`.
2. Start the game and load into story mode.
3. When the player is in the world, open `ViceHook-conformance.txt` beside the plugin. `ViceHook.log` has the same lines.

The first line says which version the DLL reports. Then there is one line per check:

- `PASS 72 of 72 exports present`: every export in [sdk/abi/exports.txt](../abi/exports.txt) is there. A missing one
  gets a `FAIL export ... is missing` line with its name and the first release that had it.
- One line per behaviour check, for calls whose result is known in the game (a native that exists, the game's
  version, a texture that fails to load).
- `RESULT: PASS` or `RESULT: FAIL` last.

It changes nothing in the game. It binds every export by name, so it loads under any build and a missing export is a
`FAIL` line, not a load error. Delete it from the mods folder when you are done.
