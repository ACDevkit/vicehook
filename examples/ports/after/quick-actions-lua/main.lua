-- Quick actions in ViceHook's Lua: the "after" of docs/porting/from-gta6master.md, gta6master's
-- examples/quick_actions.lua ported. F5 shows or hides the window. Natives run at once, so there are no callbacks.
local shown, ticks, max_wanted, status = false, 0, 5, "Ready"

local function me() return vh.native("PLAYER::PLAYER_PED_ID") end

vh.every(1000, function() ticks = ticks + 1 end)

vh.hotkey("F5", function()
  shown = not shown
  if not shown then vh.ui.focus(nil) end
end)

vh.on_frame(function()
  if not shown then return end
  local open = vh.ui.window("Quick actions", 0.05, 0.15, 0.30, function()
    vh.ui.label("Timer ticks: " .. ticks)
    vh.ui.separator()
    if vh.ui.button("Enable invincibility") then
      vh.native("ENTITY::SET_ENTITY_INVINCIBLE", me(), true)
      status = "Invincible"
    end
    if vh.ui.button("Disable invincibility") then
      vh.native("ENTITY::SET_ENTITY_INVINCIBLE", me(), false)
      status = "Not invincible"
    end
    if vh.ui.button("Restore stamina") then
      vh.native("PED::_RESTORE_PED_STAMINA", me(), 1.0)
      status = "Stamina restored"
    end
    if vh.ui.button("Clear wanted level") then
      vh.native("PLAYER::CLEAR_PLAYER_WANTED_LEVEL", me())
      status = "Wanted level cleared"
    end
    local level = vh.ui.slider("Maximum wanted level", max_wanted, 0, 5, 1)
    if level ~= max_wanted then
      max_wanted = level
      vh.native("PLAYER::SET_MAX_WANTED_LEVEL", level)
      status = "Maximum wanted level " .. level
    end
    vh.ui.label("Status: " .. status)
  end)
  if not open then shown = false; vh.ui.focus(nil) end
end)
