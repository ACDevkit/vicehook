-- The HUD example's tests, offline against the Lua template's stand-in game. Run from examples/hud/:
--   ..\..\build\Release\lua.exe test.lua
local fake = dofile("../../template-lua/tools/fake-game.lua")
local failed = 0
local function check(what, ok)
  print((ok and "pass " or "FAIL ") .. what)
  if not ok then failed = failed + 1 end
end
local function kinds()
  local t = {}
  for _, d in ipairs(fake.draws) do t[#t + 1] = d.kind end
  return table.concat(t, " ")
end

fake.load("mod")
fake.frame()
check("on foot: panel, icon, text, empty bar, line, triangle", kinds() == "rect image text rect line poly")
check("on foot: the text says so", fake.draws[3].text == "On foot" and fake.draws[3].font == 2)
check("icon.png from the mod's folder gets a texture id", fake.draws[2].id == fake.textures["icon.png"])

local car = fake.vehicle(5)
fake.enter(car)
fake.natives["ENTITY::GET_ENTITY_SPEED"] = function() return 25 end  -- 90 km/h
fake.frame()
check("in a car: the speed in km/h", fake.draws[3].text == "90 km/h")
check("in a car: a filled bar, 90 of 200 km/h", kinds() == "rect image text rect rect line poly" and
  math.abs(fake.draws[5].w - 0.16 * 90 / 200) < 1e-9)

fake.press("PAGEDOWN")
fake.frame()
check("Page Down hides it", #fake.draws == 0)
fake.press("PAGEDOWN")
fake.frame()
check("and shows it again", #fake.draws == 7)

print(failed == 0 and "PASS" or "FAIL")
os.exit(failed == 0 and 0 or 1)
