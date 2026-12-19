-- Hop as a VISE Luau script: Page Up lifts the player 3 m. The "before" of docs/porting/from-vise.md;
-- after/hop-lua is the same mod in ViceHook's Lua. ViceHook's ViceLuau.asi also runs this file as it is.
vise.on_tick(function()
    if not vise.input.just_pressed("PAGEUP") then return end
    local me = vise.native.call("PLAYER::PLAYER_PED_ID", "->h")
    local x, y, z = vise.native.call("ENTITY::GET_ENTITY_COORDS", "h,b->v3", me, true)
    vise.native.call("ENTITY::SET_ENTITY_COORDS", "h,v3,b,b,b,b,f32->", me, x, y, z + 3, false, false, false, false, -1)
    vise.gameui.notice("tip", "Hop", "Up 3 m")
end)
