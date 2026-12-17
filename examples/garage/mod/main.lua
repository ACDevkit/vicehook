-- Garage 1.2.0: vehicles saved by name with all their parts, a favourite on a hotkey, and "Keep my last car".
-- Made from ViceHook's Lua mod template; it uses only ViceHook's public Lua API (docs/lua-api.md).

local FILE = "garage.txt"
local FORMAT = 3          -- the save file's version (README.md: "Save file"); older ones are read too
local MAX_NAME = 40
local CHECK_EVERY = 250   -- ms between looks at the player's vehicle
local NEAR = 80           -- m: the last car comes back once the player is this close and the ground has loaded
local DEFAULT_KEY = "F11" -- F1-F3, F5-F10: the layers' keys (VIctory, larp, VODKA); F4: ViceMenu's

-- A car: {name, model, parts = {ids}, full, fav}. FULL: parts is every part it had (read from the game), so a
-- spawned copy gets exactly those; else only the ones set through ViceMenu, added to the model's own.
local cars = {}
local keepLast, last, hotkey = false, nil, DEFAULT_KEY
local restoredIn          -- the game session the last car came back in (vh.session())
local keep = {}           -- lines this version doesn't understand: written back as they were
local readOnly = false    -- the file is from a newer Garage: never written over

-- ---- the save file -----------------------------------------------------------------------------------------

local function cleanName(s)
  s = tostring(s or ""):gsub("[%c]", " "):gsub("^%s+", ""):gsub("%s+$", "")
  if #s > MAX_NAME then s = s:sub(1, MAX_NAME):gsub("[\128-\191]*$", ""):gsub("[\192-\255]$", "") end
  return s
end

-- "=" first: the full list. "-": none.
local function partsText(p, full)
  local t = {}
  for i, id in ipairs(p) do t[i] = tostring(id) end
  return (full and "=" or "") .. (#p == 0 and "-" or table.concat(t, ","))
end
local function readParts(s)
  local p, full = {}, s:sub(1, 1) == "="
  if full then s = s:sub(2) end
  if s ~= "-" then
    for id in s:gmatch("[^,]+") do
      local n = math.tointeger(tonumber(id))
      if not n then return nil end
      p[#p + 1] = n
    end
  end
  return p, full
end
local function readModel(s)
  if not s or not s:find("^0[xX]%x+$") then return nil end
  local n = math.tointeger(tonumber(s))
  return n ~= 0 and n or nil
end

local function save()
  if readOnly then return end
  local out = {"# Garage save file (README.md: \"Save file\"). Format " .. FORMAT .. ".", "version=" .. FORMAT,
    "keep_last=" .. (keepLast and 1 or 0), "hotkey=" .. hotkey}
  if restoredIn then out[#out + 1] = "restored=" .. restoredIn end
  if last then
    out[#out + 1] = string.format("last=0x%X %.3f %.3f %.3f %.4f %s", last.model, last.x, last.y, last.z, last.heading,
      partsText(last.parts, last.full))
  end
  for _, c in ipairs(cars) do
    out[#out + 1] = string.format("car=0x%X %d %s %s", c.model, c.fav and 1 or 0, partsText(c.parts, c.full), c.name)
  end
  for _, l in ipairs(keep) do out[#out + 1] = l end
  vh.write_file(FILE, table.concat(out, "\n") .. "\n")
end

local KNOWN = {car = true, last = true, keep_last = true, hotkey = true, restored = true}

-- Format 1: "car=<model> <name>" (no parts, no favourite, no last car). Format 2 adds them. Format 3 marks a full
-- part list with "=" and adds "restored=".
local function load()
  local text = vh.read_file(FILE)
  if not text then return end
  local version = tonumber(text:match("^version=(%d+)") or text:match("\nversion=(%d+)")) or 1
  if version > FORMAT then
    readOnly = true
    vh.notify("Garage: " .. FILE .. " is from a newer Garage (format " .. version .. "): read, but not written over")
  end
  local bad = 0
  for line in text:gmatch("[^\r\n]+") do
    local k, v = line:match("^(%w[%w_]*)=(.*)$")
    local ok = true
    if line:find("^#") or k == "version" then
    elseif k == "keep_last" then keepLast = v == "1"
    elseif k == "hotkey" then hotkey = v
    elseif k == "restored" then
      restoredIn = math.tointeger(tonumber(v))
      ok = restoredIn ~= nil
    elseif k == "last" then
      local m, x, y, z, h, p = v:match("^(%S+) (%S+) (%S+) (%S+) (%S+) (%S+)$")
      local model = readModel(m)
      local parts, full
      if p then parts, full = readParts(p) end
      x, y, z, h = tonumber(x), tonumber(y), tonumber(z), tonumber(h)
      if model and parts and x and y and z and h then
        last = {model = model, x = x, y = y, z = z, heading = h, parts = parts, full = full}
      else ok = false end
    elseif k == "car" and version == 1 then
      local m, name = v:match("^(%S+) (.+)$")
      local model = readModel(m)
      if model then cars[#cars + 1] = {model = model, name = cleanName(name), parts = {}, fav = false}
      else ok = false end
    elseif k == "car" then
      local m, fav, p, name = v:match("^(%S+) ([01]) (%S+) (.+)$")
      local model = readModel(m)
      local parts, full
      if p then parts, full = readParts(p) end
      if model and parts then
        cars[#cars + 1] = {model = model, name = cleanName(name), parts = parts, full = full, fav = fav == "1"}
      else ok = false end
    else ok = false end
    if not ok then
      keep[#keep + 1] = line
      if not k or KNOWN[k] then bad = bad + 1 end  -- a key of a later Garage is no fault
    end
  end
  if version < 3 and hotkey == "F9" then hotkey = DEFAULT_KEY end  -- 1.0.0's default: larp's and VIctory's key
  if bad > 0 then vh.notify("Garage: " .. bad .. " lines of " .. FILE .. " not understood (kept as they are)") end
end

-- ---- the game ---------------------------------------------------------------------------------------------

local function me() return vh.native("PLAYER::PLAYER_PED_ID") end
local function myVehicle() return vh.native("PED::GET_VEHICLE_PED_IS_USING", me(), false) end

-- Puts CAR's parts on V. A full list makes V exactly that car: the parts the model came with that the car hadn't are
-- taken off first. Parts this game doesn't know are left off, with a message.
local function putParts(v, car)
  if car.full then
    local want = {}
    for _, id in ipairs(car.parts) do want[id] = true end
    for _, id in ipairs((vh.vehicle_parts(v))) do
      if not want[id] then vh.remove_part(v, id) end
    end
  end
  local missing = 0
  for _, id in ipairs(car.parts) do
    if not vh.add_part(v, id) then missing = missing + 1 end
  end
  if missing > 0 then
    vh.notify(string.format("Garage: %d parts of %s are not in this game: left off", missing, car.name or "the car"))
  end
end

-- Puts a saved vehicle in the world; nil when its model isn't in this game or the game refused it.
local function spawn(car, at, heading, enter)
  local modelName = vh.model_name(car.model)
  if not modelName then
    vh.notify(string.format("Garage: %s (model 0x%X) is not in this game: skipped, kept in the garage", car.name, car.model))
    return nil
  end
  local v = vh.spawn_vehicle(car.model, at, heading)
  if not v then
    vh.notify("Garage: the game refused " .. car.name .. " (ViceHook.log says why)")
    return nil
  end
  putParts(v, car)
  if enter then vh.native("PED::SET_PED_INTO_VEHICLE", me(), v, -1) end
  return v
end

local function spawnHere(car)
  local p = me()
  local at = vh.native("ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS", p, {x = 0, y = 5, z = 0})
  if spawn(car, at, vh.native("ENTITY::GET_ENTITY_HEADING", p), true) then vh.notify("Garage: " .. car.name) end
end

-- ---- the menu ---------------------------------------------------------------------------------------------

local page = vh.page("Garage")
local carPage = vh.page("Vehicle")
local shown            -- the car on carPage
local build

local function label(c)
  local model = vh.model_name(c.model)
  return (c.fav and "* " or "") .. c.name .. (model and " (" .. model .. ")" or " (not in this game)")
end

local function showCar(c)
  shown = c
  carPage:clear()
  carPage:title(c.name)
  carPage:action("Spawn", function() spawnHere(c) end)
  carPage:action("Rename", function()
    vh.ask_text("Rename " .. c.name, c.name, function(text)
      text = cleanName(text)
      if text == "" then return vh.notify("Garage: a name needs a letter") end
      c.name = text
      save()
      build()
      showCar(c)
    end)
  end)
  carPage:toggle("Favourite (" .. hotkey .. " spawns it)", c.fav, function(on)
    for _, o in ipairs(cars) do o.fav = false end
    c.fav = on
    save()
    build()
  end)
  carPage:action("Delete", function()
    for i, o in ipairs(cars) do if o == c then table.remove(cars, i) break end end
    save()
    build()
    vh.back()
    vh.notify("Garage: deleted " .. c.name)
  end)
  carPage:info("Model: " .. (vh.model_name(c.model) or string.format("0x%X, not in this game", c.model)))
  carPage:info("Parts: " .. #c.parts .. (c.full and "" or " (set through ViceMenu; the rest are the model's own)"))
  carPage:open()
end

local function saveCurrent()
  local v = myVehicle()
  if not v then return vh.notify("Garage: get in a vehicle first") end
  local model = vh.model_key(v)
  local parts, full = vh.vehicle_parts(v)
  vh.ask_text("Name this vehicle", vh.model_name(model) or "My vehicle", function(text)
    text = cleanName(text)
    if text == "" then text = vh.model_name(model) or "My vehicle" end
    cars[#cars + 1] = {name = text, model = model, parts = parts, full = full, fav = false}
    save()
    build()
    vh.notify(string.format("Garage: saved %s with %d parts", text, #parts))
  end)
end

function build()
  page:clear()
  page:action("Save this vehicle", saveCurrent)
  if #cars == 0 then page:info("Nothing saved yet") end
  for _, c in ipairs(cars) do page:action(label(c), function() showCar(c) end) end
  page:info("Saved: " .. #cars .. "; " .. hotkey .. " spawns the favourite (*)")
end

-- ---- the favourite, and the last car ----------------------------------------------------------------------

local function spawnFavourite()
  for _, c in ipairs(cars) do if c.fav then return spawnHere(c) end end
  vh.notify("Garage: no favourite yet (Garage > a vehicle > Favourite)")
end

-- A car brought back where the floor under it hasn't loaded yet falls through (seen under larp 2026-12-11: a car left
-- on a parking deck fell 7.5 m to the deck below, although the ground around the player had loaded). For 10 s it is
-- watched: dropped more than 2 m, it is put back and held still 2 s while the floor loads, up to 5 times.
local WATCH, DROP, HOLD, TRIES = 10000, 2, 2000, 5
local watched   -- {v, at, heading, till, held, tries}
local function watchLast(now)
  local w = watched
  if not vh.native("ENTITY::DOES_ENTITY_EXIST", w.v) then watched = nil return end
  if w.held then
    if now < w.held then return end
    vh.native("ENTITY::FREEZE_ENTITY_POSITION", w.v, false)
    w.held = nil
  end
  local p = vh.native("ENTITY::GET_ENTITY_COORDS", w.v, true)
  if w.at.z - p.z > DROP and w.tries > 0 then
    w.tries = w.tries - 1
    vh.native("ENTITY::SET_ENTITY_COORDS", w.v, w.at, false, false, false, false, -1.0)
    vh.native("ENTITY::SET_ENTITY_HEADING", w.v, w.heading)
    vh.native("ENTITY::FREEZE_ENTITY_POSITION", w.v, true)
    w.held, w.till = now + HOLD, now + HOLD + WATCH
    vh.log(string.format("the last car fell %.1f m; put back and held %d s", w.at.z - p.z, HOLD // 1000))
  elseif now > w.till then
    watched = nil
  end
end

-- The last car comes back once per run of the game (vh.session(): a "Reload Lua mods" is the same run, so it
-- doesn't bring a second copy), when the player is near where it was left and the ground around the player has
-- loaded. Then it is watched (watchLast).
local function bringBackLast(p)
  local at = vh.native("ENTITY::GET_ENTITY_COORDS", p, true)
  local dx, dy, dz = at.x - last.x, at.y - last.y, at.z - last.z
  if dx * dx + dy * dy + dz * dz > NEAR * NEAR then return false end
  if not vh.native("ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY", p) then return false end
  restoredIn = vh.session()
  save()
  local spot = {x = last.x, y = last.y, z = last.z + 0.5}
  local v = spawn(last, spot, last.heading, false)
  if v then watched = {v = v, at = spot, heading = last.heading, till = vh.ticks() + WATCH, tries = TRIES} end
  return true
end

local driving, nextCheck = nil, 0
local waiting = false  -- the last car is still to come back in this run: set after load() below
vh.on_frame(function()
  local now = vh.ticks()
  if now < nextCheck then return end
  nextCheck = now + CHECK_EVERY
  local p = me()
  if not p then return end
  if waiting and keepLast and last then
    if bringBackLast(p) then waiting = false end
  end
  if watched then watchLast(now) end
  if not keepLast then driving = nil return end
  local v = myVehicle()
  if v then driving = v return end
  if driving and vh.native("ENTITY::DOES_ENTITY_EXIST", driving) then  -- just got out: remember where it stands
    local at = vh.native("ENTITY::GET_ENTITY_COORDS", driving, true)
    local parts, full = vh.vehicle_parts(driving)
    last = {model = vh.model_key(driving), x = at.x, y = at.y, z = at.z,
      heading = vh.native("ENTITY::GET_ENTITY_HEADING", driving), parts = parts, full = full}
    waiting = false
    restoredIn = vh.session()  -- this car is in this run: nothing to bring back until the game starts again
    save()
  end
  driving = nil
end)

load()
-- The two options are on Garage's settings page (ViceMenu > Lua mods > Garage: settings), kept by ViceHook. The
-- file's values are their defaults, so a 1.1.0 file's carry over; the file still gets them, for an older Garage.
local KEYS = {"F11", "F12", "NUMPAD0", "HOME", "END"}
local listed = false
for _, k in ipairs(KEYS) do listed = listed or k == hotkey:upper() end
if not listed then table.insert(KEYS, 1, hotkey) end
local settings = vh.settings({
  {key = "keep_last", label = "Keep my last car", default = keepLast},
  {key = "hotkey", label = "Favourite's hotkey", default = hotkey, options = KEYS},
}, function(key, v)
  if key == "keep_last" then
    keepLast = v
    if v then restoredIn = vh.session() end  -- from now on; no older car comes back in this session
  else
    hotkey = v
    vh.notify("Garage: " .. v .. " spawns the favourite after Reload Lua mods")
  end
  save()
end)
keepLast, hotkey = settings.keep_last, settings.hotkey
waiting = keepLast and last ~= nil and restoredIn ~= vh.session()
build()
if not pcall(vh.hotkey, hotkey, spawnFavourite) then
  vh.notify("Garage: hotkey=" .. hotkey .. " in " .. FILE .. " is not a key name; " .. DEFAULT_KEY .. " it is")
  hotkey = DEFAULT_KEY
  vh.hotkey(hotkey, spawnFavourite)
  build()
end
