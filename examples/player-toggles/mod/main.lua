-- Player toggles: can't be hurt, can't fall over and invisible, from one settings page. The settings are kept, and
-- the mod sets them each frame while they're on. Its own page heals you.
local function me() return vh.native("PLAYER::PLAYER_PED_ID") end

local cfg = vh.settings({
  {key = "god", label = "Can't be hurt", default = false},
  {key = "ragdoll", label = "Can't fall over", default = false},
  {key = "invisible", label = "Invisible", default = false},
}, function(key, on)
  if on then return end  -- turning one off undoes it once
  if key == "god" then vh.native("ENTITY::SET_ENTITY_INVINCIBLE", me(), false) end
  if key == "ragdoll" then vh.native("PED::SET_PED_CAN_RAGDOLL", me(), true) end
  if key == "invisible" then vh.native("ENTITY::SET_ENTITY_VISIBLE", me(), true) end
end)

vh.on_frame(function()
  local p = me()
  if cfg.god then vh.native("ENTITY::SET_ENTITY_INVINCIBLE", p, true) end
  if cfg.ragdoll then vh.native("PED::SET_PED_CAN_RAGDOLL", p, false) end
  if cfg.invisible then vh.native("ENTITY::SET_ENTITY_VISIBLE", p, false) end
end)

vh.page("Player toggles"):action("Heal me", function()
  local p = me()
  vh.native("ENTITY::SET_ENTITY_HEALTH", p, vh.native("ENTITY::GET_ENTITY_MAX_HEALTH", p, false), nil, false, false)
  vh.notify("Healed")
end)
