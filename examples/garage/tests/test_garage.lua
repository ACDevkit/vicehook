-- Garage's tests, offline against tools/fake-game.lua:   lua tools/test.lua
local BANSHEE, COMET, GONE = 0x1A2B3C4D5E6F7081, -0x3D0763EAC5A1B2C1, 0x0BADC0DE0BADC0DE  -- COMET: a key above 2^63

local function world()
  fake.models[BANSHEE] = {name = "banshee", kind = "vehicle"}
  fake.models[COMET] = {name = "comet", kind = "vehicle"}
end

local function lines(name)
  local t = {}
  for l in (fake.files[name] or ""):gmatch("[^\n]+") do t[#t + 1] = l end
  return t
end
local function has(name, want)
  for _, l in ipairs(lines(name)) do if l == want then return true end end
  return false
end

-- Drives a car with parts, then saves it under NAME.
local function saveCar(model, name, parts)
  local v = fake.vehicle(model, {x = 1, y = 2, z = 3}, 0, parts or {})
  fake.enter(v)
  fake.select("Garage", "Save this vehicle")
  eq(fake.asked.title, "Name this vehicle")
  fake.answer(name)
  fake.enter(nil)
  return v
end

test("save: the vehicle, its model and parts, under a name", function()
  world()
  fake.load("mod")
  saveCar(BANSHEE, "Red one", {101, 202})
  ok(fake.noted("Garage: saved Red one with 2 parts"), "notice")
  ok(has("garage.txt", "version=3"), "format line")
  ok(has("garage.txt", "car=0x1A2B3C4D5E6F7081 0 =101,202 Red one"), "car line: " .. tostring(fake.files["garage.txt"]))
  fake.select("Garage", "Save this vehicle")
  ok(fake.noted("get in a vehicle first"), "on foot")
end)

test("save: the name offered is the model's; an empty answer keeps it", function()
  world()
  fake.load("mod")
  fake.enter(fake.vehicle(COMET))
  fake.select("Garage", "Save this vehicle")
  eq(fake.asked.start, "comet")
  fake.answer("   ")
  ok(has("garage.txt", "car=0xC2F89C153A5E4D3F 0 =- comet"), "a key above 2^63 in hex: " .. fake.files["garage.txt"])
end)

test("list: every saved vehicle, no slot limit", function()
  world()
  fake.load("mod")
  for i = 1, 30 do saveCar(i % 2 == 0 and BANSHEE or COMET, "Car " .. i) end
  local labels = fake.labels("Garage")
  eq(labels[2], "Car 1 (comet)")
  eq(labels[31], "Car 30 (banshee)")
  eq(labels[32], "Saved: 30; F11 spawns the favourite (*)")
  fake.restart()
  eq(#fake.labels("Garage"), 32, "items after a restart")
end)

test("rename: the list and the file follow", function()
  world()
  fake.load("mod")
  saveCar(BANSHEE, "Old name")
  fake.select("Garage", "Old name (banshee)")
  eq(fake.opened, fake.page("Old name"))
  fake.select("Old name", "Rename")
  eq(fake.asked.start, "Old name")
  fake.answer("New name")
  eq(fake.labels("Garage")[2], "New name (banshee)")
  ok(has("garage.txt", "car=0x1A2B3C4D5E6F7081 0 =- New name"), "file")
end)

test("delete: gone from the list and the file, back to the list", function()
  world()
  fake.load("mod")
  saveCar(BANSHEE, "Keep")
  saveCar(COMET, "Drop")
  fake.select("Garage", "Drop (comet)")
  fake.select("Drop", "Delete")
  eq(fake.backs, 1, "back to the list")
  eq(fake.labels("Garage")[2], "Keep (banshee)")
  eq(fake.labels("Garage")[3], "Saved: 1; F11 spawns the favourite (*)")
  ok(not fake.files["garage.txt"]:find("Drop"), "file")
end)

test("spawn: the saved model in front of the player, its parts on, the player in it", function()
  world()
  fake.load("mod")
  saveCar(BANSHEE, "Red one", {101, 202})
  fake.player.pos, fake.player.heading = {x = 10, y = 20, z = 5}, 0
  fake.select("Garage", "Red one (banshee)")
  fake.select("Red one", "Spawn")
  local v = fake.spawned[1]
  ok(v, "spawned")
  eq(v.model, BANSHEE, "model")
  eq(v.pos.x, 10) eq(v.pos.y, 25, "5 m ahead") eq(v.pos.z, 5)
  eq(table.concat(v.parts, ","), "101,202", "parts")
  eq(fake.player_vehicle, v, "the player is in it")
  eq(#fake.called("PED::SET_PED_INTO_VEHICLE"), 1)
end)

-- A full part list: paint, factory parts and shop parts all come back, and the model's own parts the saved car
-- didn't have come off (a spawned car of the model starts with its own).
test("spawn: a full part list makes the copy exactly the saved car", function()
  world()
  fake.part_slot = {[1] = "paint", [2] = "paint", [3] = "spoiler", [4] = "rims", [5] = "rims", [9] = "neon"}
  fake.load("mod")
  saveCar(BANSHEE, "Custom", {2, 5, 9})          -- paint 2, rims 5, neon, no spoiler
  ok(has("garage.txt", "car=0x1A2B3C4D5E6F7081 0 =2,5,9 Custom"), fake.files["garage.txt"])
  fake.models[BANSHEE].parts = {1, 3, 4}          -- a spawned banshee comes with paint 1, a spoiler, rims 4
  fake.select("Garage", "Custom (banshee)")
  fake.select("Custom", "Spawn")
  local v = fake.spawned[1]
  local got = {}
  for _, id in ipairs(v.parts) do got[#got + 1] = id end
  table.sort(got)
  eq(table.concat(got, ","), "2,5,9", "exactly the saved parts")
end)

test("spawn: a list set through ViceMenu only (no full list) is added to the model's own parts", function()
  world()
  fake.files["garage.txt"] = "version=2\ncar=0x1A2B3C4D5E6F7081 0 7 Old\n"
  fake.load("mod")
  fake.models[BANSHEE].parts = {1, 3}
  fake.select("Garage", "Old (banshee)")
  fake.select("Old", "Spawn")
  eq(table.concat(fake.spawned[1].parts, ","), "1,3,7", "nothing taken off")
end)

test("save without a full part list: kept as such, and said so", function()
  world()
  fake.parts_full = false
  fake.load("mod")
  local v = fake.vehicle(BANSHEE, {x = 0, y = 0, z = 0}, 0, {1, 3})
  fake.enter(v)
  fake.select("Garage", "Save this vehicle")
  fake.answer("Partial")
  ok(has("garage.txt", "car=0x1A2B3C4D5E6F7081 0 - Partial"), fake.files["garage.txt"])
  fake.select("Garage", "Partial (banshee)")
  ok(fake.labels("Partial")[6]:find("the rest are the model's own", 1, true), fake.labels("Partial")[6])
end)

test("spawn: parts this game doesn't know are left off, with a message", function()
  world()
  fake.part_ids = setmetatable({}, {__index = function(_, id) return id < 1000 end})
  fake.files["garage.txt"] = "version=3\ncar=0x1A2B3C4D5E6F7081 0 =5,5000,6000 Odd\n"
  fake.load("mod")
  fake.select("Garage", "Odd (banshee)")
  fake.select("Odd", "Spawn")
  ok(fake.noted("Garage: 2 parts of Odd are not in this game: left off"), fake.last_note())
  eq(table.concat(fake.spawned[1].parts, ","), "5")
end)

test("favourite: the hotkey spawns it; one favourite at a time", function()
  world()
  fake.load("mod")
  saveCar(BANSHEE, "A")
  saveCar(COMET, "B")
  ok(fake.press("F11"), "F11 is bound")
  ok(not fake.press("F9"), "F9 is the layers' key")
  ok(fake.noted("no favourite yet"), "no favourite")
  fake.select("Garage", "A (banshee)")
  fake.select("A", "Favourite (F11 spawns it)")
  fake.select("Garage", "B (comet)")
  fake.select("B", "Favourite (F11 spawns it)")
  eq(fake.labels("Garage")[2], "A (banshee)")
  eq(fake.labels("Garage")[3], "* B (comet)")
  fake.press("F11")
  eq(fake.spawned[1].model, COMET, "favourite spawned")
  ok(has("garage.txt", "car=0xC2F89C153A5E4D3F 1 =- B"), "kept in the file")
end)

test("an old save (format 1) loads, and is written back as format 3", function()
  world()
  fake.files["garage.txt"] = "version=1\ncar=0x1A2B3C4D5E6F7081 Old faithful\ncar=0xC2F89C153A5E4D3F Second\n"
  fake.load("mod")
  eq(fake.labels("Garage")[2], "Old faithful (banshee)")
  eq(fake.labels("Garage")[3], "Second (comet)")
  fake.select("Garage settings", "Keep my last car")
  ok(has("garage.txt", "version=3") and has("garage.txt", "car=0x1A2B3C4D5E6F7081 0 - Old faithful")
     and has("garage.txt", "keep_last=1"), fake.files["garage.txt"])
end)

test("a save from a newer Garage is read but not written over", function()
  world()
  local newer = "version=4\ncar=0x1A2B3C4D5E6F7081 1 - Future car\ncolour=12\n"
  fake.files["garage.txt"] = newer
  fake.load("mod")
  ok(fake.noted("is from a newer Garage (format 4)"), "notice")
  eq(fake.labels("Garage")[2], "* Future car (banshee)")
  saveCar(COMET, "Now")
  eq(fake.files["garage.txt"], newer, "file untouched")
end)

test("a model not in this game: skipped with a message, kept in the file", function()
  world()
  fake.files["garage.txt"] = "version=2\ncar=0x0BADC0DE0BADC0DE 0 5,6 Lost car\ncar=0x1A2B3C4D5E6F7081 0 - Fine\n"
  fake.load("mod")
  eq(fake.labels("Garage")[2], "Lost car (not in this game)")
  fake.select("Garage", "Lost car (not in this game)")
  fake.select("Lost car", "Spawn")
  eq(#fake.spawned, 0, "nothing spawned")
  ok(fake.noted("Lost car (model 0xBADC0DE0BADC0DE) is not in this game: skipped, kept in the garage"), fake.last_note())
  saveCar(BANSHEE, "Another")
  ok(has("garage.txt", "car=0xBADC0DE0BADC0DE 0 5,6 Lost car"), "kept: " .. fake.files["garage.txt"])
end)

test("a model the game refuses: a message, nothing spawned", function()
  world()
  fake.load("mod")
  saveCar(BANSHEE, "Picky")
  fake.refuse[BANSHEE] = true
  fake.select("Garage", "Picky (banshee)")
  fake.select("Picky", "Spawn")
  ok(fake.noted("the game refused Picky"), "notice")
end)

-- Drives a banshee with parts 7, 8 to 100.5, -42.25, 12 and gets out, with "Keep my last car" on.
local function parkLast()
  world()
  fake.load("mod")
  fake.select("Garage settings", "Keep my last car")
  local v = fake.vehicle(BANSHEE, {x = 0, y = 0, z = 0}, 0, {7, 8})
  fake.enter(v)
  fake.frame(40)
  v.pos, v.heading = {x = 100.5, y = -42.25, z = 12}, 1.25
  fake.enter(nil)                                   -- gets out
  fake.frame(20)
  ok(has("garage.txt", "last=0x1A2B3C4D5E6F7081 100.500 -42.250 12.000 1.2500 =7,8"), tostring(fake.files["garage.txt"]))
  eq(#fake.spawned, 0, "nothing comes back in the run it was left in")
  return v
end

test("keep my last car: back where it was left after a restart, once the ground there has loaded", function()
  parkLast()
  fake.restart()
  fake.player.pos = {x = 90, y = -40, z = 12}       -- the game loads near where the car was left
  fake.collision = false
  fake.frame(300)
  eq(#fake.spawned, 0, "not while the ground has not loaded: it would fall through")
  fake.collision = true
  fake.frame(20)
  local back = fake.spawned[1]
  ok(back, "spawned after the restart")
  eq(back.model, BANSHEE)
  eq(back.pos.x, 100.5) eq(back.pos.y, -42.25) eq(back.pos.z, 12.5, "just above where it stood") eq(back.heading, 1.25)
  eq(table.concat(back.parts, ","), "7,8", "parts")
  eq(fake.player_vehicle, nil, "it waits; the player is not put in")
  fake.frame(300)
  eq(#fake.spawned, 1, "once")
end)

test("keep my last car: brought back where the floor hasn't loaded, it falls; it is put back and held", function()
  parkLast()                                        -- left at z 12
  fake.restart()
  fake.player.pos = {x = 100, y = -40, z = 12}
  fake.frame(20)
  local v = fake.spawned[1]
  ok(v, "back")
  v.pos.z = 5                                        -- fell through a deck to the one below
  fake.frame(20)
  eq(v.pos.z, 12.5, "put back where it was left")
  ok(v.frozen, "held still")
  fake.frame(150)                                    -- 2.4 s
  ok(not v.frozen, "let go once the floor had time to load")
  eq(v.pos.z, 12.5, "and stays")
  fake.frame(800)
  v.pos.z = 0                                        -- long after: driven off a ledge is not a fall to undo
  fake.frame(100)
  eq(v.pos.z, 0, "left alone after the watch")
end)

test("keep my last car: far away, it waits until the player comes near", function()
  parkLast()
  fake.restart()
  fake.player.pos = {x = 2000, y = 2000, z = 30}
  fake.frame(600)
  eq(#fake.spawned, 0, "not while the player is 2 km away")
  fake.player.pos = {x = 150, y = -42, z = 12}       -- 50 m away
  fake.frame(20)
  eq(#fake.spawned, 1, "there once the player is near")
end)

test("keep my last car: Reload Lua mods brings no second copy", function()
  parkLast()
  fake.restart()
  fake.player.pos = {x = 100, y = -40, z = 12}
  fake.frame(20)
  eq(#fake.spawned, 1, "back after the restart")
  fake.reload()
  fake.frame(600)
  eq(#fake.spawned, 1, "not again after a reload in the same run")
  fake.restart()
  fake.player.pos = {x = 100, y = -40, z = 12}
  fake.frame(20)
  eq(#fake.spawned, 1, "a new run brings it back again")
end)

test("keep my last car: a car left in this run is not brought back by a reload (on since the start)", function()
  parkLast()
  fake.restart()                                    -- keep_last=1 from the start: the old last car is waiting
  fake.player.pos = {x = 5000, y = 5000, z = 0}     -- far from it, so it doesn't come back yet
  local v = fake.vehicle(COMET, {x = 5001, y = 5000, z = 0}, 0, {9})
  fake.enter(v)
  fake.frame(20)
  fake.enter(nil)                                   -- a new last car, here, in this run
  fake.frame(20)
  ok(has("garage.txt", "last=0xC2F89C153A5E4D3F 5001.000 5000.000 0.000 0.0000 =9"), fake.files["garage.txt"])
  fake.reload()
  fake.frame(600)
  eq(#fake.spawned, 0, "no copy of a car that is standing there")
end)

test("keep my last car: turned on mid-run, an older last car does not come back now", function()
  world()
  fake.files["garage.txt"] = "version=3\nkeep_last=0\nlast=0x1A2B3C4D5E6F7081 1.000 2.000 3.000 0.0000 -\n"
  fake.load("mod")
  fake.select("Garage settings", "Keep my last car")
  fake.frame(600)
  eq(#fake.spawned, 0)
end)

test("keep my last car: off, nothing comes back", function()
  world()
  fake.files["garage.txt"] = "version=2\nkeep_last=0\nlast=0x1A2B3C4D5E6F7081 1.000 2.000 3.000 0.0000 -\n"
  fake.load("mod")
  fake.frame(600)
  eq(#fake.spawned, 0)
end)

test("keep my last car: a last car not in this game is skipped with a message", function()
  world()
  fake.files["garage.txt"] = "version=3\nkeep_last=1\nlast=0x0BADC0DE0BADC0DE 1.000 2.000 3.000 0.0000 -\n"
  fake.load("mod")
  fake.frame(600)
  eq(#fake.spawned, 0)
  ok(fake.noted("is not in this game: skipped"), "notice")
  ok(has("garage.txt", "last=0x0BADC0DE0BADC0DE 1.000 2.000 3.000 0.0000 -") or fake.files["garage.txt"]:find("last=0xBADC0DE0BADC0DE"), "kept")
end)

test("broken lines are kept as they are and counted", function()
  world()
  fake.files["garage.txt"] = "version=2\ncar=nonsense\ncar=0x1A2B3C4D5E6F7081 0 - Good\nfuture_field=1\n"
  fake.load("mod")
  ok(fake.noted("1 lines of garage.txt not understood"), fake.last_note())
  saveCar(COMET, "New")
  ok(has("garage.txt", "car=nonsense") and has("garage.txt", "future_field=1"), fake.files["garage.txt"])
end)

test("a bad hotkey in the file falls back to F11", function()
  world()
  fake.files["garage.txt"] = "version=3\nhotkey=NOTAKEY\n"
  fake.load("mod")
  ok(fake.noted("is not a key name; F11 it is"), "notice")
  ok(fake.keys["F11"], "F11 bound")
end)

test("1.0.0's F9 (the layers' key) becomes F11; a key chosen in format 3 stays", function()
  world()
  fake.files["garage.txt"] = "version=2\nhotkey=F9\n"
  fake.load("mod")
  ok(fake.keys["F11"] and not fake.keys["F9"], "F11")
  fake.reset()
  world()
  fake.files["garage.txt"] = "version=3\nhotkey=F9\n"
  fake.load("mod")
  ok(fake.keys["F9"], "kept")
end)

test("settings: keep my last car and the hotkey are on Garage's settings page, listed under the mod", function()
  world()
  fake.load("mod")
  ok(fake.page("Garage settings").settings, "a settings page")
  eq(table.concat(fake.labels("Garage settings"), " | "), "Keep my last car | Favourite's hotkey")
  eq(fake.item("Garage settings", "Favourite's hotkey").options[1], "F11")
end)

test("settings: a new hotkey is kept by ViceHook and in garage.txt, and bound after a reload", function()
  world()
  fake.load("mod")
  fake.select("Garage settings", "Favourite's hotkey")  -- F11 -> F12
  ok(fake.noted("F12 spawns the favourite after Reload Lua mods"), "notice")
  ok(has("garage.txt", "hotkey=F12"), "file")
  fake.reload()
  ok(fake.keys["F12"], "F12 bound after the reload")
  eq(fake.item("Garage settings", "Favourite's hotkey").value, 2, "still F12 on the page")
end)

test("settings: a 1.1.0 file's keep_last=1 carries over as the setting", function()
  world()
  fake.files["garage.txt"] = "version=3\nkeep_last=1\nhotkey=F11\n"
  fake.load("mod")
  eq(fake.item("Garage settings", "Keep my last car").on, true)
end)
