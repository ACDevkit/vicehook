-- A small HUD in the bottom-left corner: a picture from the mod's folder, the speed in a vehicle, a bar for it.
-- Page Down shows or hides it.
local icon = vh.texture("icon.png")
local shown = true
vh.hotkey("PAGEDOWN", function() shown = not shown end)

local function speedKmh()
  local me = vh.native("PLAYER::PLAYER_PED_ID")
  local car = me and vh.native("PED::GET_VEHICLE_PED_IS_USING", me, false)
  if not car then return nil end
  return vh.native("ENTITY::GET_ENTITY_SPEED", car) * 3.6
end

vh.on_frame(function()
  if not shown then return end
  local kmh = speedKmh()
  local x, y, w, h = 0.02, 0.80, 0.22, 0.09
  vh.draw.rect(x, y, w, h, 0x101418C0)
  if icon then vh.draw.image(icon, x + 0.008, y + 0.012, 0.035) end
  local text = kmh and string.format("%d km/h", math.floor(kmh + 0.5)) or "On foot"
  vh.draw.text(text, x + 0.05, y + 0.015, 0.035, 0xFFFFFFFF, 0, 2)
  vh.draw.rect(x + 0.05, y + 0.065, 0.16, 0.008, 0x303840FF)
  local bar = math.min((kmh or 0) / 200, 1)
  if bar > 0 then vh.draw.rect(x + 0.05, y + 0.065, 0.16 * bar, 0.008, 0x3E9AFFFF) end
  vh.draw.line(x, y, x + w, y, 0.004, 0xFF8000FF)
  vh.draw.poly({x + w - 0.03, y + 0.015, x + w - 0.01, y + 0.015, x + w - 0.02, y + 0.04}, 0x2EE6D6FF)
end)
