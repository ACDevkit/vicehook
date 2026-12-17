-- Clock HUD: the game's time in the top right corner, and the real time under it if you want. Its settings page,
-- on the Lua mods page, picks 24 or 12 hours and the size.
local cfg = vh.settings({
  {key = "shown", label = "Show the clock", default = true},
  {key = "real", label = "Show the real time too", default = false},
  {key = "hours", label = "Hours", default = "24", options = {"24", "12"}},
  {key = "size", label = "Size", default = 0.03, min = 0.02, max = 0.05, step = 0.005},
})

local function fmt(h, m)
  if cfg.hours == "24" then return string.format("%02d:%02d", h, m) end
  return string.format("%d:%02d %s", (h + 11) % 12 + 1, m, h < 12 and "AM" or "PM")
end

vh.on_frame(function()
  if not cfg.shown then return end
  local h, m = vh.native("CLOCK::GET_CLOCK_HOURS"), vh.native("CLOCK::GET_CLOCK_MINUTES")
  vh.draw.text(fmt(h, m), 0.98, 0.02, cfg.size, 0xFFFFFFFF, 2, 2)
  if cfg.real then
    local t = os.date("*t")
    vh.draw.text(fmt(t.hour, t.min), 0.98, 0.02 + cfg.size * 1.2, cfg.size * 0.7, 0x9AA0AAFF, 2, 2)
  end
end)
