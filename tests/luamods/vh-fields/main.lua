-- ViceHookTest's "fields" part (tests/vhtest.cpp) starts this mod with a "vhfields.start" event. It reads and writes
-- the game fields of B25 from Lua, in the game, and reports each check as a "vhfields.check" event: "1" or "0", a
-- tab, what, a tab, detail.
local function report(what, ok, detail)
  vh.emit("vhfields.check", (ok and "1" or "0") .. "\t" .. what .. "\t" .. tostring(detail or ""))
end

vh.on("vhfields.start", function()
  local me = vh.native("PLAYER::PLAYER_PED_ID")
  local ok, what = vh.game_field_info("ped.knock_off_vehicle")
  report("B25 lua: vh.game_field_info confirms ped.knock_off_vehicle", ok, what)
  local was = vh.game_field(me, "ped.knock_off_vehicle")
  vh.native("PED::SET_PED_CAN_BE_KNOCKED_OFF_VEHICLE", me, 1)
  local one = vh.game_field(me, "ped.knock_off_vehicle")
  local set = vh.game_field_set(me, "ped.knock_off_vehicle", 2)
  local two = vh.game_field(me, "ped.knock_off_vehicle")
  vh.game_field_set(me, "ped.knock_off_vehicle", was or 0)
  report("B25 lua: vh.game_field reads what the native set, and vh.game_field_set writes it",
    one == 1 and set and two == 2,
    string.format("was %s, after the native's 1: %s, set 2 %s, then %s", tostring(was), tostring(one), tostring(set), tostring(two)))

  local at = vh.native("ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS", me, {x = 0, y = 8, z = 0})
  local car = vh.spawn_vehicle(0x4892BE1F9E76DE37, at, 0)  -- banshee
  if not car then return report("B25 lua: a car to read", false, "vh.spawn_vehicle gave nil") end
  vh.native("VEHICLE::MODIFY_VEHICLE_TOP_SPEED", car, 20.0)
  local a = vh.game_field(car, "vehicle.top_speed_modifier")
  local wrote = vh.game_field_set(car, "vehicle.top_speed_modifier", 35.5)
  local b = vh.game_field(car, "vehicle.top_speed_modifier")
  local n, why = vh.game_field(car, "ped.knock_off_vehicle")
  report("B25 lua: a car's top speed modifier reads the native's 20 and takes 35.5; a ped field on a car is nil",
    a == 20 and wrote and b == 35.5 and n == nil,
    string.format("%s, set %s, %s; the ped field: %s (%s)", tostring(a), tostring(wrote), tostring(b), tostring(n), tostring(why)))
  vh.emit("vhfields.ready", "")
end)
