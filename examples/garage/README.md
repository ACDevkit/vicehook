# Garage

A Lua mod for ViceMenu (ViceHook 0.9.0 or newer, GTA VI) that keeps your vehicles.

## Features

- **Save the vehicle you are in** under a name you type: its model and every part it has.
  - That is the whole car: its paint and window tint, rims, neon, body parts and trim (a hardtop or a convertible,
    stripes), and its performance parts. Factory parts, parts from the game's shops and parts set through ViceMenu
    are all saved.
  - There is no limit on how many vehicles you save.
- **The Garage page** (ViceMenu > Lua mods > Garage) lists them. Pick one to:
  - **Spawn** it in front of you, exactly as you saved it, with you in it;
  - **Rename** it;
  - make it the **Favourite**;
  - **Delete** it.
- **F11** spawns the favourite (marked `*`). F1 to F3 and F5 to F10 are the layers' own keys (VIctory, larp, VODKA).
- **Keep my last car:** with this on, the vehicle you last got out of comes back where you left it, facing the same
  way, when the game starts again.
  - It comes once you are within 80 m of it and the world around you has loaded. If you start far away, it waits
    there for you.
  - For 10 seconds after it comes back, it is watched: if it falls through a floor that hadn't loaded yet (a parking
    deck), it is put back and held still for 2 seconds, up to 5 times.
  - Once per game start: "Reload Lua mods" doesn't bring a second copy.
- **Missing models:** a saved vehicle whose model is not in this game is skipped, with a message. It stays in the
  garage, and in the file.

### What it can't save

- Damage, dirt and fuel.
- Vehicles saved by Garage 1.0.0 have only the parts set through ViceMenu. Spawned, they get those on top of the
  model's own; saving them again from the game saves the whole car.

ViceHook's `docs/research/vehicle-parts.md` explains how the parts are read and put back.

## Install

1. Install ViceHook 0.9.0 or newer, with its installer.
2. Run ViceHook's installer with this zip: `install.bat -Mod garage-1.1.0.zip`. It puts the mod in
   `scripts\garage\`, beside `ViceMenu.asi`, in every mods folder it finds.
   - Or unzip it into the mods folder yourself. The zip already has the `scripts\garage\` folders.
3. Start the game, or, if it is running, pick **ViceMenu > Lua mods > Reload Lua mods**.

Updating works the same way. Your garage is kept.

## Save file

`scripts\garage\garage.txt`, one line per item:

```
version=3
keep_last=1
hotkey=F11
restored=<game run>
last=<model> <x> <y> <z> <heading> <parts>
car=<model> <favourite 0/1> <parts> <name>
```

- **The fields:**
  - `model` is the 64-bit model key in hex; `heading` is in radians.
  - `parts` is a comma-separated list of part ids, or `-` for none. A `=` in front marks the whole car's list; the
    spawned copy is made exactly that. Without it (Garage 1.0.0), the parts are added to the model's own.
  - `restored` is the game run the last car last came back in.
- **Changing the hotkey:** set `hotkey=` to a key name as in ViceMenu.ini (F11, NUMPAD7, K...). Garage 1.0.0's F9
  becomes F11.
- **Versions:**
  - Formats 1 (`car=<model> <name>`) and 2 (Garage 1.0.0) are read too.
  - A file from a newer Garage is read but never written over.
  - Lines Garage doesn't understand are kept as they are.

## Develop

`lua tools/test.lua` runs the tests offline against `tools/fake-game.lua`, and
`powershell -File tools\package.ps1` makes the zip. See ViceHook's `template-lua/README.md`.

MIT licence (LICENSE).
