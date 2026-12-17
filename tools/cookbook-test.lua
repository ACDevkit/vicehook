-- Runs every recipe in docs/cookbook.md offline, in the Lua template's stand-in game. From the repo root:
--   build\Release\lua.exe tools\cookbook-test.lua
-- Each "## N. Title" recipe's ```lua block is written as main.lua of a mod folder in the temp folder and loaded. Then
-- the test uses every menu item it made, presses each hotkey it bound, runs frames, timers and events, and does it all
-- again in a car with a pad and a mouse. Any error fails the recipe. Exit code 1 when one fails or there are under 40.
local fake = dofile("template-lua/tools/fake-game.lua")
local windows = package.config:sub(1, 1) == "\\"

local f = assert(io.open("docs/cookbook.md", "rb"), "run it from the repo root")
local text = f:read("a"):gsub("\r\n", "\n")
f:close()

-- The recipes, in order: number, title and the code of its one lua block.
local recipes, current = {}, nil
local inLua, lines = false, nil
for line in (text .. "\n"):gmatch("(.-)\n") do
  if inLua then
    if line == "```" then
      current.blocks = current.blocks + 1
      current.code = table.concat(lines, "\n") .. "\n"
      inLua = false
    else lines[#lines + 1] = line end
  elseif line:find("^```lua") then
    if not current then error("a lua block before the first recipe") end
    inLua, lines = true, {}
  else
    local n, title = line:match("^## (%d+)%. (.+)$")
    if n then
      current = {n = tonumber(n), title = title, blocks = 0}
      recipes[#recipes + 1] = current
    end
  end
end

local dir = (os.getenv("TEMP") or os.getenv("TMPDIR") or "/tmp") .. "/cookbook"
os.execute(windows and ('mkdir "' .. dir:gsub("/", "\\") .. '" 2>nul') or ('mkdir -p "' .. dir .. '"'))

-- The world a recipe finds: the models it spawns by name.
local function world()
  fake.reset()
  fake.version = "0.12.0"
  fake.models[0x4892BE1F9E76DE37] = {name = "banshee", kind = "vehicle", parts = {11, 12}}
  fake.models[0x3B0670BEA7102573] = {name = "ambulance", kind = "vehicle"}
  fake.models[0x11CE72690BB236BC] = {name = "a_m_y_aa_tourist_casual_mixed_mid_00", kind = "ped"}
  fake.models[0x8F8AD1211E7CA63B] = {name = "prop_am_light_cone_01a", kind = "object"}
end

-- Uses every item on every page once, answering any text the mod asks for; then presses every hotkey.
local function useAll()
  local used, pressed = 0, 0
  local pages = {table.unpack(fake.pages)}
  for _, p in ipairs(pages) do
    local labels = {}
    for i, it in ipairs(p.items) do labels[i] = it.label end
    for _, label in ipairs(labels) do
      local there = false
      for _, it in ipairs(p.items) do if it.label == label then there = true end end
      if there then
        fake.select(p.name, label)
        used = used + 1
        if fake.asked then fake.answer("42") end
        fake.frame()
      end
    end
  end
  local keys = {}
  for k in pairs(fake.keys) do keys[#keys + 1] = k end
  table.sort(keys)
  for _, k in ipairs(keys) do
    if fake.press(k) then pressed = pressed + 1 end
    if fake.asked then fake.answer("42") end
    fake.frame()
  end
  return used, pressed
end

local function events()
  for _, e in ipairs({{"wanted_changed", '{"level":2,"was":0}'}, {"player_died", "{}"}, {"player_spawned", "{}"},
      {"entered_vehicle", "{}"}, {"left_vehicle", "{}"}}) do
    fake.event(e[1], e[2])
  end
end

local function run(r)
  world()
  local out = assert(io.open(dir .. "/main.lua", "wb"))
  out:write(r.code)
  out:close()
  fake.load(dir)
  fake.frame(3)
  local used, pressed = useAll()
  events()
  fake.frame(400)  -- about 6 seconds: timers, waits and every handler
  -- Again in a car, with a pad and a mouse button down, after a reload (vh.keep) and with the menu's answers
  fake.reload()
  local car = fake.vehicle(0x4892BE1F9E76DE37, {x = 10, y = 20, z = 30})
  fake.enter(car)
  fake.pad_state = {a = true, lx = 0.5, ly = -0.25}
  fake.mouse_state = {x = 0.4, y = 0.6, left = true}
  fake.key("NUMPAD9", true)
  fake.natives["HUD::IS_WAYPOINT_ACTIVE"] = function() return true end
  fake.natives["MAP::_GET_WAYPOINT_COORDS"] = function() return {x = 100, y = 200, z = 0} end
  fake.frame(3)
  local used2, pressed2 = useAll()
  events()
  fake.key("NUMPAD9", false)
  fake.frame(400)
  return used + used2, pressed + pressed2
end

local failed = 0
for i, r in ipairs(recipes) do
  local why
  if r.n ~= i then why = "numbered " .. r.n .. ", want " .. i
  elseif r.blocks ~= 1 then why = r.blocks .. " lua blocks, want 1" end
  local used, pressed = 0, 0
  if not why then
    local good, a, b = xpcall(run, debug.traceback, r)
    if good then used, pressed = a, b else why = tostring(a) end
  end
  if why then
    failed = failed + 1
    print(("FAIL %d. %s\n  %s"):format(r.n, r.title, why:gsub("\n", "\n  ")))
  else
    print(("pass %d. %s (%d items used, %d hotkey presses)"):format(r.n, r.title, used, pressed))
  end
end
os.remove(dir .. "/main.lua")

if #recipes < 40 then
  print("FAIL: " .. #recipes .. " recipes, want at least 40")
  failed = failed + 1
end
print(failed == 0 and ("PASS: " .. #recipes .. " recipes") or ("FAIL: " .. failed .. " of " .. #recipes))
os.exit(failed == 0 and 0 or 1)
