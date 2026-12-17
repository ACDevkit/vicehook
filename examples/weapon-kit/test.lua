-- Weapon kit's tests, offline against the Lua template's stand-in game. Run from examples/weapon-kit/:
--   ..\..\build\Release\lua.exe test.lua
local fake = dofile("../../template-lua/tools/fake-game.lua")
local passed, failed = 0, 0
local function check(what, ok)
  print((ok and "pass " or "FAIL ") .. what)
  if ok then passed = passed + 1 else failed = failed + 1 end
end
local function given()
  local t = {}
  for _, w in ipairs(fake.weapons) do t[#t + 1] = string.format("%X", w.key) end
  return table.concat(t, " ")
end

fake.load("mod")
fake.select("Weapon kit", "Give my kit")
check("an empty kit gives nothing and says so", #fake.weapons == 0 and fake.last_note() == "Your kit is empty")
check("the kit page lists six weapons", #fake.labels("Weapons in the kit") == 6)

fake.select("Weapons in the kit", "Shotgun")
fake.select("Weapons in the kit", "Pistol")
fake.press("NUMPAD0")
check("Numpad 0 gives the picks, in the list's order", given() == "7F0243FE E33BF980" and
  fake.weapons[1].ped == fake.player and fake.last_note() == "Gave 2 weapons")

fake.select("Weapons in the kit", "Shotgun")
fake.weapons = {}
fake.select("Weapon kit", "Give my kit")
check("a weapon taken out of the kit isn't given", given() == "7F0243FE" and fake.last_note() == "Gave 1 weapon")

fake.weapons = {}
fake.event("player_spawned", "{}")
fake.frame()
check("respawning gives nothing while that is off", #fake.weapons == 0)
fake.select("Weapon kit", "Give it when I respawn")
fake.event("player_spawned", "{}")
fake.frame()
check("and the kit when it is on", given() == "7F0243FE")

fake.restart()
check("after a restart the picks are kept", fake.item("Weapons in the kit", "Pistol").on == true and
  fake.item("Weapons in the kit", "Shotgun").on == false and fake.item("Weapon kit", "Give it when I respawn").on)

print(failed == 0 and ("PASS: " .. passed .. " checks") or ("FAIL: " .. failed .. " of " .. (passed + failed)))
os.exit(failed == 0 and 0 or 1)
