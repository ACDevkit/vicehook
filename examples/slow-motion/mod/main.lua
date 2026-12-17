-- Slow motion: Numpad 0 steps the game's speed from 100% to 75%, 50%, 25% and back to 100%. A tag at the top of the
-- screen shows the speed while it is slowed. The speed stays through a reload of the mod.
local SPEEDS = {1.0, 0.75, 0.5, 0.25}
local names = {}
for i, s in ipairs(SPEEDS) do names[i] = math.floor(s * 100 + 0.5) .. "%" end
local at = vh.kept("at") or 1
local page = vh.page("Slow motion")
local set

-- The page shows the speed now, also after the hotkey changed it.
local function build()
  page:clear()
  page:choice("Speed", names, at, set)
end

function set(i)
  at = i
  vh.keep("at", at)
  if at == 1 then vh.native("MISC::SET_TIME_SCALE", 1.0) end
  build()
end

vh.hotkey("NUMPAD0", function() set(at % #SPEEDS + 1) end)
build()

-- The game resets its speed, so a slowed speed is set each frame.
vh.on_frame(function()
  if at == 1 then return end
  vh.native("MISC::SET_TIME_SCALE", SPEEDS[at])
  vh.draw.text("Slow motion " .. names[at], 0.5, 0.03, 0.03, 0xFFD24AFF, 1, 1)
end)
