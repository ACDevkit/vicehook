-- ViceHookTest's "lua" part (tests/vhtest.cpp) drives this mod through events and logs what it reports. It runs
-- under ViceLua.asi with no ViceMenu (L1) and checks, in the game, the functions L2 added. Each check goes out as a
-- "vhlua.check" event: "1" or "0", a tab, what, a tab, detail.
local function report(what, ok, detail)
  vh.emit("vhlua.check", (ok and "1" or "0") .. "\t" .. what .. "\t" .. tostring(detail or ""))
end

vh.on_unload(function(why) vh.emit("vhlua.unloaded", why) end)
local loads = (vh.kept("loads") or 0) + 1
vh.keep("loads", loads)
vh.emit("vhlua.hello", "loads " .. loads)

local drawing, tex, font, frames = false, nil, nil, 0
local thumb  -- W19: the banshee's picture from vh.thumb, drawn with vh.draw.image
local atlas, atlasGlyphs  -- W13: "VH" in pricedown from the game atlas, drawn with vh.draw.image_part
local sdf, sdfGlyphs  -- W17: "VH" in pricedown from its distance field, drawn with vh.draw.image_part_sdf at 32, 96 and 200 px
vh.on_frame(function()
  frames = frames + 1
  if not drawing then return end
  vh.draw.clip(0.05, 0.20, 0.10, 0.10)
  vh.draw.rect(0, 0, 1, 1, 0x00FF00FF)  -- green, shown only inside the clip box
  vh.draw.clip()
  vh.draw.outline(0.20, 0.20, 0.10, 0.10, 0.01, 0xFFFF00FF)
  if tex then vh.draw.image(tex, 0.35, 0.20, 0.10, 0) end
  if thumb then vh.draw.image(thumb, 0.80, 0.55, 0.12, 0) end
  if font then vh.draw.text("FONT", 0.50, 0.20, 0.06, 0xFFFFFFFF, 0, font) end
  if atlasGlyphs then  -- pen from 0.55 on a baseline at 0.48, 0.08 of the screen's height to the em, on a dark box
    vh.draw.rect(0.54, 0.38, 0.12, 0.12, 0x202020FF)
    local W, H = vh.screen()
    local k, px = 0.08 / atlas.em, 0.55
    for _, g in ipairs(atlasGlyphs) do
      vh.draw.image_part(atlas.texture, g.x, g.y, g.w, g.h, px - g.origin_x * k * H / W, 0.48 - g.origin_y * k, g.w * k * H / W, g.h * k)
      px = px + g.advance * k * H / W
    end
  end
  if sdfGlyphs then  -- each size on a dark box, the pen on a baseline at 0.95, px being the em in pixels of a 720 px high window
    local W, H = vh.screen()
    for _, s in ipairs({{32, 0.35, 0.34, 0.07, 0.09}, {96, 0.43, 0.42, 0.12, 0.17}, {200, 0.57, 0.55, 0.24, 0.27}}) do
      local px, penx, bx, bw, bh = s[1], s[2], s[3], s[4], s[5]
      vh.draw.rect(bx, 0.97 - bh, bw, bh, 0x202020FF)
      local k = px / 720 / sdf.em
      for _, g in ipairs(sdfGlyphs) do
        vh.draw.image_part_sdf(sdf.texture, g.x, g.y, g.w, g.h, penx - g.origin_x * k * H / W, 0.95 - g.origin_y * k,
          g.w * k * H / W, g.h * k, 0xFF8800FF, sdf.spread)
        penx = penx + g.advance * k * H / W
      end
    end
  end
  vh.ui.window("vh-luatest", 0.05, 0.55, 0.25, function()
    vh.ui.push_color("dim", 0xFF00FFFF)
    vh.ui.label("magenta")
    vh.ui.pop_color()
    vh.ui.separator()
    vh.ui.button("left")
    vh.ui.same_line()
    vh.ui.button("right")
  end)
end)

-- A short silent WAV: 16-bit mono at 22,050 Hz, 0.5 s
local function wav()
  local n = 11025
  local data = string.rep("\0\0", n)
  return "RIFF" .. string.pack("<I4", 36 + #data) .. "WAVEfmt " ..
    string.pack("<I4I2I2I4I4I2I2", 16, 1, 1, 22050, 44100, 2, 16) .. "data" .. string.pack("<I4", #data) .. data
end

local DICT = "ambient@scenarios@lean@bar@front@dance@rock@med@female_a@average@base"

vh.on("vhlua.start", function()
  report("lua: the mod runs under ViceLua, frames come", frames > 0, "frames " .. frames)
  report("lua: vh.platform", vh.platform() == "windows" or vh.platform() == "linux", vh.platform())
  local w, h = vh.screen()
  report("lua: vh.screen gives the game window's size", w and w >= 640 and h >= 360, tostring(w) .. "x" .. tostring(h))
  local m = vh.missions()
  report("lua: vh.missions lists the story's missions", #m >= 100 and m[1].node > 0, #m .. " missions")
  local mz = vh.mem_string(vh.game_base())
  report("lua: vh.mem_string reads the game's image", mz ~= nil and mz:sub(1, 2) == "MZ", mz and #mz)
  local id = vh.native_id("PLAYER::PLAYER_PED_ID")
  local me = vh.native("PLAYER::PLAYER_PED_ID")
  report("lua: vh.native_id gives an id vh.native calls", id ~= nil and vh.native(id) == me, id)
  font = vh.font("Arial", 700)
  report("lua: vh.font finds Arial in Windows", font ~= nil and font >= 64, font)
  -- W15 from Lua: the run puts W15's loose clip dictionary in mods\loose\w7\stream and a loader with the list
  -- (vicerpf_mods.dll 0.2.2 or newer, rt.ps1 -ModLoader)
  local clips, total = vh.stream_files("clip_dictionary")
  local dance
  for _, f in ipairs(clips or {}) do if f.name:find("vh_w7_dance", 1, true) then dance = f end end
  report("lua: vh.stream_files lists the loose clip dictionary vh_w7_dance, added", dance ~= nil and dance.added and dance.type == 67,
    clips and string.format("%d clip dictionaries%s", total, dance and (": " .. dance.name .. string.format(" hash %08X", dance.hash)) or "") or "nil: no loader with the list")
  local LABEL = 0x2226FB22  -- "Settings", the label W2's own check uses
  local stock = vh.text_label_get(LABEL)
  local set = vh.text_label(LABEL, "vh-luatest label")
  local now = vh.text_label_get(LABEL)
  vh.text_label_clear(LABEL)
  report("lua: vh.text_label sets a label the game reads back, and gives it back",
    set and now == "vh-luatest label" and vh.text_label_get(LABEL) == stock, tostring(stock) .. " / " .. tostring(now))
  local cid = vh.hud.choices({"Yes", "No", "Later", "Never"}, "vh-luatest choices")
  local picked = cid and vh.hud.chosen(cid)
  if cid then vh.hud.clear(cid, "choices") end
  report("lua: vh.hud.choices gets a game prompt on each of A, B, X and Y (no picture of the HUD; presses can't reach the game)",
    cid ~= nil and picked == nil, tostring(cid))
  tex = vh.pixels(string.pack("<I4", 0xFFFF0000):rep(64 * 64), 64, 64)
  report("lua: vh.pixels makes a picture", tex ~= nil, tex)
  vh.write_file("t.wav", wav())
  local at = vh.native("ENTITY::GET_ENTITY_COORDS", me, true)
  local s = vh.audio.play_at("t.wav", at, 30, {loop = true})
  local moved = s and vh.audio.move(s, {x = at.x + 5, y = at.y, z = at.z})
  report("lua: vh.audio.play_at, move and playing", s ~= nil and moved and vh.audio.playing(s), tostring(s))
  if s then vh.audio.stop(s) end
  vh.after(0, function()
    -- B15's exports from Lua: the game's blip pool reads back the sprite; size doesn't read back in 1.0.2.1 (B15's run)
    local mk = vh.marker_add({x = at.x + 60, y = at.y, z = at.z})
    local set = mk and vh.marker_sprite(mk, 0x8A7166BC) and vh.marker_colour(mk, "purple") and vh.marker_scale(mk, 1.5)
    vh.wait(200)
    local i = mk and vh.marker_info(mk)
    report("lua: vh.marker_sprite, colour and scale take, and vh.marker_info reads the sprite back from the game",
      set and i and i.sprite == 0x8A7166BC and i.style == 0x85C4987B and i.category ~= 0 and not vh.marker_sprite(123456789, 1),
      i and string.format("id %s; style 0x%08X sprite 0x%08X row 0x%08X size %.2f", mk, i.style, i.sprite, i.category, i.scale) or tostring(mk))
    if mk then vh.marker_remove(mk) end
    -- W13 from Lua: the game atlas is made the first time it's asked for, a few seconds
    local why
    for _ = 1, 200 do
      atlas, why = vh.game_atlas()
      if atlas or why ~= "making" then break end
      vh.wait(100)
    end
    local V, Hg = vh.game_atlas_glyph("pricedown", "V"), vh.game_atlas_glyph("pricedown", "H")
    local icon = atlas and atlas.icons[1] and vh.game_atlas_icon(atlas.icons[1])
    report("lua: vh.game_atlas is made, with its fonts, button icons and pricedown's V and H",
      atlas ~= nil and #atlas.fonts >= 17 and #atlas.icons >= 38 and V ~= nil and Hg ~= nil and icon ~= nil,
      atlas and string.format("%dx%d, em %g, %d fonts, %d icons; V %s, icon %s", atlas.width, atlas.height, atlas.em, #atlas.fonts,
        #atlas.icons, V and (V.w .. "x" .. V.h) or "nil", icon and (icon.w .. "x" .. icon.h) or "nil") or tostring(why))
    if atlas and V and Hg then atlasGlyphs = {V, Hg} end
    -- W17 from Lua: pricedown alone as a distance field (48 px to the em, a reach of 6), drawn at 32, 96 and 200 px
    local sd, swhy
    for _ = 1, 300 do
      sd, swhy = vh.game_atlas_sdf("pricedown")
      if sd or swhy ~= "making" then break end
      vh.wait(100)
    end
    local sV, sH = sd and vh.game_atlas_glyph("pricedown", "V", sd), sd and vh.game_atlas_glyph("pricedown", "H", sd)
    local sDefault = vh.game_atlas_glyph("pricedown", "V")
    report("lua: vh.game_atlas_sdf makes pricedown alone as a distance field, with its V and H, and vh.draw.image_part_sdf draws it",
      sd ~= nil and sd.sdf == true and sd.font == "pricedown" and sd.spread > 0 and sd.em > 0 and #sd.icons == 0 and sV ~= nil and sH ~= nil
        and sDefault ~= nil and sV.w > sDefault.w,
      sd and string.format("%dx%d texture %d, em %g, reach %g; V %dx%d, H %dx%d; the default atlas' V %dx%d", sd.width, sd.height, sd.texture,
        sd.em, sd.spread, sV and sV.w or 0, sV and sV.h or 0, sH and sH.w or 0, sH and sH.h or 0, sDefault and sDefault.w or 0, sDefault and sDefault.h or 0)
        or tostring(swhy))
    if sd and sV and sH then sdf, sdfGlyphs = sd, {sV, sH} end
    -- W16 from Lua: pricedown alone at 180 px and every font at 64, each with its own glyph places and a size of its own
    local function made(font, size)
      local a, w
      for _ = 1, 300 do
        a, w = vh.game_atlas(font, size)
        if a or w ~= "making" then break end
        vh.wait(100)
      end
      return a, w
    end
    local big, bwhy = made("pricedown", 180)
    local all, awhy = made(nil, 64)
    local bigV = big and vh.game_atlas_glyph("pricedown", "V", big)
    local allV = all and vh.game_atlas_glyph("pricedown", "V", all)
    local allIcon = all and all.icons[1] and vh.game_atlas_icon(all.icons[1], all)
    local defV = vh.game_atlas_glyph("pricedown", "V")
    report("lua: vh.game_atlas(font, size) makes pricedown alone at 180 px and every font at 64, each with places of its own size",
      big ~= nil and all ~= nil and big.size == 180 and big.font == "pricedown" and all.size == 64 and all.font == "" and #big.icons == 0
        and #all.icons >= 38 and bigV ~= nil and allV ~= nil and allIcon ~= nil and defV ~= nil
        and big.texture ~= all.texture and bigV.h > allV.h * 2 and bigV.h > defV.h * 4 and allV.h > defV.h,
      big and all and string.format("180: %dx%d texture %d, V %dx%d; 64: %dx%d texture %d, %d icons, V %dx%d, icon %s; default V %dx%d",
        big.width, big.height, big.texture, bigV and bigV.w or 0, bigV and bigV.h or 0, all.width, all.height, all.texture, #all.icons,
        allV and allV.w or 0, allV and allV.h or 0, allIcon and (allIcon.w .. "x" .. allIcon.h) or "nil", defV and defV.w or 0, defV and defV.h or 0)
        or (tostring(bwhy) .. ", " .. tostring(awhy)))
    -- W12 from Lua, as W12's own part: the loose dictionary vh_w12 loads, a map sprite of the mod's own takes on a marker (the
    -- game's blip reads it back), and a stock phone icon is swapped and given back
    local loaded, lwhy
    for _ = 1, 200 do
      loaded, lwhy = vh.picture_dictionary("vh_w12")
      if loaded or lwhy ~= "loading" then break end
      vh.wait(100)
    end
    local _, nowhy = vh.picture_dictionary("vh_w12_none")
    local spr, sprWhy = vh.map_sprite("vh_w12", "player_status_cash_bag")
    local wm = spr and vh.marker_add({x = at.x + 8, y = at.y, z = at.z})
    local took = wm and vh.marker_sprite(wm, spr)
    vh.wait(2000)
    local wi = wm and vh.marker_info(wm)
    local swapped = vh.ui_picture_swap("app_icon_default", "vh_w12", "player_status_danger")
    local unswapped = vh.ui_picture_restore("app_icon_default")
    local unsprited = spr and vh.map_sprite_restore(spr)
    if wm then vh.marker_remove(wm) end
    report("lua: vh.picture_dictionary loads vh_w12, vh.map_sprite takes on a marker, vh.ui_picture_swap and the restores answer",
      loaded == true and nowhy == "no such dictionary" and spr ~= nil and took == true and wi ~= nil and wi.sprite == spr
        and swapped == true and unswapped == true and unsprited == true,
      string.format("loaded %s (%s), none: %s; sprite %s (%s), on marker %s, the game holds %s; ui swap %s, restore %s, sprite restore %s",
        tostring(loaded), tostring(lwhy), tostring(nowhy), tostring(spr), tostring(sprWhy), tostring(took), wi and string.format("0x%08X", wi.sprite) or "nil",
        tostring(swapped), tostring(unswapped), tostring(unsprited)))
    -- W9 from Lua, as W9's own part: the player's tasks cleared first, then the left elbow's angle (from the upper arm,
    -- forearm and hand bones) with the forearm given back and turned 80 degrees about Z, 10 frames apart (the pose shows
    -- within a few frames, not always 3), -80 then +80. The player's own animation drifts (the elbow read 155 at the start
    -- and 92 a minute on), so each turn is read against the reading just before it, and the last clear against the last turn
    local function bone(tag) return vh.native("ENTITY::GET_WORLD_POSITION_OF_ENTITY_BONE", me, vh.native("PED::GET_PED_BONE_INDEX", me, tag)) end
    local function elbow()
      local u, f, h = bone(0x93F1), bone(0xD1AB), bone(0x872E)
      local ax, ay, az, bx, by, bz = u.x - f.x, u.y - f.y, u.z - f.z, h.x - f.x, h.y - f.y, h.z - f.z
      local d = math.sqrt(ax * ax + ay * ay + az * az) * math.sqrt(bx * bx + by * by + bz * bz)
      return d > 0 and math.deg(math.acos(math.max(-1, math.min(1, (ax * bx + ay * by + az * bz) / d)))) or 0
    end
    local function frames(n) for _ = 1, n do vh.wait(0) end end
    vh.native("TASK::CLEAR_PED_TASKS_IMMEDIATELY", me, false, false)
    vh.wait(1000)
    -- The player's own idle animation moves the left elbow once, from about 155 to 92 degrees, a second or two after the
    -- tasks are cleared; whether a turned reading came before or after that decided the check (12 or 75 degrees in runs of
    -- the same code, the move coming 30 to 50 frames in). So nothing is turned until the elbow has held within 3 degrees for
    -- 80 frames (8 readings 10 apart), which is past the move
    local lastElbow, still, looks = elbow(), 0, 0
    while still < 8 and looks < 40 do
      frames(10)
      local e = elbow()
      still = math.abs(e - lastElbow) < 3 and still + 1 or 0
      lastElbow, looks = e, looks + 1
    end
    local settled = still >= 8
    local onScreen = vh.native("ENTITY::IS_ENTITY_ON_SCREEN", me)
    local frame0 = vh.native("MISC::GET_FRAME_COUNT")
    local seen, backs, best, okName, okTag = {}, {}, 0, nil, nil
    for i, z in ipairs({-80, 80}) do
      vh.bone_rotation_clear(me)
      frames(10)
      local back = elbow()
      backs[i] = back
      if i == 1 then okName = vh.bone_rotation(me, "SKEL_L_FOREARM", 0, 0, z) else okTag = vh.bone_rotation(me, 0xD1AB, 0, 0, z) end
      frames(10)
      local turned = elbow()
      best = math.max(best, math.abs(turned - back))
      seen[#seen + 1] = string.format("%+d: %.1f>%.1f", z, back, turned)
    end
    local none, notMine = vh.bone_rotation(me, 0x1234, 0, 0, 1), vh.bone_rotation_clear(me, "SKEL_HEAD")
    local turnedNow = elbow()
    local cleared = vh.bone_rotation_clear(me)
    frames(10)
    local back = elbow()
    -- the last turn given back: the elbow moved off it. The player's own animation can move it again after that (112 then 24
    -- degrees in one run), so it is read once it has held within 3 degrees for 80 frames, as before the turns
    local back30, backStill, backLooks = elbow(), 0, 0
    while backStill < 8 and backLooks < 40 do
      frames(10)
      local e = elbow()
      backStill = math.abs(e - back30) < 3 and backStill + 1 or 0
      back30, backLooks = e, backLooks + 1
    end
    report("lua: vh.bone_rotation turns the left forearm by name and tag, and vh.bone_rotation_clear gives it back",
      settled and okName == true and okTag == true and none == false and notMine == false and cleared == true and best > 30
        and backStill >= 8 and math.abs(turnedNow - back30) > 30,
      string.format("elbow still after %d readings (%s) at %.1f; set %s %s, no such bone %s, not mine %s, clear %s; on screen %s, %d game frames; the left "
        .. "elbow given back>turned %s; turned %.1f, given back %.1f, then still at %.1f after %d readings", looks, tostring(settled), lastElbow, tostring(okName), tostring(okTag),
        tostring(none), tostring(notMine), tostring(cleared), tostring(onScreen),
        vh.native("MISC::GET_FRAME_COUNT") - frame0,
        table.concat(seen, ", "), turnedNow, back, back30, backLooks))
    -- W23 from Lua, as W23's own part: a banshee made 9 m ahead gets its text before the game draws its plate (about a
    -- second after the car is made) and reads it back; 4 s on the text is still there and a second set says false
    local ahead = vh.native("ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS", me, {x = 0, y = 9, z = 0})
    local car = vh.spawn_vehicle(0x4892BE1F9E76DE37, ahead, 0)
    local what = "lua: vh.vehicle_plate_set gives a new car its own text, and says false once the plate is drawn"
    if not car then
      report(what, false, "no car was made")
    else
      local bad = vh.vehicle_plate_set(car, "AB-12")
      local set = vh.vehicle_plate_set(car, "kt7  42z")
      local first = vh.vehicle_plate(car)
      vh.wait(4000)
      local drawn = vh.vehicle_plate(car)
      local second = vh.vehicle_plate_set(car, "NEW  123")
      local after = vh.vehicle_plate(car)
      report(what, bad == false and set == true and first == "KT7  42Z" and drawn == "KT7  42Z" and second == false and after == "KT7  42Z",
        string.format("a '-' %s; set %s, read '%s'; after 4 s '%s'; a second set %s, still '%s'", tostring(bad), tostring(set),
          tostring(first), tostring(drawn), tostring(second), tostring(after)))
      pcall(vh.native, "ENTITY::DELETE_ENTITY", car)
    end
    -- W28 from Lua: the nearest colour of Paint 1 to Pink (#b31b37) is Pink itself, found exactly, and on a banshee it goes on
    do
      local what2 = "lua: vh.paint_nearest finds a game colour exactly, and vh.vehicle_paint_nearest puts the part on a car"
      local part, colour, dist = vh.paint_nearest(1, "#b31b37")
      local badSlot, badWhy = vh.paint_nearest(0, 0)
      local paintCar = vh.spawn_vehicle(0x4892BE1F9E76DE37, ahead, 0)
      local ap, ac, ad
      if paintCar then ap, ac, ad = vh.vehicle_paint_nearest(paintCar, 1, 0x00B020) end
      report(what2, part == 0xC2526BAE and colour == 0xB31B37 and dist < 0.01 and badSlot == nil and ap ~= nil and ac ~= nil and ad ~= nil and ad > 0,
        string.format("Pink: part %s colour %s distance %s; slot 0: %s %s; green on a car: part %s colour %s distance %s", tostring(part),
          tostring(colour), tostring(dist), tostring(badSlot), tostring(badWhy), tostring(ap), tostring(ac), tostring(ad)))
      if paintCar then pcall(vh.native, "ENTITY::DELETE_ENTITY", paintCar) end
    end
    -- W19 from Lua, as W19's own part: vh.thumb makes the banshee's picture from the game's files (the first call starts it: nil and
    -- "pending", or the picture at once from the cache), then a texture (0 is one); a kind it doesn't take is nil and a reason
    local firstTex, firstWhy = vh.thumb("vehicle", "4892be1f9e76de37", 256)
    local made, madeWhy, waited = firstTex, firstWhy, 0
    while made == nil and madeWhy == "pending" and waited < 90 do
      vh.wait(500)
      waited = waited + 0.5
      made, madeWhy = vh.thumb("vehicle", "4892be1f9e76de37", 256)
    end
    local pedTex, pedWhy = vh.thumb("ped", "4892be1f9e76de37", 256)
    thumb = made
    report("lua: vh.thumb makes a vehicle's picture from the game's files, and gives a reason for a kind it doesn't take",
      (firstTex ~= nil or firstWhy == "pending") and made ~= nil and made >= 0 and pedTex == nil and type(pedWhy) == "string",
      string.format("first %s %s, then texture %s after %.1f s (%s); a ped: %s", tostring(firstTex), tostring(firstWhy), tostring(made), waited,
        tostring(madeWhy), tostring(pedWhy)))
    -- B14 from Lua: a layer of this mod's own goes on the phone's screen and comes off again; a layer that isn't this mod's is nil and a
    -- reason (not an error); the phone isn't open in this part, so is_open is false
    local pl = vh.layer_begin()
    vh.draw.rect(0, 0, 1, 0.1, 0x2040C0FF)
    vh.layer_end()
    local closedNow = vh.phone.is_open()
    local shown, shownWhy = vh.phone.show(pl)
    local fakeOk, fakeWhy = vh.phone.show(987654)
    local hidden = vh.phone.hide()
    local hiddenAgain = vh.phone.hide()
    local back = vh.phone.show(pl)
    local freed = vh.layer_free(pl)
    local afterFree = vh.phone.hide()
    local scr = vh.phone.screen()
    report("lua: vh.phone puts this mod's layer on the phone's screen, takes it off, and answers a layer that isn't its own with a reason",
      pl ~= nil and closedNow == false and shown == true and fakeOk == nil and type(fakeWhy) == "string" and hidden == true and hiddenAgain == false
        and back == true and freed == true and afterFree == false and scr.w == 512 and scr.h == 1024,
      string.format("open %s; show %s %s; a layer it doesn't have %s %s; hide %s then %s; show again %s, freed %s, hide after %s; screen %sx%s",
        tostring(closedNow), tostring(shown), tostring(shownWhy), tostring(fakeOk), tostring(fakeWhy), tostring(hidden), tostring(hiddenAgain),
        tostring(back), tostring(freed), tostring(afterFree), tostring(scr.w), tostring(scr.h)))
    -- B14 from Lua, reading the phone: before the phone has been opened home_apps is a list (empty) and selected_app is nil, with no error
    local home, homeWhy = vh.phone.home_apps()
    local picked, pickedWhy = vh.phone.selected_app()
    report("lua: vh.phone.home_apps is a list and selected_app is nil while the phone has not been opened",
      type(home) == "table" and #home == 0 and picked == nil and pickedWhy == nil,
      string.format("home_apps %s (%s tiles) %s; selected_app %s %s", type(home), type(home) == "table" and tostring(#home) or "-", tostring(homeWhy),
        tostring(picked), tostring(pickedWhy)))
    -- B14 from Lua, the badges and the wallpaper: home_status is a list before the phone has been opened; the wallpaper is swapped for a picture of
    -- the game's own phone dictionary and given back (the swap says true; the restore says true once and then false)
    local stat, statWhy = vh.phone.home_status()
    local wset, wsetWhy = vh.phone.wallpaper_set("phone", "phone_ib09")
    local wback, wback2 = vh.phone.wallpaper_restore(), vh.phone.wallpaper_restore()
    report("lua: vh.phone.home_status is a list before the phone has been opened, and the wallpaper is set and given back",
      type(stat) == "table" and #stat == 0 and wset == true and wback == true and wback2 == false,
      string.format("home_status %s (%s tiles) %s; wallpaper_set %s %s, restore %s then %s", type(stat), type(stat) == "table" and tostring(#stat) or "-",
        tostring(statWhy), tostring(wset), tostring(wsetWhy), tostring(wback), tostring(wback2)))
    -- W5 from Lua, as W5's own part: the owned starting piece counts, the locked one doesn't until its award
    local owned, locked = vh.item_count(me, 0x28B9713F), vh.item_count(me, 0xE3C07CEB)
    local tx = vh.item_award(0xA7328FCC)
    vh.wait(3000)
    local after = vh.item_count(me, 0xE3C07CEB)
    report("lua: vh.item_count reads the wardrobe and vh.item_award puts the locked piece in it",
      owned and owned >= 1 and locked == 0 and tx ~= nil and after and after >= 1,
      string.format("owned %s, locked %s; award id %s; locked after 3 s %s", tostring(owned), tostring(locked), tostring(tx), tostring(after)))
    -- W4 from Lua, with W4's own pairs, checked with the game's own answer to "does the gun counter offer it"
    local G, NEW, NEWCAT, OLD, OLDCAT = 0x15812A9B, 0xF591E1D5, 0x11A918CA, 0x01B42DD9, 0x5E35092A
    local function offered(item, cat)
      local r = vh.native("_UNNAMED::_0xD790C2F4B1F419C5", item, G, 0, cat, 0)
      return r == true or (type(r) == "number" and r & 0xFF ~= 0)
    end
    local list = vh.shop_items(G)
    local nb, ob = offered(NEW, NEWCAT), offered(OLD, OLDCAT)
    local add, rem = vh.shop_item_add(G, NEW, NEWCAT), vh.shop_item_remove(G, OLD, OLDCAT)
    vh.wait(100)
    local na, oa = offered(NEW, NEWCAT), offered(OLD, OLDCAT)
    local cleared = vh.shop_clear()
    vh.wait(100)
    local nc, oc = offered(NEW, NEWCAT), offered(OLD, OLDCAT)
    report("lua: vh.shop_item_add and remove change what the gun counter offers, and vh.shop_clear undoes them",
      list and #list > 0 and not nb and ob and add and rem and na and not oa and cleared and not nc and oc,
      string.format("%s pairs; new %s>%s>%s, old %s>%s>%s; add %s remove %s clear %s", list and #list or "nil", tostring(nb), tostring(na),
        tostring(nc), tostring(ob), tostring(oa), tostring(oc), tostring(add), tostring(rem), tostring(cleared)))
    local ok, why = false, nil
    for _ = 1, 50 do
      ok, why = vh.anim.play(me, DICT, "base", {loop = true})
      if ok or why ~= "loading" then break end
      vh.wait(100)
    end
    local on = false
    for _ = 1, 30 do
      on = vh.anim.playing(me, DICT, "base")
      if on then break end
      vh.wait(100)
    end
    report("lua: vh.anim plays a clip on the player and sees it", ok and on, tostring(why) .. ", playing " .. tostring(on))
    vh.anim.stop(me, DICT, "base")
    vh.anim.release(DICT)
    vh.emit("vhlua.ready", "done")
  end)
end)
vh.on("vhlua.draw", function() drawing = true end)
vh.on("vhlua.nodraw", function() drawing = false vh.ui.focus(nil) end)
-- A .lua file of its own changing reloads the mod: vh.on_unload runs first, then it loads again
vh.on("vhlua.reload", function() vh.write_file("touched.lua", "-- " .. vh.ticks()) end)
