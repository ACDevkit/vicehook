-- ViceHookTest's "textstyle" part (tests/vhtest.cpp) starts this mod with a "vhtext.start" event. The mod makes a
-- style, reports it as "vhtext.check" events ("1" or "0", a tab, what, a tab, detail), and then draws red text with a
-- blue outline and the game's pricedown in green along the bottom of the screen every frame until "vhtext.stop".
local function report(what, ok, detail)
  vh.emit("vhtext.check", (ok and "1" or "0") .. "\t" .. what .. "\t" .. tostring(detail or ""))
end

local drawing, style, game = false, nil, nil
vh.on("vhtext.start", function()
  local why
  style, why = vh.text_style{size = 0.06, color = 0xFF3030FF, outline = 0.004, outline_color = 0x3060FFFF, font = 2}
  local again = vh.text_style{size = 0.06, color = 0xFF3030FF, outline = 0.004, outline_color = 0x3060FFFF, font = 2}
  report("B28 lua: vh.text_style makes a style, the same one for the same fields", style ~= nil and again == style,
    tostring(style) .. " " .. tostring(again) .. " " .. tostring(why))
  game = vh.text_style{size = 0.07, color = 0x30FF60FF, align = 2}
  report("B28 lua: an unknown field is an error", not pcall(vh.text_style, {outline_colour = 1}), "")
  drawing = style ~= nil and game ~= nil
  vh.emit("vhtext.ready", "")
end)
vh.on("vhtext.stop", function() drawing = false end)
vh.on_frame(function()
  if not drawing then return end
  vh.draw.text_styled("Styled from Lua", 0.05, 0.86, 0, 0, style)
  vh.draw.game_text("pricedown", "LUA", 0.95, 0.86, 0, 0, game)
end)
