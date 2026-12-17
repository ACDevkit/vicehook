-- Trip meter's tests, offline against the Lua template's stand-in game. Run from examples/trip-meter/:
--   ..\..\build\Release\lua.exe test.lua
local fake = dofile("../../template-lua/tools/fake-game.lua")
local passed, failed = 0, 0
local function check(what, ok)
  print((ok and "pass " or "FAIL ") .. what)
  if ok then passed = passed + 1 else failed = failed + 1 end
end
local function texts()
  local t = {}
  for _, d in ipairs(fake.draws) do if d.kind == "text" then t[#t + 1] = d.text end end
  return table.concat(t, "|")
end
local function quarter() fake.frame(16) end  -- 256 ms: one sample

fake.load("mod")
quarter()
check("at the start: nothing gone yet", texts() == "Trip 0.00 km|Top 0 km/h|Total 0.0 km")
fake.player.pos = {x = 30, y = 40, z = 0}
quarter()
check("50 m walked", texts():find("Trip 0.05 km", 1, true) ~= nil)
fake.player.pos = {x = 5000, y = 40, z = 0}
quarter()
check("a teleport doesn't count", texts():find("Trip 0.05 km", 1, true) ~= nil)

local car = fake.vehicle(5)
fake.enter(car)
fake.natives["ENTITY::GET_ENTITY_SPEED"] = function() return 25.0 end
for i = 1, 20 do
  fake.player.pos = {x = 5000 + i * 50, y = 40, z = 0}
  quarter()
end
check("in a car: 1 km more and a top speed of 90 km/h", texts() == "Trip 1.05 km|Top 90 km/h|Total 1.1 km")
fake.natives["ENTITY::GET_ENTITY_SPEED"] = function() return 5.0 end
quarter()
check("the top speed stays the top", texts():find("Top 90 km/h", 1, true) ~= nil)

fake.frame(400)
check("every 10 s the total is kept", math.abs(fake.mod_vh.json.decode(fake.files["store.json"]).total_m - 1050) < 1e-6)

fake.select("Trip meter", "Reset the trip")
fake.frame()
check("Reset the trip: trip and top start again, the total stays", texts() == "Trip 0.00 km|Top 0 km/h|Total 1.1 km")

fake.restart()
fake.frame()
check("after a restart the total is still there", texts():find("Total 1.1 km", 1, true) ~= nil)
fake.select("Trip meter", "Show it")
fake.frame()
check("Show it off: nothing drawn", #fake.draws == 0)

print(failed == 0 and ("PASS: " .. passed .. " checks") or ("FAIL: " .. failed .. " of " .. (passed + failed)))
os.exit(failed == 0 and 0 or 1)
