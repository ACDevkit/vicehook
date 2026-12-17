# Lua cookbook

Short Lua mods for ViceMenu, one job each. Every recipe is a whole `main.lua`. To try one, make a folder
`scripts\<name>\` beside `ViceMenu.asi`, save the code there as `main.lua`, then pick ViceMenu > Lua mods > Reload
Lua mods. The functions are all in [lua-api.md](lua-api.md).

Most recipes need ViceHook and ViceMenu 0.12.0 or newer. The hotkeys here are `PAGEUP`, `PAGEDOWN`, the number pad
and `F13` to `F24`, since other mods use most F keys. Change them to suit you.

`tools/cookbook-test.lua` runs every recipe offline in the Lua template's stand-in game. It loads each one, uses
every menu item it makes, presses each hotkey and runs frames, timers and events. CI runs it on each push, so the
code here always runs. From the repo root:

```
build\Release\lua.exe tools\cookbook-test.lua
```

## 1. A page with one item

The smallest mod. It adds a page under ViceMenu > Lua mods with one item that shows a message.

```lua
vh.page("Hello"):action("Say hello", function()
  vh.notify("Hello from Lua!")
end)
```

## 2. An ON/OFF item that works every frame

The toggle keeps a flag, and the frame function does the work while it is on. Turning it off undoes it once.

```lua
local god = false

vh.page("God mode"):toggle("Can't be hurt", god, function(on)
  god = on
  if not on then
    vh.native("ENTITY::SET_ENTITY_INVINCIBLE", vh.native("PLAYER::PLAYER_PED_ID"), false)
  end
end)

vh.on_frame(function()
  if god then
    vh.native("ENTITY::SET_ENTITY_INVINCIBLE", vh.native("PLAYER::PLAYER_PED_ID"), true)
  end
end)
```

## 3. A choice of options

Left and Right pick an option, and the function gets its number. This one sets the most wanted stars you can get.

```lua
local stars = {"0", "1", "2", "3", "4", "5"}

vh.page("Wanted cap"):choice("Most stars", stars, 6, function(i)
  vh.native("PLAYER::SET_MAX_WANTED_LEVEL", i - 1)
  vh.notify("Most stars: " .. (i - 1))
end)
```

## 4. Pages that link to each other

The first page is the one on the Lua mods page. Links reach the others, and `vh.back` goes back one page.

```lua
local main = vh.page("Toolbox")
local player = vh.page("Player")
local world = vh.page("World")
main:link("Player", player)
main:link("World", world)

player:action("Clear wanted level", function()
  vh.native("PLAYER::CLEAR_PLAYER_WANTED_LEVEL", vh.native("PLAYER::PLAYER_PED_ID"))
end)
player:action("Back", vh.back)

world:action("Noon", function() vh.native("CLOCK::SET_CLOCK_TIME", 12, 0, 0, false) end)
world:action("Midnight", function() vh.native("CLOCK::SET_CLOCK_TIME", 0, 0, 0, false) end)
world:action("Back", vh.back)
```

## 5. A page that builds itself again

`page:clear()` empties a page so you can fill it from your own list. This one keeps a short to-do list.

```lua
local page = vh.page("To do")
local list = {}
local build

function build()
  page:clear()
  page:title("To do (" .. #list .. ")")
  page:action("Add a line", function()
    vh.ask_text("New line", "", function(text)
      list[#list + 1] = text
      build()
    end)
  end)
  for i, line in ipairs(list) do
    page:action("Done: " .. line, function()
      table.remove(list, i)
      build()
    end)
  end
end

build()
```

## 6. Ask the player for text

`vh.ask_text` opens ViceMenu's name page. The function gets the text when the player picks Save.

```lua
local name = "Jason"
local page = vh.page("Greeting")

page:action("Set my name", function()
  vh.ask_text("Your name", name, function(text)
    name = text
    vh.notify("Hi " .. name .. "!")
  end)
end)
page:action("Greet me", function() vh.notify("Hi " .. name .. "!") end)
```

## 7. Open your page from a hotkey

`page:open()` shows a page and opens the menu if it is closed.

```lua
local page = vh.page("Quick page")
page:info("Opened with Page Up")
page:action("Close the page", vh.back)

vh.hotkey("PAGEUP", function() page:open() end)
```

## 8. Show live values on a page

An info line can't be used, but you can rebuild it. Here a timer rewrites it twice a second with your position.

```lua
local page = vh.page("Where am I")

vh.every(500, function()
  local p = vh.native("ENTITY::GET_ENTITY_COORDS", vh.native("PLAYER::PLAYER_PED_ID"), true)
  page:clear()
  page:info(string.format("X %.1f  Y %.1f  Z %.1f", p.x, p.y, p.z))
end)
```

## 9. Heal on a hotkey

A hotkey runs while the menu is closed. This one fills the player's health.

```lua
vh.hotkey("PAGEDOWN", function()
  local me = vh.native("PLAYER::PLAYER_PED_ID")
  local max = vh.native("ENTITY::GET_ENTITY_MAX_HEALTH", me, false)
  vh.native("ENTITY::SET_ENTITY_HEALTH", me, max, nil, false, false)
  vh.notify("Healed")
end)
```

## 10. A hotkey that turns something on and off

Keep the state in a local and flip it on each press.

```lua
local ignored = false

vh.hotkey("NUMPAD1", function()
  ignored = not ignored
  vh.native("PLAYER::SET_POLICE_IGNORE_PLAYER", vh.native("PLAYER::PLAYER_PED_ID"), ignored)
  vh.notify(ignored and "Police ignore you" or "Police see you again")
end)
```

## 11. Let the player bind a key to a menu item

Every action and toggle can have a hotkey, set in ViceMenu by its name `<mod name>: <label>`. So a mod needs no
key of its own. In `scripts\wanted`, this item is `wanted: Clear wanted level`.

```lua
vh.page("Wanted"):action("Clear wanted level", function()
  vh.native("PLAYER::CLEAR_PLAYER_WANTED_LEVEL", vh.native("PLAYER::PLAYER_PED_ID"))
  vh.notify("Wanted level cleared")
end)
```

## 12. Move 10 metres forward

`GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS` turns "10 m in front of me" into a map position.

```lua
vh.hotkey("NUMPAD8", function()
  local me = vh.native("PLAYER::PLAYER_PED_ID")
  local ahead = vh.native("ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS", me, {x = 0, y = 10, z = 0})
  vh.native("ENTITY::SET_ENTITY_COORDS", me, ahead, false, false, false, false, -1.0)
end)
```

## 13. Teleport to the waypoint

The waypoint has no height. So the mod holds the player high up until the ground there loads, then asks the game
for the ground's height. That native writes into memory, so it gets buffers, and it is called by its id from
natives.h.

```lua
local GROUND_Z = 0x9CE61954D5D63565  -- MISC::GET_GROUND_Z_AND_NORMAL_FOR_3D_COORD

local function groundZ(x, y)
  local z, normal = vh.buffer(8), vh.buffer(32)
  if vh.native(GROUND_Z, {x = x, y = y, z = 1000.0}, z, normal) then return z:f32(0) end
end

local function put(e, x, y, z)
  vh.native("ENTITY::SET_ENTITY_COORDS", e, {x = x, y = y, z = z}, false, false, false, false, -1.0)
end

vh.page("Waypoint"):action("Go to the waypoint", function()
  if not vh.native("HUD::IS_WAYPOINT_ACTIVE") then return vh.notify("No waypoint set") end
  local to = vh.native("MAP::_GET_WAYPOINT_COORDS")
  local me = vh.native("PLAYER::PLAYER_PED_ID")
  local mover = vh.native("PED::GET_VEHICLE_PED_IS_USING", me, false) or me
  local from = vh.native("ENTITY::GET_ENTITY_COORDS", mover, true)
  vh.after(0, function()
    vh.native("ENTITY::FREEZE_ENTITY_POSITION", mover, true)
    put(mover, to.x, to.y, 300.0)
    for _ = 1, 50 do  -- up to 5 seconds for the ground to load
      if vh.native("ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY", mover) then break end
      vh.wait(100)
    end
    local z = groundZ(to.x, to.y)
    if z then put(mover, to.x, to.y, z + 1.0) else put(mover, from.x, from.y, from.z) end
    vh.native("ENTITY::FREEZE_ENTITY_POSITION", mover, false)
    if not z then vh.notify("No ground found there") end
  end)
end)
```

## 14. Save a spot and come back to it

`vh.store` keeps the spot between game sessions, so it is still there after a restart.

```lua
local page = vh.page("Spot")
local function me() return vh.native("PLAYER::PLAYER_PED_ID") end

page:action("Save this spot", function()
  local p = vh.native("ENTITY::GET_ENTITY_COORDS", me(), true)
  vh.store.set("spot", {x = p.x, y = p.y, z = p.z, h = vh.native("ENTITY::GET_ENTITY_HEADING", me())})
  vh.notify("Spot saved")
end)

page:action("Go to the spot", function()
  local s = vh.store.get("spot")
  if not s then return vh.notify("No spot saved yet") end
  vh.native("ENTITY::SET_ENTITY_COORDS", me(), {x = s.x, y = s.y, z = s.z}, false, false, false, false, -1.0)
  vh.native("ENTITY::SET_ENTITY_HEADING", me(), s.h)
end)
```

## 15. Spawn a vehicle and get in

`vh.find_model` turns a spawn-list name into a model key. The new car goes 5 m in front of the player.

```lua
local function spawn(name)
  local key = vh.find_model(name)
  if not key then return vh.notify("No model called " .. name) end
  local me = vh.native("PLAYER::PLAYER_PED_ID")
  local at = vh.native("ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS", me, {x = 0, y = 5, z = 0})
  local car = vh.spawn_vehicle(key, at, vh.native("ENTITY::GET_ENTITY_HEADING", me))
  if not car then return vh.notify("The game refused " .. name) end
  vh.native("PED::SET_PED_INTO_VEHICLE", me, car, -1)
end

local page = vh.page("Cars")
for _, name in ipairs({"banshee", "ambulance", "rhode"}) do
  page:action("Spawn " .. name, function() spawn(name) end)
end
```

## 16. Spawn a person beside you

The same with `vh.spawn_ped`. The ped walks off on its own.

```lua
local MODEL = "a_m_y_aa_tourist_casual_mixed_mid_00"

vh.page("People"):action("Spawn a tourist", function()
  local me = vh.native("PLAYER::PLAYER_PED_ID")
  local at = vh.native("ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS", me, {x = 2, y = 2, z = 0})
  local key = vh.find_model(MODEL)
  local ped = key and vh.spawn_ped(key, at, 0.0)
  if not ped then return vh.notify("The game refused the model") end
  vh.native("TASK::TASK_WANDER_STANDARD", ped, 10.0, 10)
end)
```

## 17. Place an object

`vh.spawn_object` puts a prop on the map. This one drops a cone 3 m ahead.

```lua
vh.page("Props"):action("Place a cone", function()
  local key = vh.find_model("prop_am_light_cone_01a")
  if not key then return vh.notify("No cone in the spawn lists") end
  local me = vh.native("PLAYER::PLAYER_PED_ID")
  local at = vh.native("ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS", me, {x = 0, y = 3, z = 0})
  if not vh.spawn_object(key, at) then vh.notify("The game refused the cone") end
end)
```

## 18. Become someone else for a while

`vh.change_model` swaps the player for a new ped. `vh.back_to_own` brings their own character back. Save first,
since missions expect the player's own character.

```lua
local page = vh.page("Disguise")

page:action("Become a tourist", function()
  local key = vh.find_model("a_m_y_aa_tourist_casual_mixed_mid_00")
  if not key or not vh.change_model(key) then vh.notify("Can't change now (on foot only)") end
end)
page:action("Be myself again", function()
  if not vh.back_to_own() then vh.notify("You already are") end
end)
```

## 19. Repair the car you're in

Each vehicle native takes the vehicle, which `GET_VEHICLE_PED_IS_USING` gives. It's nil on foot.

```lua
local function myCar()
  return vh.native("PED::GET_VEHICLE_PED_IS_USING", vh.native("PLAYER::PLAYER_PED_ID"), false)
end

vh.hotkey("NUMPAD5", function()
  local car = myCar()
  if not car then return vh.notify("Not in a vehicle") end
  vh.native("VEHICLE::SET_VEHICLE_FIXED", car)
  vh.native("VEHICLE::SET_VEHICLE_ENGINE_HEALTH", car, 1000.0)
  vh.native("VEHICLE::SET_VEHICLE_DIRT_LEVEL", car, 0.0)
  vh.notify("Repaired")
end)
```

## 20. Put the car back on its wheels

Keep the heading and set the other two angles to 0.

```lua
vh.page("Flip"):action("Flip my car", function()
  local car = vh.native("PED::GET_VEHICLE_PED_IS_USING", vh.native("PLAYER::PLAYER_PED_ID"), false)
  if not car then return vh.notify("Not in a vehicle") end
  local r = vh.native("ENTITY::GET_ENTITY_ROTATION", car, 2)
  vh.native("ENTITY::SET_ENTITY_ROTATION", car, {x = 0, y = 0, z = r.z}, 2, true)
end)
```

## 21. Name the car you're in

`vh.model_key` gives the whole 64-bit key, and `vh.model_name` finds its spawn-list name.

```lua
vh.page("What car"):action("What am I driving?", function()
  local car = vh.native("PED::GET_VEHICLE_PED_IS_USING", vh.native("PLAYER::PLAYER_PED_ID"), false)
  if not car then return vh.notify("Not in a vehicle") end
  local key = vh.model_key(car)
  local name = vh.model_name(key)
  vh.notify((name or "Unknown") .. string.format(" (0x%X)", key))
end)
```

## 22. Copy a car's parts to a new one

`vh.vehicle_parts` lists the parts. The copy loses the parts the list lacks, then gets the list.

```lua
local saved

local page = vh.page("Part copier")
page:action("Copy my car", function()
  local car = vh.native("PED::GET_VEHICLE_PED_IS_USING", vh.native("PLAYER::PLAYER_PED_ID"), false)
  if not car then return vh.notify("Not in a vehicle") end
  local parts, full = vh.vehicle_parts(car)
  saved = {model = vh.model_key(car), parts = parts}
  vh.notify(#parts .. " parts copied" .. (full and "" or " (only those set through ViceMenu)"))
end)

page:action("Spawn the copy", function()
  if not saved then return vh.notify("Copy a car first") end
  local me = vh.native("PLAYER::PLAYER_PED_ID")
  local at = vh.native("ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS", me, {x = 4, y = 0, z = 0})
  local copy = vh.spawn_vehicle(saved.model, at, 0.0)
  if not copy then return vh.notify("The game refused the model") end
  local want = {}
  for _, id in ipairs(saved.parts) do want[id] = true end
  for _, id in ipairs((vh.vehicle_parts(copy))) do
    if not want[id] then vh.remove_part(copy, id) end
  end
  for _, id in ipairs(saved.parts) do vh.add_part(copy, id) end
end)
```

## 23. Add a part by its id

Type a part id (decimal or `0x...`) and it goes on the car you're in.

```lua
vh.page("Add a part"):action("Type a part id", function()
  local car = vh.native("PED::GET_VEHICLE_PED_IS_USING", vh.native("PLAYER::PLAYER_PED_ID"), false)
  if not car then return vh.notify("Not in a vehicle") end
  vh.ask_text("Part id", "", function(text)
    local id = math.tointeger(tonumber(text))
    if not id then return vh.notify("Not a number: " .. text) end
    vh.notify(vh.add_part(car, id) and "Part added" or "No such part")
  end)
end)
```

## 24. Give a few weapons

`vh.give_weapon` takes a `WEAPONSPEC_` name or its hash, as ViceMenu's weapon list has them.

```lua
local KIT = {
  "WEAPONSPEC_PISTOL_SERVICE_DEFAULT",
  0xE33BF980,  -- Shotgun
  0xA13BCF8E,  -- Assault Rifle
}

vh.page("Kit"):action("Give my kit", function()
  local me = vh.native("PLAYER::PLAYER_PED_ID")
  for _, weapon in ipairs(KIT) do vh.give_weapon(me, weapon) end
  vh.notify("Kit given")
end)
```

## 25. Never reload

Some settings only last a frame, so the mod sets them each frame while the toggle is on.

```lua
local on = false

vh.page("Ammo"):toggle("Never reload", on, function(v)
  on = v
  if not v then
    vh.native("WEAPON::SET_PED_INFINITE_AMMO_CLIP", vh.native("PLAYER::PLAYER_PED_ID"), false)
  end
end)

vh.on_frame(function()
  if on then vh.native("WEAPON::SET_PED_INFINITE_AMMO_CLIP", vh.native("PLAYER::PLAYER_PED_ID"), true) end
end)
```

## 26. Set the time of day

`SET_CLOCK_TIME` takes hours, minutes and seconds.

```lua
local hours = {"06:00", "12:00", "18:00", "22:00"}

vh.page("Clock"):choice("Time", hours, 2, function(i)
  local h = tonumber(hours[i]:sub(1, 2))
  vh.native("CLOCK::SET_CLOCK_TIME", h, 0, 0, false)
end)
```

## 27. Stop the clock

`PAUSE_CLOCK` holds the time of day where it is.

```lua
vh.page("Clock stop"):toggle("Stop the clock", false, function(on)
  vh.native("CLOCK::PAUSE_CLOCK", on, false)
end)
```

## 28. Change the weather

The weather natives take a hash of the weather's name. `vh.joaat` makes it.

```lua
local NAMES = {"Sunny", "Fog", "Heavy rain", "Thunderstorm", "Hurricane"}
local TYPES = {"sunny", "fog", "am_heavyrain", "am_thunder_storm", "hurricane"}

vh.page("Weather"):choice("Weather", NAMES, 1, function(i)
  vh.native("MISC::SET_WEATHER_TYPE", vh.joaat(TYPES[i]), true, false, true, 0.0, false, false)
end)
```

## 29. Slow motion

`SET_TIME_SCALE` slows the game. 1.0 is normal speed.

```lua
local scales = {1.0, 0.5, 0.25}
local at = 1

vh.hotkey("NUMPAD0", function()
  at = at % #scales + 1
  vh.native("MISC::SET_TIME_SCALE", scales[at])
  vh.notify(string.format("Speed %d%%", scales[at] * 100))
end)
```

## 30. A speedometer

Draw in `vh.on_frame`. What you draw shows for one frame, so draw it every frame.

```lua
vh.on_frame(function()
  local car = vh.native("PED::GET_VEHICLE_PED_IS_USING", vh.native("PLAYER::PLAYER_PED_ID"), false)
  if not car then return end
  local kmh = vh.native("ENTITY::GET_ENTITY_SPEED", car) * 3.6
  vh.draw.rect(0.85, 0.88, 0.12, 0.06, 0x000000A0)
  vh.draw.text(string.format("%d km/h", math.floor(kmh + 0.5)), 0.91, 0.895, 0.03, 0xFFFFFFFF, 1)
end)
```

## 31. The game's clock on screen

`GET_CLOCK_HOURS` and `GET_CLOCK_MINUTES` give the time in the game.

```lua
vh.on_frame(function()
  local h = vh.native("CLOCK::GET_CLOCK_HOURS")
  local m = vh.native("CLOCK::GET_CLOCK_MINUTES")
  vh.draw.text(string.format("%02d:%02d", h, m), 0.98, 0.02, 0.03, 0xFFFFFFFF, 2, 2)
end)
```

## 32. A crosshair

Two short lines in the middle of the screen. Width is a fraction of the window's height.

```lua
local shown = true
vh.hotkey("F13", function() shown = not shown end)

vh.on_frame(function()
  if not shown then return end
  vh.draw.line(0.495, 0.5, 0.505, 0.5, 0.002, 0xFFFFFFC0)
  vh.draw.line(0.5, 0.49, 0.5, 0.51, 0.002, 0xFFFFFFC0)
end)
```

## 33. An arrow that shows your heading

`vh.draw.poly` fills a shape from a list of points. The arrow turns with the player.

```lua
vh.on_frame(function()
  local h = vh.native("ENTITY::GET_ENTITY_HEADING", vh.native("PLAYER::PLAYER_PED_ID"))
  local cx, cy, r = 0.5, 0.08, 0.03
  local function at(a, d) return cx - math.sin(h + a) * d, cy - math.cos(h + a) * d * 1.7 end
  local x1, y1 = at(0, r)
  local x2, y2 = at(2.5, r)
  local x3, y3 = at(-2.5, r)
  vh.draw.poly({x1, y1, x2, y2, x3, y3}, 0xFF8000FF)
end)
```

## 34. A picture from the mod's folder

Load the picture once with `vh.texture`, then draw it each frame. Put `logo.png` in the mod's folder.

```lua
local logo = vh.texture("logo.png")
if not logo then vh.log("logo.png is not in the mod's folder") end

vh.on_frame(function()
  if logo then vh.draw.image(logo, 0.02, 0.02, 0.08, 0, 0.9) end
end)
```

## 35. A banner that fits its text

`vh.text_width` measures text, so the box around it fits. Measure each frame, since the window can change size.

```lua
local text = "Welcome to Leonida"

vh.on_frame(function()
  local size = 0.035
  local w = vh.text_width(text, size)
  if w == 0 then return end
  vh.draw.rect(0.5 - w / 2 - 0.01, 0.1, w + 0.02, size + 0.02, 0x101418C0)
  vh.draw.text(text, 0.5, 0.11, size, 0xFFFFFFFF, 1)
end)
```

## 36. A window of widgets on a hotkey

Draw the window each frame while it is open. When it closes, `vh.ui.focus(nil)` gives the keys back to the game.

```lua
local open = false
local s = {god = false, hour = 12}

vh.hotkey("F14", function()
  open = not open
  if not open then vh.ui.focus(nil) end
end)

vh.on_frame(function()
  if not open then return end
  open = vh.ui.window("Quick tools", 0.05, 0.2, 0.25, function()
    s.god = vh.ui.checkbox("Can't be hurt", s.god)
    s.hour = vh.ui.slider("Hour", s.hour, 0, 23, 1)
    if vh.ui.button("Set the time") then vh.native("CLOCK::SET_CLOCK_TIME", s.hour, 0, 0, false) end
  end)
  vh.native("ENTITY::SET_ENTITY_INVINCIBLE", vh.native("PLAYER::PLAYER_PED_ID"), s.god)
  if not open then vh.ui.focus(nil) end
end)
```

## 37. A settings page in one table

`vh.settings` makes the page, keeps the values and hands them back. Read them where you use them.

```lua
local cfg = vh.settings({
  {key = "clock", label = "Show the clock", default = true},
  {key = "size", label = "Text size", default = 0.03, min = 0.02, max = 0.05, step = 0.01},
  {key = "corner", label = "Corner", default = "Right", options = {"Left", "Right"}},
}, function(key, value) vh.log(key .. " is now " .. tostring(value)) end)

vh.on_frame(function()
  if not cfg.clock then return end
  local text = string.format("%02d:%02d", vh.native("CLOCK::GET_CLOCK_HOURS"), vh.native("CLOCK::GET_CLOCK_MINUTES"))
  local right = cfg.corner == "Right"
  vh.draw.text(text, right and 0.98 or 0.02, 0.02, cfg.size, 0xFFFFFFFF, right and 2 or 0)
end)
```

## 38. Count something across game sessions

`vh.store` writes `store.json` in the mod's folder. Don't call `set` every frame.

```lua
local deaths = vh.store.get("deaths", 0)

vh.on("player_died", function()
  deaths = deaths + 1
  vh.store.set("deaths", deaths)
  vh.notify("Deaths so far: " .. deaths)
end)

vh.page("Deaths"):action("Reset the count", function()
  deaths = 0
  vh.store.delete("deaths")
end)
```

## 39. Save a table as JSON in a file

`vh.json.encode` makes text and `vh.write_file` saves it in the mod's folder. `vh.json.decode` reads it back.

```lua
local page = vh.page("Snapshot")

page:action("Write snapshot.json", function()
  local me = vh.native("PLAYER::PLAYER_PED_ID")
  local p = vh.native("ENTITY::GET_ENTITY_COORDS", me, true)
  local data = {time = os.date("%Y-%m-%d %H:%M"), pos = {p.x, p.y, p.z},
                health = vh.native("ENTITY::GET_ENTITY_HEALTH", me)}
  vh.write_file("snapshot.json", vh.json.encode(data))
  vh.notify("Saved")
end)

page:action("Read it back", function()
  local data, why = vh.json.decode(vh.read_file("snapshot.json") or "")
  if not data then return vh.notify("No snapshot: " .. why) end
  vh.notify("Saved at " .. data.time .. " with health " .. data.health)
end)
```

## 40. Read a settings file you edit by hand

A plain `key = value` file is easy to edit in Notepad. Missing keys keep their defaults.

```lua
local cfg = {greeting = "Welcome back", seconds = 5}

local text = vh.read_file("config.txt")
if not text then
  vh.write_file("config.txt", "greeting = Welcome back\nseconds = 5\n")
else
  for key, value in text:gmatch("(%w+)%s*=%s*([^\r\n]*)") do
    if cfg[key] ~= nil then cfg[key] = tonumber(value) or value end
  end
end

vh.after(math.floor(cfg.seconds * 1000), function() vh.notify(cfg.greeting) end)
```

## 41. Log your route to a CSV file

A timer adds a row each second. The file is written when you stop, not each second.

```lua
local rows, timer = {}, nil
local page = vh.page("Route log")

page:action("Start", function()
  if timer then return end
  rows = {"seconds,x,y,z"}
  local start = vh.ticks()
  timer = vh.every(1000, function()
    local p = vh.native("ENTITY::GET_ENTITY_COORDS", vh.native("PLAYER::PLAYER_PED_ID"), true)
    rows[#rows + 1] = string.format("%d,%.2f,%.2f,%.2f", (vh.ticks() - start) // 1000, p.x, p.y, p.z)
  end)
end)

page:action("Stop and save", function()
  if not timer then return end
  vh.cancel(timer)
  timer = nil
  vh.write_file("route.csv", table.concat(rows, "\n") .. "\n")
  vh.notify((#rows - 1) .. " rows saved")
end)
```

## 42. Do something later

`vh.after` runs a function once, some milliseconds from now.

```lua
vh.page("Later"):action("Remind me in 10 seconds", function()
  vh.after(10000, function() vh.notify("Ten seconds are up") end)
end)
```

## 43. Repeat until turned off

`vh.every` repeats, and `vh.cancel` stops it. This one repairs your car every 2 seconds.

```lua
local timer

vh.page("Auto repair"):toggle("Repair every 2 s", false, function(on)
  if timer then vh.cancel(timer) timer = nil end
  if not on then return end
  timer = vh.every(2000, function()
    local car = vh.native("PED::GET_VEHICLE_PED_IS_USING", vh.native("PLAYER::PLAYER_PED_ID"), false)
    if car then vh.native("VEHICLE::SET_VEHICLE_FIXED", car) end
  end)
end)
```

## 44. A countdown that waits between steps

`vh.wait` pauses a timer's function and goes on later. The game keeps running meanwhile.

```lua
vh.page("Race start"):action("Count down", function()
  vh.after(0, function()
    for i = 3, 1, -1 do
      vh.notify(tostring(i))
      vh.wait(1000)
    end
    vh.notify("Go!")
  end)
end)
```

## 45. React to the game's events

ViceHook sends events when things happen in the game. `vh.on` gets them in the next frame.

```lua
vh.on("wanted_changed", function(_, v)
  if v.level > v.was then vh.notify("Wanted level " .. v.level) end
end)

vh.on("entered_vehicle", function()
  local car = vh.native("PED::GET_VEHICLE_PED_IS_USING", vh.native("PLAYER::PLAYER_PED_ID"), false)
  if car then vh.native("VEHICLE::SET_VEHICLE_DIRT_LEVEL", car, 0.0) end
end)

vh.on("player_spawned", function() vh.notify("Back on your feet") end)
```

## 46. Talk to other mods with events

`vh.emit` sends a value to every mod and plugin. Start your event names with your mod's name so they don't clash.

```lua
vh.page("Bus"):action("Say hi to other mods", function()
  vh.emit("bus-demo:hello", {from = vh.mod.name, at = vh.ticks()})
end)

vh.on("bus-demo:hello", function(_, v)
  vh.notify(v.from .. " said hi")
end)
```

## 47. Offer functions to other mods

`vh.exports` shares functions, and `vh.import` calls another mod's. Values go across as copies.

```lua
local visits = 0
vh.exports.visit = function() visits = visits + 1 return visits end

vh.page("Exports"):action("Call the bank mod", function()
  local bank = vh.import("bank")
  if not bank then return vh.notify("The bank mod is not installed") end
  vh.notify("The bank has " .. bank.deposit(100))
end)
```

## 48. Put a marker on the map

`vh.marker_add` puts your own marker on the map and minimap. It goes away when the mod reloads.

```lua
local marker
local page = vh.page("Marker")

page:action("Mark this spot", function()
  local p = vh.native("ENTITY::GET_ENTITY_COORDS", vh.native("PLAYER::PLAYER_PED_ID"), true)
  if marker then vh.marker_remove(marker) end
  marker = vh.marker_add(p, "objective")
end)
page:action("Remove the mark", function()
  if marker then vh.marker_remove(marker) marker = nil end
end)
```

## 49. A marker that follows your car

`vh.marker_add_for` sticks a marker to an entity, so you can find the car on the map.

```lua
local marker

vh.on("left_vehicle", function()
  local car = vh.native("PLAYER::GET_PLAYERS_LAST_VEHICLE")
  if marker then vh.marker_remove(marker) end
  marker = car and vh.marker_add_for(car, "friendly")
end)

vh.on("entered_vehicle", function()
  if marker then vh.marker_remove(marker) marker = nil end
end)
```

## 50. A tile on the phone

`vh.phone_app_add` puts a tile on the phone's home screen. The tile's name and screen come from a UI mod, as
[examples/phone-app](../examples/phone-app) shows. `vh.phone_app_shown` says how often the phone showed it.

```lua
local APP = vh.joaat("cookbookapp")  -- any id no game app has
local ICON = 0x7F76BAFA77B67264      -- APP_ICON_DEFAULT, the game's grey tile picture

vh.phone_app_add(APP, ICON)

vh.page("Phone"):action("How often was it shown?", function()
  vh.notify("Shown " .. (vh.phone_app_shown(APP) or 0) .. " times")
end)
```

## 51. Do something while a key is held

`vh.key_down` is true while the key is down. Hold Numpad 9 to push the car forward.

```lua
vh.on_frame(function()
  if not vh.key_down("NUMPAD9") then return end
  local car = vh.native("PED::GET_VEHICLE_PED_IS_USING", vh.native("PLAYER::PLAYER_PED_ID"), false)
  if car then
    vh.native("VEHICLE::SET_VEHICLE_FORWARD_SPEED", car, vh.native("ENTITY::GET_ENTITY_SPEED", car) + 1.0, false)
  end
end)
```

## 52. See every key

`vh.on_key` gets each key that goes down or up, by its name. This one shows the last key pressed.

```lua
local last = "none"

vh.on_key(function(key, down)
  if down then last = key end
end)

vh.on_frame(function()
  vh.draw.text("Last key: " .. last, 0.02, 0.95, 0.025, 0xFFFFFFFF)
end)
```

## 53. Read the pad

`vh.pad` gives the buttons and sticks, or nil with no pad. This draws a dot where the left stick points.

```lua
vh.on_frame(function()
  local pad = vh.pad()
  if not pad then return end
  vh.draw.rect(0.88, 0.7, 0.08, 0.14, 0x00000080)
  vh.draw.rect(0.92 + pad.lx * 0.035 - 0.004, 0.77 - pad.ly * 0.06 - 0.007, 0.008, 0.014,
               pad.a and 0x2EE6D6FF or 0xFFFFFFFF)
end)
```

## 54. Follow the mouse

`vh.mouse` gives the cursor in 0 to 1 of the window. Each click leaves a dot, up to 20.

```lua
local dots, wasDown = {}, false

vh.on_frame(function()
  local m = vh.mouse()
  if not m or not m.inside then return end
  if m.left and not wasDown and #dots < 20 then dots[#dots + 1] = {m.x, m.y} end
  wasDown = m.left
  for _, d in ipairs(dots) do vh.draw.rect(d[1] - 0.003, d[2] - 0.005, 0.006, 0.01, 0xFF8000FF) end
  vh.draw.rect(m.x - 0.002, m.y - 0.003, 0.004, 0.006, 0xFFFFFFFF)
end)
```

## 55. Keep a key from the game

`vh.block_input` keeps a key from the game for one frame, so call it every frame you need it.

```lua
local block = false

vh.page("Key block"):toggle("Keep Tab from the game", block, function(on) block = on end)

vh.on_frame(function()
  if block then vh.block_input("TAB") end
end)
```

## 56. Read a native's results from a buffer

Some natives write their answers into memory. Give them a `vh.buffer` and read it after. This one asks for the
weather, by its id from natives.h.

```lua
local WEATHER_STATE = 0xCBD0EB0DF539864D  -- MISC::GET_CURR_WEATHER_STATE
local NAMES = {}
for _, n in ipairs({"sunny", "am_clear", "fog", "am_heavyrain", "am_thunder_storm", "hurricane"}) do
  NAMES[vh.joaat(n)] = n
end

vh.page("Weather now"):action("What is the weather?", function()
  local from, to, mix = vh.buffer(8), vh.buffer(8), vh.buffer(8)
  vh.native(WEATHER_STATE, from, to, mix)
  local a, b = from:u32(0), to:u32(0)
  vh.notify(string.format("%s, turning %d%% into %s", NAMES[a] or string.format("0x%08X", a),
    math.floor(mix:f32(0) * 100), NAMES[b] or string.format("0x%08X", b)))
end)
```

## 57. Catch an error so the mod stays on

An error turns the mod off. A native the running game can't handle is an error too, so `pcall` it when unsure.

```lua
vh.page("Safe call"):action("Read the wanted cap", function()
  local ok, result = pcall(vh.native, "PLAYER::GET_MAX_WANTED_LEVEL")
  if ok then
    vh.notify("Most stars: " .. result)
  else
    vh.notify("This game can't tell: " .. tostring(result))
  end
end)
```

## 58. Keep values through a reload

ViceMenu reloads a mod when you save its files. `vh.keep` holds a value through that, and `vh.kept` gives it back.

```lua
local laps = vh.kept("laps") or 0

vh.page("Laps"):action("Add a lap", function()
  laps = laps + 1
  vh.keep("laps", laps)
  vh.notify("Laps: " .. laps)
end)
```

## 59. Do something once per game run

`vh.session()` changes only when the game starts again, so a reload doesn't repeat the job.

```lua
if vh.kept("greeted") ~= vh.session() then
  vh.keep("greeted", vh.session())
  vh.after(3000, function() vh.notify("Have a good session!") end)
end
```

## 60. Run on older versions too

`vh.has` checks for a function before you use it, so the mod still loads on an older ViceMenu. `vh.has` came in
0.12.0 too, so check that it is there first.

```lua
local page = vh.page("Version check")
page:info("ViceHook " .. vh.version())

if vh.has and vh.has("draw.text") then
  vh.on_frame(function() vh.draw.text("New drawing works", 0.02, 0.5, 0.02, 0xFFFFFFFF) end)
else
  page:info("This ViceMenu can't draw. Update to 0.12.0 for that.")
end
```

## 61. See how long your mod takes

`vh.perf` gives your mod's time per frame in ms. Keep it well under 5 ms.

```lua
vh.page("Timing"):action("Show my time", function()
  local avg, most = vh.perf()
  vh.notify(string.format("%.2f ms a frame, %.2f ms at most", avg, most))
end)
```
