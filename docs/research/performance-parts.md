# Vehicle performance parts: research notes

Status (2026-12-11): **the slots exist.** ViceMenu 0.8.0 has a Vehicle → Performance parts page for them. What each part
does in game has not been tried yet.

## How the Looks slots were found

The Looks page (paint, window tint, neon, wheels, rims) uses the game's vehicle part catalogue, as the save editor
decoded it: `gta6-save-editor/vehparts.json`, built by `gta6-save-editor/schema/vehparts.py` from
`data.rpf/4709429e5ea758d5`. That file maps a **slot hash** to its part ids. A slot hash is `joaat` of the slot's name,
for example rims is `joaat("rims")` = `5fbd8e4d` (`tools/spawnlist.py` line 80, `LOOKS`). A part is put on with
`_0xF8D9720AB9633C40(vehicle, part id)`, and adding one replaces the slot's current part.

## The same check for performance parts

`joaat` of each candidate name, looked up in `vehparts.json` `slots` (the file is one line: `vehparts.json:1`):

| Name | joaat | Slot in the catalogue | Parts | Name evidence |
|---|---|---|---|---|
| engine | `1324c9da` | yes | 44 | `schema/vehparts.py:16` lists `engine` among the names confirmed against the catalogue |
| transmission | `03bc4fb4` | yes | 3 | `schema/vehparts.py:16` (`transmission`) |
| brakes | `3a25339a` | yes | 8 | joaat of the plain word hits a slot (a chance hit among 626 slots is about 1 in 7 million) |
| suspension | `e6de018f` | yes | 60 | the same |
| exhaust | `80116e55` | yes | 7 | the same (not offered: in GTA V it is a visual part) |
| turbo, armour, armor, nitrous, nos, gearbox, engine_upgrade, brakediscs | - | no | - | - |

So engine, transmission, brakes and suspension are slots in the same catalogue as the Looks slots. `tools/perflist.py`
writes them to `menu/perflist.h` (`kPerf`, line 9) in catalogue order.

## What is still unknown

- **What a part does.** No label for these part ids has been found (the catalogue stores a label hash per part, and no
  name for these hashes is known). 44 engine and 60 suspension parts are more than a handful of upgrade levels. Some
  may be per-model visual parts (the engine bay mesh), as `ganado_intakes_hrmu_filter_06` in `schema/vehparts.py`
  suggests. The page shows the parts by number for that reason.
- **Whether a part fits every vehicle.** Rims and paint from the same catalogue went on other models in game. Engine and
  suspension parts have not been tried.
- **Read-back.** The page shows the last part set through it, not the vehicle's own. `0x5F92584040AFFA8B` (answered -1)
  is not a parts native. The vehicle's own parts can be read since ViceHook 0.9.0 (docs/research/vehicle-parts.md);
  the page doesn't use that yet.

## Trying it in game

In a vehicle: Vehicle → Performance parts, step through Engine 1..44 and drive between steps. The in-game self-test
(`ViceMenu.selftest`) adds engine part 2 and logs it ("performance part added without a fault"). It passed under VIctory and larp on 2026-12-11: the part went on with no fault. What it changed in the car was not
looked at.
