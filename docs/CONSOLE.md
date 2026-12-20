# Native console and call tracer

## Native console

Press `` ` `` in game. That's the key left of 1, unless [`ViceHook.ini`](INSTALL.md#vicehookini) moves it. Type a
native's name and its arguments. The result shows up below it. Every call and result also goes to
`ViceConsole.log`. So you end up with a record you can use to name the 4,700 natives that don't have a name yet.
While the console is open, keys don't reach the game or plugins.

```
SET_CLOCK_TIME 12 0 0
GET_ENTITY_COORDS me false          -> $1 = (123.40, -456.70, 21.03)
SET_ENTITY_COORDS me $1 false false false false -1.0
GET_ENTITY_MODEL veh                -> $2 = 0x6B13B6B43F959856   (model keys are 64-bit)
GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD here &0 &1
```

Arguments can be:

- numbers, or `true` / `false`
- `"text"`, which passes its hash
- `me`, `veh` (your vehicle) and `here` (your position)
- `x y z` for a vector
- `$1 $2 ...` for earlier results
- `&0`…`&7` for zeroed buffers. These are shown after the call, for natives that write through a pointer.

Tab completes a name. The native's parameter types and confidence show as you type.

Other commands:

- `find TEXT`, `info NAME`, `# note` and `help`
- `perf`: each plugin's time per frame, its average and the most in one frame (since 0.12.0)
- `pools`: how full the ped, vehicle and object pools are, as in use / room
- `call 0xID cells...` calls any id with raw cells
- `peek ADDR|$n [bytes]`
- `overlayshot` saves the overlay's next frame (menus, notifications) as `ViceOverlay.png` next to `ViceHook.dll`.
- `frameshot` saves the next frame the game presents as `ViceFrame.png` next to `ViceHook.dll`. With `[overlay] in_frame=1` the overlay is in it. It works where the game's frames go through `dxgi.dll`'s swap chain.
  Since 0.6.0 it also works while the game isn't in front. It's there because a capture of the game window doesn't
  show the overlay.
- `pad A [ms]` holds pad buttons down for a moment (150 ms unless given) on pad slot 0, a pad plugged in or not:
  `A`, `B`, `X`, `Y`, `START`, `BACK`, `LB`, `RB`, `UP`, `DOWN`, `LEFT`, `RIGHT`, several at once. The game and
  plugins see them. It's for test scripts sending lines through the control pipe, where no keys file reaches.
  After the first press, or after `pad CONNECT`, slot 0 stays a connected pad with nothing pressed. larp polls an
  empty slot only now and then, so send `pad CONNECT` first and a press lands every time.
  It holds the sticks too: `LX=`, `LY=`, `RX=` and `RY=` take a value from -1 to 1, up and right positive. So
  `pad LX=-1 RT 3000` steers fully left with the throttle down for 3 seconds. Newer than 0.25.0.
- `key F4 [ms]` holds keys down for a moment (150 ms unless given) for plugins such as ViceMenu, the game in front or
  not: `F1` to `F24`, `ENTER`, `ESC`, `BACK`, `UP`, `DOWN`, `LEFT`, `RIGHT`, `TAB`, `SPACE`, `DELETE`, a letter or a
  digit, several at once. The game itself doesn't get them. It's for test scripts, like `pad`.
  Through the control pipe, `pad` and `key` are answered at once, also while the pause menu holds the scripts.
- `spawn object|vehicle|ped KEY` creates one 3 m in front of you. `KEY` is a 64-bit model key, like one from
  `GET_ENTITY_MODEL veh`.
- `tasktypes [token]`, `pin` and `unpin` are for the spawning research.
- `money` prints the four balances on one line: `wallet $5919, stash $20000, checking not open, savings $0`.
  Checking says `not open` for a save whose account the game hasn't opened yet (a $0 balance there would be a
  guess) and `unreadable` when it can't be read. Newer than 0.19.0.
- `cash` runs the story cheat `playercash`, the same as ViceMenu's "Add cash". It was added in 0.5.0 and works on
  build 1.0.2.1 only.

## The flow commands

`flow` reads and drives the story flow. It was added in 0.4.0. It only works on build 1.0.2.1. On any other build
it answers `flow only knows build 1.0.2.1` and does nothing.

Node ids and ports are written as `0x%08X`. A NODE is read as hex with or without `0x`, the way the listings print
it. The other numbers are decimal, or hex with `0x`. That's N, PORT, KIND, CODE, and the `jump` and `arm` options.

The entries below are the reference for each command, with the dates things were tested in game. To skip the story,
the [save editor](https://projects.ethanaldrich.net/gta6-save-editor/)'s offline skip is still the better way. The
reasons are under `flow jump`.

- `flow` status, `flow active [N]` and `flow finished [N]` list node ids (300 by default; a cut list ends in
  `(listed N of M: give a larger N)`), `flow node NODE` shows an active node's entry (its object, the object's
  type, its first 8 qwords). Every `flow` command first prints the program and runner it found; when it finds more
  than one runner, it uses the one with the most active nodes.
- `flow post NODE PORT [KIND]` posts a node event to the runner, as a node does when it completes (KIND 0, the
  default, completes the node; PORT is the joaat of an output name, such as `completed` 0x362E5B2F). It applies on
  the runner's next tick. Refused when the node is not active, while a `flow jump` is watched, while the runner is
  paused (below), and when the current script thread doesn't run the story program (try again).
- `flow guid NODE` shows an active content node's content GUID (32 hex digits, file order), its content name hash
  (known for the story chain to chapter 2 only), node type and the codes it takes, its stored result and whether
  it waits for one.
- `flow pass NODE [CODE]` gives an active content node the content result `CODE` (default 0: `completed`, or
  `option1`; 1..4: `option2`..`option5` where the node type has them), as a mission end does: the content's own
  result handler switches the content off, stores the result, adds its tokens and queues the port, and the
  completion listeners run. For the chain nodes it then sends the pass's Discovery bit and stats-bus messages
  (one of them a frame later). It refuses, changing nothing, unless the node is a content node waiting for its
  result, the code is valid for its type, exactly one flow runner is found, no `flow jump` is watched, the flow
  controller is not busy, the runner is not paused and the console runs on the story script thread. Use it only
  while that mission has not been started (an idle offer): a mission in progress pauses the runner, which is
  refused, but beyond that nothing checks this, and on a running mission it switches the content off under the
  mission's script. The port applies on the runner's next tick (check with `flow active`).
- `flow arm NODE [NODE...] [code=N]` gives each node the pass `flow pass NODE N` gives (code 0 by default), on the
  first frame it is active and waiting for its result while the runner ticks, no `flow jump` is watched and the
  controller is idle; until then it waits, and is checked again on every frame. That is the way to pass a mission
  that starts by itself the moment its node comes on: arm it before the pass that leads to it. A node that turns
  out not to take such a pass (not a content node, or a code its type doesn't take) is dropped with the reason.
  `flow arm` lists the armed nodes and `flow arm clear` drops them. The runner found when arming is re-checked
  every frame (no heap scan): arm again after loading a save.
- The runner is paused (runner object +0x20 = 0) while the game holds it. In the live tests of 2026-12-02 that was
  for as long as a mission was in progress, also one that started by itself the moment its node came on; `pass`
  and `post` then answer `the runner is paused (a mission is probably in progress)`. Such a mission has to be
  passed before it starts. `flow start` would force the runner on under the running mission (the game then
  stopped autosaving): don't.
- Tested in game on 2026-12-02: `flow pass NODE 0` on the story chain's content nodes from Lab Fees up to and
  including `mtl_wake` (the first chapter 2 mission), with `flow post NODE 0xAA19692E` (the joaat of `received`)
  for texts the game did not deliver, took a Lab Fees save to the start of chapter 2; the game autosaved that
  state and loaded it again. The flow's timers only run once the player has control after a load (a key press
  ends the load-in camera).
- Tested in game on 2026-12-10 (0.4.0): under VIctory, from the 'Recalibration' autosave, `flow arm 9FD70CAD
  553AED00 A03CE927` then `flow pass 0xC86B8CD3` (Tourist Trap): the three missions that start by themselves (Home
  Sweet Home, Discharge Time, `mtl_wake`) were each passed on the frame they came on, none started, and the game
  autosaved the chapter 2 entry 4.7 minutes after the first pass. `flow jump 33EE17F7` then reached Girls' Trip in
  192 frames (the flow running again, its content on offer). Under larp: `flow`, `flow ctl` and `flow arm` on an
  offered mission.
- `flow jump` and the save after it (2026-12-10, 0.5.0 build, from the chapter 2 autosave to Girls' Trip): the game's
  autosave queued with `_QUEUE_SAVEGAME_OPERATION 0` afterwards loaded again cleanly. Compared with the [save editor](https://projects.ethanaldrich.net/gta6-save-editor/)'s
  offline skip to the same node, it has the same story %, completions and Discovery bits, but it also dropped 22
  older finished flow ids, reset 22 per-mission stat rows (`6c7628d0`) to 0, and the carried cash was $0 (it may be the story step the
  jump lands on that takes it). The editor's
  offline skip keeps all of those, so it stays the way to skip the story.
- If a script call made by `flow` faults or does not return, or the VM allocator faults, every later `flow` script
  call is refused until the game is restarted: the game's script thread is left mid-call and can't be repaired
  from outside.
- `flow ctl` shows the flow controller (busy byte, IsRunning, current context); `flow stop` and `flow start`
  stop and start the flow. Neither is refused while the runner is paused or a jump is watched.
- Tried in game on 2026-12-13 under VODKA (larp), from a plugin through `flowRun`: `flow stop` then `flow start`,
  several times in one run. IsRunning read false after each stop and true after each start; while the flow was
  stopped the missions stayed on the map and could still be started.
- `flow jump NODE [NODE...] [flags=30] [restart=1] [timeout=18000]` stops the flow and runs the game's own flow
  jump to those nodes. It runs over many frames; the outcome is printed when the controller is no longer busy
  (or after `timeout` frames); every 600 frames while it runs, a line shows what the job waits on (the
  applier's RequiresUpdate and the content service's lookup queue). A jump that ends with the flow stopped gets
  `StartFlow` when it ended at once or ran with restart=1. It refuses (and calls `StartFlow`) if a garbage
  collection runs while it builds the target set. It runs only on the story script thread, and is refused when
  the content store is not loaded (the job would stall), while an earlier jump is still watched, and while the
  controller is busy. Keep the game unpaused while it runs (its ticker most likely skips a paused game). Back up
  your saves first and jump from free roam, not during an active mission: jumping triggers real `SARC0015` autosaves
  of the jumped chapter state, and jumping mid-mission does not cleanly tear down the running mission script
  (verified live under VODKA 0.6.1, issue #20).

## Scripted console runs

For scripted tests, put console lines in a file named `ViceConsole.run` next to `ViceHook.dll`. They run every time
the file changes, even when the console is closed. `wait MS` pauses between lines. The output goes to
`ViceConsole.log`.

## Native call tracer

The tracer is for figuring out what a native does. It watches the game's own scripts call it. You run it from the
console:

- `trace NAME`, `trace PREFIX*` or `trace 0xID` logs the calls the game's scripts make to those natives, to
  `ViceTrace.log`. Each distinct call is logged with its decoded arguments, its result and the script thread that
  made it. For a pointer argument (`Any`), the line ends with the 4 cells it points to after the call
  (`*arg1 = ...`, since 0.10.0). That's how you see a message that a native filled in. Those cells are what make a
  call distinct. The buffer's address isn't. Calls from ViceHook and plugins are left out.
- `trace count 10` counts calls to every native for 10 seconds. Do something in game while it's counting, like open
  a door or start a car. Then you can see which natives that uses.
- `trace find V1 V2 ...` hooks every native and logs each game script call that has one of those values in it. It
  was added in 0.4.0. It checks the low 32 bits of each argument and of the result. It also checks the u32 an
  argument points to after the call. Values are decimal, or hex with `0x`. Each distinct argument list is logged
  once per native, up to 6,000 lines, to `ViceTrace.log`. `@FILE` reads whitespace-separated values from a file
  next to `ViceHook.dll`. It replaces a trace that's already running.
- `untrace` stops tracing.

## Control pipe

Since 0.12.0. Other programs on your PC can type into the console: an editor, a macro pad, a script. It's off until
you add this to ViceHook.ini and start the game again:

```ini
[pipe]
on = 1
```

Then `\\.\pipe\ViceHook` takes console lines, one per line, and answers each with one line of JSON:

```
> find PLAYER_PED_ID
{"ok":true,"lines":["PLAYER_PED_ID() -> entity  [verified-medium]","1 found"]}
```

`ok` is false when a line the command printed was an error. Each line runs in the console's own script, as if typed
into the console, the console open or closed, so `reload`, native calls and `flow` all work. Before 0.15.0 the lines
ran outside any script, and native calls through the pipe were refused. Only programs of your own Windows user on this PC can
connect; the pipe refuses other users and other computers. From PowerShell:

```powershell
$p = New-Object IO.Pipes.NamedPipeClientStream '.', 'ViceHook', 'InOut'
$p.Connect(2000); $w = New-Object IO.StreamWriter $p; $r = New-Object IO.StreamReader $p
$w.WriteLine('reload'); $w.Flush(); $r.ReadLine()
```

### Checking a plugin in a running game

`tools/live.py` uses the pipe to check a plugin without starting the game again. Start the game once with the pipe on
and a test plugin whose word file says `hold` (`ViceHookTest.selftest` or `ViceMenu.selftest`). Then, after each
build:

```
python tools/live.py run <mods folder> pipe --asi build\Release\ViceHookTest.asi
```

It copies the plugin in, writes the part's word to the word file, sends `reload`, and reads the part's `selftest`
lines from `ViceHook.log` until it says done. It answers what the part asks for on the way: overlay and frame
pictures through the pipe, window pictures with PrintWindow, key presses and pipe lines. Then it puts `hold` back.
A part whose feature is something drawn asks for `selftest: fixedpic NAME [window|frame|overlay] [SECONDS]`
before and after its change. The first one puts a scripted camera 3 m behind the player and 8 m up, looking at
where the player stood, and the part's end takes it away, so both pictures show the same view. Before each picture
it presses LB on the pad, so the game's idle camera doesn't hide the HUD, then waits SECONDS (2 unless given) for the
change to show.
The pause menu holds the game's scripts, so a part asks the script for what needs it open: `selftest: pausepic NAME`
pictures the pause menu's list, and `selftest: pausemappic NAME` the map's index, its filter list. For that one the
script presses BACK (the map, picture NAME-map), LEFT and RIGHT (the index on its first tab, NAME-01), then DOWN
through the other tabs (NAME-02 on) until the first comes round again, and B twice back to the game. It writes
`shots\NAME.done`, or `shots\NAME.none` with the reason. It tells each screen from the picture and tries each press
up to 3 times. All of this is pad state through the pipe, no Windows key presses.
`selftest: legendpic NAME` pictures the index's lists to be read, with nothing checked in them: each tab's own list
(RIGHT into it, NAME-tab1 on, then LEFT, DOWN and RIGHT to the next), up to 8 or until the first comes round again.
`selftest: legendpic NAME tab=K` opens only tab K's list and pictures it a page at a time (NAME-tabK-p1, then 10
DOWNs, p2, up to 4 pages or until a page doesn't change).
A part that needs the game in a known state first asks for a fixture: `selftest: fixture NAME [PLACE]`. The script
sets it up through the pipe and checks it took, then writes `shots\NAME.done`, or `shots\NAME.none` with what didn't
take:

- `onfoot`: lets go of any seat, stool, scenario or vehicle (tasks cleared at once, detached, the load scene and
  focus cleared, unfrozen), and stands the player at PLACE when given, once the world there has loaded
- `penthouse` and `keys`: `onfoot` at those places (where the test save starts, and the Keys billboard's road)
- `car`: `onfoot`, then the driver's seat of a car spawned beside the player
- `pausemap`: the pause map open. The pause menu holds the part's own script until it closes, at the part's end
- `checking`: the save has a BuckMe checking account, read with the console line `money`. A save is chosen at boot,
  so this one only checks: start the live game on a save that has one (`live.ps1 start -Backup FOLDER`)

PLACE is one of those names or `x,y,z`. Each takes about 3 s. The MCP server has the same as its `fixture` tool.
Once the part is done, `tools/shotcheck.py` compares its pictures with their specs in `tests/shots` (`--specs`
picks another folder). A picture that fails its spec, never came or has no spec fails the part.
It exits 0 when the part passed. Plugins load from copies, so the file in the mods folder can be overwritten while the
game runs. A changed `ViceHook.dll` still needs a restart.

`python tools/live.py pipe GET_ENTITY_COORDS me false` sends one line and prints the answer.

### Jobs for a second PC

We run long in-game checks on a second PC from job files (a JSON file with `from`, `repo`, `commit`, `run`, `layers`
and `boots`, dropped in its jobs folder). Before you queue one, run:

```
python tools/jobcheck.py my-job.json --home \\SECOND-PC\GTA6
```

It catches the setup faults that cost whole runs: a job name already used, a commit that isn't pushed, a part word the
build doesn't have, `live.ps1` lines whose `-HookIni` differ between `start` and `run`, a part that needs
`[vicerpf] exe=` and `game=` without them, a path the second PC doesn't have, and a `-Loose` folder with files at its
top instead of one folder per mod (`loose\<mod>\stream\...`). It exits 1 on an error. To stop a job that has started,
drop `NAME.cancel` beside its file; never remove or rename the file.

### Which runs passed, and which checks are flaky

`tools/results.py` keeps an index of a PC's runs, one JSON line per run: the job, commit, layer, ViceHook.dll and
plugin hashes, verdict, counts, parts, time and each check's PASS or FAIL. It reads `live.ps1` and `rt.ps1` run
folders, and a second PC's job folders with the runs inside them:

```
python tools/results.py index layers\results --pc main --out results-main.json
python tools/results.py index \\SECOND-PC\GTA6\layers\results \\SECOND-PC\GTA6\runner\results --jobs \\SECOND-PC\GTA6\runner\jobs --pc second --out results-second.json
python tools/results.py list results-main.json results-second.json --day 2026-12-19
python tools/results.py flaky results-main.json results-second.json
```

A second index only reads folders that changed. `flaky` names each check that passed in one run and failed in
another of the same build: the same commit, layer and file hashes. A check that differs between layers, or between
a local build and a committed one, is not flaky.

`tools/status.py` writes a status page of both PCs, a local HTML file that reloads itself: each PC's game.lock and free
memory, the second PC's queue and its running job with the step it is on, and the last ten results of each.

```
python tools/status.py --here GTA6 --home \\SECOND-PC\GTA6 --out status.html
```

It writes the page again every 15 s (`--every`). The second PC's memory comes from its `runner\status.txt`, which it
writes between steps, so the page shows how old that line is and marks it stale after 30 minutes.

### For programs: where, log, lua, menu

These console lines are there mostly for programs on the pipe, and work typed too:

- `where` prints the mods folder and the path of `ViceHook.log`.
- `log [N] [TEXT]` prints the last N lines of `ViceHook.log` (20 when N is left out, up to 500), only those holding
  TEXT when it's given.
- `lua CODE` runs CODE in the game's Lua host (`ViceLua.asi`, or ViceMenu with its Lua mods on) in a fresh sandbox,
  with the `vh` API a mod gets, and prints what it printed and returned. It waits up to 5 s. A program sends code of
  several lines as `lua b64:` and the code in base64, since a pipe line is one line.
- `lua @MOD CODE` runs CODE inside the running Lua mod MOD instead (its folder name: letters, digits, `_`, `-` and
  `.`), so it sees and can change that mod's globals: `lua @clock-hud return shown`. With base64 it's
  `lua @MOD b64:...`. A Lua host older than this answers from a fresh sandbox, and the line says so.
- `menu` prints the menu tree: each plugin menu page (`menuPageAdd`) as one JSON line with its items, then ViceMenu's
  own pages and the page it shows now, as one JSON line, when ViceMenu answers within 1 s.

### MCP server

`tools/mcp.py` is an MCP server over the pipe, so an AI coding tool or an editor that speaks MCP can work with the
running game. It needs Python 3 and nothing else. In Claude Code:

```
claude mcp add vicehook -- python C:\path\to\vicehook\tools\mcp.py
```

Its tools: `console` (any console line), `native` (one native by name), `lua` (with `mod`, inside a running Lua
mod), `log`, `menu` (the menu tree), `picture` (the overlay, the
presented frame or the game window as a PNG), `reload` (copy new `.asi` files in and reload), `run_part` (one part
of a test plugin's self-test, as `tools/live.py` runs it) and `fixture` (a named ready state, as a part's
`selftest: fixture`). For scripts that drive and watch the game there are also `player` (where the player is, and a
teleport), `world` (the clock and the weather, read and set), `stats` (frame time, the pools, the game's memory and
each plugin's time), `log_stream` (the log's new lines since the last call, filtered, waiting for some), `pad` (a
sequence of pad presses and waits) and `wait_until` (a log line or a native's answer, up to a timeout, in place of a
fixed sleep). `python tools/mcp.py selftest` checks it against a stand-in for the game.

vicerpf has an MCP server too, for the game's archives. Add both and one client can read a file out of an archive,
pack a mod, and check it in the running game:

```
claude mcp add vicerpf -- C:\path\to\vicerpf.exe mcp C:\path\to\game --out C:\path\to\work
```

vicerpf's `pack` and `patch` write only below `--out`, never into the game folder.
