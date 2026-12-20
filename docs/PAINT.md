# Paint

How to colour a car from a plugin or a Lua mod: the nearest colour the game has, and a colour of your own.

The game has no custom RGB. A car's paint is a part (a 32-bit id), and each paint part stands for one colour of the game's
palette. A write into the game's memory does not change it: the colour that reaches the screen is not read from any copy
of it that ViceHook can see (W22, six runs, 2026-12-19). So a plugin has two ways to a colour.

## The nearest colour the game has

`paintNearest(slot, rgb, &part, &colour, &distance)` finds the paint part nearest to an RGB, and
`vehiclePaintNearest(car, slot, rgb, &part, &colour, &distance)` also puts it on a car.

```cpp
uint32_t part, colour;
float distance;
if (vehiclePaintNearest(car, 1, 0x00B020, &part, &colour, &distance))
    vhLog("painted %08X, colour %06X, %.1f off", part, colour, distance);
```

In Lua, the same:

```lua
local part, colour, distance = vh.vehicle_paint_nearest(car, 1, "#00b020")
```

- `slot` is 1 to 5, for Paint 1 to Paint 5 as ViceMenu's Looks names them. Slot 1 colours the body. What the other slots
  colour is not named yet.
- `rgb` is `0xRRGGBB` (Lua: a number, or a string `"#rrggbb"`).
- Slots 1 to 3 have 250 colours each, slot 4 has 59 and slot 5 has 21 (build 1.0.2.1).
- `distance` is CIE76 delta E: 0 is the same colour, about 2 is the least an eye tells apart, 100 is black against white.
  A bright green like `0x00FF00` comes back as the nearest green the game has, with a distance of some 40.
- `paintNearest` touches no car and works from any thread. `vehiclePaintNearest` is for a script thread.

## A colour of your own (an exact RGB, fixed from the next start)

A palette entry is data in the game's files, so a mod can change one with vicerpf's mod loader. The colour is read when the
game starts, so the change shows at the next start and stays for the run. It is not a colour you can change while playing.

Worked example: make ViceMenu's Paint 1 "Pink" (#b31b37) pure green.

1. Convert the palette to text. In the game folder, with vicerpf 0.8.0 or newer:

   ```
   vicerpf convert "packs.rpf/packs/base/data/vehicles/vehicle_metadata.rpf/_common/albedopalettes.zmt" -o mymod
   ```

   Keep the folders it makes (`mymod/packs.rpf/packs/base/data/vehicles/vehicle_metadata.rpf/_common/`), with
   `albedopalettes.zmt.xml` in it.

2. Open that file and find the entry named `0x71CAEC60`. Its colour is `_0x5BDC13E3`, a 32-bit number in decimal with red in
   the low byte: `4281801651` is `0xFF371BB3`, which is #b31b37. Make it `4278255360` (`0xFF00FF00`, green).

   To get a number for a colour: `0xFF000000 + blue * 65536 + green * 256 + red`.

3. Write the mod's manifest and check it:

   ```
   vicerpf mod init mymod
   vicerpf mod check "<game folder>" mymod
   ```

   `mod check` says every file names an entry and goes back into it. The folder holds only the one file you changed.

4. Install it:

   ```
   vicerpf mod install "<game folder>" mymod
   ```

   A normal install rebuilds the archive the file goes into, which writes a few gigabytes. A mod that ships only
   `albedopalettes.zmt` can go as a loose file instead: `vicerpf mod pack --loose --out loose "<game folder>" mymod` writes
   `stream/albedopalettes.zmt` (200 KB), and in a mod package (docs/PACKAGE.md) it goes in `data/stream/`.

5. Start the game, put Paint 1 "Pink" on a car, and the body is green.

For your own new colour, not one that replaces Pink: copy an `<Item>` of the palette, give it a new `name` (the joaat of a
name of yours), set `n` on the array to one more, and put your colour in it. A paint part that uses it needs a paint
preset and a part that name it (copy the chain from `paint1_premix.zmt`: a part, its group, the albedo record that names
the palette entry). That is more work than the example, and not written up yet.

## Limits

- The offline steps above are checked: `vicerpf mod check` passes and `mod pack` writes the new colour once. Putting the
  mod in the game and looking at the car has not been done yet (2026-12-19), so treat step 5 as the thing to confirm.
- A colour changed at run time (a slider, a colour wheel) needs the renderer's side: the palette is uploaded to the GPU
  when the game loads. That is W22 in the roadmap and is not done.
- ViceHook carries its own table of the game's paint parts for `paintNearest` (build 1.0.2.1). A new game build needs it made
  again (`tools/gen_paintcolours.py`).
