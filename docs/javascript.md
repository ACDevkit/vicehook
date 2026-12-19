# JavaScript and TypeScript scripts

`ViceJS.asi` runs JavaScript scripts on QuickJS. You drop a `.js` file in `mods\js\` and it runs. Save it while the
game runs and it starts again within a second. Write TypeScript if you like: `SDK\js\vh.d.ts` types every native, and
`tsc` turns it into the `.js` file.

## Set it up

1. `ViceJS.asi` comes in the release zip's `bin` folder, and the installer puts it beside `ViceHook.dll`.
2. Make a folder `mods\js\` and put your scripts in it. To try one, copy `examples\js\spawn-car.js` from the source.
3. Start the game. `ViceHook.log` names each file as it starts: `ViceJS: spawn-car.js: started`. Press F7 for a
   Banshee.

## A script

```js
const F7 = 0x76;

vh.onTick(() => {
  if (!vh.keyPressed(F7)) return;
  const me = vh.native("PLAYER::PLAYER_PED_ID");
  const at = vh.native("ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS", me, { x: 0, y: 5, z: 0 });
  const car = vh.spawnVehicle("banshee", at, vh.native("ENTITY::GET_ENTITY_HEADING", me));
  vh.notify(car ? "Here's a Banshee" : "No car: see ViceHook.log");
});
```

- Each file runs in a context of its own, so two scripts can use the same names.
- A file with a syntax error isn't started. The log gives the file and line:
  `ViceJS: bad.js: not started: SyntaxError: unexpected token in expression: ';' at bad.js:3:9`.
- A tick that throws is stopped, and the log has the error with its file and line. The script's other ticks go on.

## `vh`

| Call | What it does |
|---|---|
| `vh.native(name, ...args)` | Any native in `natives.h`, by `NAMESPACE::NAME`, with its types: a number, a boolean, an entity `{a, b}` or a vector `{x, y, z}`. A `Hash` argument takes a number or a name (hashed as the game does) |
| `vh.onTick(fn)` | Runs `fn` every frame |
| `vh.keyDown(vk)`, `vh.keyPressed(vk)` | A key held, or pressed this frame (a virtual-key code) |
| `vh.spawnVehicle(model, at, heading)` | A new vehicle by name (`"banshee"`) or key, or null. It takes a few frames |
| `vh.modelKey(name)` | The game's 64-bit key of a model name, as a BigInt |
| `vh.log(text)`, `vh.notify(text)` | A line in `ViceHook.log`, a message on screen |

An entity is `{a, b}`, its two 64-bit halves as BigInts. Keep it and pass it back as it is.

## TypeScript

`SDK\js\vh.d.ts` (in the release zip) has `vh` and all 6,829 natives, with their argument and result types. Put it in
your `tsconfig.json`'s `files` beside your script, as `examples/js/tsconfig.json` does. Then `tsc` says so before
the game ever runs it when a native's name is wrong or it gets the wrong arguments:

```
bad.ts(2,4): error TS2554: Expected 3 arguments, but got 2.
```

## Limits

- Scripts can't read or write files, open connections or start programs: QuickJS has no calls for those, and ViceJS
  adds none.
- No `import` between files yet: each file is a script on its own.
- `vh.native` and `vh.spawnVehicle` work in a tick (and at the top of the file, as it starts).
