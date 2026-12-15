# A new game build: an Xbox update or a PC release

ViceHook knows one build, Xbox Series 1.0.2.1 (PE timestamp 1794606036), which runs under the layers in
[COMPAT.md](COMPAT.md). A new build may run with no change at all: natives bind by the id each handler holds, engine
functions are found by byte pattern, and whatever is not found turns itself off and says so in `ViceHook.log`. This
is the order to check things in, and what to change. Nothing here has been tried on a PC build, since none exists
yet: the PC parts below are what the code is ready for, not what has been seen.

## 1. Does ViceHook find the game?

`ViceHook.log`: `game image at ... (<module>, found by <rule>), build <timestamp> (<name or UNKNOWN>)`. The rules, in
`findGameImage` (src/core.cpp):

- its PDB name: the CodeView record names `game_<platform>_master.pdb` (Xbox: `game_scarlett_master.pdb`; a PC build
  is expected to follow Rockstar's naming);
- a layer's image name: `victory-image-*`, `darner-image-*`, `larp-image-*`;
- the main module: on a PC build the game is the process's own exe (64 MB or more). It is taken only with 1,000
  native handlers or more: a layer's own exe can be that big too (VODKA's is), and then ViceHook logs that the main
  module is not the game and waits for the layer to map it.

Whichever rule matched, the native scan that follows is the real check: without `PLAYER_PED_ID`, `GET_FRAME_COUNT`
and `GET_ID_OF_THIS_THREAD` ViceHook stays off. If a PC build's PDB is named some other way and its exe is under
64 MB, add its rule here.

## 2. Anti-cheat

ViceHook is for offline story mode. If BattlEye or EasyAntiCheat is in the process (`kAntiCheat`, src/core.cpp),
ViceHook stays off, or stands down (hooks off, no more ticks) if one loads later. This is not a bug to work around:
if a PC build runs anti-cheat in story mode, ViceHook does not run there.

## 3. Offline checks against the new exe

    build\Release\selftest.exe <path to the new exe>

It maps the exe, binds natives as in game and searches the 7 engine patterns. Its expectations are 1.0.2.1's (6,820
natives, fixed addresses), so those lines fail on any other build by design. What matters is:

- the native count: near 6,800 means the handler shape (`cmp dword [rcx+10h], 0`, then the id in a cold block) holds;
  near 0 means it changed, and `scanNatives` (src/core.cpp) needs the new shape;
- each `pattern <name>: 1 match` line. A pattern with 0 or 2+ matches is off in game, and so are the features
  that need it (src/patterns.cpp says which). Take the new bytes from the new exe, keep `?` for call targets and
  displacements, and add the address check to tests/selftest.cpp.

## 4. Natives

`data/natives-<timestamp>.json` is the NativeDB (names, parameter types) for one build. Ids are what bind, so the
1.0.2.1 table keeps working while ids stay the same. If they changed, get the new build's NativeDB, save it as
`data/natives-<new timestamp>.json`, point `SRC` in `tools/gen_natives.py` at it and run
`python tools/gen_natives.py`.

## 5. The known-builds table

Add a row to `kBuilds` (src/core.cpp): `{timestamp, "<platform> <version>", story}`. `story` stays `false` until the
script programs' layout that flow, cash and tasktypes read (the type indexes and offsets in src/flow.cpp and
src/console.cpp) has been checked against the new build: those features then say they don't know the build instead
of reading the wrong memory. About shows the row's name.

## 6. The TLS slot

Under a layer the game's `gs:[0x58]` loads are redirected to the layer's own TLS slot; on a PC build they are the
real TEB's. `spawn.cpp` searches for the slot the way it is used either way, and the log names it ("the game's TLS
slot is N"). Spawning, pin and the flow commands depend on it: check that line first if they fail.

## 7. Generated headers

Regenerate each from the new build's data (each script says where its inputs come from): `tools/storylist.py`
(the save editor's `storyflow.json`), `tools/landmarks.py`, `tools/perflist.py`, `tools/spawnlist.py`,
`tools/weaponlist.py`.

## 8. Loading it

- Xbox layers: the layer's mods folder (README, Install).
- A PC build: an ASI loader, such as Ultimate ASI Loader, as a proxy DLL beside the game's exe (which proxy name works
  depends on what the exe imports: try `version.dll`, `winmm.dll`, `dinput8.dll`). Put `ViceHook.dll`, `ViceMenu.asi`
  and the other `.asi` plugins beside the exe as well. The loader loads `ViceMenu.asi`, which pulls in `ViceHook.dll`
  from the exe's folder; ViceHook then skips every `.asi` the loader has already loaded, so none loads twice.
- Linux: the Windows build under Proton or Wine. Tell Wine to load the proxy:
  `WINEDLLOVERRIDES="version=n,b" %command%` in Steam's launch options (the proxy's name in place of `version`).
  ViceHook's overlay draws in software where Wine's Direct2D has no DC target (README, Credits).
- macOS: the Windows build under CrossOver or another Wine, as on Linux. A native macOS build would need a port
  (Mach-O, arm64): there is nothing to port to until one exists.

## 9. In game

Run ViceMenu's self-test (an empty `ViceMenu.selftest` beside `ViceMenu.asi`), read its last line, and add a row to
[COMPAT.md](COMPAT.md).
