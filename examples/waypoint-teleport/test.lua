-- Waypoint teleport's tests, offline against the Lua template's stand-in game. Run from examples/waypoint-teleport/:
--   ..\..\build\Release\lua.exe test.lua
local fake = dofile("../../template-lua/tools/fake-game.lua")
local passed, failed = 0, 0
local function check(what, ok)
  print((ok and "pass " or "FAIL ") .. what)
  if ok then passed = passed + 1 else failed = failed + 1 end
end
local GROUND = 0x9CE61954D5D63565
local PAGE, ITEM = "Waypoint teleport", "Go to the waypoint"

fake.load("mod")
fake.select(PAGE, ITEM)
check("no waypoint: it says so and nothing moves", fake.last_note() == "No waypoint set" and fake.player.pos.x == 0)

fake.natives["HUD::IS_WAYPOINT_ACTIVE"] = function() return true end
fake.natives["MAP::_GET_WAYPOINT_COORDS"] = function() return {x = 100, y = 200, z = 0} end
local asked
fake.natives_by_id[GROUND] = function(at, z) asked = at z:set_f32(0, 35.5) return true end
fake.collision = false
fake.press("PAGEUP")
fake.frame()
check("Page Up: held 300 m up and frozen while the ground loads",
  fake.player.pos.x == 100 and fake.player.pos.z == 300 and fake.player.frozen == true)
fake.frame(30)
check("it waits while the ground hasn't loaded", fake.player.pos.z == 300 and asked == nil)
fake.collision = true
fake.frame(10)
check("then it stands 1 m over the ground, free to move",
  fake.player.pos.y == 200 and fake.player.pos.z == 36.5 and fake.player.frozen == false)
check("the ground was looked for from above the waypoint", asked.x == 100 and asked.y == 200 and asked.z == 1000)

local car = fake.vehicle(5, {x = 1, y = 2, z = 3})
fake.enter(car)
fake.player.pos = {x = 1, y = 2, z = 3}
fake.select(PAGE, ITEM)
fake.frame(3)
check("in a vehicle: the vehicle goes, with you in it", car.pos.x == 100 and car.pos.z == 36.5 and fake.player.pos.x == 1)

fake.natives_by_id[GROUND] = function() return false end
car.pos = {x = 7, y = 8, z = 9}
fake.select(PAGE, ITEM)
fake.frame(3)
check("no ground there: back where it was, and it says so",
  car.pos.x == 7 and car.pos.z == 9 and car.frozen == false and fake.last_note():find("No ground", 1, true) ~= nil)

fake.natives_by_id[GROUND] = function(_, z) z:set_f32(0, 10) return true end
fake.collision = false
fake.select(PAGE, ITEM)
fake.select(PAGE, ITEM)
fake.frame(200)
check("a second press while it waits does nothing", #fake.called("MAP::_GET_WAYPOINT_COORDS") == 4)
check("still no ground after 3 s: it keeps waiting", car.pos.z == 300)
fake.frame(200)
check("after 5 s it stops waiting and uses what it finds", car.pos.z == 11 and car.frozen == false)

print(failed == 0 and ("PASS: " .. passed .. " checks") or ("FAIL: " .. failed .. " of " .. (passed + failed)))
os.exit(failed == 0 and 0 or 1)
