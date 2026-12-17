-- Saved places' tests, offline against the Lua template's stand-in game. Run from examples/saved-places/:
--   ..\..\build\Release\lua.exe test.lua
local fake = dofile("../../template-lua/tools/fake-game.lua")
local passed, failed = 0, 0
local function check(what, ok)
  print((ok and "pass " or "FAIL ") .. what)
  if ok then passed = passed + 1 else failed = failed + 1 end
end
local function labels() return table.concat(fake.labels("Saved places"), "|") end
local function save(name, x, y, z, h)
  fake.player.pos, fake.player.heading = {x = x, y = y, z = z}, h
  fake.select("Saved places", "Save this place")
  fake.answer(name)
end

fake.load("mod")
check("at first: only the save item", labels() == "Save this place")

save("Beach", 1, 2, 3, 1.5)
save("  Airport ", 40, 50, 6, 0.25)
check("two places, the name trimmed, and a link to delete", labels() == "Save this place|Beach|Airport|Delete a place")
check("it says it saved", fake.last_note() == "Saved Airport")

fake.player.pos, fake.player.heading = {x = 900, y = 900, z = 9}, 0
fake.select("Saved places", "Beach")
check("going there puts you on the spot, facing the same way",
  fake.player.pos.x == 1 and fake.player.pos.y == 2 and fake.player.pos.z == 3 and fake.player.heading == 1.5)

local car = fake.vehicle(5, {x = 0, y = 0, z = 0})
fake.enter(car)
fake.select("Saved places", "Airport")
check("in a vehicle: the vehicle goes", car.pos.x == 40 and car.heading == 0.25)
fake.enter(nil)

save("   ", 0, 0, 0, 0)
check("a blank name is refused", fake.last_note() == "A place needs a name" and #fake.labels("Saved places") == 4)

fake.restart()
check("after a game restart the places are still there", labels() == "Save this place|Beach|Airport|Delete a place")

fake.select("Delete a place", "Beach")
check("delete one: it leaves both pages", labels() == "Save this place|Airport|Delete a place" and
  table.concat(fake.labels("Delete a place"), "|") == "Airport" and fake.backs == 1)
fake.select("Delete a place", "Airport")
check("delete the last: the delete link goes too", labels() == "Save this place")
check("and the store is empty", fake.files["store.json"] == '{"places":[]}')

for i = 1, 50 do save("P" .. i, i, 0, 0, 0) end
save("One more", 0, 0, 0, 0)
check("50 places at most", #fake.labels("Saved places") == 52 and fake.last_note():find("50 places", 1, true) ~= nil)

print(failed == 0 and ("PASS: " .. passed .. " checks") or ("FAIL: " .. failed .. " of " .. (passed + failed)))
os.exit(failed == 0 and 0 or 1)
