-- Event log's tests, offline against the Lua template's stand-in game. Run from examples/event-log/:
--   ..\..\build\Release\lua.exe test.lua
local fake = dofile("../../template-lua/tools/fake-game.lua")
local passed, failed = 0, 0
local function check(what, ok)
  print((ok and "pass " or "FAIL ") .. what)
  if ok then passed = passed + 1 else failed = failed + 1 end
end
local P = "Event log"
local function lines() local l = fake.labels(P) return {table.unpack(l, 4)} end

fake.load("mod")
check("no events yet: the three items only", #fake.labels(P) == 3)

fake.event("wanted_changed", '{"level":2,"was":0}')
fake.event("menu_opened", "{}")
fake.frame()
local l = lines()
check("two events, newest first, with the time", #l == 2 and l[1]:find("^%d%d:%d%d:%d%d menu_opened %[%]$") ~= nil)
check("the value as JSON", l[2]:find("wanted_changed {", 1, true) ~= nil and l[2]:find('"level":2', 1, true) ~= nil)

fake.event("plugin:note", "not json")
fake.event("othermod:big", '{"text":"' .. string.rep("x", 100) .. '"}')
fake.frame()
l = lines()
check("text that isn't JSON comes as text", l[2]:find('plugin:note "not json"', 1, true) ~= nil)
check("long values are cut at 60 characters", l[1]:sub(-3) == "..." and #l[1]:match(" (%S+)$") == 60)

for i = 1, 25 do fake.event("tick", tostring(i)) end
fake.frame()
l = lines()
check("20 events at most, the oldest go", #l == 20 and l[1]:find("tick 25$") ~= nil and l[20]:find("tick 6$") ~= nil)

fake.select(P, "Save to events.txt")
local saved = fake.files["events.txt"]
check("saved to events.txt, oldest first", saved and select(2, saved:gsub("\r\n", "")) == 20 and
  saved:match("^[^\r]*"):find("tick 6$") ~= nil and fake.last_note() == "20 events saved")

fake.frame()
check("off screen by default", #fake.draws == 0)
fake.select(P, "Show on screen")
fake.frame()
check("Show on screen: the last 5", #fake.draws == 5 and fake.draws[5].text:find("tick 25$") ~= nil)

fake.mod_vh.emit("event-log:test", {n = 1})
fake.frame()
check("the mod's own events show too", lines()[1]:find('event-log:test {"n":1}', 1, true) ~= nil)
fake.select(P, "Clear")
check("Clear empties it", #fake.labels(P) == 3)

print(failed == 0 and ("PASS: " .. passed .. " checks") or ("FAIL: " .. failed .. " of " .. (passed + failed)))
os.exit(failed == 0 and 0 or 1)
