-- Tests for mod/main.lua, run offline: lua tools/test.lua

test("the page has its items", function()
  fake.load("mod")
  local labels = fake.labels("My mod")
  eq(#labels, 3, "items")
  eq(labels[1], "Say hello")
end)

test("saying hello counts, saves, and the count is back after a restart", function()
  fake.load("mod")
  fake.select("My mod", "Say hello")
  fake.press("F12")
  eq(fake.last_note(), "Hello from My mod! (2 times)")
  eq(fake.files["save.txt"], "2", "saved value")
  fake.restart()
  fake.select("My mod", "Say hello")
  eq(fake.last_note(), "Hello from My mod! (3 times)")
end)

test("where am I asks the game for the player's position", function()
  fake.load("mod")
  fake.player.pos = {x = 1, y = 2.25, z = 3}
  fake.select("My mod", "Where am I?")
  eq(fake.last_note(), "You are at 1.0, 2.2, 3.0")
  eq(#fake.called("ENTITY::GET_ENTITY_COORDS"), 1, "native calls")
end)
