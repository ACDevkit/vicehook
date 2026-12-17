-- Weather and time: pick the weather and the hour, and stop the clock. The picks are kept. When the mod loads it
-- sets your weather again, and your hour too if the clock was stopped. "Forget my picks" lets the game take over.
local WEATHER = {
  {"Sunny", "sunny"}, {"Clear", "am_clear"}, {"Mixed", "am_mixed"}, {"Fog", "fog"},
  {"Heavy rain", "am_heavyrain"}, {"Thunderstorm", "am_thunder_storm"}, {"Hurricane", "hurricane"},
}
local saved = vh.store.get("state")
local s = saved or {weather = 1, hour = 12, stopped = false}
if not WEATHER[s.weather] then s.weather = 1 end

local function setWeather()
  vh.native("MISC::SET_WEATHER_TYPE", vh.joaat(WEATHER[s.weather][2]), true, false, true, 0.0, false, false)
end
local function setHour() vh.native("CLOCK::SET_CLOCK_TIME", s.hour, 0, 0, false) end
local function setStopped() vh.native("CLOCK::PAUSE_CLOCK", s.stopped, false) end
local function keep() vh.store.set("state", s) end

local names, hours = {}, {}
for i, w in ipairs(WEATHER) do names[i] = w[1] end
for h = 0, 23 do hours[#hours + 1] = string.format("%02d:00", h) end

local page = vh.page("Weather and time")
page:choice("Weather", names, s.weather, function(i) s.weather = i keep() setWeather() end)
page:choice("Hour", hours, s.hour + 1, function(i) s.hour = i - 1 keep() setHour() end)
page:toggle("Stop the clock", s.stopped, function(on) s.stopped = on keep() setStopped() end)
page:action("Forget my picks", function()
  vh.store.delete("state")
  s.stopped = false
  setStopped()
  vh.notify("The game picks the weather and time again from the next load")
end)

if saved then
  vh.after(0, function()  -- in the first frame, once the game runs
    setWeather()
    if s.stopped then setHour() setStopped() end
  end)
end
