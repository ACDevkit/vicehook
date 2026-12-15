# A vehicle's parts: reading them, and putting any of them on or off

Written 2026-12-11. Found in the 1.0.2.1 exe, then checked in game under VIctory and larp (ViceMenu's self-test,
Garage section). ViceHook 0.9.0 uses it: `getVehicleParts`, `addVehiclePart`, `removeVehiclePart` (sdk/inc/main.h),
and the Lua API's `vh.vehicle_parts`, `vh.add_part`, `vh.remove_part` (docs/lua-api.md).

## What a part is

Every look in this game is a part of the game's part catalogue, a 32-bit id in a slot. The paint, window tint, neon,
rims, body panels and their trim, the stripes (a livery or trim part) and performance parts are all parts. A banshee has
about 150 parts in about 130 slots, one part per slot. The save editor's `vehparts.json` lists the catalogue: 626
slots. A save stores each player car as the same list (the save editor's "look code").

Some catalogue records stand for others: a **preset**. ViceMenu's paints (each a premix of paint layers), window tints
and neon kits are presets. Adding a preset puts on the parts it stands for. The vehicle's list holds those parts, not
the preset.

## Where the list is (build 1.0.2.1)

Everything below is read out of the add-a-part native's handler at run time (src/vehparts.cpp), not written in as
addresses. tests/selftest.cpp checks that reading against the exe.

| What | 1.0.2.1 | How it is found |
|---|---|---|
| Add-a-part native `_0xF8D9720AB9633C40` (vehicle, part) | handler +0x4A7E390 | by native id |
| The natives' lock, and its lock and unlock functions | +0xAAD44E0, +0x4B40, +0x4D9DAB0 | `lea rdi` and the calls around the handler's body |
| Its body | +0x4ABE000 | the handler's call after `vmovaps [rcx], xmm0` |
| Entity to object | +0xD35050 | the body's first call |
| Object to its part component | +0x4E68150, from the object's +0x9C | `mov ecx, [rax+0x9C]`; call |
| Part add | +0x3D1E490 | the body's tail jump |
| Part catalogue (records: id at +0x20, "alone" byte at +0x19) | global +0xAB83EB8; offsets added to the base at global +0xAB83EC0 | part add's `mov rax, [rip]` and `mov r10, [rip]` |
| Apply one record | +0x3D1E560 (component, record, 0, expand) | part add's tail jump |
| The component's list | count at +0x304, record pointers at +0x308 | apply's first two loads |
| Parts waiting to go on / come off | lists at +0x288 / +0x290 ({.., u32 count +0xC, record pointers from +0x10}) | apply's loads |
| Remove-a-part native `_0xBAF45734DD937C4E` | body +0x4AA5360, remove +0x3D1E200 (component, id, 0) | by native id; the body's tail jump |

`0x5F92584040AFFA8B`, which earlier notes tried as a read-back and which answered -1, is not a parts native: its
handler sits among the GET_CURRENT_PED_WEAPON natives.

## The "alone" byte

The game's add and remove take only records whose byte at +0x19 is 1 ("alone"): presets and plain parts. The parts a
preset stands for (a paint's layers, a neon kit's lights, a trim's body panels) are 0. So:

- the add native ignores them,
- the remove native and the remove inside an add (the part already in the slot) ignore them.

`addVehiclePart` calls apply directly: a record marked alone is expanded as the native does, any other goes on as
the expansion puts it on. Before it, every record the vehicle has is marked alone for that one call, so the part in the
slot comes off. `removeVehiclePart` marks the one record for its call. Both put the bytes back at once, under the
natives' lock.

## Checked in game (2026-12-11)

VIctory and larp, logs and pictures in `H:\GTA6\save-backups\tests-20261211\vh090-garage`:

- A spawned banshee's list: 146-154 parts. Each look ViceMenu sets shows: rims and engine by their ids; paint 1,
  paint 2 and window tint as their layers (2, 2 and 7 parts), each replacing the slot's old ones; the neon kit as 4.
- A banshee of another trim (39-62 parts different) made exactly another with remove + add: same list, same look in
  the picture (body, stripes, paint).
- Garage's copy of a saved car: the same list as the saved car, 157-165 parts, from the first frame to 5 s later.

## Not known

- Whether the paint/tint presets' ids can be found again from their layers (Garage doesn't need it: it saves the
  layers).
- Neon: its lights are in the list and come back, but no picture shows the glow yet.
