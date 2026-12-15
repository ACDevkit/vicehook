# Position recorder

Copy the contents of `mod` to `scripts\position-recorder` beside `ViceMenu.asi`
(ViceHook and ViceMenu 0.9.0 or newer). Reload Lua mods. The recorder stays
idle until you choose **Start recording** on the Position recorder page.

Choose **Stop and save** before reloading or quitting. The recorder also
stops after 1,800 callbacks or a read error. Each stop with samples
**replaces positions.tsv** in the mod folder. Copy any earlier recording
first. An empty run leaves the file alone. Keep this local file private.
It contains your route and Windows uptime.

## Reading the tab-separated rows

- `callback` counts [vh.on_frame](../../docs/lua-api.md) calls from 1,
  including skipped samples. Only a live player on foot with finite
  coordinates (`x`, `y`, `z` in metres) gets a row.
- `uptime_ms` comes from `vh.ticks()`, milliseconds since Windows started.
  Neither column counts simulation ticks.
- `segment` starts at 1 and changes after a skipped sample, a player ped
  change, a repeated or backwards timestamp, or a gap over 250 ms.
  The cutoff is a heuristic. Even within a segment, check for jumps
  such as teleports before comparing adjacent rows.

Distance divided by elapsed Windows time only estimates speed. Avoid
bridging segments. Positions alone cannot establish a collision.

## Offline test

From this directory run `..\..\build\Release\lua.exe test.lua` with the
repo build, or `lua test.lua` with Lua 5.4. The mock keeps writes in memory.
