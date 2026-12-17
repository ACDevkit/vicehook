# Two mods that call each other

`bank` offers `deposit` and `balance` through `vh.exports`. `shop` calls them with `vh.import("bank")`. Copy both
folders to `scripts\` beside `ViceMenu.asi` (ViceHook and ViceMenu 0.12.0 or newer), then pick ViceMenu > Lua mods >
Reload Lua mods. The Shop page sells a car and the bank keeps the money between sessions.

A call copies its arguments and results, as `vh.json` would. A table you pass is a copy on the other side, and a
function can't be passed. An error in the other mod comes back to the caller, and the other mod keeps running.
[docs/lua-api.md](../../docs/lua-api.md#modules-and-other-mods) has the rest.
