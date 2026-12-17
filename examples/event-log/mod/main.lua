-- Event log: the last 20 events on ViceHook's event bus, from the game and from other mods, newest first on its
-- page. "Save to events.txt" writes them to the mod's folder. "Show on screen" draws the last 5.
local MAX = 20
local events = {}
local onScreen = false
local page = vh.page("Event log")
local build

local function short(v)
  local ok, text = pcall(vh.json.encode, v)
  if not ok then text = tostring(v) end
  return #text > 60 and text:sub(1, 57) .. "..." or text
end

function build()
  page:clear()
  page:toggle("Show on screen", onScreen, function(on) onScreen = on end)
  page:action("Save to events.txt", function()
    vh.write_file("events.txt", table.concat(events, "\r\n") .. "\r\n")
    vh.notify(#events .. " events saved")
  end)
  page:action("Clear", function()
    events = {}
    build()
  end)
  for i = #events, 1, -1 do page:info(events[i]) end
end

vh.on("*", function(name, v)
  events[#events + 1] = os.date("%H:%M:%S ") .. name .. " " .. short(v)
  if #events > MAX then table.remove(events, 1) end
  build()
end)

vh.on_frame(function()
  if not onScreen then return end
  local first = math.max(1, #events - 4)
  for i = first, #events do
    vh.draw.text(events[i], 0.02, 0.6 + (i - first) * 0.025, 0.02, 0xFFFFFFFF)
  end
end)

build()
