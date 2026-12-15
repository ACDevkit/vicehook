# Money, vehicle looks, run speed and jumping: research notes

Status (2026-12-10): ViceHook 0.5.0 uses sections 1 and 2. Under VIctory, `addStoryCash()` / the console's `cash`
runs the same cheat body (from any heap object of the cheat menu type, 0xC3607FD5:T829): carried cash $146 -> $20,000.
The Looks page adds recipes directly: the paint changed on each add, with no remove needed, and
`0x5F92584040AFFA8B(vehicle, slot)` answered -1 for every slot tried. (2026-12-11: that is not a parts native. A
vehicle's parts are read from its part component since ViceHook 0.9.0: docs/research/vehicle-parts.md.)

Original status (2026-12-08): **notes only, no code.** Money now works in VI Menu, under larp (section 1). The README now lists them as features: money, vehicle
colours, fast run and super jump. These are findings from
[VI Menu](https://github.com/Geckomacabre/VIMenu), which runs on the [larp](https://git.larpcity.xyz/larpcity/larp)
layer. They're offered here in case they save you some digging.

**Nothing here was tried under VIctory or ViceHook.** "In game" below always means larp. The rest
comes from the decompiled scripts and from reading the handlers. The game build looks the same as yours:
our handler addresses for `VI_CREATE_PED_ASYNC` (`0x4BC8CF0`) and `VI_CREATE_OBJECT_ASYNC`
(`0x4C129C0`) match [SPAWNING.md](SPAWNING.md). So the RVAs below should hold for `1794606036`, but
please check them yourself.

## 1. Money

Story money is not a native value. It is an **inventory item**, `currency_cash`
(joaat `0x7C407083`). It sits in cash containers: pocket `0x7B78A969` and bank `0x33D93B8C`.
`SET_PED_MONEY` / `GET_PED_MONEY` deal with the cash a ped drops, not the player's balance.

### Reading the balance: works (in game, larp)

```
inv  = _INVENTORY_GET_INVENTORY_ID_FROM_PED(player_ped)                         // returned 0xC0000003
cash = _INVENTORY_GET_INVENTORY_ITEM_COUNT_WITH_ITEMID(inv, 0x7C407083, 1)      // int64; read $9, as the HUD showed
```

Both are plain natives (no task), and a plugin can call them directly. Our model was
`0x104917EF7263458D.ysc.cs` around line 12460, which reads a literal item key the same way.

### Giving cash: works by running the cheat's own code (in game, larp)

- **`VI_GIVE_ITEM_TO_PED_ASYNC` (`0xF6B90B9A3B4F8493`) gives weapons only, so it can't give cash.**
  The request check (`0x192DA80`) looks the item up with `0x81790` and gives up if the item isn't found
  there. `IS_WEAPON_VALID` goes through the same lookup (`0x4A8BA90` → `0x1D3ED50` → `0x81790`), and every
  item the scripts give this way is a weapon. In game, our call with `currency_cash` ended at once
  (task status 5, against 3 for a weapon give) and the balance stayed the same ($9 → $9). This comes from
  reading the disassembly. We haven't yet logged `IS_WEAPON_VALID(0x7C407083)` returning false.
- **Give request layout (correction of our own earlier mistake):** the scripts' 48-byte request has the
  item key at `+0x10`, a **mode** at `+0x18` (0-4, where 1 = "exactly this amount") and the **amount** at
  `+0x1C`; `shared.ysc.cs:2051250` gives 100 of an item this way. The reason is at `+0x24`
  (`0xE4DF46D5`, "default").
- **The only other candidate native** (`0x7145869C...`) moves an existing item between inventories. It
  doesn't create cash.
- **The story cheat (`playercash`, +$250,000)** adds the money with a script transaction on the live cheat
  object: `0xCB466D0841607AEC.ysc.cs` func_040FF1, around line 138553. We found no native for that step.
  **Running that body works.** Nothing global holds the cheat object, so larp waits for the engine's own
  call into one of the cheat program's (`0xC3607FD5`) LB/RB menu-tab handlers: func_0974F2 while the
  cheat entry is off, func_040ADF once it's on. Both are delegates bound to the cheat object, which is
  their first argument. When that outermost call returns, larp runs `func_040FF1(cheat, 1)` on the same
  script thread, with the program's heap 2. The plugin presses LB+RB just before asking.

  In game on 2026-12-08 the body returned true and the balance went **$9 → $20,000**. It added only
  $19,991 of the $250,000. The transaction seems capped by the free room in the carried-cash container:
  the HUD's second counter (house icon) stayed at $0. We didn't establish whether that second container
  can take cash this way.

  On our side this is a larp change: a new script call, `0xFFFFFF09`, not published yet. A ViceHook version would need the same two things: a script thread to run on, and the
  cheat object.

### Giving one weapon (ViceHook research, 2026-12-10, offline; ViceHook 0.6.0 `giveWeapon`)

- There is no plain give-weapon native. `_GIVE_WEAPON_COLLECTION_TO_PED(ped, collection, joaat("loadout"))` is
  synchronous, but its collection is a loadout name from `common.rpf/data/ai/loadouts.meta` (760 loadouts; 54 weapons
  have a loadout of their own, such as `LO_MISSION_DEFAULT_PISTOL`). The `LOADOUT_CHEAT_*` names ViceMenu has used
  for its weapon sets were found in no game file, script or the exe, so those sets may give nothing.
- The game's own weapon cheats (program 0xC3607FD5, e.g. f_17caf for the RPG) call `VI_GIVE_ITEM_TO_PED_ASYNC`
  (0xF6B90B9A3B4F8493, handler 0x4A87F20) with 10 cells: the ped (2), the 48-byte request (6), a cancel token, and
  the calling program's token for the give task type 0x8DD851918FCDCCA4 (module 0x48391B87 type #2244, imported by
  743 of 745 programs). Request: +0x10 the weapon key, +0x14 0 or a WEAPONPRESET key used instead, +0x18 mode (2 =
  the usual quantity, as every cheat; 1 = exactly the amount), +0x1C amount (-1), +0x24 reason 0xE4DF46D5
  ("Default"), +0x28 0 (1 in many script gives; probably how it is equipped), +0x2C 0 or 2. The task is the same kind
  as the create tasks: pin, wait for status 5, release; +0x20 = 0 means given.
- A weapon key is the 32-bit joaat of the uppercase `WEAPONSPEC_*` name (`WEAPONSPEC_PISTOL_SERVICE_DEFAULT` =
  0x63701876, "Duke 1922"), checked against the cheat program's literals, 236 `HAS_PED_GOT_WEAPON` sites, the story
  catalogue's 131 weapon items and the English text table `idb_weapon`, which is keyed by the same hash.
  `tools/weaponlist.py` builds ViceMenu's list from that catalogue.

## 2. Vehicle colours and looks

This build has no colour, livery, mod, extra, tint, plate or tyre-smoke setter in the vehicle natives.
Every look is a **recipe**:

| Native | Use | Script example |
|---|---|---|
| `0xF8D9720AB9633C40(vehicle, recipe_hash)` | add a recipe | `0xA59181FFDB0364A6.ysc.cs:72000` |
| `0xBAF45734DD937C4E(vehicle, recipe_hash)` | remove a recipe | `0x6F5A59B0B9E4FBBE.ysc.cs:33140` |
| `0x2A3EF9B7C56C783A(vehicle, recipe_hash)` → bool | "is it available" (?) | `shared.ysc.cs:2262475` |
| `0x49332DB0E89E355E` → bool | recipe bit set (?) | `shared.ysc.cs:5225620` |

- **Don't gate the add on `0x2A3EF9B7C56C783A`.** The scripts call the add directly: back to back, with no
  availability check, no wait and no apply step afterwards. There are 109 add sites in 26 scripts. In
  game, `0x2A3EF9B7C56C783A` answered false, so a menu that asked first never added anything.
- **Whether a direct add from a plugin shows on the car is not confirmed yet.** That is our next in-game
  test.
- **Neon:** `0x2D3301DFFC5A2B99(vehicle, bool)` is named `SUPPRESS_NEONS_ON_VEHICLE` in some lists (an
  inferred name). The scripts mostly call it next to the alarm natives
  (`0x6823303D69F9EE39.ysc.cs:241131`, `0x03A7BC8409368B54.ysc.cs:137917`), so it may not be about neons at
  all. Low confidence. The neon colour itself looks like a recipe in a "Neon" group.

### Option names (ViceHook research, 2026-12-10, offline)

ViceMenu's Looks options are the part ids of the save editor's `vehparts.json`. Their names were found offline in the
story item catalogue (`catalog_sp`), not in the vehicle part data:

- Item records (`#0622eda3.#c53812ff`, 27,114 of them) carry the vehicle part id in field `#6c42f444`; the catalogue
  section `#50b297c8` maps each item key to its labels (context `73186832` = the name), and that text key resolves in
  `american_final.rpf/idb_vehiclemod.json`.
- **Window tint: 20 of 20 named**, each part id belonging to exactly one item (category `9f74f7ac`): Front 10%  Back
  40% ... Blackout, Limo Tint, Murdered Out, then eight colours (the double spaces are in the game's strings).
- **Neon: 4 of 4** (Blue, White, Hot Pink, Green). The preset in `lightmod_neonlight_presets.zmt` points (struct
  `51aab7c1`, field +0x14) at three light parts, each a shop item "Underglow Front/Back/Side" with the same colour name.
- **Paints 4 and 5** resolve through the catalogue record's premix key (+0x30) the same way as paints 1-3 (premix ->
  layers -> albedo palettes); all five paint slots hold the same 11 colours. Options 4 (brown, #543713) and 11 (pink,
  #b31b37) have no name in any slot. Seven of the nine names are hash matches with a colour family and shade that
  agree, not whole strings: treat them as likely, not certain.
- **Wheels: no names.** Options 4-14 are not rim styles but lists of wheel bones (`wheels.zmt` struct `165ed3cd`;
  wheel_lf `c5632281`, wheel_rf `07f7a965`, wheel_lr `6512e1d6`, wheel_rr `638be088`): all four, the front pair, the
  rear pair, single wheels and the four three-wheel sets. Whether a set means wheels kept or taken off was not
  checked, so ViceMenu keeps them numbered. Options 1-3 hold values with no name. Real rims are the slot hashed
  from "rims" (`5fbd8e4d`).
- **Rims (0.6.1).** `wheels.zmt` holds 586 recipes (struct `0caef606`) whose slot field (+0x0c, member `37a6f9ef`) is
  `5fbd8e4d`; the field at +0x18 (member `7a5c560d`) splits them into about 20 unnamed groups. 475 of them are the
  part (`#6c42f444`) of a `catalog_sp` item, and that item's name text in `idb_vehiclemod` names the rim (such as
  "Davis Straight Wire Rims"; `~case_lower~s~case_end~` is a lower-case "s", as in "10s Sport Rims"). ViceMenu offers
  those 475 through the same add-a-part native as the other looks. The save editor's vehparts.json lists only 2 of
  them, so `tools/spawnlist.py` takes the rims from the names table instead.

## 3. Run speed (`SET_PED_MOVE_RATE_OVERRIDE`)

This is from reading the handler, not from a measurement. The path behind `SET_PED_MOVE_RATE_OVERRIDE`
(`0x4BE35C0`) seems to accept a rate only within **[0, 1.15]** (the float at `0x616264C`) and to drop any
other value. The game's one script call passes `0x3F933333` = 1.15.

Our earlier rate of 1.49 never applied under larp, so VI Menu now uses a sprint velocity push instead. README says
x1.25-x3 was tried in game under ViceHook. If those rates really change the speed there, either our
reading is wrong or the layers differ. Either answer would be good to know.

## 4. Jumping (`IS_PED_JUMPING`)

Under larp, `IS_PED_JUMPING` **never read true** in our 2026-12-07 test, even while the player jumped. ViceHook's super jump uses it and works under VIctory. This may
be a layer difference (worth knowing now that ViceHook also runs under larp). VI Menu falls back to
watching the jump button plus `IS_ENTITY_IN_AIR`. It then pushes `SET_ENTITY_VELOCITY` every tick for
about 300 ms, because one or two kicks were overwritten by the jump's own movement.
