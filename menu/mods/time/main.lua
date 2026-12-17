-- ViceMenu's Time page. ViceMenu builds this mod in and shows its first page as Main > Time, with the ids the page
-- had when it was C++ ("Hour +1", "Freeze clock"), so hotkeys and favourites set on them still work. What it keeps is
-- in its store.json: frozen, sync, speed.
local SPEEDS = {1.0, 0.75, 0.5, 0.25}
local frozen = vh.store.get("frozen", false)
local sync = vh.store.get("sync", false)
local speed = vh.store.get("speed", 1)
if type(speed) ~= "number" or not SPEEDS[speed] then speed = 1 end

local function setHour(h, m)
  vh.native("CLOCK::SET_CLOCK_TIME", h, m, 0, false)
end
local function addHours(n)
  local h = ((vh.native("CLOCK::GET_CLOCK_HOURS") + n) % 24 + 24) % 24
  local m = vh.native("CLOCK::GET_CLOCK_MINUTES")
  setHour(h, m)
  vh.notify(string.format("Time %02d:%02d", h, m))
end

local page = vh.page("Time")
page:action("Hour +1", function() addHours(1) end)
page:action("Hour -1", function() addHours(-1) end)
page:action("Morning (07:00)", function() setHour(7, 0) end)
page:action("Noon (12:00)", function() setHour(12, 0) end)
page:action("Evening (19:00)", function() setHour(19, 0) end)
page:action("Midnight (00:00)", function() setHour(0, 0) end)
page:toggle("Freeze clock", frozen, function(on)
  frozen = on
  vh.native("CLOCK::PAUSE_CLOCK", on, false)
  vh.store.set("frozen", on)
end)
page:toggle("Follow PC clock", sync, function(on)
  sync = on
  vh.store.set("sync", on)
end)
local names = {}
for i, s in ipairs(SPEEDS) do names[i] = string.format("x%.2f", s) end
page:choice("Game speed", names, speed, function(i)
  speed = i
  if i == 1 then vh.native("MISC::SET_TIME_SCALE", 1.0) end
  vh.store.set("speed", i)
end)

local started = false
vh.on_frame(function()
  if not started then  -- once the game runs: the stopped clock again
    started = true
    if frozen then vh.native("CLOCK::PAUSE_CLOCK", true, false) end
  end
  if sync then
    local t = os.date("*t")
    vh.native("CLOCK::SET_CLOCK_TIME", t.hour, t.min, t.sec, false)
  end
  if speed > 1 then vh.native("MISC::SET_TIME_SCALE", SPEEDS[speed]) end
end)
