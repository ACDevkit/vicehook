-- Vehicle tools' tests, offline against the Lua template's stand-in game. Run from examples/vehicle-tools/:
--   ..\..\build\Release\lua.exe test.lua
local fake = dofile("../../template-lua/tools/fake-game.lua")
local passed, failed = 0, 0
local function check(what, ok)
  print((ok and "pass " or "FAIL ") .. what)
  if ok then passed = passed + 1 else failed = failed + 1 end
end
local function last(name) local c = fake.called(name) return c[#c] and c[#c].args end
local P = "Vehicle tools"

fake.load("mod")
fake.select(P, "Repair")
check("on foot: it says so and calls nothing", fake.last_note() == "Not in a vehicle" and
  #fake.called("VEHICLE::SET_VEHICLE_FIXED") == 0)

local car = fake.vehicle(5)
fake.enter(car)
fake.select(P, "Repair")
check("Repair fixes the car, engine, body and dirt", last("VEHICLE::SET_VEHICLE_FIXED")[1] == car and
  last("VEHICLE::SET_VEHICLE_ENGINE_HEALTH")[2] == 1000.0 and last("VEHICLE::SET_VEHICLE_BODY_HEALTH")[2] == 1000.0 and
  last("VEHICLE::SET_VEHICLE_DIRT_LEVEL")[2] == 0.0 and fake.last_note() == "Repaired")

fake.natives["ENTITY::GET_ENTITY_ROTATION"] = function() return {x = 170, y = -20, z = 1.25} end
fake.select(P, "Flip upright")
local r = last("ENTITY::SET_ENTITY_ROTATION")
check("Flip keeps the heading and levels the rest", r[1] == car and r[2].x == 0 and r[2].y == 0 and r[2].z == 1.25)

fake.natives["ENTITY::GET_ENTITY_SPEED"] = function() return 20.0 end
fake.press("NUMPAD8")
check("Numpad 8 boosts 10 m/s over the speed now", last("VEHICLE::SET_VEHICLE_FORWARD_SPEED")[2] == 30.0)
fake.select(P, "Stop")
check("Stop sets the speed to 0", last("VEHICLE::SET_VEHICLE_FORWARD_SPEED")[2] == 0.0)
fake.press("NUMPAD5")
check("Numpad 5 repairs", #fake.called("VEHICLE::SET_VEHICLE_FIXED") == 2)

fake.select(P, "Keep it repaired")
fake.frame(130)  -- about 2.1 s
check("Keep it repaired: once a second", #fake.called("VEHICLE::SET_VEHICLE_FIXED") == 4)
fake.enter(nil)
fake.frame(70)
check("on foot it waits", #fake.called("VEHICLE::SET_VEHICLE_FIXED") == 4)
fake.enter(car)
fake.select(P, "Keep it repaired")
fake.frame(130)
check("turned off, it stops", #fake.called("VEHICLE::SET_VEHICLE_FIXED") == 4 and #fake.timers == 0)

print(failed == 0 and ("PASS: " .. passed .. " checks") or ("FAIL: " .. failed .. " of " .. (passed + failed)))
os.exit(failed == 0 and 0 or 1)
