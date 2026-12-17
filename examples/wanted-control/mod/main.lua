-- Wanted control: never get wanted, have the police ignore you, or clear your stars with Page Down. It also tells
-- you when your stars go up.
local never, ignore = false, false
local before  -- the most stars the game allowed before "Never wanted"

local function me() return vh.native("PLAYER::PLAYER_PED_ID") end
local function clear() vh.native("PLAYER::CLEAR_PLAYER_WANTED_LEVEL", me()) end

local page = vh.page("Wanted control")
page:toggle("Never wanted", never, function(on)
  never = on
  if on then
    before = vh.native("PLAYER::GET_MAX_WANTED_LEVEL")
    vh.native("PLAYER::SET_MAX_WANTED_LEVEL", 0)
    clear()
  else
    vh.native("PLAYER::SET_MAX_WANTED_LEVEL", before and before > 0 and before or 5)
  end
end)
page:toggle("Police ignore me", ignore, function(on)
  ignore = on
  vh.native("PLAYER::SET_POLICE_IGNORE_PLAYER", me(), on)
end)
page:action("Clear my stars", clear)
vh.hotkey("PAGEDOWN", clear)

vh.on_frame(function()
  if never and vh.native("PLAYER::GET_PLAYER_WANTED_LEVEL", me()) > 0 then clear() end
end)

vh.on("wanted_changed", function(_, v)
  if v.level > v.was then vh.notify(v.level .. (v.level == 1 and " star" or " stars")) end
end)

-- A new player ped (after dying or being busted) needs it set again.
vh.on("player_spawned", function()
  if ignore then vh.native("PLAYER::SET_POLICE_IGNORE_PLAYER", me(), true) end
end)
