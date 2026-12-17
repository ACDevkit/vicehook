-- Wanted control's tests, offline against the Lua template's stand-in game. Run from examples/wanted-control/:
--   ..\..\build\Release\lua.exe test.lua
local fake = dofile("../../template-lua/tools/fake-game.lua")
local passed, failed = 0, 0
local function check(what, ok)
  print((ok and "pass " or "FAIL ") .. what)
  if ok then passed = passed + 1 else failed = failed + 1 end
end
local function last(name) local c = fake.called(name) return c[#c] and c[#c].args end
local function count(name) return #fake.called(name) end
local P = "Wanted control"
local stars = 0
fake.natives["PLAYER::GET_PLAYER_WANTED_LEVEL"] = function() return stars end
fake.natives["PLAYER::GET_MAX_WANTED_LEVEL"] = function() return 4 end

fake.load("mod")
fake.select(P, "Never wanted")
check("Never wanted: no stars allowed, and the stars now cleared",
  last("PLAYER::SET_MAX_WANTED_LEVEL")[1] == 0 and count("PLAYER::CLEAR_PLAYER_WANTED_LEVEL") == 1)
fake.frame(5)
check("no stars: nothing more to clear", count("PLAYER::CLEAR_PLAYER_WANTED_LEVEL") == 1)
stars = 2
fake.frame()
check("stars anyway: cleared in the next frame", count("PLAYER::CLEAR_PLAYER_WANTED_LEVEL") == 2 and
  last("PLAYER::CLEAR_PLAYER_WANTED_LEVEL")[1] == fake.player)
fake.select(P, "Never wanted")
fake.frame(5)
check("turned off: the old cap comes back and stars stay", last("PLAYER::SET_MAX_WANTED_LEVEL")[1] == 4 and
  count("PLAYER::CLEAR_PLAYER_WANTED_LEVEL") == 2)

fake.press("PAGEDOWN")
check("Page Down clears the stars", count("PLAYER::CLEAR_PLAYER_WANTED_LEVEL") == 3)
fake.select(P, "Clear my stars")
check("so does the page", count("PLAYER::CLEAR_PLAYER_WANTED_LEVEL") == 4)

fake.select(P, "Police ignore me")
check("Police ignore me", last("PLAYER::SET_POLICE_IGNORE_PLAYER")[2] == true)
fake.event("player_spawned", "{}")
fake.frame()
check("set again for a new player ped", count("PLAYER::SET_POLICE_IGNORE_PLAYER") == 2)
fake.select(P, "Police ignore me")
fake.event("player_spawned", "{}")
fake.frame()
check("off: set back, and not again on a respawn", last("PLAYER::SET_POLICE_IGNORE_PLAYER")[2] == false and
  count("PLAYER::SET_POLICE_IGNORE_PLAYER") == 3)

fake.event("wanted_changed", '{"level":1,"was":0}')
fake.frame()
check("one star: it says so", fake.last_note() == "1 star")
fake.event("wanted_changed", '{"level":3,"was":1}')
fake.event("wanted_changed", '{"level":2,"was":3}')
fake.frame()
check("up to three says so, down to two doesn't", fake.last_note() == "3 stars" and #fake.notes == 2)

print(failed == 0 and ("PASS: " .. passed .. " checks") or ("FAIL: " .. failed .. " of " .. (passed + failed)))
os.exit(failed == 0 and 0 or 1)
