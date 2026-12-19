-- Hop in ViceHook's Lua: Page Up lifts the player 3 m. The "after" of docs/porting/from-vise.md: before/vise-hop.luau
-- ported. Natives take their arguments as they are typed in natives.lua, so there is no signature string.
vh.hotkey("PAGEUP", function()
  local me = vh.native("PLAYER::PLAYER_PED_ID")
  local at = vh.native("ENTITY::GET_ENTITY_COORDS", me, true)
  at.z = at.z + 3
  vh.native("ENTITY::SET_ENTITY_COORDS", me, at, false, false, false, false, -1.0)
  vh.hud.tip("Hop: up 3 m", 5)
end)
