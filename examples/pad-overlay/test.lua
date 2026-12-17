-- Pad overlay's tests, offline against the Lua template's stand-in game. Run from examples/pad-overlay/:
--   ..\..\build\Release\lua.exe test.lua
local fake = dofile("../../template-lua/tools/fake-game.lua")
local passed, failed = 0, 0
local function check(what, ok)
  print((ok and "pass " or "FAIL ") .. what)
  if ok then passed = passed + 1 else failed = failed + 1 end
end
local function near(a, b) return math.abs(a - b) < 1e-9 end
-- Draws: 1 panel, 2-3 left stick (square, dot), 4-5 right stick, 6-7 triggers, 8-11 A B X Y
local OFF = 0x303840FF

fake.load("mod")
fake.frame()
check("no pad: nothing drawn", #fake.draws == 0)

fake.pad_state = {}
fake.frame()
check("a pad at rest: panel, two sticks, two triggers, four buttons", #fake.draws == 11)
check("bottom right by default", near(fake.draws[1].x, 0.82) and near(fake.draws[1].y, 0.84))
local restL, restR = fake.draws[3].x, fake.draws[5].y
check("buttons up are grey", fake.draws[8].color == OFF and fake.draws[11].color == OFF)

fake.pad_state = {lx = 1, ry = 1, a = true, y = true, lt = 0.5}
fake.frame()
check("left stick right: its dot moves right", near(fake.draws[3].x - restL, 0.016))
check("right stick up: its dot moves up", near(restR - fake.draws[5].y, 0.024))
check("A and Y light up, B and X don't", fake.draws[8].color == 0x2EE6D6FF and fake.draws[11].color == 0xFFD24AFF and
  fake.draws[9].color == OFF and fake.draws[10].color == OFF)
check("the left trigger half way: half a bar", near(fake.draws[6].w, 0.025) and near(fake.draws[7].w, 0))

fake.select("Pad overlay", "Corner")
fake.frame()
check("Corner: bottom left", near(fake.draws[1].x, 0.02) and near(fake.draws[1].y, 0.84))
fake.select("Pad overlay", "Corner")
fake.select("Pad overlay", "Corner")
fake.frame()
check("then top left", near(fake.draws[1].x, 0.02) and near(fake.draws[1].y, 0.04))

fake.restart()
fake.pad_state = {}
fake.frame()
check("the corner is kept", near(fake.draws[1].y, 0.04))
fake.select("Pad overlay", "Show it")
fake.frame()
check("Show it off: nothing drawn", #fake.draws == 0)

print(failed == 0 and ("PASS: " .. passed .. " checks") or ("FAIL: " .. failed .. " of " .. (passed + failed)))
os.exit(failed == 0 and 0 or 1)
