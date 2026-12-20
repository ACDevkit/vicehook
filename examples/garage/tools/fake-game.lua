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
--   fake.plate_ms, fake.plate           a car vh.spawn_vehicle made gets its plate drawn fake.plate_ms (1000) after;
--                                       until then vh.vehicle_plate_set works. A plate nobody set reads fake.plate
--                                       ("FAKE  01"), and a car from fake.vehicle has its plate drawn already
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
--                                       fake.pressed_prompt = id: vh.hud.pressed(id) is true;
--                                       fake.choices[id] (vh.hud.choices), fake.chosen[id] = n: the one picked
--   fake.platform ("windows"), fake.screen ({1280, 720}), fake.missions ({{node =, title =, ...}}), fake.fonts,
--   fake.pictures (vh.pixels' pictures, {w =, h =, bytes =}), fake.anims[vh.joaat(dict)] = true (a loaded animation
--                                       dictionary), fake.playing[ped] = {dict =, clip =, loop =}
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
      local e = entity({model = model, kind = kind, pos = copy(pos), heading = heading or 0, parts = own,
        made = kind == "vehicle" and fake.now or nil})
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
    if math.type(font) ~= "integer" or font < 0 or (font > 5 and font < 64) then fail("font is 0 to 5, or a number vh.font gave") end
    drew({kind = "text", text = tostring(text), x = x, y = y, size = size, color = c, align = align, font = font})
  end
  -- vh.text_style: the fields by name, an unknown one an error; the styles kept in fake.text_styles (a number each)
  fake.text_styles = fake.text_styles or {}
  local styleNums = {size = 1, outline = 1, shadow_x = 1, shadow_y = 1, shadow_blur = 1, tracking = 1, line_spacing = 1}
  local styleCols = {color = 1, gradient = 1, outline_color = 1, shadow_color = 1}
  function vh.text_style(f)
    if type(f) ~= "table" then fail("vh.text_style takes a table") end
    local st = {size = 0.025, color = 0xFFFFFFFF, font = 0, align = 0, fit = "line", kerning = true}
    for k, v in pairs(f) do
      if styleNums[k] then nums("text_style " .. k, v)
      elseif styleCols[k] then rgba(v, "text_style " .. k)
      elseif k == "font" then
        if math.type(v) ~= "integer" or v < 0 or (v > 5 and v < 64) then fail("font is 0 to 5, or a number vh.font gave") end
      elseif k == "align" then
        if math.type(v) ~= "integer" or v < 0 or v > 2 then fail("align is 0 (left), 1 (centre) or 2 (right)") end
      elseif k == "fit" then
        if v ~= "line" and v ~= "wrap" and v ~= "shrink" then fail('fit is "line", "wrap" or "shrink"') end
      elseif k == "kerning" then v = not not v
      else fail("vh.text_style has no field " .. tostring(k)) end
      st[k] = v
    end
    if #fake.text_styles >= 256 then return nil, "256 styles made already, or a number that isn't one" end
    fake.text_styles[#fake.text_styles + 1] = st
    return #fake.text_styles - 1
  end
  local function styleArg(style)
    if math.type(style) ~= "integer" then fail("a style is a number from vh.text_style") end
  end
  -- vh.layer_begin and the rest: a layer is the list of what was drawn while it recorded; vh.draw.layer draws it again
  fake.layers = fake.layers or {}
  local recording
  function vh.layer_begin(layer)
    if recording then return nil, "a layer is being recorded already, or 1024 are made" end
    if layer ~= nil and fake.layers[layer] == nil then fail("layer " .. tostring(layer) .. " isn't one of this mod's") end
    layer = layer or #fake.layers + 1
    recording = {layer = layer, from = #fake.draws + 1}
    return layer
  end
  function vh.layer_end()
    if not recording then return end
    local got = {}
    for i = recording.from, #fake.draws do got[#got + 1] = fake.draws[i]; fake.draws[i] = nil end
    fake.layers[recording.layer] = got
    recording = nil
  end
  function vh.layer_free(layer)
    if fake.layers[layer] == nil or fake.layers[layer] == false then return false end
    if fake.phone_layer == layer then fake.phone_layer = nil end  -- off the phone before it goes
    fake.layers[layer] = false
    return true
  end
  -- vh.phone: fake.phone_open = true makes the phone open; the layer that is its screen is fake.phone_layer (what it drew is in
  -- fake.layers[fake.phone_layer])
  vh.phone = {}
  function vh.phone.is_open() return fake.phone_open == true end
  function vh.phone.show(layer)
    if math.type(layer) ~= "integer" then fail("vh.phone.show: a layer number from vh.layer_begin") end
    if not fake.layers[layer] then return nil, "that isn't one of this mod's layers (vh.layer_begin makes one)" end
    fake.phone_layer = layer
    return true
  end
  function vh.phone.hide()
    if fake.phone_layer == nil then return false end
    fake.phone_layer = nil
    return true
  end
  function vh.phone.screen() return {w = 512, h = 1024} end
  -- fake.phone_home = {ids...} is what the phone's home screen shows; fake.phone_focus = id is the tile that has focus
  function vh.phone.home_apps()
    local out = {}
    for i, id in ipairs(fake.phone_home or {}) do out[i] = id end
    return out
  end
  function vh.phone.selected_app() return fake.phone_focus end
  -- fake.phone_badges = {[id] = true} marks the tiles that carry the red dot; fake.phone_wallpaper is the {dictionary, texture} that holds it
  function vh.phone.home_status()
    local out = {}
    for i, id in ipairs(fake.phone_home or {}) do out[i] = {id = id, badge = (fake.phone_badges or {})[id] == true} end
    return out
  end
  function vh.phone.wallpaper_set(dictionary, texture)
    if type(dictionary) ~= "string" or type(texture) ~= "string" then fail("vh.phone.wallpaper_set: a dictionary and a texture name") end
    fake.phone_wallpaper = {dictionary, texture}
    return true
  end
  function vh.phone.wallpaper_restore()
    if not fake.phone_wallpaper then return false end
    fake.phone_wallpaper = nil
    return true
  end
  function vh.draw.layer(layer, dx, dy)
    if math.type(layer) ~= "integer" then fail("layer: a number from vh.layer_begin") end
    nums("layer", dx or 0, dy or 0)
    if fake.layers[layer] then drew({kind = "layer", layer = layer, dx = dx or 0, dy = dy or 0}) end
  end
  function vh.draw.gradient(x, y, w, h, from, to, across, radius, line)
    nums("gradient", x, y, w, h, radius or 0, line or 0)
    rgba(from, "gradient")
    rgba(to, "gradient")
    if not (w > 0) or not (h > 0) then return end
    drew({kind = "gradient", x = x, y = y, w = w, h = h, from = from, to = to, across = across and true or false,
      radius = radius or 0, line = line or 0})
  end
  function vh.draw.blur(x, y, w, h, strength, c)
    nums("blur", x, y, w, h, strength)
    if c ~= nil then rgba(c, "blur") end
    if not (w > 0) or not (h > 0) or not (strength >= 0) or strength > 1 then return end
    drew({kind = "blur", x = x, y = y, w = w, h = h, strength = strength, color = c or 0})
  end
  function vh.draw.text_styled(text, x, y, w, h, style)
    if type(text) ~= "string" and type(text) ~= "number" then fail("text_styled: a string") end
    nums("text_styled", x, y, w, h) styleArg(style)
    drew({kind = "text_styled", text = tostring(text), x = x, y = y, w = w, h = h, style = style})
  end
  function vh.draw.game_text(font, text, x, y, w, h, style)
    if type(font) ~= "string" then fail("game_text: the game font's name") end
    if type(text) ~= "string" and type(text) ~= "number" then fail("game_text: a string") end
    nums("game_text", x, y, w, h) styleArg(style)
    drew({kind = "game_text", font = font, text = tostring(text), x = x, y = y, w = w, h = h, style = style})
  end
  function vh.draw.image(id, x, y, w, h, opacity)
    if math.type(id) ~= "integer" then fail("image: a texture id from vh.texture") end
    nums("image", x, y, w, h or 0, opacity or 1)
    drew({kind = "image", id = id, x = x, y = y, w = w, h = h or 0, opacity = opacity or 1})
  end
  function vh.draw.image_part(id, sx, sy, sw, sh, x, y, w, h, opacity)
    if math.type(id) ~= "integer" then fail("image_part: a texture id") end
    nums("image_part", sx, sy, sw, sh, x, y, w, h or 0, opacity or 1)
    if not (sw > 0) or not (sh > 0) or sx ~= sx or sy ~= sy then return end
    drew({kind = "image_part", id = id, sx = sx, sy = sy, sw = sw, sh = sh, x = x, y = y, w = w, h = h or 0, opacity = opacity or 1})
  end
  -- vh.draw.image_part_sdf: the part of a distance field picture, sharp, in a colour; SPREAD is the field's reach (0 to 64)
  function vh.draw.image_part_sdf(id, sx, sy, sw, sh, x, y, w, h, c, spread)
    if math.type(id) ~= "integer" then fail("image_part_sdf: a texture id") end
    nums("image_part_sdf", sx, sy, sw, sh, x, y, w, h, spread) rgba(c, "image_part_sdf")
    if not (sw > 0) or not (sh > 0) or sx ~= sx or sy ~= sy or not (w > 0) or not (h > 0) or not (spread >= 0) then return end
    drew({kind = "image_part_sdf", id = id, sx = sx, sy = sy, sw = sw, sh = sh, x = x, y = y, w = w, h = h, color = c,
      spread = math.min(spread, 64)})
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
  -- fake.thumbs["vehicle:4892be1f9e76de37"] = a texture id (0 or more), "pending" (the first vh.thumb says so and the picture is
  -- there from the next call) or a reason text (what vh.thumb gives as the reason): the pictures of vh.thumb; any other entry
  -- is "no such entry". A kind other than vehicle or weapon, a key that isn't 8 or 16 lower-case hex digits and a size
  -- outside 16 to 1024 are refused as in the game.
  function vh.thumb(kind, key, size)
    if type(kind) ~= "string" or type(key) ~= "string" then fail("vh.thumb: a kind and a key, both text") end
    if size == nil then size = 256 end
    if math.type(size) ~= "integer" then fail("vh.thumb: the size is a whole number") end
    if kind ~= "vehicle" and kind ~= "weapon" then return nil, "no pictures of kind " .. kind end
    if not (key:match("^%x+$") and (#key == 8 or #key == 16) and key == key:lower()) then return nil, "the key isn't 8 or 16 lower-case hex digits" end
    if size < 16 or size > 1024 then return nil, "the size is 16 to 1024" end
    local id = fake.thumbs[kind .. ":" .. key]
    if id == nil then return nil, "no such entry" end
    if id == "pending" then
      fake.next_thumb = (fake.next_thumb or 1000) + 1
      fake.thumbs[kind .. ":" .. key] = fake.next_thumb
      return nil, "pending"
    end
    if type(id) == "string" then return nil, id end
    return id
  end
  local function keyArg(k)
    if not keyKnown(k) then fail('unknown key "' .. tostring(k) .. '" (names as in ViceMenu.ini: F7, NUMPAD5, K, ...)') end
    return k:upper()
  end
  -- the mod holds owners and none is on top (another menu's is): it reads no input
  function fake.under()
    local top, mine = fake.owners and fake.owners[#fake.owners], false
    for _, o in ipairs(fake.owners or {}) do if o.mine then mine = true end end
    return mine and not (top and top.mine)
  end
  function vh.key_down(k) k = keyArg(k) return not fake.under() and fake.held[k] == true end
  function vh.key_pressed(k) k = keyArg(k) return not fake.under() and fake.pressed[k] == true end
  function vh.on_key(f) fake.keyFns[#fake.keyFns + 1] = fn(f) end
  local BUTTONS = {"a", "b", "x", "y", "lb", "rb", "up", "down", "left", "right", "start", "back", "ls", "rs"}
  function vh.pad()
    if not fake.pad_state then return nil end
    local p = {lx = 0, ly = 0, rx = 0, ry = 0, lt = 0, rt = 0, buttons = 0}
    for _, b in ipairs(BUTTONS) do p[b] = false end
    if not fake.under() then for k, v in pairs(fake.pad_state) do p[k] = v end end
    return p
  end
  function vh.mouse()
    if not fake.mouse_state then return nil end
    local m = {x = 0.5, y = 0.5, inside = true, left = false, right = false, middle = false}
    for k, v in pairs(fake.mouse_state) do m[k] = v end
    if fake.under() then m.left, m.right, m.middle = false, false, false end
    return m
  end
  function vh.block_input(what)
    if what ~= "keyboard" and what ~= "pad" and what ~= "mouse" then what = keyArg(what) end
    fake.blocked[#fake.blocked + 1] = what
  end
  -- vh.input_owner: the stack in fake.owners (the last on top); a test pushes another menu's with
  -- table.insert(fake.owners, {name = "Kerosene"}) to see the mod's window lose input
  fake.owners = fake.owners or {}
  function vh.input_owner(name, block)
    if type(name) ~= "string" or name == "" or #name > 100 then return nil, "an empty name, one over 100 bytes, or 64 owners already" end
    for w in string.gmatch(block or "", "[^,]+") do
      if w ~= "keyboard" and w ~= "pad" and w ~= "mouse" then fail('block is "keyboard", "pad" and "mouse" with commas between, not "' .. w .. '"') end
    end
    local o = {name = name, block = block or "", mine = true}
    fake.owners[#fake.owners + 1] = o
    return o
  end
  function vh.input_owner_close(o)
    for i, x in ipairs(fake.owners) do
      if x == o and x.mine then table.remove(fake.owners, i) return true end
    end
    return false
  end
  function vh.input_is_top(o) return fake.owners[#fake.owners] == o end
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
  local COLOURS = {red = 0x4A03AC42, green = 0x0493C56C, light_blue = 0xBAA4FFB4, yellow = 0x020EAFA0, gold = 0x1AD05544,
    orange = 0x5496DDC0, purple = 0x3B249995, pink = 0x550E9B04, white = 0x3E772F40, grey = 0x4BDC0561}
  function vh.marker_sprite(id, s) local m = fake.markers[id] if m then m.sprite = type(s) == "string" and vh.joaat(s) or s end return m ~= nil end
  function vh.marker_colour(id, c)
    if type(c) == "string" then c = COLOURS[c] or fail('marker colour "' .. c .. '": red, green, light_blue, yellow, gold, orange, purple, pink, white, grey, a blip modifier hash, or nil') end
    local m = fake.markers[id] if m then m.colour = c or 0 end return m ~= nil
  end
  function vh.marker_scale(id, s) local m = fake.markers[id] if m then m.scale = s end return m ~= nil end
  function vh.marker_info(id)
    local m = fake.markers[id]
    return m and {style = m.style, sprite = m.sprite or 0, category = 0, scale = m.scale or 1} or nil
  end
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
    if kind ~= "hint" and kind ~= "subtitle" and kind ~= "tip" and kind ~= "toast" and kind ~= "prompt" and kind ~= "choices" then
      fail("vh.hud.clear: hint, subtitle, tip, toast, prompt or choices")
    end
    if kind == "choices" then fake.choices[id] = nil else fake.hud[id] = nil end
  end
  -- fake.choices[id] = {texts =, title =}; fake.chosen[id] = n: vh.hud.chosen(id) gives n
  function vh.hud.choices(list, title)
    if type(list) ~= "table" or #list < 1 or #list > 4 then fail("vh.hud.choices: 1 to 4 choices") end
    local texts = {}
    for i, t in ipairs(list) do texts[i] = hudText(t, 255) end
    fake.nextTimer = fake.nextTimer + 1
    fake.choices[fake.nextTimer] = {texts = texts, title = title and hudText(title, 255)}
    return fake.nextTimer
  end
  function vh.hud.chosen(id) return fake.choices[id] and fake.chosen[id] or nil end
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
  function vh.perf(reset) if reset == "reset" then fake.perf_ms = 0 return end return fake.perf_ms or 0, fake.perf_ms or 0 end
  vh.api = 2
  function vh.has(path)
    local t = vh
    for part in tostring(path):gmatch("[^%.]+") do
      if type(t) ~= "table" then return false end
      t = t[part]
    end
    return t ~= nil and path ~= ""
  end
  function vh.joaat(s, exact)
    if type(s) ~= "string" then fail("vh.joaat takes a string") end
    local h = 0
    for c in (exact and s or s:lower()):gmatch(".") do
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

  -- Since 0.15.0 (docs/lua-api.md): what the rest of VISE's Luau has, the way ViceHook does it.
  function vh.on_unload(f) fake.unloadFns[#fake.unloadFns + 1] = fn(f) end
  function vh.platform() return fake.platform end
  function vh.stats()
    return {mods = 1, running = 1, frame_fns = #fake.frameFns, timers = #fake.timers, handlers = #fake.eventSubs,
            memory = math.floor(collectgarbage("count") * 1024), memory_cap = 64 << 20}
  end
  function vh.imports()
    local out = {}
    for folder, t in pairs(fake.imports) do
      local names = {}
      for k in pairs(t) do names[#names + 1] = k end
      table.sort(names)
      out[folder] = names
    end
    return out
  end
  -- natives.lua has names only: a made-up id here (fake.native_ids[name] to choose one)
  function vh.native_id(name) return signatures[name] and (fake.native_ids[name] or vh.joaat(name)) or nil end
  function vh.mem_string(at)
    local b = fake.memory[at]
    return b and b:sub(1, 4096):match("^[^%z]*") or nil
  end
  function vh.cancel_all() local n = #fake.timers fake.timers = {} return n end
  function vh.store.keys()
    local out = {}
    for k in pairs(store()) do out[#out + 1] = k end
    table.sort(out)
    return out
  end
  function vh.store.clear() fake.storeTable = {} save() end
  function vh.audio.playing(id) return fake.sounds[id] ~= nil end
  function vh.audio.move(id, pos)
    checkVector(pos, "sound position")
    local s = fake.sounds[id]
    if s and s.pos then s.pos = copy(pos) end
    return s ~= nil and s.pos ~= nil
  end
  function vh.font(what, weight, italic)
    if type(what) ~= "string" then fail("vh.font takes a file name or a font family") end
    weight = weight or 0
    if math.type(weight) ~= "integer" or weight < 0 or weight > 999 then fail("the weight is 0 (the font's own) or 1 to 999") end
    local ext = what:match("%.(%w+)$")
    if ext and ({ttf = 1, otf = 1, ttc = 1})[ext:lower()] then
      checkName(what)
      if fake.files[what] == nil and not readFile((fake.dir or ".") .. "/" .. what) then return nil end
    end
    local key = what .. "\0" .. weight .. "\0" .. tostring(italic and true or false)
    if not fake.fonts[key] then
      local n = 64
      for _ in pairs(fake.fonts) do n = n + 1 end
      fake.fonts[key] = n
    end
    return fake.fonts[key]
  end
  function vh.pixels(data, w, h, texture)
    if math.type(w) ~= "integer" or math.type(h) ~= "integer" or w < 1 or h < 1 or w > 8192 or h > 8192 then
      fail("a picture is 1 to 8192 pixels each way")
    end
    local bytes = type(data) == "table" and data.bytes or data
    if type(bytes) ~= "string" then fail("vh.pixels: a string or a vh.buffer of pixels") end
    if #bytes < w * h * 4 then fail(w .. "x" .. h .. " pixels need " .. w * h * 4 .. " bytes, not " .. #bytes) end
    if texture == nil then
      texture = 1000 + #fake.pictures
      fake.pictures[#fake.pictures + 1] = {}
    elseif not fake.pictures[texture - 999] then return nil end
    fake.pictures[texture - 999] = {w = w, h = h, bytes = bytes:sub(1, w * h * 4)}
    return texture
  end
  function vh.screen() return fake.screen[1], fake.screen[2] end
  -- fake.game_text[hash]: the game's own texts for labels; what a mod sets goes in fake.text_set
  local function labelKey(l) return math.type(l) == "integer" and l or vh.joaat(l) end
  function vh.text_label(l, text)
    if type(text) ~= "string" or #text >= 512 then fail("vh.text_label: a text of up to 511 bytes") end
    fake.text_set[labelKey(l)] = text
    return true
  end
  function vh.text_label_clear(l) fake.text_set[labelKey(l)] = nil end
  function vh.text_label_get(l) return fake.text_set[labelKey(l)] or fake.game_text[labelKey(l)] end
  -- fake.game_timecycle[hash]: the game's own time-cycle values (a name not there isn't in the game); the mod's
  -- held ones go in fake.timecycle_set
  function vh.timecycle_var(v) v = labelKey(v) return fake.timecycle_set[v] or fake.game_timecycle[v] end
  function vh.timecycle_var_set(v, value)
    v = labelKey(v)
    if type(value) ~= "number" then fail("vh.timecycle_var_set: a number") end
    if fake.game_timecycle[v] == nil then return false end
    fake.timecycle_set[v] = value
    return true
  end
  function vh.timecycle_var_clear(v)
    if v == nil then local any = next(fake.timecycle_set) ~= nil fake.timecycle_set = {} return any end
    v = labelKey(v)
    local mine = fake.timecycle_set[v] ~= nil
    fake.timecycle_set[v] = nil
    return mine
  end
  -- fake.bones = {[tag] = true, ...}: the only bones peds have (nil: every bone). Names hash to tags as the game's do.
  -- The mod's turns go in fake.bone_set[ped][tag] = {x, y, z}
  local function boneTag(b)
    if type(b) == "number" then
      if math.type(b) ~= "integer" or b < 0 or b > 0xFFFF then fail("vh.bone_rotation: not a bone tag (0 to 0xFFFF)") end
      return b
    end
    if type(b) ~= "string" then fail("vh.bone_rotation: a bone tag or name") end
    local h = 0
    for c in b:upper():gmatch(".") do
      h = ((h << 4) + c:byte()) & 0xFFFFFFFF
      local top = h & 0xF0000000
      h = (h ~ (top >> 24)) & ~top & 0xFFFFFFFF
    end
    return h % 0xFE8F + 0x170
  end
  function vh.bone_rotation(ped, bone, x, y, z)
    local tag = boneTag(bone)
    if type(x) ~= "number" or type(y) ~= "number" or type(z) ~= "number" then fail("vh.bone_rotation: x, y and z in degrees") end
    if not isEntity(ped) or ped.kind ~= "ped" or (fake.bones and not fake.bones[tag]) then return false end
    fake.bone_set[ped] = fake.bone_set[ped] or {}
    fake.bone_set[ped][tag] = {x, y, z}
    return true
  end
  function vh.bone_rotation_clear(ped, bone)
    local tag = bone ~= nil and boneTag(bone) or nil
    local mine = fake.bone_set[ped]
    if not mine then return false end
    if tag == nil then fake.bone_set[ped] = nil return next(mine) ~= nil end
    local had = mine[tag] ~= nil
    mine[tag] = nil
    return had
  end
  -- A spawned car's plate is drawn fake.plate_ms after it is made (a car from fake.vehicle has none to wait for). Until then
  -- the text can be set, after that a set returns false, as in the game. A plate nobody set reads fake.plate.
  local function plateDrawn(v) return fake.now - (v.made or -math.huge) >= fake.plate_ms end
  function vh.vehicle_plate(v)
    if not isEntity(v) then fail("vh.vehicle_plate takes a vehicle") end
    if v.kind ~= "vehicle" then return nil, "no plate yet" end
    if v.plate == nil and plateDrawn(v) then v.plate = fake.plate end
    if v.plate == nil then return nil, "no plate yet" end
    return v.plate
  end
  function vh.vehicle_plate_set(v, text)
    if not isEntity(v) then fail("vh.vehicle_plate_set takes a vehicle") end
    if type(text) == "number" then text = tostring(text) end  -- as the game's host takes it
    if type(text) ~= "string" then fail("vh.vehicle_plate_set: the text is a string") end
    text = text:upper()
    if v.kind ~= "vehicle" or v.deleted or #text < 1 or #text > 8 or text:find("[^A-Z0-9 ]") or plateDrawn(v) then return false end
    v.plate = text .. (" "):rep(8 - #text)
    return true
  end
  -- vh.paint_nearest and vh.vehicle_paint_nearest: the stand-in has a few colours in each slot (fake.paints, {part, rgb} pairs; the
  -- game's has 250 in slots 1 to 3) and picks the nearest by plain RGB distance; a car it is put on keeps it in v.paint[slot]
  fake.paints = fake.paints or {{0xC2526BAE, 0xB31B37}, {0x1E999670, 0xC8C8C8}, {0x05F909B9, 0xBFBA17}, {0xB0682DDC, 0x00008B}, {0x61474F9A, 0x93C572}}
  local function rgbOf(c)
    if type(c) == "string" then c = tonumber((c:gsub("^#", "")), 16) end
    if math.type(c) ~= "integer" or c < 0 or c > 0xFFFFFF then fail("a colour is 0xRRGGBB or \"#rrggbb\"") end
    return c
  end
  local function nearestPaint(slot, rgb)
    if math.type(slot) ~= "integer" then fail("the slot is a whole number") end
    rgb = rgbOf(rgb)
    if slot < 1 or slot > 5 then return nil, "slot is 1 to 5 (Paint 1 to Paint 5)" end
    local best, bestd
    for _, p in ipairs(fake.paints) do
      local dr, dg, db = (p[2] >> 16) - (rgb >> 16), ((p[2] >> 8) & 255) - ((rgb >> 8) & 255), (p[2] & 255) - (rgb & 255)
      local d = math.sqrt(dr * dr + dg * dg + db * db)
      if not bestd or d < bestd then best, bestd = p, d end
    end
    return best[1], best[2], bestd
  end
  function vh.paint_nearest(slot, rgb) return nearestPaint(slot, rgb) end
  function vh.vehicle_paint_nearest(v, slot, rgb)
    if not isEntity(v) then fail("vh.vehicle_paint_nearest takes a vehicle") end
    local part, colour, dist = nearestPaint(slot, rgb)
    if not part then return nil, colour end
    if v.kind ~= "vehicle" or v.deleted then return nil, "the game would not put that part on this vehicle" end
    v.paint = v.paint or {}
    v.paint[slot] = part
    return part, colour, dist
  end
  -- fake.items[item hash] = count: the player's inventory; fake.awards[award hash] = {item hashes}: what each award gives
  local function itemKey(k) return math.type(k) == "integer" and k or vh.joaat(k) end
  function vh.item_count(ped, item)
    if ped ~= fake.player then return nil end
    return fake.items[itemKey(item)] or 0
  end
  function vh.item_award(award)
    award = itemKey(award)
    local gives = fake.awards[award]
    if not gives or fake.awarded[award] then return nil end
    fake.awarded[award] = true
    for _, k in ipairs(gives) do fake.items[k] = (fake.items[k] or 0) + 1 end
    fake.next_award = (fake.next_award or 0x1000) + 1
    return fake.next_award
  end
  -- fake.fields[entity][name] = value: the game fields a test sets up; any other name is unavailable
  function vh.game_field(ent, name)
    if type(name) ~= "string" then fail("vh.game_field: a name") end
    local f = fake.fields[ent]
    if f and f[name] ~= nil then return f[name] end
    return nil, "unavailable: not set up in fake.fields"
  end
  function vh.game_field_set(ent, name, value)
    if type(value) ~= "number" then fail("vh.game_field_set: a number") end
    local f = fake.fields[ent]
    if not f or f[name] == nil then return false end
    f[name] = value
    return true
  end
  function vh.game_field_info(name)
    for _, f in pairs(fake.fields) do if f[name] ~= nil then return true, "a field set up in fake.fields" end end
    return false, "unavailable: not set up in fake.fields"
  end
  -- vh.entity_owner: tags in fake.entity_tags[entity] (a test tags another mod's entity there itself)
  fake.entity_tags = fake.entity_tags or {}
  function vh.entity_owner(e, owner)
    if not isEntity(e) then fail("entity_owner: an entity") end
    if owner == nil then return fake.entity_tags[e] end
    if type(owner) ~= "string" then fail("entity_owner: the owner is a name") end
    if #owner > 64 then fail("an owner is up to 64 bytes") end
    if owner == "" then
      local had = fake.entity_tags[e] ~= nil
      fake.entity_tags[e] = nil
      return had
    end
    fake.entity_tags[e] = owner
    return true
  end
  function vh.entities_owned(owner)
    local out = {}
    for e, o in pairs(fake.entity_tags) do if owner == nil or owner == "" or o == owner then out[#out + 1] = e end end
    return out
  end
  -- fake.key_claims[id] = {keys = "sorted codes", label =}: this mod's claims; another claim of the same keys is a conflict
  local function keySet(keys)
    local t = {}
    for i = 1, 3 do if keys[i] then t[#t + 1] = keys[i] end end
    table.sort(t)
    return table.concat(t, ",")
  end
  function vh.input_claim(keys, label)
    if type(keys) ~= "table" then fail("vh.input_claim: a table of key codes") end
    if #keys < 1 or #keys > 3 then return nil, "keys are 1 to 3 virtual-key codes, 1 to 254" end
    local set, with = keySet(keys), {}
    for _, c in pairs(fake.key_claims) do if c.keys == set then with[#with + 1] = "fake: " .. c.label end end
    local id = fake.next_claim
    fake.next_claim = id + 1
    fake.key_claims[id] = {keys = set, label = label or "(no label)"}
    return id, table.concat(with, "; ")
  end
  function vh.input_release(id)
    if not fake.key_claims[id] then return false end
    fake.key_claims[id] = nil
    return true
  end
  function vh.input_claims()
    local s = ""
    for _, c in pairs(fake.key_claims) do s = s .. c.keys .. ": " .. c.label .. "\n" end
    return s .. "--\n--\n"
  end
  -- fake.shops[shop hash] = {{item =, category =}, ...}: the shops' lists; a mod's own changes are undone on reload
  local function shopFind(list, item, cat)
    for i, p in ipairs(list) do if p.item == item and (cat == 0 or p.category == cat) then return i end end
  end
  function vh.shop_items(shop)
    local list = fake.shops[itemKey(shop)]
    if not list then return nil end
    local out = {}
    for i, p in ipairs(list) do out[i] = {item = p.item, category = p.category} end
    return out
  end
  function vh.shop_item_add(shop, item, cat)
    shop, item, cat = itemKey(shop), itemKey(item), itemKey(cat)
    local list = fake.shops[shop]
    if not list then return false end
    if shopFind(list, item, cat) then return true end
    list[#list + 1] = {item = item, category = cat}
    fake.shop_changes[#fake.shop_changes + 1] = {shop = shop, item = item, category = cat, added = true}
    return true
  end
  function vh.shop_item_remove(shop, item, cat)
    shop, item, cat = itemKey(shop), itemKey(item), cat == nil and 0 or itemKey(cat)
    local list = fake.shops[shop]
    if not list or not shopFind(list, item, cat) then return false end
    for i = #list, 1, -1 do
      local p = list[i]
      if p.item == item and (cat == 0 or p.category == cat) then
        table.remove(list, i)
        fake.shop_changes[#fake.shop_changes + 1] = {shop = shop, item = item, category = p.category, added = false}
      end
    end
    return true
  end
  function vh.shop_clear()
    local any = #fake.shop_changes > 0
    for i = #fake.shop_changes, 1, -1 do
      local c = fake.shop_changes[i]
      local list = fake.shops[c.shop]
      local at = list and shopFind(list, c.item, c.category)
      if c.added and at then table.remove(list, at)
      elseif not c.added and list and not at then list[#list + 1] = {item = c.item, category = c.category} end
    end
    fake.shop_changes = {}
    return any
  end
  -- fake.stream = {{name =, hash =, type =, key =, index =, replaced =, added =}, ...}: the loader's loose files
  -- (false: no loader with the list)
  function vh.stream_files(t, from, count)
    if t == "clip_dictionary" then t = 67 elseif t ~= nil and math.type(t) ~= "integer" then
      fail('stream file type "' .. tostring(t) .. '": "clip_dictionary", a number, or nil for every type') end
    from, count = from or 1, count or 256
    if from < 1 or count < 1 or count > 256 then fail("vh.stream_files: from 1 up, count 1 to 256") end
    if not fake.stream then return nil end
    local all = {}
    for _, f in ipairs(fake.stream) do if not t or t == 0 or f.type == t then all[#all + 1] = f end end
    local out = {}
    for i = from, math.min(#all, from + count - 1) do out[#out + 1] = all[i] end
    return out, #all
  end
  -- fake.atlas = {texture =, width =, height =, em =, fonts = {{name =, ascent =, descent =}}, icons = {names},
  -- glyphs = {[font] = {[code] = place}}, places = {[icon] = place}}; "making" or a reason text while it isn't ready
  local function place(p) return p and {x = p.x, y = p.y, w = p.w, h = p.h, origin_x = p.origin_x, origin_y = p.origin_y, advance = p.advance} end
  -- fake.atlas_at[size] = {width =, height =, glyphs = {[font] = {[code] = place}}, places = {[icon] = place}}: the
  -- atlases at other sizes (W16), every font; a font alone at a size is the same with only that font's glyphs
  local function atlasRef(t, where)
    if t == nil then return nil end
    if type(t) ~= "table" or math.type(t.texture) ~= "integer" then fail(where .. ": an atlas from vh.game_atlas") end
    if t.sdf == true then
      if type(t.font) ~= "string" or t.size ~= nil then fail(where .. ": an atlas from vh.game_atlas_sdf") end
      return t
    end
    if t.sdf ~= nil or (t.font == nil) ~= (t.size == nil) or (t.font ~= nil and (type(t.font) ~= "string" or math.type(t.size) ~= "integer")) then
      fail(where .. ": an atlas from vh.game_atlas")
    end
    if t.size and (t.size < 8 or t.size > 512) then fail(where .. ": a size of 8 to 512 px to the em") end
    return t.size and t or nil
  end
  function vh.game_atlas(font, size)
    local a = fake.atlas
    if font == nil and size == nil then
      if type(a) ~= "table" then return nil, a or "making" end
      return {texture = a.texture, width = a.width, height = a.height, em = a.em, fonts = a.fonts, icons = a.icons}
    end
    if math.type(size) ~= "integer" or size < 8 or size > 512 then fail("vh.game_atlas: a size of 8 to 512 px to the em") end
    font = font or ""
    local at = (fake.atlas_at or {})[size]
    if type(at) ~= "table" then return nil, at or "making" end
    local fonts = {}
    for i, f in ipairs(type(a) == "table" and a.fonts or {}) do fonts[i] = {name = f.name, ascent = f.ascent * size / 32, descent = f.descent * size / 32} end
    return {texture = 950 + size, width = at.width, height = at.height, em = size, font = font, size = size, fonts = fonts,
      icons = font == "" and (type(a) == "table" and a.icons or {}) or {}}
  end
  -- fake.atlas_sdf[font or ""] = {width =, height =, em =, spread =, glyphs =, places =}: the distance field atlases (W17)
  function vh.game_atlas_sdf(font)
    font = font or ""
    local at = (fake.atlas_sdf or {})[string.lower(font)]
    if type(at) ~= "table" then return nil, at or "making" end
    local a = fake.atlas
    local fonts = {}
    for i, f in ipairs(type(a) == "table" and a.fonts or {}) do fonts[i] = {name = f.name, ascent = f.ascent * at.em / 32, descent = f.descent * at.em / 32} end
    return {texture = 970 + at.em, width = at.width, height = at.height, em = at.em, font = font, sdf = true, spread = at.spread,
      fonts = fonts, icons = {}}
  end
  function vh.game_atlas_glyph(font, ch, atlas)
    local code
    if type(ch) == "number" then code = math.tointeger(ch) or fail("vh.game_atlas_glyph: a whole character code")
    else local ok, c = pcall(utf8.codepoint, ch) if not ok then return nil end code = c end
    local r = atlasRef(atlas, "vh.game_atlas_glyph")
    local a = r and (r.sdf and (fake.atlas_sdf or {})[string.lower(r.font)] or (fake.atlas_at or {})[r.size]) or fake.atlas
    if r and r.font ~= "" and string.lower(r.font) ~= string.lower(font) then return nil end
    local g = type(a) == "table" and a.glyphs[string.lower(font)]
    return g and place(g[code]) or nil
  end
  function vh.game_atlas_icon(name, atlas)
    local r = atlasRef(atlas, "vh.game_atlas_icon")
    if r and (r.sdf or r.font ~= "") then return nil end
    local a = r and (fake.atlas_at or {})[r.size] or fake.atlas
    return type(a) == "table" and place(a.places[name]) or nil
  end
  -- fake.dictionaries[name] = {texture, ...} (or false while it "loads"): the pictures the game has; a dictionary not
  -- there isn't in the game. The mod's swaps go in fake.map_swaps[sprite] / fake.ui_swaps[key] = {dictionary, texture}
  local function rotl64(x, r) return (x << r) | (x >> (64 - r)) end
  local function fmix64(k)
    k = k ~ (k >> 33)
    k = k * 0xFF51AFD7ED558CCD
    k = k ~ (k >> 33)
    k = k * 0xC4CEB9FE1A85EC53
    return k ~ (k >> 33)
  end
  local function name64(name) -- the game's key for a picture or model name: MurmurHash3_x64_128 (seed 0) of the lower-case name, low 64 bits
    local s = name:lower()
    local len, c1, c2, h1, h2 = #s, 0x87C37B91114253D5, 0x4CF5AD432745937F, 0, 0
    local function le(p, n) return string.unpack("<I" .. n, s, p) end
    for b = 0, len // 16 - 1 do
      local k1, k2 = string.unpack("<i8i8", s, b * 16 + 1)
      k1 = rotl64(k1 * c1, 31) * c2
      h1 = h1 ~ k1
      h1 = (rotl64(h1, 27) + h2) * 5 + 0x52DCE729
      k2 = rotl64(k2 * c2, 33) * c1
      h2 = h2 ~ k2
      h2 = (rotl64(h2, 31) + h1) * 5 + 0x38495AB5
    end
    local tail, rest = len // 16 * 16, len & 15
    local k1, k2 = 0, 0
    for i = 0, math.min(rest, 8) - 1 do k1 = k1 | (s:byte(tail + 1 + i) << (8 * i)) end
    for i = 0, rest - 9 do k2 = k2 | (s:byte(tail + 9 + i) << (8 * i)) end
    if rest > 8 then h2 = h2 ~ (rotl64(k2 * c2, 33) * c1) end
    if rest > 0 then h1 = h1 ~ (rotl64(k1 * c1, 31) * c2) end
    h1, h2 = h1 ~ len, h2 ~ len
    h1 = h1 + h2
    h2 = h2 + h1
    h1, h2 = fmix64(h1), fmix64(h2)
    return h1 + h2
  end
  local function swapKey(v, ui, where)
    if math.type(v) == "integer" then
      if v == 0 then fail(where .. ": " .. (ui and "a picture key (0 is every picture)" or "a sprite (0 is every sprite)")) end
      return v
    end
    if type(v) ~= "string" then fail(where .. ": a name or a whole number") end
    return ui and name64(v) or vh.joaat(v)
  end
  function vh.picture_dictionary(d)
    if type(d) ~= "string" then fail("vh.picture_dictionary: a dictionary name") end
    local g = fake.dictionaries[d]
    if g == nil then return nil, "no such dictionary" end
    if g == false then return nil, "loading" end
    return true
  end
  function vh.map_sprite(d, t)
    if type(d) ~= "string" or type(t) ~= "string" then fail("vh.map_sprite: a dictionary and a texture name") end
    local g = fake.dictionaries[d]
    local has = false
    for _, x in ipairs(g or {}) do has = has or x == t end
    if not has then return nil, "the dictionary isn't loaded yet, or has no such picture" end
    local id = vh.joaat("mod_sprite:" .. d .. "/" .. t)
    fake.map_swaps[id] = {d, t}
    return id
  end
  function vh.map_sprite_swap(sprite, d, t)
    local id = swapKey(sprite, false, "vh.map_sprite_swap")
    if type(d) ~= "string" or type(t) ~= "string" then fail("vh.map_sprite_swap: a dictionary and a texture name") end
    if not fake.dictionaries[d] then return false end
    fake.map_swaps[id] = {d, t}
    return true
  end
  function vh.map_sprite_restore(sprite)
    if sprite == nil then local any = next(fake.map_swaps) ~= nil fake.map_swaps = {} return any end
    local id = swapKey(sprite, false, "vh.map_sprite_restore")
    local mine = fake.map_swaps[id] ~= nil
    fake.map_swaps[id] = nil
    return mine
  end
  function vh.ui_picture_swap(key, d, t)
    local k = swapKey(key, true, "vh.ui_picture_swap")
    if type(d) ~= "string" or type(t) ~= "string" then fail("vh.ui_picture_swap: a dictionary and a texture name") end
    if not fake.dictionaries[d] then return false end
    fake.ui_swaps[k] = {d, t}
    return true
  end
  function vh.ui_picture_restore(key)
    if key == nil then local any = next(fake.ui_swaps) ~= nil fake.ui_swaps = {} return any end
    local k = swapKey(key, true, "vh.ui_picture_restore")
    local mine = fake.ui_swaps[k] ~= nil
    fake.ui_swaps[k] = nil
    return mine
  end
  function vh.missions() return fake.missions end
  function vh.draw.clip(x, y, w, h)
    if x == nil then drew({kind = "clip"}) return end
    nums("clip", x, y, w, h)
    drew({kind = "clip", x = x, y = y, w = w, h = h})
  end
  -- vh.anim: fake.anims[dict] = true makes a dictionary known and loaded; fake.playing[ped] = {dict =, clip =, loop =}
  vh.anim = {}
  local function animKey(v) return math.type(v) == "integer" and v or vh.joaat(v) end
  function vh.anim.exists(d) return fake.anims[animKey(d)] ~= nil end
  function vh.anim.request(d) return fake.anims[animKey(d)] == true end
  function vh.anim.loaded(d) return fake.anims[animKey(d)] == true end
  function vh.anim.release(d) return true end
  function vh.anim.play(ped, d, c, opts)
    if ped == nil then fail("vh.anim.play: a ped") end
    if fake.anims[animKey(d)] ~= true then return false, "loading" end
    fake.playing[ped] = {dict = animKey(d), clip = animKey(c), loop = opts and opts.loop and true or false}
    return true
  end
  function vh.anim.stop(ped) fake.playing[ped] = nil return true end
  function vh.anim.playing(ped, d, c)
    local p = fake.playing[ped]
    return p ~= nil and p.dict == animKey(d) and p.clip == animKey(c)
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
  fake.owners, fake.entity_tags = {}, {}
  fake.pad_state, fake.mouse_state = nil, {x = 0.5, y = 0.5}
  fake.timers, fake.waits, fake.threads, fake.nextTimer, fake.game_time = {}, {}, setmetatable({}, {__mode = "k"}), 0, 0
  fake.eventSubs, fake.eventQueue, fake.emitted, fake.imports, fake.natives_by_id = {}, {}, {}, {}, {}
  fake.markers, fake.phone, fake.weapons, fake.memory, fake.game_base = {}, {}, {}, {}, 0x140000000
  fake.flow, fake.autosave, fake.saves_held = nil, false, nil
  fake.sounds, fake.camera = {}, {x = 0, y = 0, z = 0}
  fake.hud, fake.objective, fake.pressed_prompt = {}, "", nil
  fake.choices, fake.chosen = {}, {}
  fake.unloadFns, fake.platform, fake.native_ids, fake.fonts, fake.pictures = {}, "windows", {}, {}, {}
  fake.screen, fake.missions, fake.anims, fake.playing = {1280, 720}, {}, {}, {}
  fake.game_text, fake.text_set = {}, {}
  fake.game_timecycle, fake.timecycle_set = {}, {}
  fake.bones, fake.bone_set = nil, {}
  fake.plate_ms, fake.plate = 1000, "FAKE  01"
  fake.thumbs, fake.next_thumb = {}, nil
  fake.phone_open, fake.phone_layer, fake.phone_home, fake.phone_focus = nil, nil, nil, nil
  fake.phone_badges, fake.phone_wallpaper = nil, nil
  fake.dictionaries, fake.map_swaps, fake.ui_swaps = {}, {}, {}
  fake.items, fake.awards, fake.awarded = {}, {}, {}
  fake.key_claims, fake.next_claim = {}, 1
  fake.fields = {}
  fake.shops, fake.shop_changes = {}, {}
  fake.stream = {}
  fake.atlas = {texture = 900, width = 2048, height = 1024, em = 32, fonts = {{name = "pricedown", ascent = 28, descent = 6}},
    icons = {"Main_Button_1"}, glyphs = {pricedown = {[65] = {x = 0, y = 0, w = 24, h = 30, origin_x = 1, origin_y = 26, advance = 22}}},
    places = {Main_Button_1 = {x = 100, y = 0, w = 40, h = 40, origin_x = 0, origin_y = 0, advance = 40}}}
  fake.flow_answer = function(line) return false, "flow: no story flow in the stand-in game (" .. line .. ")" end
  fake.pages, fake.keys, fake.frameFns, fake.backs, fake.opened, fake.asked = {}, {}, {}, 0, nil, nil
  fake.player = entity({kind = "ped", model = 1})
  fake.player_vehicle, fake.own = nil, nil
  fake.session = fake.session + 1
  if noLoad ~= true and fake.dir then fake.load(fake.dir) end
end

-- "Reload Lua mods": the mod starts again from its files; the world, the player and the game session stay.
function fake.reload()
  for i = #fake.unloadFns, 1, -1 do fake.unloadFns[i]("reload") end
  if fake.mod_vh then fake.mod_vh.shop_clear() end  -- the mod's shop changes go back, as in the game
  fake.text_set, fake.timecycle_set, fake.bone_set = {}, {}, {}
  fake.phone_layer = nil  -- the mod's layers go, so its screen on the phone does
  fake.map_swaps, fake.ui_swaps = {}, {}
  fake.unloadFns = {}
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
    for _, e in ipairs(q) do
      if not (e[2] and fake.under()) then for _, f in ipairs(fake.keyFns) do f(e[1], e[2]) end end
    end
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
