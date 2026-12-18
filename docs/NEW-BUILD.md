# A new game build: an Xbox update or a PC release

ViceHook knows one build, Xbox Series 1.0.2.1 (PE timestamp 1794606036). It runs under the layers in
[COMPAT.md](COMPAT.md). A new build might run with no changes at all. Natives bind by the id each handler has.
Engine functions are found by byte pattern. Anything that isn't found turns itself off and says so in
`ViceHook.log`.

Start with the script. It runs every offline check below and writes one report:

    pwsh tools/newbuild.ps1 <game folder>
    pwsh tools/newbuild.ps1 <game folder> -Regenerate

The report is `build\newbuild-<time>\report.md`. With `-Regenerate` it also writes the native table and the files made
from it. Run on 1.0.2.1 it changes nothing. The sections below say what each part of the report means.

This is the order to check things in, and what to change. None of it has been tried on a PC build, because there
isn't one yet. The PC parts below are what the code is ready for. None of that has been seen running.

## 1. Does ViceHook find the game?

Look for this line in `ViceHook.log`:
`game image at ... (<module>, found by <rule>), build <timestamp> (<name or UNKNOWN>)`. The rules are in
`findGameImage` (src/core.cpp):

- Its PDB name. The CodeView record names `game_<platform>_master.pdb`. On Xbox that's `game_scarlett_master.pdb`.
  A PC build is expected to follow Rockstar's naming.
- A layer's image name: `victory-image-*`, `darner-image-*`, `larp-image-*`.
- The main module. On a PC build the game is the process's own exe (64 MB or more). It's taken only with 1,000
  native handlers or more. A layer's own exe can be that big too (VODKA's is). Then ViceHook logs that the main
  module is not the game and waits for the layer to map it.

Whichever rule matched, the native scan that follows is the real check. Without `PLAYER_PED_ID`, `GET_FRAME_COUNT`
and `GET_ID_OF_THIS_THREAD` ViceHook stays off. If a PC build's PDB is named some other way and its exe is under
64 MB, add its rule here.

## 2. Anti-cheat

ViceHook is for offline story mode. If BattlEye or EasyAntiCheat is in the process (`kAntiCheat`, src/core.cpp),
ViceHook stays off. If one loads later, it stands down: hooks off, no more ticks. This is not a bug to work around.
If a PC build runs anti-cheat in story mode, ViceHook does not run there.

## 3. Offline checks against the new exe

    build\Release\selftest.exe --report <path to the new exe>

It maps the exe, binds natives as in game and searches the 7 engine patterns. It reports and fails nothing:

- The build stamp, and whether ViceHook knows it.
- The native count. Near 6,800 means the handler shape holds (`cmp dword [rcx+10h], 0`, then the id in a cold
  block). Near 0 means it changed, and `scanNatives` (src/core.cpp) needs the new shape. Then each native against
  1.0.2.1's table: at the same place, moved, new, or not found.
- Each pattern's matches. A pattern with 0 or 2+ matches is off in game. So are the features that need it
  (src/patterns.cpp says which). Take the new bytes from the new exe and keep `?` for call targets and
  displacements. Then add the address check to tests/selftest.cpp.
- The fixed offsets that are only right for 1.0.2.1: flow's two exe functions, the VM heap's offsets and the
  vehicle part code. A "NO" there means that feature needs its offsets read again.
- Anti-cheat files beside the exe.

`build\Release\selftest.exe <path to the exe>`, without `--report`, still checks 1.0.2.1's exact addresses.

## 4. Natives

`data/natives-<timestamp>.json` is the NativeDB (names, parameter types) for one build. Ids are what bind, so the
1.0.2.1 table keeps working while ids stay the same. `newbuild.ps1 -Regenerate` writes `data/natives-<new timestamp>.json`
with `tools/restamp.py`: each name by id, at the new build's handler. A native the new exe doesn't have keeps its
name with no address, and a new id is added unnamed. It then runs `tools/gen_natives.py`, `tools/luanatives.py` and
`tools/nativedb_page.py` on that table (the `VICEHOOK_NATIVES` variable points them at it).

## 5. The known-builds table

Add a row to `kBuilds` (src/core.cpp): `{timestamp, "<platform> <version>", story}`. `story` stays `false` until
the script programs' layout has been checked against the new build. That's the layout flow, cash and tasktypes read:
the type indexes and offsets in src/flow.cpp and src/console.cpp. Until then those features say they don't know the
build instead of reading the wrong memory. Spawning, giving a weapon and phone tiles also stay off on a build with no
row: their task and list layouts were read from 1.0.2.1. About shows the row's name.

## 6. The TLS slot

Under a layer the game's `gs:[0x58]` loads are redirected to the layer's own TLS slot. On a PC build they are the
real TEB's. `spawn.cpp` searches for the slot the way it is used either way. The log names it ("the game's TLS slot
is N"). Spawning, pin and the flow commands depend on it. Check that line first if they fail.

## 7. Generated headers

`newbuild.ps1 -Regenerate -VehParts <vehparts.json>` also runs vicerpf's `names build` and `index`, then
`tools/spawnlist.py` and `tools/perflist.py`. The others are by hand. Each script says where its inputs come from:
`tools/storylist.py` (the save editor's `storyflow.json`), `tools/landmarks.py` and `tools/weaponlist.py`.

## 8. Loading it

- Xbox layers: the layer's mods folder (README, Install).
- A PC build: use an ASI loader, such as Ultimate ASI Loader, as a proxy DLL next to the game's exe. Which proxy
  name works depends on what the exe imports. Try `version.dll`, `winmm.dll`, `dinput8.dll`. Put `ViceHook.dll`,
  `ViceMenu.asi` and the other `.asi` plugins next to the exe as well. The loader loads `ViceMenu.asi`, which pulls
  in `ViceHook.dll` from the exe's folder. ViceHook then skips every `.asi` the loader has already loaded, so none
  loads twice.
- Linux: the Windows build under Proton or Wine. Tell Wine to load the proxy with
  `WINEDLLOVERRIDES="version=n,b" %command%` in Steam's launch options. Use the proxy's name in place of `version`.
  ViceHook's overlay draws in software where Wine's Direct2D has no DC target (README, Credits).
- macOS: the Windows build under CrossOver or another Wine, as on Linux. A native macOS build would need a port
  (Mach-O, arm64). There is nothing to port to until one exists.

## The unknown-build drill

To see what a build ViceHook doesn't know looks like before one exists, put this in `ViceHook.ini`:

    [debug]
    pretend_build = 1

ViceHook then takes the game for build 1. Run ViceHook's self-test with `drill` in `ViceHookTest.selftest`
([BUILDING.md](BUILDING.md#vicehooks-self-test)). It checks that spawning, giving a weapon, phone tiles and the story
tools are off, that ViceHook.log says why, and that natives still work. Take the line out afterwards.

## 9. In game

Run ViceMenu's self-test. It needs an empty `ViceMenu.selftest` next to `ViceMenu.asi`. Read its last line, and add
a row to [COMPAT.md](COMPAT.md).

## From the files to a release

The order, with the hours it usually takes:

1. Hour 0: copy the new build's files. Run `tools/newbuild.ps1 <folder>` and read the report.
2. Hour 1: fix what the report says is off: the native scan, then the patterns.
3. Hour 2: `-Regenerate`, then build and run the offline tests. Add the `kBuilds` row with `story` false.
4. Hours 3 to 6: run the self-test in game under each layer that runs the build. Add the rows to COMPAT.md.
5. Then a release with the core working (mod loading, natives, the menu), and its status in COMPAT.md.
   The story tools follow once their layout is checked.
