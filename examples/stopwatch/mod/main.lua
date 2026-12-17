-- Stopwatch: F15 starts and stops it, F16 takes a lap. The time shows at the top of the screen, with the last lap
-- and your best lap. The best lap is kept between game sessions.
local start, stopped, lapStart = nil, nil, nil
local laps = {}
local best = vh.store.get("best_ms")

local function fmt(ms) return string.format("%d:%02d.%02d", ms // 60000, ms // 1000 % 60, ms // 10 % 100) end

local function startStop()
  local now = vh.ticks()
  if start and not stopped then
    stopped = now
  else
    start, stopped, lapStart, laps = now, nil, now, {}
  end
end

local function lap()
  if not start or stopped then return end
  local now = vh.ticks()
  local ms = now - lapStart
  laps[#laps + 1] = ms
  lapStart = now
  if not best or ms < best then
    best = ms
    vh.store.set("best_ms", best)
    vh.notify("Best lap: " .. fmt(ms))
  end
end

vh.hotkey("F15", startStop)
vh.hotkey("F16", lap)

local page = vh.page("Stopwatch")
page:action("Start or stop", startStop)
page:action("Lap", lap)
page:action("Forget the best lap", function()
  best = nil
  vh.store.delete("best_ms")
end)

vh.on_frame(function()
  if not start then return end
  local ms = (stopped or vh.ticks()) - start
  vh.draw.rect(0.42, 0.02, 0.16, 0.1, 0x101418C0)
  vh.draw.text(fmt(ms), 0.5, 0.025, 0.04, stopped and 0xFFD24AFF or 0xFFFFFFFF, 1, 2)
  if #laps > 0 then vh.draw.text("Lap " .. #laps .. "  " .. fmt(laps[#laps]), 0.5, 0.07, 0.02, 0xFFFFFFFF, 1) end
  if best then vh.draw.text("Best " .. fmt(best), 0.5, 0.095, 0.02, 0x2EE6D6FF, 1) end
end)
