-- Vehicle spawner's tests, offline against the Lua template's stand-in game. Run from examples/vehicle-spawner/:
--   ..\..\build\Release\lua.exe test.lua
local fake = dofile("../../template-lua/tools/fake-game.lua")
local passed, failed = 0, 0
local function check(what, ok)
  print((ok and "pass " or "FAIL ") .. what)
  if ok then passed = passed + 1 else failed = failed + 1 end
end
local BANSHEE, RHODE, TOURIST = 0x4892BE1F9E76DE37, 0x1234, 0x11CE72690BB236BC  -- RHODE: a stand-in key
fake.models[BANSHEE] = {name = "banshee", kind = "vehicle"}
fake.models[RHODE] = {name = "rhode", kind = "vehicle"}
fake.models[TOURIST] = {name = "a_m_y_aa_tourist_casual_mixed_mid_00", kind = "ped"}
local P = "Vehicle spawner"
local function type_name(text) fake.select(P, "Type a name") fake.answer(text) end

fake.load("mod")
fake.player.pos, fake.player.heading = {x = 10, y = 20, z = 1}, 0
fake.select(P, "Spawn it")
local car = fake.spawned[1]
check("Spawn it: a banshee 6 m in front", car and car.model == BANSHEE and car.pos.x == 10 and car.pos.y == 26)
check("and you're in it", fake.player_vehicle == car)

fake.select(P, "Vehicle")
fake.select(P, "Get in")
fake.enter(nil)
fake.select(P, "Spawn it")
check("the choice picks the rhode, and with Get in off you stay out",
  fake.spawned[2].model == RHODE and fake.player_vehicle == nil)

type_name("Banshee")
check("a typed name works in capitals too", fake.spawned[3].model == BANSHEE)
check("and it is listed to spawn again", fake.labels(P)[5] == "Again: banshee")
type_name("rhode")
type_name("banshee")
check("the newest first, no repeats", fake.labels(P)[5] == "Again: banshee" and fake.labels(P)[6] == "Again: rhode" and
  #fake.labels(P) == 6)

type_name("nothing")
check("an unknown name says so", fake.last_note() == "No vehicle called nothing" and #fake.spawned == 5)
type_name("a_m_y_aa_tourist_casual_mixed_mid_00")
check("a ped's name is not a vehicle", fake.last_note():find("No vehicle called", 1, true) ~= nil and #fake.spawned == 5)
fake.refuse[RHODE] = true
fake.select(P, "Again: rhode")
check("when the game refuses the model it says so", fake.last_note() == "The game refused rhode")

fake.restart()
check("after a restart: Get in stays off and the names are kept",
  fake.item(P, "Get in").on == false and fake.labels(P)[5] == "Again: banshee")
for i = 1, 6 do fake.models[i * 1000] = {name = "car" .. i, kind = "vehicle"} type_name("car" .. i) end
check("5 names at most", #fake.labels(P) == 9 and fake.labels(P)[5] == "Again: car6")

print(failed == 0 and ("PASS: " .. passed .. " checks") or ("FAIL: " .. failed .. " of " .. (passed + failed)))
os.exit(failed == 0 and 0 or 1)
