-- A settings window made with vh.ui: F8 opens and closes it. Every widget is here, and every value is kept with
-- vh.store. Use it with the mouse, with the arrow keys and Enter, or with the pad's d-pad and A. Escape or B closes it.
local s = {
  hud = vh.store.get("hud", true),
  speed = vh.store.get("speed", 1.0),
  name = vh.store.get("name", "Player"),
  weather = vh.store.get("weather", 1),
}
local WEATHER = {"Sunny", "Clouds", "Rain", "Thunder"}
local open = false

vh.hotkey("F8", function()
  open = not open
  vh.ui.focus(open and "Settings" or nil)
end)

local saved = {}
for k, v in pairs(s) do saved[k] = v end
local function save()  -- only what changed: vh.store writes its file
  for k, v in pairs(s) do
    if saved[k] ~= v then vh.store.set(k, v) saved[k] = v end
  end
end

vh.on_frame(function()
  if not open then return end
  open = vh.ui.window("Settings", 0.05, 0.15, 0.30, function()
    vh.ui.label("Saved as you change them")
    s.hud = vh.ui.checkbox("Show the HUD", s.hud)
    s.speed = vh.ui.slider("Speed", s.speed, 0.5, 2.0, 0.1)
    s.name = vh.ui.text_input("Name", s.name)
    s.weather = vh.ui.list("Weather", WEATHER, s.weather)
    if vh.ui.button("Reset") then
      s.hud, s.speed, s.name, s.weather = true, 1.0, "Player", 1
      vh.notify("Settings reset")
    end
  end)
  save()
end)
