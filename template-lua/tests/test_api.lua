-- The stand-in game has every function tools/vh.d.lua (ViceHook's API, for editors) names.
test("the stand-in game covers every vh function", function()
  local here = (debug.getinfo(1, "S").source:match("^@(.*[/\\])") or "./")
  local f = assert(io.open(here .. "../tools/vh.d.lua", "rb"))
  local stubs = f:read("a")
  f:close()
  fake.files["main.lua"] = nil
  local vh
  local dir = os.tmpname():gsub("[^/\\]+$", "") .. "vh-api-check"
  os.execute((package.config:sub(1, 1) == "\\" and 'mkdir "' or 'mkdir -p "') .. dir .. '" 2>' .. (package.config:sub(1, 1) == "\\" and "nul" or "/dev/null"))
  local main = assert(io.open(dir .. "/main.lua", "wb"))
  main:write("")
  main:close()
  fake.load(dir)
  vh = fake.mod_vh
  local missing = {}
  for name in stubs:gmatch("\nfunction vh%.([%w_%.]+)%(") do
    local t = vh
    for part in name:gmatch("[^%.]+") do t = type(t) == "table" and t[part] or nil end
    if type(t) ~= "function" then missing[#missing + 1] = name end
  end
  eq(table.concat(missing, " "), "", "functions the stand-in lacks")
end)
test("bones: names hash to the game's tags, a mod's turn is cleared by tag or for the whole ped", function()
  fake.load("mod")
  local vh = fake.mod_vh
  local me = fake.player
  eq(vh.bone_rotation(me, "skel_l_forearm", 0, 0, 80), true, "turn by name")
  eq(fake.bone_set[me][0xD1AB][3], 80, "SKEL_L_FOREARM is tag 0xD1AB")
  eq(vh.bone_rotation(me, 0x93F1, 10, 0, 0), true, "turn by tag")
  eq(vh.bone_rotation_clear(me, "SKEL_L_UPPERARM"), true, "clear by name")
  eq(vh.bone_rotation_clear(me, "SKEL_L_UPPERARM"), false, "clear again")
  eq(vh.bone_rotation_clear(me), true, "clear the ped")
  fake.bones = {[0xD1AB] = true}
  eq(vh.bone_rotation(me, "SKEL_HEAD", 0, 0, 1), false, "a bone the ped hasn't")
  fails(function() vh.bone_rotation(me, 1.5, 0, 0, 0) end, "not a bone tag")
  fails(function() vh.bone_rotation(me, "SKEL_HEAD", 0, 0) end, "x, y and z")
end)
test("atlas sizes: a table says its font and size, the glyph is looked up in it, a table from elsewhere is an error", function()
  fake.load("mod")
  local vh = fake.mod_vh
  fake.atlas_at = {[64] = {width = 640, height = 320, glyphs = {pricedown = {[65] = {x = 7, y = 1, w = 5, h = 5, origin_x = 0, origin_y = 0, advance = 5}}}, places = {}}}
  local a = vh.game_atlas(nil, 64)
  eq(a.size, 64, "size")
  eq(a.font, "", "every font")
  eq(vh.game_atlas_glyph("pricedown", "A", a).x, 7, "the glyph in that atlas")
  eq(vh.game_atlas_glyph("pricedown", "A").x, 0, "the default atlas")
  local nada, why = vh.game_atlas("pricedown", 180)
  eq(nada, nil, "not made")
  eq(why, "making", "making")
  fails(function() vh.game_atlas("pricedown", 600) end, "8 to 512")
  fails(function() vh.game_atlas_glyph("pricedown", "A", {}) end, "an atlas from")
  fails(function() vh.game_atlas_glyph("pricedown", "A", {texture = 9, font = "pricedown", size = 100000}) end, "8 to 512")
end)
test("atlas sdf: the table says it is a distance field, its glyph is looked up in it, image_part_sdf draws", function()
  fake.load("mod")
  local vh = fake.mod_vh
  fake.atlas_sdf = {pricedown = {width = 1024, height = 512, em = 48, spread = 6, glyphs = {pricedown = {[65] = {x = 3, y = 3, w = 9, h = 9, origin_x = 0, origin_y = 0, advance = 8}}}, places = {}}}
  local a = vh.game_atlas_sdf("pricedown")
  eq(a.sdf, true, "sdf")
  eq(a.spread, 6, "reach")
  eq(vh.game_atlas_glyph("pricedown", "A", a).x, 3, "the glyph in the field")
  eq(vh.game_atlas_icon("Main_Button_1", a), nil, "no icons")
  eq(select(2, vh.game_atlas_sdf("slowfont")), "making", "making")
  vh.draw.image_part_sdf(a.texture, 3, 3, 9, 9, 0.1, 0.2, 0.3, 0.1, 0xFF8800FF, a.spread)
  vh.draw.image_part_sdf(a.texture, 3, 3, 9, 9, 0.1, 0.2, 0.3, 0.1, 0xFF8800FF, 500)
  vh.draw.image_part_sdf(a.texture, 3, 3, 0, 9, 0.1, 0.2, 0.3, 0.1, 0xFF8800FF, 6)
  eq(#fake.draws, 2, "a part of no size draws nothing")
  eq(fake.draws[2].spread, 64, "a reach over 64")
  fails(function() vh.game_atlas_glyph("pricedown", "A", {texture = 9, sdf = true}) end, "an atlas from")
end)
