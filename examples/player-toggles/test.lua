-- Player toggles' tests, offline against the Lua template's stand-in game. Run from examples/player-toggles/:
--   ..\..\build\Release\lua.exe test.lua
local fake = dofile("../../template-lua/tools/fake-game.lua")
local passed, failed = 0, 0
local function check(what, ok)
  print((ok and "pass " or "FAIL ") .. what)
  if ok then passed = passed + 1 else failed = failed + 1 end
end
-- What NAME was called with since the last look: its second argument for each call
local function seen(name)
  local t = {}
  for _, c in ipairs(fake.called(name)) do t[#t + 1] = tostring(c.args[2]) end
  return table.concat(t, " ")
end
local function clear() fake.calls = {} end
local S = "Player toggles settings"

fake.load("mod")
check("a settings page and a page of its own", fake.pages[1].name == S and fake.pages[1].settings and
  fake.pages[2].name == "Player toggles")
fake.frame(3)
check("all off: it sets nothing", #fake.called("ENTITY::SET_ENTITY_INVINCIBLE") + #fake.called("PED::SET_PED_CAN_RAGDOLL") +
  #fake.called("ENTITY::SET_ENTITY_VISIBLE") == 0)

fake.select(S, "Can't be hurt")
fake.frame(3)
check("Can't be hurt: set every frame", seen("ENTITY::SET_ENTITY_INVINCIBLE") == "true true true")
clear()
fake.select(S, "Can't be hurt")
fake.frame(3)
check("turned off: undone once, then left alone", seen("ENTITY::SET_ENTITY_INVINCIBLE") == "false")

clear()
fake.select(S, "Can't fall over")
fake.select(S, "Invisible")
fake.frame()
check("Can't fall over and Invisible", seen("PED::SET_PED_CAN_RAGDOLL") == "false" and
  seen("ENTITY::SET_ENTITY_VISIBLE") == "false" and fake.called("PED::SET_PED_CAN_RAGDOLL")[1].args[1] == fake.player)

fake.restart()
clear()
fake.frame()
check("after a restart the settings are kept", seen("PED::SET_PED_CAN_RAGDOLL") == "false" and
  seen("ENTITY::SET_ENTITY_VISIBLE") == "false" and seen("ENTITY::SET_ENTITY_INVINCIBLE") == "")
clear()
fake.select(S, "Invisible")
check("Invisible off: visible again", seen("ENTITY::SET_ENTITY_VISIBLE") == "true")

fake.natives["ENTITY::GET_ENTITY_MAX_HEALTH"] = function() return 200 end
fake.select("Player toggles", "Heal me")
check("Heal me: full health", seen("ENTITY::SET_ENTITY_HEALTH") == "200" and fake.last_note() == "Healed")

print(failed == 0 and ("PASS: " .. passed .. " checks") or ("FAIL: " .. failed .. " of " .. (passed + failed)))
os.exit(failed == 0 and 0 or 1)
