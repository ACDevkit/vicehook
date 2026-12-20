"use strict";
// A ViceJS script in TypeScript: F7 puts a Banshee 5 m in front of you. `npx tsc -p examples/js` turns it into
// spawn-car.js; copy that to mods\js\.
const F7 = 0x76;
vh.onTick(() => {
    if (!vh.keyPressed(F7))
        return;
    const me = vh.native("PLAYER::PLAYER_PED_ID");
    const at = vh.native("ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS", me, { x: 0, y: 5, z: 0 });
    const car = vh.spawnVehicle("banshee", at, vh.native("ENTITY::GET_ENTITY_HEADING", me));
    if (!car) {
        vh.notify("No car: see ViceHook.log");
        return;
    }
    vh.notify("Here's a Banshee");
    const where = vh.native("ENTITY::GET_ENTITY_COORDS", car, false);
    vh.log(`a banshee at ${where.x.toFixed(1)} ${where.y.toFixed(1)} ${where.z.toFixed(1)}, it exists: ${vh.native("ENTITY::DOES_ENTITY_EXIST", car)}`);
});
