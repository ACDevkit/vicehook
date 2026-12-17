-- Map markers: drop markers on the map where you stand, up to 20, and remove them one by one or all at once. They
-- are kept and put back when the mod loads. Another marker follows your car once you get out.
local MAX = 20
local spots = vh.store.get("spots", {})
local ids = {}  -- the marker of each spot, or false when the game made none
local markCar = vh.store.get("mark_car", true)
local carMark
local page = vh.page("Map markers")
local build

local function place(i) ids[i] = vh.marker_add(spots[i], "objective") or false end
local function save() vh.store.set("spots", spots) end

function build()
  page:clear()
  page:action("Mark this spot", function()
    if #spots >= MAX then return vh.notify("20 markers at most") end
    local p = vh.native("ENTITY::GET_ENTITY_COORDS", vh.native("PLAYER::PLAYER_PED_ID"), true)
    spots[#spots + 1] = {x = p.x, y = p.y, z = p.z}
    place(#spots)
    save()
    build()
  end)
  page:toggle("Mark my car when I get out", markCar, function(on)
    markCar = on
    vh.store.set("mark_car", on)
    if not on and carMark then vh.marker_remove(carMark) carMark = nil end
  end)
  if #spots > 0 then
    page:action("Remove all", function()
      for _, id in ipairs(ids) do if id then vh.marker_remove(id) end end
      spots, ids = {}, {}
      save()
      build()
    end)
  end
  for i, s in ipairs(spots) do
    page:action(string.format("Remove %d (%.0f, %.0f)", i, s.x, s.y), function()
      if ids[i] then vh.marker_remove(ids[i]) end
      table.remove(ids, i)
      table.remove(spots, i)
      save()
      build()
    end)
  end
end

vh.on("left_vehicle", function()
  if not markCar then return end
  if carMark then vh.marker_remove(carMark) end
  carMark = vh.marker_add_for(vh.native("PLAYER::GET_PLAYERS_LAST_VEHICLE"), "friendly")
end)
vh.on("entered_vehicle", function()
  if carMark then vh.marker_remove(carMark) carMark = nil end
end)

for i in ipairs(spots) do place(i) end
build()
