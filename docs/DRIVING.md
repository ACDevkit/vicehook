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
| 0 | 0x1 | 264 | **the car waits behind a car in its way, then goes round it** (same as 0x4 in our runs) | checked in game |
| 1 | 0x2 | 236 | **the car stops for a ped in its way**; without it, it drives on and hits the ped | checked in game |
| 2 | 0x4 | 222 | **the car waits behind a car in its way, then goes round it** (same as 0x1 in our runs) | checked in game |
| 3 | 0x8 | 2 | | from the game's scripts |
| 4 | 0x10 | 90 | | from the game's scripts |
| 5 | 0x20 | 19 | | from the game's scripts |
| 7 | 0x80 | 185 | in most everyday styles; no car stopped at a light in our drives, with it or without | from the game's scripts, no clear effect in game |
| 8 | 0x100 | 8 | | from the game's scripts |
| 9 | 0x200 | 22 | | from the game's scripts |
| 10 | 0x400 | 1 | **the car backs up to its target** | checked in game |
| 11 | 0x800 | 15 | | from the game's scripts |
| 12 | 0x1000 | 14 | | from the game's scripts |
| 13 | 0x2000 | 5 | | from the game's scripts |
| 14 | 0x4000 | 266 | a lower top speed in a 40 m/s wander (13.1 to 13.6 m/s against 15.6 to 16.6, three runs) | checked in game, effect unknown |
| 15 | 0x8000 | 22 | | from the game's scripts |
| 16 | 0x10000 | 15 | | from the game's scripts |
| 17 | 0x20000 | 17 | | from the game's scripts |
| 19 | 0x80000 | 13 | | from the game's scripts |
| 20 | 0x100000 | 280 | in most styles; GTA V doesn't have it; our runs of it weren't at the same speed, so no reading | from the game's scripts |
| 23 | 0x800000 | 6 | | from the game's scripts |
| 25 | 0x2000000 | 2 | | from the game's scripts |
| 26 | 0x4000000 | 0 | **with no route set, a drive to a point doesn't move the car at all** | checked in game |
| 28 | 0x10000000 | 1 | | from the game's scripts |
| 30 | 0x40000000 | 1 | | from the game's scripts |

Bits 6, 18, 21, 22, 24, 27, 29 and 31 aren't in any style the scripts pass.

### What the drive part saw

A banshee with a ped driver, on a road near (-2328, -5819), under larp, on 2026-12-18 and 2026-12-19.

- **0x104087, wander at 15 m/s:** the car drove off: 20.9 to 31.1 m in 8 s, top speed 6.7 to 9.6 m/s.
- **0x400, drive to a point 40 m up the road at 6 m/s:** with it, the car backed up. Its forward speed went down to
  -5.9 m/s and it covered 6.5 m. Without it the car drove forwards at up to 6.8 m/s and covered 30.8 m.
- **0x4000, wander at 40 m/s for 10 s:** with it, top speed 13.1 to 13.6 m/s; without it (0x100083), 15.6 to
  16.6 m/s. Both covered about 100 m. Its meaning is still open.
- **0x100000:** 0x104083 against 0x4083 in a wander. The runs weren't at the same speed, so there's no reading.
- **0x4000000, drive to a point 170 m away, off the road:** with it, the car didn't move (0.0 to 0.2 m in 15 s, five
  runs). Without it (0x104087) the car drove 102 to 121 m. We didn't set a GPS route first.
- **0x1 and 0x4, a car with a driver held still 30 m ahead, drive to the road 70 m ahead at 10 m/s:** with 0x1 the car
  stood still 9.2 s, then went round it, 4.9 m to the side. With 0x4: 9.0 s, then 5.4 m to the side. With no flags it
  didn't stop (0.0 s) and swerved 16.2 m to get past. None of them touched it.
- **0x2, a ped standing in the road 30 m ahead, same drive:** with it the car stood still 9.2 s and stopped 5.0 m
  short, never passing. Without it the car didn't stop and hit the ped.
- **0x80:** two traffic lights near the road (-2397, -5867 and -2191, -5767), found by the game's own
  `IS_VEHICLE_STOPPED_AT_TRAFFIC_LIGHTS` during wanders. In the 14 drives through them we logged, with and without 0x80 in turn,
  no car was ever stopped at a light, so there's no reading.

Give drive tasks a target on the road, such as the nearest road node. In one run, targets a little off the road left
the car almost still, even without 0x4000000.

Headings are radians. The road heading `GET_CLOSEST_VEHICLE_NODE_WITH_HEADING` gives is radians too.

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
speed 15 and height 40, with both new vectors at 0. After 20 s it had 6.7 m left to go and was 43.7 m above the
ground.

`TASK_PLANE_MISSION` takes 19 cells: the same start as the heli, heights 30 to 100 in the scripts, then two vectors.
**Mission 4 flies to the position (checked in game).** A duster started 150 m up at 40 m/s, told to fly to a point
1,500 m ahead at speed 40, radius 50 and height 100. After 20 s it had 711 m left and was 114 m above the ground.

`TASK_BOAT_MISSION` takes 15 cells: `(skipper, boat, targetVehicle, targetPed, position, missionType, speed,
style, radius, flags, vector)`. The last vector isn't in GTA V, and natives.h leaves it out. Call the native by hash
with it. The scripts pass mission 4, radius 20.0 and flags 0x7 (also 0x3F and 0x83F).

**Mission 4 takes the boat to the position (checked in game).** A dinghy with a skipper, 150 m from a point on open
water, given mission 4 at speed 10, style 0x104087, radius 20, flags 0x7 and the last vector at 0: after 10 s it had
78 m left, and after 20 s 3 m. Flags 0 did the same. Without the last vector the boat barely moved (3.9 m in 40 s).

A boat far from the player doesn't move at all, even when pushed. Our runs held the player 25 m above it.

From the game's scripts only:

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

`tests/vhtest.cpp`, part `drive`. It moves the player to the road, spawns the car, the heli, the plane and the boat, and checks each step
by reading the game's state. It doesn't use pictures. Run it with `live.ps1 run -Part drive`.
