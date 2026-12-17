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
--   fake.draws                          what vh.draw drew in the last frame: {kind = "rect", x =, y =, ...} each
--   fake.textures[name]                 the id vh.texture gave a picture file (one in fake.files or the mod's folder)
--   fake.key("W", true)                 a key goes down (false: up), seen by vh.key_down now and by vh.key_pressed and
--                                       vh.on_key in the next fake.frame;  fake.pad_state = {a = true, lx = 0.5, ...}
--                                       (nil: no pad);  fake.mouse_state = {x =, y =, left = true, ...};
--                                       fake.blocked: what vh.block_input asked for in the last frame
--   fake.frame(n)                       also runs vh.after and vh.every functions that are due (fake.now moves
--                                       fake.frame_ms each frame) and wakes vh.wait;  fake.game_time: vh.game_time()
--   fake.event("player_died", "{}")     an event from the bus (a JSON text) for vh.on handlers in the next frame;
--                                       fake.emitted: what the mod sent with vh.emit ({name =, json =} each)
--   fake.files["store.json"]            vh.store's file, JSON text, as ViceHook keeps it
--   require("util")                     the mod's util.lua, else ../lib/util.lua (ViceHook's scripts\lib)
--   fake.imports["bank"] = {deposit = f}  what vh.import("bank") gives (the fake runs one mod); vh.exports: a table
--   vh.keep / vh.kept                   values that last through fake.reload() (as through an edit in the game)
--   fake.markers[id] = {pos =, entity =, style =, name =}   map markers;  fake.phone[id] = {icon =, shown = n}
--   fake.flow = {running =, ticking =, busy =, active = {ids}}  (nil: unreadable);  fake.flow_answer(line) -> ok, text
--   fake.saves_held (ms of the last vh.hold_saves), fake.autosave (true/false/nil), fake.weapons ({ped =, key =}),
--   fake.memory[address] = "bytes", fake.game_base
--   fake.hud[id] = {kind =, title =, text =, seconds =}   what vh.hud shows;  fake.objective: the objective line;
--                                       fake.pressed_prompt = id: vh.hud.pressed(id) is true
--   fake.sounds[id] = {file =, volume =, loop =, pos =, range =}   what vh.audio plays (a file in fake.files or the
--                                       mod's folder);  fake.camera = {x =, y =, z =};  fake.heard(id): its volume now
--   vh.ui                               the widgets, as in ViceMenu: drive them with fake.key, fake.mouse_state and
--                                       fake.pad_state, and fake.answer for vh.ui.text_input
--   fake.natives_by_id[0x...] = function(...)  your answer for vh.native by an id natives.lua doesn't name (it gets
--                                       the arguments as given, buffers included); without one it returns 0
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

local readFile  -- below

-- ---- the API ----------------------------------------------------------------------------------------------------

local function api()
  local vh, mod = {}, fake.mod

  function vh.native(name, ...)
    if math.type(name) == "integer" then  -- by id: natives.lua has names only, so an id is always "unknown" here
      fake.calls[#fake.calls + 1] = {id = name, args = table.pack(...)}
      local f = fake.natives_by_id[name]
      if f then return f(...) end
      return 0
    end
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

  function vh.page(title, kind)
    if type(title) ~= "string" then fail("a page needs a title") end
    if kind ~= nil and kind ~= "page" and kind ~= "settings" then fail('a page is "page" or "settings"') end
    if #fake.pages >= 100 then fail("a mod has at most 100 pages") end
    local p = setmetatable({name = title, items = {}, settings = kind == "settings"}, Page)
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

  -- vh.draw: recorded in fake.draws (the last frame's); the same checks as ViceHook.
  local function nums(what, ...)
    for i = 1, select("#", ...) do
      if type((select(i, ...))) ~= "number" then fail(what .. " argument " .. i .. ": a number") end
    end
  end
  local function rgba(c, what)
    if math.type(c) ~= "integer" then fail(what .. ": a colour is an integer 0xRRGGBBAA") end
  end
  local function drew(t) fake.draws[#fake.draws + 1] = t end
  vh.draw = {}
  function vh.draw.rect(x, y, w, h, c)
    nums("rect", x, y, w, h) rgba(c, "rect")
    drew({kind = "rect", x = x, y = y, w = w, h = h, color = c})
  end
  function vh.draw.line(x1, y1, x2, y2, width, c)
    nums("line", x1, y1, x2, y2, width) rgba(c, "line")
    drew({kind = "line", x1 = x1, y1 = y1, x2 = x2, y2 = y2, width = width, color = c})
  end
  function vh.draw.poly(points, c)
    if type(points) ~= "table" or #points % 2 ~= 0 or #points < 6 or #points > 128 then
      fail("a polygon is a list {x1, y1, x2, y2, ...} of 3 to 64 points")
    end
    for i, v in ipairs(points) do if type(v) ~= "number" then fail("polygon point " .. i .. " is not a number") end end
    rgba(c, "poly")
    drew({kind = "poly", points = points, color = c})
  end
  function vh.draw.text(text, x, y, size, c, align, font)
    if type(text) ~= "string" and type(text) ~= "number" then fail("text: a string") end
    nums("text", x, y, size) rgba(c, "text")
    align, font = align or 0, font or 0
    if math.type(align) ~= "integer" or align < 0 or align > 2 then fail("align is 0 (left), 1 (centre) or 2 (right)") end
    if math.type(font) ~= "integer" or font < 0 or font > 5 then fail("font is 0 to 5") end
    drew({kind = "text", text = tostring(text), x = x, y = y, size = size, color = c, align = align, font = font})
  end
  function vh.draw.image(id, x, y, w, h, opacity)
    if math.type(id) ~= "integer" then fail("image: a texture id from vh.texture") end
    nums("image", x, y, w, h or 0, opacity or 1)
    drew({kind = "image", id = id, x = x, y = y, w = w, h = h or 0, opacity = opacity or 1})
  end
  function vh.texture(name)
    checkName(name)
    if fake.files[name] == nil and not readFile((fake.dir or ".") .. "/" .. name) then return nil end
    if not fake.textures[name] then
      local n = 0
      for _ in pairs(fake.textures) do n = n + 1 end
      fake.textures[name] = n
    end
    return fake.textures[name]
  end
  local function keyArg(k)
    if not keyKnown(k) then fail('unknown key "' .. tostring(k) .. '" (names as in ViceMenu.ini: F7, NUMPAD5, K, ...)') end
    return k:upper()
  end
  function vh.key_down(k) return fake.held[keyArg(k)] == true end
  function vh.key_pressed(k) return fake.pressed[keyArg(k)] == true end
  function vh.on_key(f) fake.keyFns[#fake.keyFns + 1] = fn(f) end
  local BUTTONS = {"a", "b", "x", "y", "lb", "rb", "up", "down", "left", "right", "start", "back", "ls", "rs"}
  function vh.pad()
    if not fake.pad_state then return nil end
    local p = {lx = 0, ly = 0, rx = 0, ry = 0, lt = 0, rt = 0, buttons = 0}
    for _, b in ipairs(BUTTONS) do p[b] = false end
    for k, v in pairs(fake.pad_state) do p[k] = v end
    return p
  end
  function vh.mouse()
    if not fake.mouse_state then return nil end
    local m = {x = 0.5, y = 0.5, inside = true, left = false, right = false, middle = false}
    for k, v in pairs(fake.mouse_state) do m[k] = v end
    return m
  end
  function vh.block_input(what)
    if what ~= "keyboard" and what ~= "pad" and what ~= "mouse" then what = keyArg(what) end
    fake.blocked[#fake.blocked + 1] = what
  end
  local function addTimer(ms, f, every)
    if math.type(ms) ~= "integer" or ms < 0 then fail("the time is an integer of ms, 0 or more") end
    if every and ms == 0 then fail("vh.every needs a time over 0 ms") end
    fake.nextTimer = fake.nextTimer + 1
    fake.timers[#fake.timers + 1] = {id = fake.nextTimer, due = fake.now + ms, every = every and ms or nil, fn = fn(f)}
    return fake.nextTimer
  end
  function vh.after(ms, f) return addTimer(ms, f, false) end
  function vh.every(ms, f) return addTimer(ms, f, true) end
  function vh.cancel(id)
    for i, t in ipairs(fake.timers) do if t.id == id then table.remove(fake.timers, i) return true end end
    return false
  end
  function vh.wait(ms)
    ms = ms or 0
    if math.type(ms) ~= "integer" or ms < 0 then fail("the time is an integer of ms, 0 or more") end
    local co, main = coroutine.running()
    if main or not fake.threads[co] then fail("vh.wait works only inside a function vh.after or vh.every runs") end
    coroutine.yield(ms)
  end
  function vh.game_time() return fake.game_time end
  -- vh.json: the same rules as ViceHook's (lists 1..n, objects with string keys, 64 deep at most).
  local function encode(v, depth, out)
    local t = type(v)
    if v == nil then out[#out + 1] = "null"
    elseif t == "boolean" then out[#out + 1] = tostring(v)
    elseif math.type(v) == "integer" then out[#out + 1] = string.format("%d", v)
    elseif t == "number" then
      if v ~= v or v == math.huge or v == -math.huge then fail("vh.json.encode: a number that is not finite (nan or inf)") end
      local s = string.format("%.17g", v)
      out[#out + 1] = s:find("[%.eE]") and s or s .. ".0"
    elseif t == "string" then
      out[#out + 1] = '"' .. v:gsub('[%c"\\]', function(c)
        local named = {['"'] = '\\"', ["\\"] = "\\\\", ["\n"] = "\\n", ["\r"] = "\\r", ["\t"] = "\\t"}
        return named[c] or string.format("\\u%04x", c:byte())
      end) .. '"'
    elseif t == "table" then
      if depth >= 64 then fail("vh.json.encode: tables nested deeper than 64") end
      local n, count, listy, strs = #v, 0, true, true
      for k in pairs(v) do
        count = count + 1
        if type(k) ~= "string" then strs = false end
        if math.type(k) ~= "integer" or k < 1 or k > n then listy = false end
      end
      if count == 0 then out[#out + 1] = "[]"
      elseif listy and count == n then
        out[#out + 1] = "["
        for i = 1, n do if i > 1 then out[#out + 1] = "," end encode(v[i], depth + 1, out) end
        out[#out + 1] = "]"
      elseif strs then
        out[#out + 1] = "{"
        local first = true
        for k, x in pairs(v) do
          if not first then out[#out + 1] = "," end
          first = false
          encode(k, depth + 1, out) out[#out + 1] = ":" encode(x, depth + 1, out)
        end
        out[#out + 1] = "}"
      else fail("vh.json.encode: a table with keys that are neither 1..n nor all strings") end
    else fail("vh.json.encode: a " .. t .. " can't be JSON") end
  end
  local function decode(s)
    local i = 1
    local function ws() i = s:find("[^ \t\r\n]", i) or #s + 1 end
    local value
    local function str()
      local o = {}
      i = i + 1
      while true do
        local c = s:sub(i, i)
        if c == "" then error("a string that doesn't end", 0) end
        if c == '"' then i = i + 1 return table.concat(o) end
        if c:byte() < 32 then error("a control character in a string", 0) end
        if c == "\\" then
          local e = s:sub(i + 1, i + 1)
          local simple = {['"'] = '"', ["\\"] = "\\", ["/"] = "/", b = "\b", f = "\f", n = "\n", r = "\r", t = "\t"}
          if simple[e] then o[#o + 1] = simple[e] i = i + 2
          elseif e == "u" then
            local h = tonumber(s:sub(i + 2, i + 5):match("^%x%x%x%x$") or "", 16)
            if not h then error("a bad \\u escape", 0) end
            i = i + 6
            if h >= 0xD800 and h < 0xDC00 then
              local l = s:sub(i, i + 1) == "\\u" and tonumber(s:sub(i + 2, i + 5):match("^%x%x%x%x$") or "", 16)
              if not l or l < 0xDC00 or l > 0xDFFF then error("a lone surrogate in \\u", 0) end
              h, i = 0x10000 + ((h - 0xD800) << 10) + (l - 0xDC00), i + 6
            end
            o[#o + 1] = utf8.char(h)
          else error("a bad escape in a string", 0) end
        else o[#o + 1] = c i = i + 1 end
      end
    end
    value = function(depth)
      if depth > 64 then error("nested deeper than 64", 0) end
      ws()
      local c = s:sub(i, i)
      if c == '"' then return str() end
      for lit, v in pairs({["true"] = true, ["false"] = false}) do
        if s:sub(i, i + #lit - 1) == lit then i = i + #lit return v end
      end
      if s:sub(i, i + 3) == "null" then i = i + 4 return nil end
      if c == "[" then
        i = i + 1
        local t, k = {}, 0
        ws()
        if s:sub(i, i) == "]" then i = i + 1 return t end
        while true do
          k = k + 1
          t[k] = value(depth + 1)
          ws()
          local d = s:sub(i, i)
          i = i + 1
          if d == "]" then return t end
          if d ~= "," then error("a list that is not closed with ]", 0) end
        end
      end
      if c == "{" then
        i = i + 1
        local t = {}
        ws()
        if s:sub(i, i) == "}" then i = i + 1 return t end
        while true do
          ws()
          if s:sub(i, i) ~= '"' then error("an object key that is not a string", 0) end
          local k = str()
          ws()
          if s:sub(i, i) ~= ":" then error("a key without a : after it", 0) end
          i = i + 1
          t[k] = value(depth + 1)
          ws()
          local d = s:sub(i, i)
          i = i + 1
          if d == "}" then return t end
          if d ~= "," then error("an object that is not closed with }", 0) end
        end
      end
      local num = s:match("^-?[%d%.eE+-]+", i)
      if num and math.tointeger(tonumber(num)) ~= nil and not num:find("[%.eE]") then i = i + #num return math.tointeger(tonumber(num)) end
      if num and tonumber(num) then i = i + #num return tonumber(num) + 0.0 end
      error("not JSON", 0)
    end
    local ok, v = pcall(function()
      local r = value(0)
      ws()
      if i <= #s then error("more text after the value", 0) end
      return r
    end)
    if ok then return v end
    return nil, v .. " (at byte " .. (i - 1) .. ")"
  end
  vh.json = {}
  function vh.json.encode(v) local out = {} encode(v, 0, out) return table.concat(out) end
  function vh.json.decode(s)
    if type(s) ~= "string" then fail("vh.json.decode takes a string") end
    return decode(s)
  end
  -- vh.store: one JSON object in fake.files["store.json"]; a broken one is moved to store.json.bad.
  local function store()
    if not fake.storeTable then
      local text = fake.files["store.json"]
      local t = text and vh.json.decode(text)
      if text and type(t) ~= "table" then
        fake.files["store.json.bad"], fake.files["store.json"] = text, nil
        fake.logs[#fake.logs + 1] = "store.json could not be read: kept as store.json.bad, the store starts empty"
      end
      fake.storeTable = type(t) == "table" and t or {}
    end
    return fake.storeTable
  end
  local function key(k)
    if type(k) ~= "string" or #k == 0 or #k > 256 then fail("a store key is a string of 1 to 256 bytes") end
    return k
  end
  local function save()
    local json = vh.json.encode(store())
    fake.files["store.json"] = json == "[]" and "{}" or json
  end
  vh.store = {}
  function vh.store.get(k, default)
    local v = store()[key(k)]
    if v == nil then return default end
    return v
  end
  function vh.store.set(k, v)
    key(k)
    store()[k] = vh.json.decode(vh.json.encode(v))
    save()
  end
  function vh.store.delete(k) store()[key(k)] = nil save() end
  vh.exports = {}
  function vh.keep(name, v)
    if type(name) ~= "string" then fail("vh.keep takes a name") end
    fake.kept[name] = v ~= nil and vh.json.encode(v) or nil
  end
  function vh.kept(name)
    local j = fake.kept[name]
    return j and (vh.json.decode(j))
  end
  local STYLES = {waypoint = 0x85C4987B, friendly = 0xFAAB68A9, objective = 0x1857A152, safehouse = 0xFA79D23F}
  local function style(s)
    if s == nil then return STYLES.waypoint end
    if math.type(s) == "integer" then return s end
    return STYLES[s] or fail('marker style "' .. tostring(s) .. '": waypoint, friendly, objective, safehouse, or a style hash')
  end
  local function marker(t) fake.nextTimer = fake.nextTimer + 1 fake.markers[fake.nextTimer] = t return fake.nextTimer end
  function vh.marker_add(pos, s) checkVector(pos, "marker position") return marker({pos = copy(pos), style = style(s)}) end
  function vh.marker_add_for(e, s) return e and marker({entity = e, style = style(s)}) or nil end
  function vh.marker_move(id, pos) checkVector(pos, "marker position") local m = fake.markers[id] if m then m.pos = copy(pos) end return m ~= nil end
  function vh.marker_remove(id) local m = fake.markers[id] fake.markers[id] = nil return m ~= nil end
  function vh.marker_name(id, label) local m = fake.markers[id] if m then m.name = label end return m ~= nil end
  function vh.phone_app_add(id, icon) fake.phone[id] = {icon = icon, shown = 0} return true end
  function vh.phone_app_remove(id) local p = fake.phone[id] fake.phone[id] = nil return p ~= nil end
  function vh.phone_app_shown(id) return fake.phone[id] and fake.phone[id].shown or nil end
  function vh.flow_state()
    local f = fake.flow
    return f and {running = f.running ~= false, ticking = f.ticking ~= false, busy = f.busy == true, active = #(f.active or {})}
  end
  function vh.flow_active() return fake.flow and {table.unpack(fake.flow.active or {})} or nil end
  function vh.flow(line) return fake.flow_answer(line or "") end
  -- vh.audio: recorded in fake.sounds; play_at is as loud as ViceHook makes it, from fake.camera (fake.heard)
  local function playSound(name, opts, pos, range)
    checkName(name)
    if opts ~= nil and type(opts) ~= "table" then fail("vh.audio: the options are a table") end
    opts = opts or {}
    if fake.files[name] == nil and not readFile((fake.dir or ".") .. "/" .. name) then return nil, "not a sound file Windows can read" end
    local n = 0
    for _ in pairs(fake.sounds) do n = n + 1 end
    if n >= 16 then fail("vh.audio: a mod plays at most 16 sounds at once") end
    local v = math.max(0, math.min(1, tonumber(opts.volume) or 1))
    fake.nextTimer = fake.nextTimer + 1
    fake.sounds[fake.nextTimer] = {file = name, volume = v, loop = opts.loop and true or false, pos = pos and copy(pos), range = range}
    return fake.nextTimer
  end
  vh.audio = {}
  function vh.audio.play(name, opts) return playSound(name, opts) end
  function vh.audio.play_at(name, pos, range, opts)
    checkVector(pos, "sound position")
    range = range or 30
    if type(range) ~= "number" or range <= 0 then fail("the range is in metres, above 0") end
    return playSound(name, opts, pos, range)
  end
  function vh.audio.stop(id) local s = fake.sounds[id] fake.sounds[id] = nil return s ~= nil end
  function vh.audio.volume(id, v)
    if type(v) ~= "number" then fail("vh.audio.volume: a number, 0 to 1") end
    local s = fake.sounds[id]
    if s then s.volume = math.max(0, math.min(1, v)) end
    return s ~= nil
  end
  -- vh.hud: recorded in fake.hud ({kind =, title =, text =, seconds =} by id); fake.objective is the objective line
  local function hudText(t, max)
    if type(t) ~= "string" or #t == 0 or #t > max or t:find("[%c\127]") then fail("vh.hud: a text of 1 to " .. max .. " bytes, no control characters") end
    return t
  end
  local function hudSeconds(s, def)
    s = s == nil and def or s
    if type(s) ~= "number" or s <= 0 or s > 60 then fail("vh.hud: 0 to 60 seconds") end
    return s
  end
  local function shown(kind, title, text, seconds)
    fake.nextTimer = fake.nextTimer + 1
    fake.hud[fake.nextTimer] = {kind = kind, title = title, text = text, seconds = seconds}
    return fake.nextTimer
  end
  vh.hud = {}
  function vh.hud.objective(text, seconds) fake.objective = hudText(text, 255) return true end
  function vh.hud.objective_clear() fake.objective = "" end
  function vh.hud.objective_text() return fake.objective end
  function vh.hud.hint(body, title, seconds) return shown("hint", title and hudText(title, 255), hudText(body, 255), hudSeconds(seconds, 8)) end
  function vh.hud.subtitle(text, seconds) return shown("subtitle", nil, hudText(text, 511), hudSeconds(seconds, 4)) end
  function vh.hud.tip(text, seconds) return shown("tip", nil, hudText(text, 255), hudSeconds(seconds, 7.5)) end
  function vh.hud.toast(text, seconds) return shown("toast", nil, hudText(text, 255), hudSeconds(seconds, 5)) end
  function vh.hud.prompt(text) return shown("prompt", nil, hudText(text, 255), 0) end
  function vh.hud.pressed(id) return fake.pressed_prompt == id end
  function vh.hud.clear(id, kind)
    if kind ~= "hint" and kind ~= "subtitle" and kind ~= "tip" and kind ~= "toast" and kind ~= "prompt" then fail("vh.hud.clear: hint, subtitle, tip, toast or prompt") end
    fake.hud[id] = nil
  end
  function vh.hold_saves(ms)
    if math.type(ms) ~= "integer" or ms < 0 or ms > 600000 then fail("vh.hold_saves: 0 to 600000 ms") end
    fake.saves_held = ms
    return 0
  end
  function vh.autosave_running() return fake.autosave end
  function vh.give_weapon(ped, key)
    fake.weapons[#fake.weapons + 1] = {ped = ped, key = type(key) == "string" and vh.joaat(key) or key}
    return ped ~= nil
  end
  function vh.mem_read(at, n)
    if math.type(n) ~= "integer" or n < 1 or n > 4096 then fail("vh.mem_read reads 1 to 4096 bytes") end
    local b = fake.memory[at]
    return b and b:sub(1, n) or nil
  end
  function vh.game_base() return fake.game_base end
  function vh.perf() return fake.perf_ms or 0, fake.perf_ms or 0 end
  vh.api = 2
  function vh.has(path)
    local t = vh
    for part in tostring(path):gmatch("[^%.]+") do
      if type(t) ~= "table" then return false end
      t = t[part]
    end
    return t ~= nil and path ~= ""
  end
  function vh.joaat(s)
    if type(s) ~= "string" then fail("vh.joaat takes a string") end
    local h = 0
    for c in s:lower():gmatch(".") do
      h = (h + c:byte()) & 0xFFFFFFFF
      h = (h + (h << 10)) & 0xFFFFFFFF
      h = h ~ (h >> 6)
    end
    h = (h + (h << 3)) & 0xFFFFFFFF
    h = h ~ (h >> 11)
    return (h + (h << 15)) & 0xFFFFFFFF
  end
  vh.model_hash = vh.joaat
  -- vh.buffer: the same methods and bounds as ViceHook's, over a byte string.
  local Buffer = {}
  Buffer.__index = Buffer
  local function span(b, off, n)
    if math.type(off) ~= "integer" or off < 0 or off + n > #b.bytes then
      fail("offset " .. tostring(off) .. " and " .. n .. " bytes are past the buffer's " .. #b.bytes)
    end
  end
  local function getter(fmt, n) return function(b, off) span(b, off, n) return (string.unpack(fmt, b.bytes, off + 1)) end end
  local function setter(fmt, n)
    return function(b, off, v)
      span(b, off, n)
      b.bytes = b.bytes:sub(1, off) .. string.pack(fmt, v) .. b.bytes:sub(off + n + 1)
    end
  end
  Buffer.i32, Buffer.u32, Buffer.i64, Buffer.f32, Buffer.u8 = getter("<i4", 4), getter("<I4", 4), getter("<i8", 8), getter("<f", 4), getter("B", 1)
  Buffer.set_i32, Buffer.set_u32, Buffer.set_i64, Buffer.set_f32, Buffer.set_u8 = setter("<i4", 4), setter("<I4", 4), setter("<i8", 8), setter("<f", 4), setter("B", 1)
  function Buffer.vector(b, off) span(b, off, 12) local x, y, z = string.unpack("<fff", b.bytes, off + 1) return {x = x, y = y, z = z} end
  function Buffer.string(b, off) span(b, off, 0) return (b.bytes:sub(off + 1):match("^[^%z]*")) end
  function Buffer.size(b) return #b.bytes end
  function vh.buffer(n)
    if math.type(n) ~= "integer" or n < 1 or n > 65536 then fail("a buffer is 1 to 65536 bytes") end
    return setmetatable({bytes = string.rep("\0", n)}, Buffer)
  end
  function vh.import(folder) return fake.imports[folder] end
  -- Events: vh.emit goes to fake.emitted and, as with ViceHook's bus, to every vh.on handler in the next fake.frame.
  local function eventName(n, star)
    return type(n) == "string" and ((star and n == "*") or (#n >= 1 and #n <= 128 and not n:find("[^%w_:%.%-]")))
  end
  function vh.on(name, f)
    if not eventName(name, true) then fail('"' .. tostring(name) .. '" is not an event name (1 to 128 letters, digits, _ : . -, or *)') end
    fake.nextTimer = fake.nextTimer + 1
    fake.eventSubs[#fake.eventSubs + 1] = {id = fake.nextTimer, name = name, fn = fn(f)}
    return fake.nextTimer
  end
  function vh.off(id)
    for i, s in ipairs(fake.eventSubs) do if s.id == id then table.remove(fake.eventSubs, i) return true end end
    return false
  end
  function vh.emit(name, v)
    if not eventName(name) then fail('"' .. tostring(name) .. '" is not an event name (1 to 128 letters, digits, _ : . -)') end
    local json = vh.json.encode(v)
    if #json > 32 * 1024 then fail("vh.emit: the payload is " .. #json .. " bytes as JSON, over 32 KiB") end
    fake.emitted[#fake.emitted + 1] = {name = name, json = json}
    fake.event(name, json)
    return true
  end

  function vh.text_width(text, size)
    nums("text_width", size)
    return #tostring(text) * size * 0.5  -- about half the height a letter: a stand-in, not the game's font
  end

  dofile(here .. "vh.lua")(vh)  -- ViceMenu's own vh.ui and vh.settings (menu/vh.lua); widgets draw into fake.draws
  fake.mod_vh = vh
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
  local loaded = {}
  env.require = function(name)
    if type(name) ~= "string" or #name > 128 or not name:find("^[%w_%-]+$") and not name:find("^[%w_%-]+[%w_%-%.]*[%w_%-]$")
        or name:find("%.%.") then
      error('require "' .. tostring(name) .. '": a module name is letters, digits, _ and -, in parts joined by dots', 2)
    end
    if loaded[name] ~= nil then return loaded[name] end
    local rel = name:gsub("%.", "/") .. ".lua"
    local dir = fake.dir or "."
    local text, chunk = readFile(dir .. "/" .. rel), "@" .. fake.mod.folder .. "/" .. rel
    if not text then text, chunk = readFile(dir .. "/../lib/" .. rel), "@lib/" .. rel end
    if not text then error('require "' .. name .. '": no ' .. rel .. " in the mod's folder or in scripts\\lib", 2) end
    loaded[name] = true
    local r = assert(load(text, chunk, "t", env))(name)
    if r == nil then r = true end
    loaded[name] = r
    return r
  end
  env._G = env
  return env
end

-- ---- driving it from a test -----------------------------------------------------------------------------------

function readFile(path)
  local f = io.open(path, "rb")
  if not f then return nil end
  local s = f:read("a")
  f:close()
  return s
end

-- Everything back to the start: no mod, no files, a player standing at 0,0,0.
function fake.reset()
  fake.kept = {}
  fake.files, fake.models, fake.refuse, fake.part_ids = {}, {}, {}, setmetatable({}, {__index = function(_, id)
    return id > 0 end})
  fake.natives, fake.version, fake.now, fake.frame_ms, fake.dir = {}, "0.9.0", 0, 16, nil
  fake.textures = {}
  fake.part_slot, fake.parts_full, fake.collision, fake.session = {}, true, true, 0
  fake.restart(true)
end

-- How loud sound ID is now: its volume, and for play_at, straight down to silence at its range from fake.camera
function fake.heard(id)
  local s = fake.sounds[id]
  if not s then return nil end
  if not s.pos then return s.volume end
  local c = fake.camera
  local d = math.sqrt((c.x - s.pos.x) ^ 2 + (c.y - s.pos.y) ^ 2 + (c.z - s.pos.z) ^ 2)
  return d >= s.range and 0 or s.volume * (1 - d / s.range)
end

-- A new game session: the world and the mod start again; files, models and settings stay.
function fake.restart(noLoad)
  fake.notes, fake.logs, fake.calls, fake.spawned, fake.entities, fake.draws = {}, {}, {}, {}, {}, {}
  fake.held, fake.pressed, fake.keyQueue, fake.keyFns, fake.blocked = {}, {}, {}, {}, {}
  fake.pad_state, fake.mouse_state = nil, {x = 0.5, y = 0.5}
  fake.timers, fake.waits, fake.threads, fake.nextTimer, fake.game_time = {}, {}, setmetatable({}, {__mode = "k"}), 0, 0
  fake.eventSubs, fake.eventQueue, fake.emitted, fake.imports, fake.natives_by_id = {}, {}, {}, {}, {}
  fake.markers, fake.phone, fake.weapons, fake.memory, fake.game_base = {}, {}, {}, {}, 0x140000000
  fake.flow, fake.autosave, fake.saves_held = nil, false, nil
  fake.sounds, fake.camera = {}, {x = 0, y = 0, z = 0}
  fake.hud, fake.objective, fake.pressed_prompt = {}, "", nil
  fake.flow_answer = function(line) return false, "flow: no story flow in the stand-in game (" .. line .. ")" end
  fake.pages, fake.keys, fake.frameFns, fake.backs, fake.opened, fake.asked = {}, {}, {}, 0, nil, nil
  fake.player = entity({kind = "ped", model = 1})
  fake.player_vehicle, fake.own = nil, nil
  fake.session = fake.session + 1
  if noLoad ~= true and fake.dir then fake.load(fake.dir) end
end

-- "Reload Lua mods": the mod starts again from its files; the world, the player and the game session stay.
function fake.reload()
  fake.pages, fake.keys, fake.frameFns, fake.opened, fake.asked, fake.keyFns = {}, {}, {}, nil, nil, {}
  fake.timers, fake.waits, fake.eventSubs, fake.sounds = {}, {}, {}, {}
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
  fake.mod, fake.storeTable = mod, nil
  if tonumber(mod.min_api or "") and tonumber(mod.min_api) > 2 then
    error("the mod needs Lua API " .. mod.min_api .. " or newer (this ViceMenu has 2)", 2)
  end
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
function fake.key(k, down)
  k = k:upper()
  if down and not fake.held[k] then fake.pressed[k] = true end
  fake.held[k] = down or nil
  fake.keyQueue[#fake.keyQueue + 1] = {k, down}
end
local function resume(co)
  local ok, ms = coroutine.resume(co)
  if not ok then error(ms, 0) end
  if coroutine.status(co) == "suspended" then fake.waits[#fake.waits + 1] = {co = co, due = fake.now + (ms or 0)} end
end
function fake.event(name, json) fake.eventQueue[#fake.eventQueue + 1] = {name, json} end
function fake.frame(n)
  for _ = 1, n or 1 do
    local evs = fake.eventQueue
    fake.eventQueue = {}
    for _, e in ipairs(evs) do
      for _, s in ipairs(fake.eventSubs) do
        if s.name == "*" or s.name == e[1] then
          local v, why = fake.mod_vh.json.decode(e[2])
          if why then v = e[2] end
          s.fn(e[1], v)
        end
      end
    end
    fake.now = fake.now + fake.frame_ms
    fake.draws, fake.blocked = {}, {}
    local due = {}
    for _, t in ipairs(fake.timers) do if t.due <= fake.now then due[#due + 1] = t end end
    for _, t in ipairs(due) do
      if t.every then t.due = math.max(t.due + t.every, fake.now + 1)
      else for i, x in ipairs(fake.timers) do if x == t then table.remove(fake.timers, i) break end end end
      local co = coroutine.create(t.fn)
      fake.threads[co] = true
      resume(co)
    end
    local ready, waits = {}, {}
    for _, w in ipairs(fake.waits) do if w.due <= fake.now then ready[#ready + 1] = w else waits[#waits + 1] = w end end
    fake.waits = waits
    for _, w in ipairs(ready) do resume(w.co) end
    local q = fake.keyQueue
    fake.keyQueue = {}
    for _, e in ipairs(q) do for _, f in ipairs(fake.keyFns) do f(e[1], e[2]) end end
    for _, f in ipairs(fake.frameFns) do f() end
    fake.pressed = {}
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
