# HUD example

A Lua mod that draws a small HUD in the bottom-left corner. It shows a picture from its own folder, the speed when
you're in a vehicle, and a bar for it. Page Down shows or hides it.

Copy the contents of `mod` to `scripts\hud` beside `ViceMenu.asi` (ViceHook and ViceMenu 0.12.0 or newer). Then
pick ViceMenu > Lua mods > Reload Lua mods.

It uses `vh.draw.rect`, `vh.draw.image`, `vh.draw.text`, `vh.draw.line`, `vh.draw.poly` and `vh.texture`
([docs/lua-api.md](../../docs/lua-api.md#drawing)). `icon.png` was drawn for this example.
