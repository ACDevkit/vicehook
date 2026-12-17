# Garage

A Lua mod for ViceMenu (ViceHook 0.9.0 or newer, GTA VI) that keeps your vehicles.

## What it does

You save the vehicle you're in under a name you type. It saves the model and every part the vehicle has. That's the
whole car: its paint and window tint, rims, neon, body parts and trim (a hardtop or a convertible, stripes), and its
performance parts. Factory parts, parts from the game's shops and parts set through ViceMenu all get saved. There's
no limit on how many vehicles you save.

The Garage page (ViceMenu > Lua mods > Garage) lists them. Pick one to spawn it in front of you, with you in it. It
comes back exactly as you saved it. You can also rename it, make it the favourite, or delete it.

F11 spawns the favourite (it's marked with `*`). F1 to F3 and F5 to F10 are the layers' own keys (VIctory, larp,
VODKA). Garage's settings page (ViceMenu > Lua mods > Garage: settings) has the other keys you can pick.

Turn on "Keep my last car" on the settings page and the vehicle you last got out of comes back when the game starts again. It's where
you left it, facing the same way.

- It comes back once you're within 80 m of it and the world around you has loaded. If you start far away, it waits
  there for you.
- It's watched for 10 seconds after it comes back. It can fall through a floor that hadn't loaded yet, like a
  parking deck. Then it gets put back and held still for 2 seconds, up to 5 times.
- It only happens once per game start, so "Reload Lua mods" doesn't bring a second copy.

If a saved vehicle's model isn't in this game, it's skipped with a message. It stays in the garage and in the file.

### What it can't save

- Damage, dirt and fuel.
- Vehicles saved by Garage 1.0.0 only have the parts set through ViceMenu. When you spawn one, it gets those on top
  of the model's own parts. Saving it again from the game saves the whole car.

ViceHook's `docs/research/vehicle-parts.md` explains how the parts are read and put back.

## Install

1. Install ViceHook 0.9.0 or newer, with its installer.
2. Run ViceHook's installer with this zip: `install.bat -Mod garage-1.1.0.zip`. It puts the mod in
   `scripts\garage\`, next to `ViceMenu.asi`, in every mods folder it finds. You can also unzip it into the mods
   folder yourself. The zip already has the `scripts\garage\` folders.
3. Start the game. If it's already running, pick ViceMenu > Lua mods > Reload Lua mods.

Updating works the same way, and your garage is kept.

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

- `model` is the 64-bit model key in hex, and `heading` is in radians.
- `parts` is a comma-separated list of part ids, or `-` for none. A `=` in front marks the list as the whole car's.
  The spawned copy is then made to match it exactly. Without the `=` (Garage 1.0.0), the parts are added to the
  model's own.
- `restored` is the game run the last car last came back in.

To change the hotkey, set `hotkey=` to a key name like the ones in ViceMenu.ini (F11, NUMPAD7, K...). Garage 1.0.0's
F9 becomes F11.

Formats 1 (`car=<model> <name>`) and 2 (Garage 1.0.0) are read too. A file from a newer Garage is read but never
written over. Lines Garage doesn't understand are kept as they are.

## Develop

`lua tools/test.lua` runs the tests offline against `tools/fake-game.lua`, and `powershell -File tools\package.ps1`
makes the zip. See ViceHook's `template-lua/README.md`.

MIT licence (LICENSE).
