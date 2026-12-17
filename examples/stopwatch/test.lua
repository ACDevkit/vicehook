-- Stopwatch's tests, offline against the Lua template's stand-in game. Run from examples/stopwatch/:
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
-- The next frame comes MS after the last press (a frame adds fake.frame_ms itself).
local function after(ms) fake.now = fake.now + ms - fake.frame_ms fake.frame() end

fake.load("mod")
fake.frame()
check("not started: nothing drawn", #fake.draws == 0)
fake.press("F15")
after(61234)
check("F15 starts it: 1:01.23", texts() == "1:01.23")
fake.press("F16")
check("F16 takes a lap, the first is the best", fake.last_note() == "Best lap: 1:01.23")
after(30000)
check("the time, the last lap and the best", texts() == "1:31.23|Lap 1  1:01.23|Best 1:01.23")
fake.press("F16")
after(45000)
check("a faster lap is the new best", texts() == "2:16.23|Lap 2  0:30.00|Best 0:30.00")
fake.press("F16")
check("a slower one isn't", fake.last_note() == "Best lap: 0:30.00")

fake.press("F15")
after(5000)
check("F15 again stops it: the time stays", texts():find("^2:16%.23|") ~= nil and fake.draws[2].color == 0xFFD24AFF)
fake.select("Stopwatch", "Lap")
fake.frame()
check("no laps while stopped", texts():find("Lap 3", 1, true) ~= nil)

fake.restart()
fake.press("F15")
after(1000)
check("after a restart the best lap is kept", texts() == "0:01.00|Best 0:30.00")
fake.select("Stopwatch", "Forget the best lap")
fake.frame()
check("Forget the best lap", texts():find("Best", 1, true) == nil and fake.files["store.json"] == "{}")

print(failed == 0 and ("PASS: " .. passed .. " checks") or ("FAIL: " .. failed .. " of " .. (passed + failed)))
os.exit(failed == 0 and 0 or 1)
