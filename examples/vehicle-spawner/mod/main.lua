-- Vehicle spawner: pick a vehicle from a short list, or type any name from ViceMenu's spawn lists. It appears 6 m in
-- front of you, and you get in when "Get in" is on. The last 5 names you typed stay on the page.
local LIST = {"banshee", "rhode", "ambulance", "bmx", "seashark", "bison"}
local pick = 1
local getIn = vh.store.get("get_in", true)
local recent = vh.store.get("recent", {})
local page = vh.page("Vehicle spawner")
local build

local function spawn(name)
  local key, kind = vh.find_model(name)
  if not key or kind ~= "vehicle" then return vh.notify("No vehicle called " .. name) end
  local me = vh.native("PLAYER::PLAYER_PED_ID")
  local at = vh.native("ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS", me, {x = 0, y = 6, z = 0})
  local car = vh.spawn_vehicle(key, at, vh.native("ENTITY::GET_ENTITY_HEADING", me))
  if not car then return vh.notify("The game refused " .. name) end
  if getIn then vh.native("PED::SET_PED_INTO_VEHICLE", me, car, -1) end
  return car
end

local function remember(name)
  for i = #recent, 1, -1 do
    if recent[i] == name then table.remove(recent, i) end
  end
  table.insert(recent, 1, name)
  recent[6] = nil
  vh.store.set("recent", recent)
end

function build()
  page:clear()
  page:choice("Vehicle", LIST, pick, function(i) pick = i end)
  page:action("Spawn it", function() spawn(LIST[pick]) end)
  page:toggle("Get in", getIn, function(on)
    getIn = on
    vh.store.set("get_in", on)
  end)
  page:action("Type a name", function()
    vh.ask_text("Vehicle name", "", function(text)
      text = text:lower()
      if spawn(text) then
        remember(text)
        build()
      end
    end)
  end)
  for _, name in ipairs(recent) do
    page:action("Again: " .. name, function() spawn(name) end)
  end
end

build()
