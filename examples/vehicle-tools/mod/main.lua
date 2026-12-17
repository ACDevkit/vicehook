-- Vehicle tools: repair, flip, a speed boost and a quick stop for the vehicle you're in. "Keep it repaired" repairs
-- it every second. Numpad 5 repairs and Numpad 8 boosts.
local BOOST = 10.0  -- m/s added by each boost
local timer

local function car()
  return vh.native("PED::GET_VEHICLE_PED_IS_USING", vh.native("PLAYER::PLAYER_PED_ID"), false)
end
local function fix(v)
  vh.native("VEHICLE::SET_VEHICLE_FIXED", v)
  vh.native("VEHICLE::SET_VEHICLE_ENGINE_HEALTH", v, 1000.0)
  vh.native("VEHICLE::SET_VEHICLE_BODY_HEALTH", v, 1000.0)
  vh.native("VEHICLE::SET_VEHICLE_DIRT_LEVEL", v, 0.0)
end
-- f(vehicle), or a message on foot
local function inCar(f)
  return function()
    local v = car()
    if not v then return vh.notify("Not in a vehicle") end
    f(v)
  end
end

local repair = inCar(function(v) fix(v) vh.notify("Repaired") end)
local flip = inCar(function(v)
  local r = vh.native("ENTITY::GET_ENTITY_ROTATION", v, 2)
  vh.native("ENTITY::SET_ENTITY_ROTATION", v, {x = 0, y = 0, z = r.z}, 2, true)
end)
local boost = inCar(function(v)
  vh.native("VEHICLE::SET_VEHICLE_FORWARD_SPEED", v, vh.native("ENTITY::GET_ENTITY_SPEED", v) + BOOST, false)
end)
local stop = inCar(function(v) vh.native("VEHICLE::SET_VEHICLE_FORWARD_SPEED", v, 0.0, false) end)

local page = vh.page("Vehicle tools")
page:action("Repair", repair)
page:action("Flip upright", flip)
page:action("Boost", boost)
page:action("Stop", stop)
page:toggle("Keep it repaired", false, function(on)
  if timer then vh.cancel(timer) timer = nil end
  if on then
    timer = vh.every(1000, function()
      local v = car()
      if v then fix(v) end
    end)
  end
end)
vh.hotkey("NUMPAD5", repair)
vh.hotkey("NUMPAD8", boost)
