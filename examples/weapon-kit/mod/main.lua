-- Weapon kit: pick the weapons you want, then give them all at once from the page or with Numpad 0. "Give it when
-- I respawn" gives the kit again each time you're back on your feet. The picks are kept.
local WEAPONS = {  -- names and hashes from ViceMenu's weapon list
  {"Pistol", 0x7F0243FE}, {"Duke 1922 Pistol", 0x63701876}, {"Vom Feuer VF5", 0x9B877501},
  {"Shotgun", 0xE33BF980}, {"Assault Rifle", 0xA13BCF8E}, {"Kozlov KZ-59", 0x5DD5E66D},
}
local kit = vh.store.get("kit", {})  -- weapon name -> true
local onRespawn = vh.store.get("on_respawn", false)

local function give()
  local me = vh.native("PLAYER::PLAYER_PED_ID")
  local n = 0
  for _, w in ipairs(WEAPONS) do
    if kit[w[1]] then
      vh.give_weapon(me, w[2])
      n = n + 1
    end
  end
  vh.notify(n == 0 and "Your kit is empty" or ("Gave " .. n .. (n == 1 and " weapon" or " weapons")))
end

local page = vh.page("Weapon kit")
local pick = vh.page("Weapons in the kit")
page:action("Give my kit", give)
page:link("Weapons in the kit", pick)
page:toggle("Give it when I respawn", onRespawn, function(on)
  onRespawn = on
  vh.store.set("on_respawn", on)
end)
for _, w in ipairs(WEAPONS) do
  pick:toggle(w[1], kit[w[1]] == true, function(on)
    kit[w[1]] = on or nil
    vh.store.set("kit", kit)
  end)
end

vh.hotkey("NUMPAD0", give)
vh.on("player_spawned", function()
  if onRespawn then give() end
end)
