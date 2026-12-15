# Changing the player model

Status (2026-12-12): **ViceMenu 0.9.0 has Player → Change model, built on `CHANGE_PLAYER_PED`**
(`_0x0AB768C90340657C`). `SET_PLAYER_MODEL`, the native first picked for it, does nothing in this build. It was run
in game on 2026-12-12 under VIctory and larp (see "In game"). Since 0.9.1 the game's saves wait while the player is a
model (see "Saves while changed"). Addresses are RVAs in the Xbox Series build 1.0.2.1
(`game_scarlett_master.exe`, PE timestamp `1794606036`), image-relative.

## What the player sees

- **Player → Change model** lists the Peds shelf's groups, the same groups as Spawn → Peds. Picking a model makes the
  player that model. **Back to my own character** goes back. It can take a hotkey; the models can't, and they have no
  favourites (the Spawn items have those).
- The page's first line says "Save first: missions expect your own character".
- On foot only. In a vehicle both items say "Get out of the vehicle first".
- The player's own character is **parked** where they changed: hidden, not solid, frozen, unhurt. Changing again deletes
  the previous model's ped, so only the own character and the current model exist.
- Since 0.9.1, when the game wants to autosave while the player is a model, ViceMenu takes them back to their own
  character first ("The game is saving: you are your own character again"), then the save goes through.

## Why not SET_PLAYER_MODEL

`data/natives-1794606036.json` has one native named for this:

| Native | Hash | Handler | Cells | Confidence |
|---|---|---|---|---|
| `PLAYER::SET_PLAYER_MODEL` | `0x895CEAF912BFC7FF` | `0x44FCDC0` | 3: int, uint, bool | corroborated (named from the code layout; not behaviour-checked) |

`sdk/inc/natives.h` declares it as `SET_PLAYER_MODEL(int, Hash, BOOL)`. No other native names a player or ped model
change (searched: `*PLAYER_MODEL*`, `*PED_MODEL*`, `CHANGE_PLAYER*`, `*SWAP*`, `CLONE_PED*`). `CHANGE_PLAYER_PED`
(below) is unnamed there, only `_0x0AB768C90340657C`, so that search missed it.

The handler takes the script lock, calls `0x451BDA0` and unlocks:

```
044FCDDE  mov rax, [rsi]          ; the argument cells
044FCDE1  cmp dword [rax+10h], 0  ; cell 2 != 0 -> r8b (the bool)
044FCDE5  mov rdx, [rax+8]        ; cell 1: all 64 bits -> the model
044FCDE9  mov cl, [rax]           ; cell 0: one byte -> the player
044FCDEF  call 451BDA0
```

- Cell 1 is read as a full 64-bit value. Model keys in GTA VI are 64-bit (`docs/SPAWNING.md` §2.3), so the header's
  32-bit `Hash` type is wrong here, as it is for `GET_ENTITY_MODEL`.
- `0x451BDA0` does not change anything itself. It **queues a request**: it pushes a 24-byte record `{u8 player, u32
  0x1FFFF, u64 model, u8 flag}` into a 16-slot ring at `0x6D31698`. The write index is at `0x6D31818` and the count at
  `0x6D31820`. When the count is over 15 the request is dropped without a word.
- A second push, `0x451D160`, writes the same ring with the second field taken from a ped's pool handle. Nothing calls
  it: there is no rel32 call or jump to it and no pointer to it.

**Nothing reads the ring.** A scan of every rip-relative operand in `.text` (with 0, 1 or 4 immediate bytes after it)
finds only those two functions touching `0x6D31698`–`0x6D31827`. No absolute 8-byte pointer into it is anywhere in the
file. The globals just below it (`0x6D31610` … `0x6D31678`) are separate small objects, not a base the ring is reached
from.

**No script uses it.** Across all 745 script programs (1,309,395 native call sites) `SET_PLAYER_MODEL` is called once,
inside the wrapper `f_29129` of library program `0x48391b87`, and nothing calls that wrapper.

So `SET_PLAYER_MODEL` does nothing in 1.0.2.1: it queues a request no code reads.

## CHANGE_PLAYER_PED

The game changes who the player is by moving the player into another ped, as its own lead switch does.

| Native | Hash | Handler | Params | NativeDB |
|---|---|---|---|---|
| `CHANGE_PLAYER_PED` | `0x0AB768C90340657C` | `0x44FCEA0` | int, entity, bool, bool, bool; returns bool | unnamed (`_UNNAMED::_0x0AB768C90340657C`) |

- `0x44FCEA0` calls `0x451BC50`. That finds the player's info from the index byte and the ped from its 16-byte handle,
  then a manager from `0x5506990`, and calls `0x284A940`.
- `0x284A940` swaps the global player ped (read from a global) for the given ped and returns success. Its last flag
  decides whether the old ped gets extra handling.
- Scripts call it 9 times in 5 programs. Function `f_f56` of program `0x96db713f` is a lead switch: it reads the current
  lead's character hash, picks the other lead's ped with `VI_GET_SCRIPT_ENTITY_BY_NAME`, calls
  `CHANGE_PLAYER_PED(GET_PLAYER_INDEX(), ped, FALSE, TRUE, FALSE)`, then uses `PLAYER_PED_ID()` at once.

## How ViceMenu uses it

`menu/menu.cpp`, `changeModel`, `backToOwn`, `switchTo`, `park`:

1. **Change:** park the current ped, spawn a ped of the model where the player stands (`spawnPed`), and switch to it
   with the game's own arguments, `(GET_PLAYER_INDEX(), ped, FALSE, TRUE, FALSE)`. `switchTo` waits up to 10 frames for
   `PLAYER_PED_ID()` to be that ped.
2. The first change keeps the own character, parked. A later change deletes the last model's ped.
3. **Back:** move the own character to the player and turn them the same way, park the model's ped, unpark the own
   character, switch to it, and delete the model's ped.

If the game refuses the model, the player is unparked and told ("ViceHook.log says why"). If the switch fails, the new
ped is deleted, the player is unparked, and ViceHook.log gets "CHANGE_PLAYER_PED returned … and the player ped did not
change". If the own character no longer exists, Back says "Your own character is gone: load a save".

ViceMenu's self-test has two checks for it: it gets the player out of a vehicle, changes to
`a_f_m_aa_corporate_formal_mixed_high_00`, then goes back and checks the model's ped is gone.

## In game

Run on 2026-12-12 (ViceHook 0.9.0) under VIctory and larp, screen locked, on test saves. Logs and pictures:
`H:\GTA6\save-backups\tests-20261212\vh090-final`.

- The switch is immediate: `PLAYER_PED_ID()` is the new ped as soon as `CHANGE_PLAYER_PED` returns. Under VIctory the
  own character was `player_story000_00` (`0x6B13B6B43F959856`), under larp the other lead (`0xFBF1DAE41545B75D`):
  both went to `a_f_m_aa_corporate_formal_mixed_high_00` (`0x05FE32FB3876D61D`) and back, the own character parked
  meanwhile and the model's ped deleted after.
- Dying as the model: "Wasted", a fade, then a respawn by the water still as the model. The player ped is the same
  handle, dead for about 8 s and alive again by 10 s. The parked own character stays where it was. Back to my own
  character then works as usual.
- While changed, `VI_GET_PLAYER_CHARACTER_HASH(GET_PLAYER_INDEX())` reads 0: the game no longer sees a story lead.

Edge cases, run on 2026-12-12 under VIctory on copies of the "Recalibration" autosave (Jason, Tourist Trap on offer),
with ViceMenu.selftest's `edge` mode. Logs and pictures: `H:\GTA6\save-backups\tests-20261212\vh091-edge`.

- A mission start while changed: `flow pass 0xC86B8CD3` (Tourist Trap) made Home Sweet Home start by itself, as in
  normal play. Within 20 s the game switched the player from the model to Lucia with its own `CHANGE_PLAYER_PED`
  (character `0xD058819F`), and put Jason where it puts an off-duty lead: hidden, at (4000, 4000, 2500). The mission
  went on normally. The model's ped stayed in the world until Back to my own character, which then said "You are already
  your own character", deleted that ped and left Jason to the game.
- A save while changed: this save's game autosaves in free roam about a minute after a load. One came while the player
  was the model (character hash 0). Loaded again, that save put the player in **Lucia** (her model, at another spot),
  with Jason as the other lead, although the save before it had Jason. The story itself loaded fine. So a save made as a
  model may load another lead; the page says so. 0.9.1 holds that autosave: see "Saves while changed".
- `_QUEUE_SAVEGAME_OPERATION 0` (the story autosave) reported done within a second each time, but no new save version
  came of it while a mission started 17 s later (missions hold autosaves); the version that did come was the game's own.
- No cutscene was seen. Story cutscenes are anim scenes in this build, with no native to start one, so none was forced.
- Change model refuses while the player sits in a vehicle. `CLEAR_PED_TASKS_IMMEDIATELY` did not take a seated player
  out; `SET_ENTITY_COORDS` did.

## Saves while changed

A save made while the player is a model has no lead in it. Two fields name the lead in a story save: key `$0x4e97df33`
of the PlayerPed block (`e528fe31`) and key `$0x72f469e2` of the ScriptInitialSpawn block (`ec2a7ce9`). They hold the
lead's character hash (Jason `0x072B3FF4`, Lucia `0xD058819F`), and 0 in a save captured while the player was a model.
Loaded, such a save picks a lead itself: Lucia, in the one tried (above). So since 0.9.1 ViceMenu keeps the game's saves
waiting while the player is a model.

How the game saves, found offline from the exe and the script programs:

| Save | Started by | What it does | Held |
|---|---|---|---|
| Free-roam autosave | the autosave manager in program `shared` calls `_0xC558FB942845F764` (handler `0x4461180`, its only call site); free roam asks for one every 5 minutes or 500 m, with a 60 s cooldown and a retry every 2 s while blocked | queues the job at `*0x78B2680` (worker `0x28B80B0`), which captures the game some frames later and writes slot 15, "SARC0015", labelled "(Autosave) <mission>" | yes |
| `_QUEUE_SAVEGAME_OPERATION` ops 0 and 1 | story scripts | fills a save buffer in memory (worker `0x289F070`); no path from it reaches the file writer, so no SARC file comes of it | yes |
| Pause-menu save | the `saveload_menu` screen (handler `0x23519E0`, events "save" and "pause_save") through `0x28BBCF0`, its only caller | the job at `0x78CB768` (worker `0x2899EB0`) captures when the screen opens and writes the slot picked | no |

- The autosave script ignores the native's result and stamps its timer either way, so an autosave refused or answered
  without being made is lost until the next one. That is why a held autosave is made by ViceHook once the hold ends.
- The 0.9.1 guard's first build held only `_QUEUE_SAVEGAME_OPERATION`. On 2026-12-12 the autosave went through it while
  the player was a model, and that save (SARC0015 v108) had 0 in both lead fields. That run led to the table above.

How the guard works (`src/trace.cpp`; `menu/menu.cpp`, `guardSaves` and `changeModel`):

1. `holdGameSaves(ms)` hooks both natives' handlers the first time, with the detour the native tracer uses. While a hold
   is on, a game script's call is answered "done" and remembered (bit 2 for the autosave, bits 0 and 1 for the ops).
   Plugin calls are not held.
2. ViceMenu renews the hold each frame while the own character is parked. When a save waits and the player is on foot
   and no save is being written, it goes Back and says "The game is saving: you are your own character again".
3. When the hold ends, ViceHook makes each waiting save at the end of the tick, the autosave with no arguments as the
   script calls it. One the game refuses is tried each tick and dropped after 10 s. If the game switches the player
   itself while an autosave waits (a mission start, a load), ViceMenu drops that autosave (`dropHeldSaves(4)`) rather
   than make it then; ops 0 and 1 still go, and free roam asks again within 5 minutes.
4. Change model refuses while the game is saving: `autosaveRunning()` reads the autosave job's busy flag (engine pattern
   `autosave_job`, the check at `0x28BB4E0`), and an op 0 or 1 in progress counts too. It checks again just before the
   switch: a save that a game script on another thread queued just as the hold went on only shows in the job's state
   some frames later, and `spawnPed` waits frames.
5. ViceMenu holds only from a change until the player is back. Idle, it leaves the hold alone, so a plugin can use
   `holdGameSaves` itself (it has one holder).

Not covered: the pause-menu save (what its screen does when a save is refused is not known, so it is not held; go back
before saving there), and `CHANGE_PLAYER_PED` called by a mod itself. A held autosave is also let go while the player
is still a model when Back finds the own character gone ("Your own character is gone: load a save"), and nothing is
held when neither native could be hooked (ViceHook.log says so).

In game, 2026-12-13, under VIctory, on a copy of "(Autosave) What's in the Bag?" (Lucia), with `guard` in
ViceMenu.selftest. Logs, the save and a picture: `H:\GTA6\save-backups\tests-20261212\vh091-guard`.

- The autosave came 50 s after the change and waited (bits `0x4`). ViceMenu went back to Lucia, and the autosave was
  made 0.1 s later.
- SARC0015 v107 was written about a second after that, with Lucia in both lead fields (`3495461279` and
  `-799506017`, `0xD058819F` either way).

## The ped list

The spawn list's peds come from vicerpf's name list (`tools/spawnlist.py`, `PED_GROUPS`). They include the two leads,
`player_story000_00` (`0x6B13B6B43F959856`) and `player_story000_01` (`0xFBF1DAE41545B75D`)
(`menu/spawnlist.h:15303-15304`, group "Leads"), and 1,030 other peds in six groups (ambient, service, gangs, story
characters).

## How it was found

Offline, from the exe and the decompiled script programs, with throwaway tools in the research scratch folder (not in
this repo). The first version of this page (2026-12-11) picked `SET_PLAYER_MODEL` and left open what reads its queue;
the scans above answered that.

## Open questions

1. What `CHANGE_PLAYER_PED`'s first two bools mean.
2. Which lead a save made as a model loads as when the own character is Lucia (Jason's case loaded as Lucia; since 0.9.1
   a save is made as a model only from the pause menu, or in the cases under "Not covered" above), and what a cutscene
   does with a changed player. (Death, a mission start and a save are answered under "In game".)
3. Whether the parked character survives the player going far away from it.
