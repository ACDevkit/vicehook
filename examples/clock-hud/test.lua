-- Clock HUD's tests, offline against the Lua template's stand-in game. Run from examples/clock-hud/:
--   ..\..\build\Release\lua.exe test.lua
local fake = dofile("../../template-lua/tools/fake-game.lua")
local passed, failed = 0, 0
local function check(what, ok)
  print((ok and "pass " or "FAIL ") .. what)
  if ok then passed = passed + 1 else failed = failed + 1 end
end
local S = "Clock HUD settings"
local hour, minute = 19, 5
fake.natives["CLOCK::GET_CLOCK_HOURS"] = function() return hour end
fake.natives["CLOCK::GET_CLOCK_MINUTES"] = function() return minute end

fake.load("mod")
check("a settings page, listed on the Lua mods page", fake.pages[1].name == S and fake.pages[1].settings == true)
fake.frame()
check("the game's time, 24 hours, top right", #fake.draws == 1 and fake.draws[1].text == "19:05" and
  fake.draws[1].align == 2 and fake.draws[1].size == 0.03)

fake.select(S, "Hours")
fake.frame()
check("12 hours: 7:05 PM", fake.draws[1].text == "7:05 PM")
hour, minute = 0, 30
fake.frame()
check("half past midnight is 12:30 AM", fake.draws[1].text == "12:30 AM")
hour = 12
fake.frame()
check("noon is 12:30 PM", fake.draws[1].text == "12:30 PM")

fake.select(S, "Size")
fake.frame()
check("Size goes up a step", math.abs(fake.draws[1].size - 0.035) < 1e-9)

fake.select(S, "Show the real time too")
fake.frame()
local t = os.date("*t")
check("the real time under it, smaller", #fake.draws == 2 and fake.draws[2].text:find("^%d+:%d%d [AP]M$") ~= nil and
  fake.draws[2].size < fake.draws[1].size and fake.draws[2].y > fake.draws[1].y)
check("and it is the PC's hour", tonumber(fake.draws[2].text:match("^(%d+)")) == (t.hour + 11) % 12 + 1)

fake.restart()
fake.frame()
check("after a restart the settings are kept", #fake.draws == 2 and fake.draws[1].text == "12:30 PM")
fake.select(S, "Show the clock")
fake.frame()
check("Show the clock off: nothing drawn", #fake.draws == 0)

print(failed == 0 and ("PASS: " .. passed .. " checks") or ("FAIL: " .. failed .. " of " .. (passed + failed)))
os.exit(failed == 0 and 0 or 1)
