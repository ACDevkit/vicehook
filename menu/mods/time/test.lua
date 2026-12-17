-- The Time mod's tests, offline against the Lua template's stand-in game. Run from menu/mods/time/:
--   ..\..\..\build\Release\lua.exe test.lua
local fake = dofile("../../../template-lua/tools/fake-game.lua")
local passed, failed = 0, 0
local function check(what, ok)
  print((ok and "pass " or "FAIL ") .. what)
  if ok then passed = passed + 1 else failed = failed + 1 end
end
local function last(name) local c = fake.called(name) return c[#c] and c[#c].args end
local P = "Time"

fake.natives["CLOCK::GET_CLOCK_HOURS"] = function() return 23 end
fake.natives["CLOCK::GET_CLOCK_MINUTES"] = function() return 30 end
fake.load(".")
check("the page has the items the C++ page had, in order", table.concat(fake.labels(P), "|") ==
  "Hour +1|Hour -1|Morning (07:00)|Noon (12:00)|Evening (19:00)|Midnight (00:00)|Freeze clock|Follow PC clock|Game speed")
fake.frame(2)
check("nothing kept: it leaves the clock alone", #fake.calls == 0)

fake.select(P, "Hour +1")
check("Hour +1 wraps 23:30 to 00:30", last("CLOCK::SET_CLOCK_TIME")[1] == 0 and last("CLOCK::SET_CLOCK_TIME")[2] == 30 and
  fake.last_note() == "Time 00:30")
fake.select(P, "Evening (19:00)")
check("Evening: 19:00", last("CLOCK::SET_CLOCK_TIME")[1] == 19 and last("CLOCK::SET_CLOCK_TIME")[2] == 0)
fake.select(P, "Freeze clock")
check("Freeze clock pauses it", last("CLOCK::PAUSE_CLOCK")[1] == true)
fake.select(P, "Game speed")
fake.frame()
check("Game speed x0.75, held each frame", last("MISC::SET_TIME_SCALE")[1] == 0.75)

fake.restart()
check("after a restart the page shows what was kept", fake.item(P, "Freeze clock").on == true and
  fake.item(P, "Game speed").value == 2)
fake.frame()
check("and the clock is stopped again, the speed held", last("CLOCK::PAUSE_CLOCK")[1] == true and
  last("MISC::SET_TIME_SCALE")[1] == 0.75)

fake.select(P, "Follow PC clock")
fake.frame()
local t = os.date("*t")
check("Follow PC clock sets the PC's hour each frame", last("CLOCK::SET_CLOCK_TIME")[1] == t.hour)
for _ = 1, 3 do fake.select(P, "Game speed") end
check("back to x1.00 sets normal speed", fake.item(P, "Game speed").value == 1 and last("MISC::SET_TIME_SCALE")[1] == 1.0)

fake.files["store.json"] = '{"speed":9,"frozen":false}'
fake.restart()
check("a bad kept speed falls back to x1.00", fake.item(P, "Game speed").value == 1)

print(failed == 0 and ("PASS: " .. passed .. " checks") or ("FAIL: " .. failed .. " of " .. (passed + failed)))
os.exit(failed == 0 and 0 or 1)
