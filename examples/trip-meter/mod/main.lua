-- Trip meter: how far you've gone and your top speed in a vehicle, in a small box at the bottom right. The total
-- distance is kept between game sessions. "Reset the trip" starts the trip again.
local JUMP = 100  -- m in a quarter second: more is a teleport, not a trip
local trip, top, last = 0, 0, nil
local total = vh.store.get("total_m", 0)
local shown = true

vh.every(250, function()
  local me = vh.native("PLAYER::PLAYER_PED_ID")
  local p = vh.native("ENTITY::GET_ENTITY_COORDS", me, true)
  if last then
    local d = math.sqrt((p.x - last.x) ^ 2 + (p.y - last.y) ^ 2 + (p.z - last.z) ^ 2)
    if d < JUMP then trip, total = trip + d, total + d end
  end
  last = p
  local car = vh.native("PED::GET_VEHICLE_PED_IS_USING", me, false)
  if car then top = math.max(top, vh.native("ENTITY::GET_ENTITY_SPEED", car) * 3.6) end
end)

vh.every(10000, function() vh.store.set("total_m", total) end)

vh.on_frame(function()
  if not shown then return end
  vh.draw.rect(0.82, 0.84, 0.16, 0.1, 0x101418C0)
  vh.draw.text(string.format("Trip %.2f km", trip / 1000), 0.83, 0.85, 0.025, 0xFFFFFFFF)
  vh.draw.text(string.format("Top %d km/h", math.floor(top + 0.5)), 0.83, 0.88, 0.025, 0xFFFFFFFF)
  vh.draw.text(string.format("Total %.1f km", total / 1000), 0.83, 0.91, 0.025, 0x9AA0AAFF)
end)

local page = vh.page("Trip meter")
page:toggle("Show it", shown, function(on) shown = on end)
page:action("Reset the trip", function()
  trip, top = 0, 0
  vh.notify("Trip reset")
end)
