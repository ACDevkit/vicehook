-- fake-game.lua: ViceHook's Lua API without the game, for testing a mod offline with stock Lua 5.4.
--
-- Every function of `vh` (ViceHook's docs/lua-api.md) is here, with the same checks: native names come from
-- tools/natives.lua (the list ViceHook was built with), file names must be plain names in the mod's folder, and the
-- mod runs in the same sandbox (no io, os.execute, require, debug). The game is a small world you set up and look at
-- from a test:
--
--   fake.load("mod")                    run mod/main.lua (and mod/manifest.ini) like ViceHook does
--   fake.select("My mod", "Say hello")  use a menu item (action, toggle, choice: next option, link: opens it)
--   fake.press("F12")                    a hotkey;  fake.frame(n): n frames;  fake.answer("text"): reply to vh.ask_text
--   fake.notes, fake.logs, fake.calls   what the mod showed, logged, and which natives it called
--   fake.files[name]                    the mod's files;  fake.restart(): a new game session, files kept;
--                                       fake.reload(): "Reload Lua mods" (the mod starts again, the world stays)
--   fake.part_slot[id] = slot           parts of one slot replace each other;  fake.parts_full = false: the game
--                                       can't read parts (vh.vehicle_parts gives only those added, and false)
--   fake.collision = false              the ground around the player has not loaded
--   fake.models[key] = {name=, kind=}   models the game knows (parts=: the ids a spawned one comes with);
--                                       fake.player, fake.vehicle(...), fake.enter(v)
--   fake.own                            the player's own ped while vh.change_model made them another (else nil)
--   fake.natives[name] = function(...)  your own answer for a native (the built-in ones are listed below)
local fake = {}

local here = (debug.getinfo(1, "S").source:match("^@(.*[/\\])") or "./")
local signatures = dofile(here .. "natives.lua")

local KEYS = {RETURN = 1, ENTER = 1, ESCAPE = 1, SPACE = 1, TAB = 1, BACK = 1, INSERT = 1, DELETE = 1, HOME = 1,
  END = 1, PRIOR = 1, PAGEUP = 1, NEXT = 1, PAGEDOWN = 1, UP = 1, DOWN = 1, LEFT = 1, RIGHT = 1, MULTIPLY = 1,
  ADD = 1, SUBTRACT = 1, DIVIDE = 1, DECIMAL = 1}
local DEVICES = {con = 1, prn = 1, aux = 1, nul = 1, ["conin$"] = 1, ["conout$"] = 1}
for i = 1, 9 do DEVICES["com" .. i], DEVICES["lpt" .. i] = 1, 1 end

-- ---- the world -------------------------------------------------------------------------------------------------

local Entity = {}
Entity.__index = Entity
Entity.__tostring = function(e) return "entity " .. e.id end
local nextId = 0
local function entity(t)
  nextId = nextId + 1
  t.id, t.pos, t.heading, t.parts = nextId, t.pos or {x = 0, y = 0, z = 0}, t.heading or 0, t.parts or {}
  return setmetatable(t, Entity)
end
local function isEntity(v) return getmetatable(v) == Entity end
local function copy(v) return {x = v.x, y = v.y, z = v.z} end

-- A vehicle standing in the world (not spawned by the mod).
function fake.vehicle(model, pos, heading, parts)
  local v = entity({model = model, kind = "vehicle", pos = copy(pos or {x = 0, y = 0, z = 0}), heading = heading or 0,
    parts = parts or {}})
  fake.entities[#fake.entities + 1] = v
  return v
end
function fake.enter(v) fake.player_vehicle = v end   -- the player gets in (nil: gets out)

-- The natives the fake answers; any other native in natives.lua returns its type's zero (nil for an entity).
local builtin = {
  ["PLAYER::PLAYER_PED_ID"] = function() return fake.player end,
  ["PED::GET_VEHICLE_PED_IS_USING"] = function(p) if p == fake.player then return fake.player_vehicle end end,
  ["PED::GET_VEHICLE_PED_IS_IN"] = function(p) if p == fake.player then return fake.player_vehicle end end,
  ["PED::IS_PED_IN_ANY_VEHICLE"] = function(p) return p == fake.player and fake.player_vehicle ~= nil end,
  ["PED::SET_PED_INTO_VEHICLE"] = function(p, v) if p == fake.player then fake.player_vehicle = v end end,
  ["ENTITY::DOES_ENTITY_EXIST"] = function(e) return e ~= nil and not e.deleted end,
  ["ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY"] = function(e) return e ~= nil and fake.collision end,
  ["ENTITY::GET_ENTITY_COORDS"] = function(e) return e and copy(e.pos) or {x = 0, y = 0, z = 0} end,
  ["ENTITY::GET_ENTITY_HEADING"] = function(e) return e and e.heading or 0 end,
  ["ENTITY::SET_ENTITY_HEADING"] = function(e, h) if e then e.heading = h end end,
  ["ENTITY::SET_ENTITY_COORDS"] = function(e, v) if e then e.pos = copy(v) end end,
  ["ENTITY::FREEZE_ENTITY_POSITION"] = function(e, on) if e then e.frozen = on end end,
  ["ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS"] = function(e, o)
    local p, h = e and e.pos or {x = 0, y = 0, z = 0}, e and e.heading or 0  -- heading in radians, as in the game
    return {x = p.x + o.x * math.cos(h) - o.y * math.sin(h), y = p.y + o.x * math.sin(h) + o.y * math.cos(h), z = p.z + o.z}
  end,
}

-- ---- checks shared with ViceHook ------------------------------------------------------------------------------

local function fail(msg) error(msg, 3) end
local function checkVector(v, what)
  if type(v) ~= "table" then fail(what .. ": a vector is a table {x=, y=, z=}") end
  for _, k in ipairs({"x", "y", "z"}) do
    if type(v[k]) ~= "number" then fail(what .. ": a vector needs a number in ." .. k) end
  end
end
local function checkArg(c, v, name, i)
  local what = name .. " argument " .. i
  if c == "E" then
    if v ~= nil and not isEntity(v) then fail(what .. ": an entity or nil, not " .. type(v)) end
  elseif c == "V" then checkVector(v, what)
  elseif c == "f" then if type(v) ~= "number" then fail(what .. ": a number") end
  elseif c == "b" then
    if type(v) ~= "boolean" and math.type(v) ~= "integer" then fail(what .. ": a boolean") end
  elseif math.type(v) ~= "integer" and not (c == "a" and type(v) == "boolean") then
    fail(what .. ": an integer, not " .. (math.type(v) or type(v)))
  end
end
local ZERO = {v = nil, E = nil, i = 0, f = 0.0, b = false, h = 0, a = 0}
local function safeName(n)
  if type(n) ~= "string" or n == "" or #n > 64 or n:find("^%.") or n:find("%.$") or n:find("%.%.")
      or n:find("[^%w%-_%.]") then return false end
  return not DEVICES[(n:match("^[^%.]*")):lower()]
end
local function checkName(n)
  if not safeName(n) then
    fail('"' .. tostring(n) .. "\" is not a file name in the mod's folder (letters, digits, - _ . only; no folders)")
  end
end
local function keyKnown(k)
  if type(k) ~= "string" then return false end
  k = k:upper()
  return k:find("^%w$") or k:find("^F%d%d?$") and tonumber(k:sub(2)) <= 24 or k:find("^NUMPAD%d$") or KEYS[k]
end

-- ---- the API ----------------------------------------------------------------------------------------------------

local function api()
  local vh, mod = {}, fake.mod

  function vh.native(name, ...)
    local sig = signatures[name]
    if not sig then fail("no native " .. tostring(name) .. " in natives.h (names are NAMESPACE::NAME)") end
    local n = select("#", ...)
    if n ~= #sig - 1 then fail(name .. " takes " .. (#sig - 1) .. " arguments, not " .. n) end
    local args = table.pack(...)
    for i = 1, n do checkArg(sig:sub(i + 1, i + 1), args[i], name, i) end
    fake.calls[#fake.calls + 1] = {name = name, args = args}
    local f = fake.natives[name] or builtin[name]
    if f then return f(...) end
    local r = sig:sub(1, 1)
    if r == "V" then return {x = 0, y = 0, z = 0} end
    return ZERO[r]
  end

  local Page = {}
  Page.__index = Page
  local function add(p, kind, label, t)
    if getmetatable(p) ~= Page then fail("call it as page:" .. kind .. "(...)") end
    if type(label) ~= "string" then fail("an item needs a label (a string)") end
    if #p.items >= 2000 then fail("a page has at most 2000 items") end
    t.kind, t.label = kind, label
    p.items[#p.items + 1] = t
  end
  local function fn(f, optional)
    if f == nil and optional then return nil end
    if type(f) ~= "function" then fail("a function was expected") end
    return f
  end
  function Page:action(label, f) add(self, "action", label, {fn = fn(f)}) end
  function Page:toggle(label, on, f) add(self, "toggle", label, {on = not not on, fn = fn(f, true)}) end
  function Page:choice(label, options, at, f)
    if type(options) ~= "table" or #options == 0 then fail("a choice needs at least one option") end
    local o = {}
    for i, v in ipairs(options) do o[i] = tostring(v) end
    at = math.max(1, math.min(at or 1, #o))
    add(self, "choice", label, {options = o, value = at, fn = fn(f, true)})
  end
  function Page:link(label, to)
    if getmetatable(to) ~= Page then fail("a link goes to a page of this mod") end
    add(self, "link", label, {page = to})
  end
  function Page:info(text) add(self, "info", text, {}) end
  function Page:clear() self.items = {} end
  function Page:title(t) self.name = t end
  function Page:open() fake.opened = self end

  function vh.page(title)
    if type(title) ~= "string" then fail("a page needs a title") end
    if #fake.pages >= 100 then fail("a mod has at most 100 pages") end
    local p = setmetatable({name = title, items = {}}, Page)
    fake.pages[#fake.pages + 1] = p
    return p
  end
  function vh.back() fake.backs = fake.backs + 1 end
  function vh.ask_text(title, start, f)
    if type(title) ~= "string" then fail("ask_text needs a title") end
    fake.asked = {title = title, start = start or "", fn = fn(f)}
  end
  function vh.hotkey(key, f)
    if not keyKnown(key) then fail('unknown key "' .. tostring(key) .. '" (names as in ViceMenu.ini: F7, NUMPAD5, K, ...)') end
    fake.keys[key:upper()] = fn(f, true)
  end
  function vh.on_frame(f) fake.frameFns[#fake.frameFns + 1] = fn(f) end
  function vh.notify(text) fake.notes[#fake.notes + 1] = tostring(text) end
  function vh.log(...)
    local t = table.pack(...)
    for i = 1, t.n do t[i] = tostring(t[i]) end
    fake.logs[#fake.logs + 1] = table.concat(t, "\t")
  end
  function vh.ticks() return fake.now end
  function vh.version() return fake.version end
  function vh.read_file(name) checkName(name) return fake.files[name] end
  function vh.write_file(name, text)
    checkName(name)
    if type(text) ~= "string" then fail("write_file writes a string") end
    fake.files[name] = text
  end

  local function spawn(kind)
    return function(model, pos, heading)
      if math.type(model) ~= "integer" then fail("a model key is an integer") end
      checkVector(pos, "spawn position")
      local m = fake.models[model]
      if not m or fake.refuse[model] then return nil end
      local own = {}
      for i, id in ipairs(m.parts or {}) do own[i] = id end
      local e = entity({model = model, kind = kind, pos = copy(pos), heading = heading or 0, parts = own})
      fake.entities[#fake.entities + 1] = e
      fake.spawned[#fake.spawned + 1] = e
      return e
    end
  end
  vh.spawn_vehicle, vh.spawn_ped, vh.spawn_object = spawn("vehicle"), spawn("ped"), spawn("object")
  function vh.model_key(e)
    if e ~= nil and not isEntity(e) then fail("model_key takes an entity") end
    return e and e.model or 0
  end
  function vh.model_name(key)
    local m = fake.models[key]
    if m then return m.name, m.kind end
    return nil
  end
  function vh.find_model(name)
    for key, m in pairs(fake.models) do if m.name == name then return key, m.kind end end
    return nil
  end
  -- Change model: the player becomes a new ped of the model; fake.own keeps their own character (nil: they are it).
  function vh.change_model(key)
    if math.type(key) ~= "integer" then fail("a model key is an integer") end
    local m = fake.models[key]
    if not m or m.kind ~= "ped" or fake.player_vehicle then return false end
    fake.own = fake.own or fake.player
    fake.player = entity({kind = "ped", model = key})
    return true
  end
  function vh.back_to_own()
    if not fake.own then return false end
    fake.player, fake.own = fake.own, nil
    return true
  end
  function vh.vehicle_parts(v)
    if v ~= nil and not isEntity(v) then fail("vehicle_parts takes an entity") end
    local t = {}
    for _, id in ipairs(v and v.parts or {}) do
      if fake.parts_full or (v.added and v.added[id]) then t[#t + 1] = id end
    end
    return t, fake.parts_full and v ~= nil
  end
  local function partArgs(what, v, id)
    if v ~= nil and not isEntity(v) then fail(what .. " takes an entity") end
    if math.type(id) ~= "integer" then fail("a part id is an integer") end
  end
  function vh.add_part(v, id)
    partArgs("add_part", v, id)
    if not v or not fake.part_ids[id] then return false end
    local slot = fake.part_slot[id]
    for i = #v.parts, 1, -1 do
      local have = v.parts[i]
      if have == id or (slot ~= nil and fake.part_slot[have] == slot) then table.remove(v.parts, i) end
    end
    v.parts[#v.parts + 1] = id
    v.added = v.added or {}
    v.added[id] = true
    return true
  end
  function vh.remove_part(v, id)
    partArgs("remove_part", v, id)
    if not v or id == 0 then return false end
    for i = #v.parts, 1, -1 do if v.parts[i] == id then table.remove(v.parts, i) end end
    return true
  end
  function vh.session() return fake.session end

  vh.mod = {folder = mod.folder, name = mod.name, version = mod.version, author = mod.author}
  return vh
end

-- The sandbox: what ViceHook leaves a mod.
local function sandbox(vh)
  local env = {vh = vh, _VERSION = _VERSION}
  for _, k in ipairs({"assert", "error", "ipairs", "next", "pairs", "pcall", "select", "tonumber", "tostring", "type",
      "xpcall", "rawequal", "rawget", "rawset", "rawlen", "setmetatable", "getmetatable", "collectgarbage"}) do
    env[k] = _G[k]
  end
  for _, lib in ipairs({"string", "table", "math", "utf8", "coroutine"}) do
    env[lib] = {}
    for k, v in pairs(_G[lib]) do env[lib][k] = v end
  end
  env.os = {time = os.time, clock = os.clock, date = os.date, difftime = os.difftime}
  env.load = function(chunk, name, _, ...)
    if select("#", ...) > 0 then return load(chunk, name, "t", ...) end
    return load(chunk, name, "t", env)
  end
  env.print = function(...) vh.log(...) end
  env._G = env
  return env
end

-- ---- driving it from a test -----------------------------------------------------------------------------------

local function readFile(path)
  local f = io.open(path, "rb")
  if not f then return nil end
  local s = f:read("a")
  f:close()
  return s
end

-- Everything back to the start: no mod, no files, a player standing at 0,0,0.
function fake.reset()
  fake.files, fake.models, fake.refuse, fake.part_ids = {}, {}, {}, setmetatable({}, {__index = function(_, id)
    return id > 0 end})
  fake.natives, fake.version, fake.now, fake.frame_ms, fake.dir = {}, "0.9.0", 0, 16, nil
  fake.part_slot, fake.parts_full, fake.collision, fake.session = {}, true, true, 0
  fake.restart(true)
end

-- A new game session: the world and the mod start again; files, models and settings stay.
function fake.restart(noLoad)
  fake.notes, fake.logs, fake.calls, fake.spawned, fake.entities = {}, {}, {}, {}, {}
  fake.pages, fake.keys, fake.frameFns, fake.backs, fake.opened, fake.asked = {}, {}, {}, 0, nil, nil
  fake.player = entity({kind = "ped", model = 1})
  fake.player_vehicle, fake.own = nil, nil
  fake.session = fake.session + 1
  if noLoad ~= true and fake.dir then fake.load(fake.dir) end
end

-- "Reload Lua mods": the mod starts again from its files; the world, the player and the game session stay.
function fake.reload()
  fake.pages, fake.keys, fake.frameFns, fake.opened, fake.asked = {}, {}, {}, nil, nil
  fake.load(assert(fake.dir, "no mod loaded"))
end

-- Runs DIR/main.lua as ViceHook does; DIR/manifest.ini gives vh.mod. Errors are raised (with file and line).
function fake.load(dir)
  fake.dir = dir
  local mod = {folder = dir:match("([^/\\]+)[/\\]?$"), version = "", author = ""}
  mod.name = mod.folder
  for line in (readFile(dir .. "/manifest.ini") or ""):gmatch("[^\r\n]+") do
    local k, v = line:match("^%s*([%w_]+)%s*=%s*(.-)%s*$")
    if k == "name" and v ~= "" then mod.name = v elseif k then mod[k == "min_vicehook" and "min" or k] = v end
  end
  fake.mod = mod
  local text = assert(readFile(dir .. "/main.lua"), "no " .. dir .. "/main.lua")
  local chunk = assert(load(text, "@" .. dir .. "/main.lua", "t", sandbox(api())))
  chunk()
end

function fake.page(title)
  for _, p in ipairs(fake.pages) do if p.name == title then return p end end
  error("no page \"" .. title .. "\"; pages: " .. fake.page_titles(), 2)
end
function fake.page_titles()
  local t = {}
  for _, p in ipairs(fake.pages) do t[#t + 1] = p.name end
  return table.concat(t, ", ")
end
function fake.labels(title)
  local t = {}
  for i, it in ipairs(fake.page(title).items) do t[i] = it.label end
  return t
end
function fake.item(title, label)
  for _, it in ipairs(fake.page(title).items) do if it.label == label then return it end end
  error("no item \"" .. label .. "\" on page \"" .. title .. "\"; items: " .. table.concat(fake.labels(title), " | "), 2)
end

-- Uses an item as the player would with Enter: an action runs, a toggle flips, a choice goes to its next option, a
-- link opens its page (fake.opened).
function fake.select(title, label)
  local it = fake.item(title, label)
  if it.kind == "action" then it.fn()
  elseif it.kind == "toggle" then
    it.on = not it.on
    if it.fn then it.fn(it.on) end
  elseif it.kind == "choice" then
    it.value = it.value % #it.options + 1
    if it.fn then it.fn(it.value) end
  elseif it.kind == "link" then fake.opened = it.page
  end
  return it
end
function fake.press(key)
  local f = fake.keys[key:upper()]
  if f then f() end
  return f ~= nil
end
function fake.frame(n)
  for _ = 1, n or 1 do
    fake.now = fake.now + fake.frame_ms
    for _, f in ipairs(fake.frameFns) do f() end
  end
end
function fake.answer(text)
  local a = assert(fake.asked, "the mod asked for no text")
  fake.asked = nil
  a.fn(text)
end
function fake.last_note() return fake.notes[#fake.notes] end
function fake.noted(pattern)
  for _, n in ipairs(fake.notes) do if n:find(pattern, 1, true) then return true end end
  return false
end
function fake.called(name)
  local t = {}
  for _, c in ipairs(fake.calls) do if c.name == name then t[#t + 1] = c end end
  return t
end

fake.reset()
return fake
