-- My mod: one menu page, one hotkey and one saved value. ViceHook runs this file once at start (and again on
-- "Reload Lua mods"); the functions given to the page and the hotkey run later. API: ViceHook's docs/lua-api.md.

local SAVE = "save.txt"                                   -- in this mod's own folder
local hellos = tonumber(vh.read_file(SAVE) or "") or 0   -- the saved value: how often you said hello

local function sayHello()
  hellos = hellos + 1
  vh.write_file(SAVE, tostring(hellos))
  vh.notify(string.format("Hello from %s! (%d times)", vh.mod.name, hellos))
end

local function whereAmI()
  local me = vh.native("PLAYER::PLAYER_PED_ID")
  local at = vh.native("ENTITY::GET_ENTITY_COORDS", me, true)
  vh.notify(string.format("You are at %.1f, %.1f, %.1f", at.x, at.y, at.z))
end

local page = vh.page(vh.mod.name)   -- ViceMenu > Lua mods > My mod
page:action("Say hello", sayHello)
page:action("Where am I?", whereAmI)
page:info("F12 says hello too")

vh.hotkey("F12", sayHello)  -- F1-F3 and F5-F10 are the layers' keys (VIctory, larp, VODKA)
