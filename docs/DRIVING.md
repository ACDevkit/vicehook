# Driving styles and pilot tasks

This page lists the driving-style flags and pilot task arguments for GTA VI 1.0.2.1. Each one is marked:

- **checked in game**: ViceHookTest's `drive` part ran it on a live game and read the result back from the game.
- **from the game's scripts**: the game's own scripts pass it, but we haven't seen what it does.

The scripts were read offline: 1,796 calls to the drive and pilot task natives across the game's scripts.

## Driving styles

A driving style is the int (typed `Hash` in natives.h) that `TASK_VEHICLE_DRIVE_WANDER`,
`TASK_VEHICLE_DRIVE_TO_COORD`, `TASK_VEHICLE_DRIVE_TO_DESTINATION`, `SET_DRIVE_TASK_DRIVING_STYLE` and the other
drive tasks take. It's a set of bits.

The scripts' most common styles for a wander are 0x104087 (73 calls), 0x104083 (60), 0x104017 (26), 0x4000 (23) and
0x104085 (19). If you just want a car to drive around like the game's own traffic, use **0x104087**.

| Bit | Value | Calls in the scripts | What we know | Status |
|---|---|---|---|---|
| 0 | 0x1 | 264 | in most everyday styles | from the game's scripts |
| 1 | 0x2 | 236 | in most everyday styles | from the game's scripts |
| 2 | 0x4 | 222 | in most everyday styles | from the game's scripts |
| 3 | 0x8 | 2 | | from the game's scripts |
| 4 | 0x10 | 90 | | from the game's scripts |
| 5 | 0x20 | 19 | | from the game's scripts |
| 7 | 0x80 | 185 | in most everyday styles | from the game's scripts |
| 8 | 0x100 | 8 | | from the game's scripts |
| 9 | 0x200 | 22 | | from the game's scripts |
| 10 | 0x400 | 1 | **the car drives backwards** | checked in game |
| 11 | 0x800 | 15 | | from the game's scripts |
| 12 | 0x1000 | 14 | | from the game's scripts |
| 13 | 0x2000 | 5 | | from the game's scripts |
| 14 | 0x4000 | 266 | no clear change in a 10 s wander | checked in game, effect unknown |
| 15 | 0x8000 | 22 | | from the game's scripts |
| 16 | 0x10000 | 15 | | from the game's scripts |
| 17 | 0x20000 | 17 | | from the game's scripts |
| 19 | 0x80000 | 13 | | from the game's scripts |
| 20 | 0x100000 | 280 | in most styles; GTA V doesn't have it; no clear change in a short wander | checked in game, effect unknown |
| 23 | 0x800000 | 6 | | from the game's scripts |
| 25 | 0x2000000 | 2 | | from the game's scripts |
| 28 | 0x10000000 | 1 | | from the game's scripts |
| 30 | 0x40000000 | 1 | | from the game's scripts |

Bits 6, 18, 21, 22, 24, 26, 27, 29 and 31 aren't in any style the scripts pass.

### What the drive part saw

A banshee with a ped driver, on a road near (-2328, -5819). All of these passed on 2026-12-18 under larp:

- **0x104087, wander at 15 m/s:** the car drove off: 22.6 m in 8 s, top speed 7.0 m/s.
- **0x400, drive to a point 40 m ahead at 6 m/s:** the car went backwards. Its forward speed went down to -4.4 m/s.
  Without 0x400 the same task drove forwards at up to 6.5 m/s and covered 35 m.
- **0x4000, wander at 40 m/s for 10 s:** with it, top speed 12.8 m/s and 99.9 m covered; without it (0x100083),
  15.1 m/s and 101.9 m. That's no clear difference, so its meaning is still open.
- **0x100000, wander at 15 m/s:** 0x104083 covered 99.9 m at up to 12.8 m/s; 0x4083 covered 73.1 m at up to 12.2
  m/s. Also no clear difference on an empty road.

## Pilot tasks

`TASK_HELI_MISSION` takes 21 cells:

```
TASK_HELI_MISSION(pilot, heli, targetVehicle, targetPed, position,
                  missionType, speed, radius, heading, height, float, flags,
                  vector, vector)
```

The last two vectors aren't in GTA V. The scripts pass heights from 10 to 100. The float after the height is
usually -1.0. The flags are 0, 0x20000, 0x1000 or 0x8001.

**Mission 4 flies to the position (checked in game).** A maverick 50 m up, told to fly to a point 200 m ahead at
speed 15 and height 40, with both new vectors at 0. After 20 s it was 66.7 m above the ground with 12.9 m left to go.

From the game's scripts only:

- `TASK_PLANE_MISSION` (19 cells): the same start, heights 30 to 100, then two vectors.
- `TASK_BOAT_MISSION` (15 cells): the last argument is a flags int, most often 0x7, also 0x3F and 0x83F.
- `TASK_PLANE_TAXI`: the last float is 0.2 or 0.3.
- `TASK_VEHICLE_TEMP_ACTION`: the actions the scripts use most are 0x21, 0x18, 0x22 and 0x20.

## From Lua

```lua
local car = vh.spawn_vehicle(vh.find_model("banshee"), at, 0)
local driver = vh.spawn_ped(pedKey, at, 0)
vh.native("PED::SET_PED_INTO_VEHICLE", driver, car, -1)
vh.native("TASK::TASK_VEHICLE_DRIVE_WANDER", driver, car, 15.0, 0x104087, false)
```

## Checking it yourself

`tests/vhtest.cpp`, part `drive`. It moves the player to the road, spawns the car and the heli, and checks each step
by reading the game's state. It doesn't use pictures. Run it with `live.ps1 run -Part drive`.
