-- Pad overlay: draws your pad's sticks, triggers and A, B, X and Y in a corner of the screen, for videos or to check
-- a pad. It hides when no pad is there. Its page picks the corner, which is kept.
local CORNERS = {"Bottom right", "Bottom left", "Top right", "Top left"}
local BUTTONS = {{"a", 0x2EE6D6FF}, {"b", 0xFF4A4AFF}, {"x", 0x3E9AFFFF}, {"y", 0xFFD24AFF}}
local OFF = 0x303840FF
local W, H = 0.16, 0.12
local corner = vh.store.get("corner", 1)
if not CORNERS[corner] then corner = 1 end
local shown = true

local function origin()
  local right, bottom = corner == 1 or corner == 3, corner <= 2
  return right and 0.98 - W or 0.02, bottom and 0.96 - H or 0.04
end

vh.on_frame(function()
  local pad = shown and vh.pad()
  if not pad then return end
  local x, y = origin()
  vh.draw.rect(x, y, W, H, 0x101418C0)
  -- A stick: its square, then a dot where it points (up is positive)
  local function stick(cx, sx, sy)
    vh.draw.rect(cx - 0.02, y + 0.04, 0.04, 0.06, OFF)
    vh.draw.rect(cx - 0.004 + sx * 0.016, y + 0.064 - sy * 0.024, 0.008, 0.012, 0xFFFFFFFF)
  end
  stick(x + 0.03, pad.lx, pad.ly)
  stick(x + 0.08, pad.rx, pad.ry)
  vh.draw.rect(x + 0.01, y + 0.01, 0.05 * pad.lt, 0.01, 0x3E9AFFFF)
  vh.draw.rect(x + W - 0.01 - 0.05 * pad.rt, y + 0.01, 0.05 * pad.rt, 0.01, 0x3E9AFFFF)
  for i, b in ipairs(BUTTONS) do
    vh.draw.rect(x + 0.115 + (i - 1) % 2 * 0.02, y + 0.045 + (i - 1) // 2 * 0.03, 0.014, 0.02, pad[b[1]] and b[2] or OFF)
  end
end)

local page = vh.page("Pad overlay")
page:toggle("Show it", shown, function(on) shown = on end)
page:choice("Corner", CORNERS, corner, function(i)
  corner = i
  vh.store.set("corner", i)
end)
