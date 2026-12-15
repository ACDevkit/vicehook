# Garage (examples/garage): which natives it uses, and what it saves

Garage is the example Lua mod. It uses only the public Lua API (docs/lua-api.md) and natives that are in
`sdk/inc/natives.h` (NATIVES). This note lists each native it calls, with its line in natives.h and how well it was
checked, and what it saves.

Garage 1.0.0 (2026-12-11, first version of this note) could save only the parts set through ViceMenu: no native reads
a part back. Garage 1.1.0 saves the whole car, through ViceHook 0.9.0's part list (docs/research/vehicle-parts.md:
read from the vehicle's part component, found through the add-a-part native's code). Tested in game under VIctory and
larp the same day: ViceMenu's self-test drives Garage's menu items (logs and pictures in
`H:\GTA6\save-backups\tests-20261211\vh090-garage`).

## Natives and API functions Garage uses

| What for | Native / API | natives.h | Confidence there |
|---|---|---|---|
| The player | `PLAYER::PLAYER_PED_ID` | 4902 | verified-medium |
| The vehicle the player is in (saving; noticing they got out) | `PED::GET_VEHICLE_PED_IS_USING` | 3505 | corroborated; ViceMenu uses it for every vehicle feature since 0.2 |
| Where the vehicle was left | `ENTITY::GET_ENTITY_COORDS` | 990 | verified-medium |
| Which way it faced | `ENTITY::GET_ENTITY_HEADING` | 994 | corroborated (it returns radians: seen in game 2026-12-11) |
| 5 m in front of the player | `ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS` | 1036 | verified-high |
| The last car still exists | `ENTITY::DOES_ENTITY_EXIST` | 966 | corroborated |
| Put the player in the spawned car | `PED::SET_PED_INTO_VEHICLE` | 3775 | corroborated; ViceMenu's "Put me in spawned vehicles" uses it (menu.cpp:374) |
| The model | `vh.model_key`: `GET_ENTITY_MODEL`, read as a 64-bit key | 1006 | corroborated; ViceMenu's garage uses it since 0.6 |
| Spawn | `vh.spawn_vehicle`: the SDK's `spawnVehicle` | (SDK, not a native) | in game since 0.3 |
| Parts | `vh.vehicle_parts` / `vh.add_part` / `vh.remove_part`: the part list and the add/remove natives' code (`_0xF8D9720AB9633C40`, `_0xBAF45734DD937C4E`) | 13674, 12220 | unnamed; read and checked in game 2026-12-11 (docs/research/vehicle-parts.md) |
| Bring the last car back once per game run | `vh.session()` | (API) | the game process's start time |
| The world around the player has loaded | `ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY` | 1042 | in game since 0.6 (ViceMenu's waypoint teleport) |
| Put a fallen last car back and hold it | `ENTITY::SET_ENTITY_COORDS`, `SET_ENTITY_HEADING`, `FREEZE_ENTITY_POSITION` | 1150, 1158, 974 | ViceMenu uses each since 0.2; in game for this 2026-12-11 |

## What it saves, and what not

- **Saved:** every part the car has: paint and window tint (as their layers), rims, neon (as its lights), body parts
  and trim, stripes, performance parts; the factory ones, the ones from the game's shops and the ones set through
  ViceMenu. The copy is made exactly the saved car: the model's own parts it didn't have come off first
  (`vh.remove_part`), then each saved part goes on (`vh.add_part`). In game a copy matched its car part for part
  (157-165 parts), also across trims (a convertible made a hardtop).
- **Not saved:** damage, dirt and fuel (not asked for).
- **Garage 1.0.0 files:** their part lists are only the ViceMenu ones (no `=` mark); those are added to the model's own
  parts, nothing is taken off.

## Found in game (2026-12-11)

- **"Keep my last car" put down too early fell through.** Under larp a last car left on a parking deck, brought back
  when the ground around the player had loaded, fell 7.5 m to the deck below. Now it is watched for 10 s and put back
  and held 2 s if it drops more than 2 m (up to 5 times): in game it fell 3 m once, was put back, and stayed.
  Waiting for the ground under the car instead did not work: with `GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD` asked from
  just above the car, the car came back elsewhere, so the native seems to give the top surface (the roof), not the
  one under the height asked from. Not checked further.
- **A second copy on "Reload Lua mods".** Fixed with `vh.session()`: the last car comes back once per game run.
- **F9 is the layers' key** (VIctory: frame capture; larp: its performance panel). F5-F10 are all taken by one layer
  or the other. Garage uses F11 now.
- Where the larp test save puts the player (on top of a tall building), any vehicle spawned falls through the floors,
  Garage's or not. Garage can't help that.
