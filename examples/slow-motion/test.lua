-- Slow motion's tests, offline against the Lua template's stand-in game. Run from examples/slow-motion/:
--   ..\..\build\Release\lua.exe test.lua
local fake = dofile("../../template-lua/tools/fake-game.lua")
local passed, failed = 0, 0
local function check(what, ok)
  print((ok and "pass " or "FAIL ") .. what)
  if ok then passed = passed + 1 else failed = failed + 1 end
end
local function scales()
  local t = {}
  for _, c in ipairs(fake.called("MISC::SET_TIME_SCALE")) do t[#t + 1] = tostring(c.args[1]) end
  fake.calls = {}
  return table.concat(t, " ")
end

fake.load("mod")
fake.frame(3)
check("at full speed it does nothing", scales() == "" and #fake.draws == 0)
check("the page offers four speeds", table.concat(fake.item("Slow motion", "Speed").options, " ") == "100% 75% 50% 25%")

fake.press("NUMPAD0")
fake.frame(3)
check("Numpad 0: 75%, set every frame", scales() == "0.75 0.75 0.75")
check("with a tag at the top", #fake.draws == 1 and fake.draws[1].text == "Slow motion 75%" and fake.draws[1].align == 1)
fake.press("NUMPAD0")
fake.press("NUMPAD0")
fake.frame()
check("twice more: 25%", scales() == "0.25" and fake.draws[1].text == "Slow motion 25%")

fake.reload()
fake.frame()
check("a reload keeps the speed", scales() == "0.25" and fake.item("Slow motion", "Speed").value == 4)
fake.press("NUMPAD0")
fake.frame(2)
check("once more: back to 100%, set once, no tag", scales() == "1.0" and #fake.draws == 0)

fake.select("Slow motion", "Speed")
fake.frame()
check("the page's choice works too", scales() == "0.75")

fake.kept = {}  -- the game drops vh.keep values when it starts again; fake.restart() keeps them
fake.restart()
fake.frame()
check("a new game session starts at 100%", scales() == "" and #fake.draws == 0)

print(failed == 0 and ("PASS: " .. passed .. " checks") or ("FAIL: " .. failed .. " of " .. (passed + failed)))
os.exit(failed == 0 and 0 or 1)
