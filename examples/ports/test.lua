-- The Lua port's tests (after/hop-lua), offline against the Lua template's stand-in game. Run from examples/ports/:
--   ..\..\build\Release\lua.exe test.lua
local fake = dofile("../../template-lua/tools/fake-game.lua")
local passed, failed = 0, 0
local function check(what, ok)
  print((ok and "pass " or "FAIL ") .. what)
  if ok then passed = passed + 1 else failed = failed + 1 end
end

fake.load("after/hop-lua")
fake.player.pos = {x = 100, y = -50, z = 12}
fake.frame(2)
check("without the key it does nothing", fake.player.pos.z == 12 and next(fake.hud) == nil)

fake.press("PAGEUP")
fake.frame()
local p = fake.player.pos
check("Page Up lifts the player 3 m and nothing else", p.x == 100 and p.y == -50 and p.z == 15)
local _, tip = next(fake.hud)
check("and says so in the game's tip box", tip and tip.kind == "tip" and tip.text == "Hop: up 3 m" and tip.seconds == 5)

fake.press("PAGEUP")
fake.frame()
check("again: 3 m more", fake.player.pos.z == 18)

-- The gta6master port (after/quick-actions-lua): F5 shows the window, its buttons and slider call the natives.
fake.restart()
fake.load("after/quick-actions-lua")
local function drawn(text)
  for _, d in ipairs(fake.draws) do if d.text == text then return true end end
  return false
end
local function step(key)
  fake.key(key, true); fake.frame(); fake.key(key, false); fake.frame()
end
fake.frame(2)
check("hidden until F5", not drawn("Quick actions"))
fake.press("F5")
fake.frame()
check("F5 shows the window with its buttons", drawn("Quick actions") and drawn("Enable invincibility") and drawn("Clear wanted level"))
step("RETURN")
local inv = fake.called("ENTITY::SET_ENTITY_INVINCIBLE")
check("Enter on the first button makes the player invincible", #inv == 1 and inv[1].args[2] == true)
step("DOWN"); step("DOWN"); step("DOWN"); step("RETURN")
check("Down three times and Enter clears the wanted level", #fake.called("PLAYER::CLEAR_PLAYER_WANTED_LEVEL") == 1)
step("DOWN"); step("LEFT")
local max = fake.called("PLAYER::SET_MAX_WANTED_LEVEL")
check("Left on the slider sets the maximum wanted level to 4", #max == 1 and max[1].args[1] == 4)
fake.press("F5")
fake.draws = {}
fake.frame()
check("F5 again hides it", not drawn("Quick actions"))

print(failed == 0 and ("PASS: " .. passed .. " checks") or ("FAIL: " .. failed .. " of " .. (passed + failed)))
os.exit(failed == 0 and 0 or 1)
