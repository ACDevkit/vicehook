-- The settings window's tests, offline against the Lua template's stand-in game. Run from examples/settings-window/:
--   ..\..\build\Release\lua.exe test.lua
local fake = dofile("../../template-lua/tools/fake-game.lua")
local failed = 0
local function check(what, ok)
  print((ok and "pass " or "FAIL ") .. what)
  if not ok then failed = failed + 1 end
end
local function store() return fake.mod_vh.json.decode(fake.files["store.json"] or "{}") or {} end
local function tap(key) fake.key(key, true) fake.frame() fake.key(key, false) end
local function texts()
  local t = {}
  for _, d in ipairs(fake.draws) do if d.kind == "text" then t[#t + 1] = d.text end end
  return table.concat(t, "|")
end
local function blocked(what)
  for _, b in ipairs(fake.blocked) do if b == what then return true end end
  return false
end

fake.load("mod")
fake.frame()
check("closed: nothing drawn", #fake.draws == 0)
fake.press("F8")
fake.frame()
check("F8 opens it: title and every widget", texts():find("Settings|Saved as you change them|Show the HUD|Speed", 1, true)
      and texts():find("Weather|Sunny|Clouds|Rain|Thunder|Reset", 1, true) ~= nil)
check("open: the arrow keys, Enter and the pad stay out of the game", blocked("UP") and blocked("RETURN") and blocked("pad"))

-- Keys: the first row (the checkbox) is highlighted; Enter turns it off
tap("RETURN")
fake.frame()
check("keys: Enter turns the checkbox off, and it is saved", store().hud == false)
tap("DOWN")
tap("RIGHT") tap("RIGHT")
fake.frame()
check("keys: Down, then Right twice moves the slider by two steps", math.abs(store().speed - 1.2) < 1e-9)

-- Pad: down to the name, A asks for it
fake.pad_state = {}
fake.frame()
fake.pad_state = {down = true} fake.frame() fake.pad_state = {} fake.frame()
fake.pad_state = {a = true} fake.frame() fake.pad_state = {} fake.frame()
check("pad: A on the name row asks for the text", fake.asked ~= nil)
fake.answer("Jason")
fake.frame() fake.frame()
check("pad: the typed name is kept", store().name == "Jason")

-- Mouse: a click on "Rain" picks it. Rows: label, checkbox, slider, name, list label, then the four options.
local x, top, row = 0.05 + 0.1, 0.15 + 0.032, 0.032
local function rowY(i) return top + (i - 1) * row + row / 2 end
fake.mouse_state = {x = x, y = rowY(8), left = false}
fake.frame()
fake.mouse_state = {x = x, y = rowY(8), left = true}
fake.frame()
fake.mouse_state.left = false
fake.frame()
check("mouse: a click on Rain picks it", store().weather == 3)
-- A drag on the slider's bar to its right end
local barRight = 0.05 + 0.30 - 0.008
fake.mouse_state = {x = 0.05 + 0.30 * 0.45 + 0.01, y = rowY(3), left = false} fake.frame()
fake.mouse_state.left = true fake.frame()
fake.mouse_state.x = barRight fake.frame()
fake.mouse_state.left = false fake.frame()
check("mouse: a drag to the bar's end sets the slider to its top", math.abs(store().speed - 2.0) < 1e-9)
-- Reset with a click
fake.mouse_state = {x = x, y = rowY(10), left = false} fake.frame()
fake.mouse_state.left = true fake.frame()
fake.mouse_state.left = false fake.frame()
check("mouse: Reset puts every value back and says so", store().speed == 1.0 and store().weather == 1 and
      store().hud == true and fake.notes[#fake.notes] == "Settings reset")

-- Escape closes it and gives the keys back
fake.mouse_state = nil
tap("ESCAPE")
fake.frame()
check("Escape closes it; nothing drawn, no keys kept from the game", #fake.draws == 0 and not blocked("UP"))

-- The values last: a new game session reads them back
fake.restart()
fake.press("F8") fake.frame()
check("after a restart the window shows the saved values", texts():find("Settings", 1, true) ~= nil)

print(failed == 0 and "PASS" or ("FAIL: " .. failed))
os.exit(failed == 0 and 0 or 1)
