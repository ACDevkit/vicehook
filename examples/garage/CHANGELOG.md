# Changelog

## 1.2.0

- "Keep my last car" and the favourite's hotkey are on Garage's settings page (ViceMenu > Lua mods > Garage:
  settings), made with ViceHook 0.12.0's `vh.settings`. The hotkey can be picked there now: F11, F12, NUMPAD0, HOME
  or END. A new one works after Reload Lua mods. The values in garage.txt carry over.
- Needs ViceHook 0.12.0.

## 1.1.0 (2026-12-11)

- Saves the whole car: every part it has, read from the game (ViceHook 0.9.0's `vh.vehicle_parts`). That covers the
  paint and tint, rims, neon, body parts and trim, and the parts from the game's shops, not only those set through
  ViceMenu. A spawned copy is made exactly that car: the model's own parts it didn't have come off.
- Parts this game doesn't know are left off, with a message.
- F11 spawns the favourite. F9 was larp's and VIctory's key. A 1.0.0 file's F9 becomes F11.
- "Keep my last car":
  - comes back once you are near it and the world around you has loaded, not 5 s after the start, so it doesn't
    fall through ground that isn't there yet; started far away, it waits for you;
  - is watched for 10 s after it comes back, and put back and held if it falls through a floor;
  - comes back once per game start. "Reload Lua mods" brought a second copy.
- Save file format 3: `=` marks a whole-car part list; `restored=` keeps the game run. Formats 1 and 2 are read.
- Tested in game under VIctory and larp (ViceMenu's self-test drives Garage's own menu items).

## 1.0.0 (2026-12-11)

- Save the vehicle you are in under a name: its model and the parts set on it through ViceMenu (Looks, which include
  the paint colours and rims, and Performance parts) or Garage. No limit on how many.
- The Garage page lists them; each one can be spawned, renamed, made the favourite or deleted.
- F9 spawns the favourite.
- "Keep my last car": the vehicle you last got out of comes back where you left it when the game starts again.
- A vehicle whose model is not in this game is skipped with a message and stays in the garage.
- Save file format 2, with a version line; format 1 files (name and model only) are read too. A file from a newer
  Garage is read and never written over. Lines it does not understand are kept.
