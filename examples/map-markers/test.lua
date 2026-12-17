-- Map markers' tests, offline against the Lua template's stand-in game. Run from examples/map-markers/:
--   ..\..\build\Release\lua.exe test.lua
local fake = dofile("../../template-lua/tools/fake-game.lua")
local passed, failed = 0, 0
local function check(what, ok)
  print((ok and "pass " or "FAIL ") .. what)
  if ok then passed = passed + 1 else failed = failed + 1 end
end
local OBJECTIVE, FRIENDLY = 0x1857A152, 0xFAAB68A9
local P = "Map markers"
local function markers(style)
  local t = {}
  for _, m in pairs(fake.markers) do if m.style == style then t[#t + 1] = m end end
  table.sort(t, function(a, b) return a.pos.x < b.pos.x end)
  return t
end
local function mark(x, y) fake.player.pos = {x = x, y = y, z = 1} fake.select(P, "Mark this spot") end

fake.load("mod")
mark(10, 20)
mark(-300.4, 99.6)
local m = markers(OBJECTIVE)
check("two markers where you stood", #m == 2 and m[1].pos.x == -300.4 and m[2].pos.y == 20)
check("each one listed to remove", fake.labels(P)[4] == "Remove 1 (10, 20)" and fake.labels(P)[5] == "Remove 2 (-300, 100)")

fake.restart()
check("after a restart they are put back", #markers(OBJECTIVE) == 2 and #fake.labels(P) == 5)
fake.select(P, "Remove 1 (10, 20)")
m = markers(OBJECTIVE)
check("Remove 1 takes that one only", #m == 1 and m[1].pos.x == -300.4 and fake.labels(P)[4] == "Remove 1 (-300, 100)")
fake.select(P, "Remove all")
check("Remove all", next(fake.markers) == nil and #fake.labels(P) == 2 and fake.files["store.json"]:find('"spots":[]', 1, true))

for i = 1, 21 do mark(i, 0) end
check("20 at most", #markers(OBJECTIVE) == 20 and fake.last_note() == "20 markers at most")
fake.select(P, "Remove all")

local car = fake.vehicle(5, {x = 1, y = 2, z = 3})
fake.natives["PLAYER::GET_PLAYERS_LAST_VEHICLE"] = function() return car end
fake.event("left_vehicle", "{}")
fake.frame()
m = markers(FRIENDLY)
check("getting out marks the car", #m == 1 and m[1].entity == car)
fake.event("left_vehicle", "{}")
fake.frame()
local n = 0
for _ in pairs(fake.markers) do n = n + 1 end
check("only one car marker at a time", n == 1)
fake.event("entered_vehicle", "{}")
fake.frame()
check("getting in removes it", next(fake.markers) == nil)

fake.select(P, "Mark my car when I get out")
fake.event("left_vehicle", "{}")
fake.frame()
check("with it off, no car marker", next(fake.markers) == nil)

print(failed == 0 and ("PASS: " .. passed .. " checks") or ("FAIL: " .. failed .. " of " .. (passed + failed)))
os.exit(failed == 0 and 0 or 1)
