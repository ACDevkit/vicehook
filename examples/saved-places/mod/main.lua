-- Saved places: save where you stand under a name, and go back to it from the menu. The places are kept with
-- vh.store, so they last between game sessions. Up to 50 places.
local MAX = 50
local places = vh.store.get("places", {})
local page = vh.page("Saved places")
local remove = vh.page("Delete a place")
local build

local function me() return vh.native("PLAYER::PLAYER_PED_ID") end
local function save() vh.store.set("places", places) end

local function add(name)
  name = name:gsub("^%s+", ""):gsub("%s+$", "")
  if name == "" then return vh.notify("A place needs a name") end
  if #places >= MAX then return vh.notify("50 places at most. Delete one first.") end
  local p = vh.native("ENTITY::GET_ENTITY_COORDS", me(), true)
  places[#places + 1] = {name = name, x = p.x, y = p.y, z = p.z, h = vh.native("ENTITY::GET_ENTITY_HEADING", me())}
  save()
  build()
  vh.notify("Saved " .. name)
end

-- In a vehicle, the vehicle goes too.
local function go(place)
  local mover = vh.native("PED::GET_VEHICLE_PED_IS_USING", me(), false) or me()
  vh.native("ENTITY::SET_ENTITY_COORDS", mover, {x = place.x, y = place.y, z = place.z}, false, false, false, false, -1.0)
  vh.native("ENTITY::SET_ENTITY_HEADING", mover, place.h)
end

function build()
  page:clear()
  remove:clear()
  page:action("Save this place", function() vh.ask_text("Name of the place", "", add) end)
  for _, place in ipairs(places) do
    page:action(place.name, function() go(place) end)
  end
  if #places > 0 then page:link("Delete a place", remove) end
  for i, place in ipairs(places) do
    remove:action(place.name, function()
      table.remove(places, i)
      save()
      build()
      vh.back()
      vh.notify("Deleted " .. place.name)
    end)
  end
end

build()
