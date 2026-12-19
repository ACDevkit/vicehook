-- The parts of vh written in Lua: vh.ui (windows of widgets, drawn with vh.draw and used with the mouse, the keys or a
-- pad) and vh.settings (a settings page from one table). ViceMenu runs this file for each mod. The Lua template's
-- stand-in game runs a copy (tools/vh.lua), so a mod's tests see the same. docs/lua-api.md, "Widgets" and "Settings".
return function(vh)
  local ui = {}
  local C = {bg = 0x101418E8, bar = 0x1E2530FF, hot = 0x3E9AFF55, accent = 0x3E9AFFFF, text = 0xF2F2F7FF,
             dim = 0x9AA0AAFF, box = 0x303840FF}
  local ROW, SIZE, PAD = 0.032, 0.018, 0.008
  local windows = {}  -- title -> what lasts between frames: place, highlighted row, rows, mouse and pad last frame
  local focus         -- the title of the window the keys and the pad steer
  local typed = {}    -- answers from vh.ask_text, by window and row, until the widget picks them up
  local w             -- the window being built

  local function nextRow(s, from, step)
    for k = 1, s.n do
      local i = (from - 1 + step * k) % s.n + 1
      if s.items[i] then return i end
    end
    return from
  end

  -- One row of the window: its index, top, whether it is highlighted, used this frame, and under the mouse.
  local function row(focusable)
    if not w then error("vh.ui widgets go inside vh.ui.window's function", 3) end
    w.i = w.i + 1
    local i, s = w.i, w.s
    w.items[i] = focusable or false
    if w.same then  -- vh.ui.same_line: the right half of the row before
      w.same = false
      w.x, w.width = w.x0 + w.width0 / 2, w.width0 / 2
    else
      w.rows = w.rows + 1
      w.x, w.width = w.x0, w.width0
    end
    local y = w.y + (w.rows - 1) * ROW
    local m = w.m
    local over = m and m.inside and m.x >= w.x and m.x <= w.x + w.width and m.y >= y and m.y < y + ROW or false
    if over and focusable and w.moved then s.hot = i end
    local hot = focusable and s.hot == i and (w.focused or over)
    if hot then vh.draw.rect(w.x, y, w.width, ROW, C.hot) end
    local used = focusable and ((hot and w.focused and w.enter) or (over and w.click)) or false
    return i, y, hot, used, over
  end
  local function label(text, y, color)
    vh.draw.text(tostring(text), w.x + PAD, y + (ROW - SIZE) / 2, SIZE, color or C.text)
  end
  local function right(text, y, color)
    vh.draw.text(tostring(text), w.x + w.width - PAD, y + (ROW - SIZE) / 2, SIZE, color or C.text, 2)
  end

  -- A window at (x, y) of the screen (0 to 1), WIDTH wide; FN draws its widgets. Call it every frame it is shown.
  -- Returns false in the frame the player backs out of it (Escape, Backspace or B while it has the keys).
  function ui.window(title, x, y, width, fn)
    if type(title) ~= "string" or type(fn) ~= "function" then error("vh.ui.window(title, x, y, width, fn)", 2) end
    local s = windows[title]
    if not s then
      s = {x = x, y = y, hot = 1, n = 0, items = {}, pad = {}}
      windows[title] = s
    end
    focus = focus or title
    local m, p = vh.mouse(), vh.pad() or {}
    local left = m and m.left or false
    local click = left and not s.left
    local moved = m and (m.x ~= s.mx or m.y ~= s.my) or false
    s.left, s.mx, s.my = left, m and m.x, m and m.y
    local function padEdge(b) local e = p[b] and not s.pad[b] s.pad[b] = p[b] return e end
    local barH = ROW
    -- The title bar: a click takes the keys, a drag moves the window
    if click and m.x >= s.x and m.x <= s.x + width and m.y >= s.y and m.y < s.y + barH then
      s.drag = {m.x - s.x, m.y - s.y}
    end
    if s.drag and left then s.x, s.y = m.x - s.drag[1], m.y - s.drag[2] elseif not left then s.drag = nil end
    local h = barH + (s.rows or s.n) * ROW + PAD
    if m and m.x >= s.x and m.x <= s.x + width and m.y >= s.y and m.y < s.y + h then vh.block_input("mouse") end
    if click and m.x >= s.x and m.x <= s.x + width and m.y >= s.y and m.y < s.y + h then focus = title end
    local focused = focus == title
    local up, down = padEdge("up"), padEdge("down")
    local lft, rgt, a, b = padEdge("left"), padEdge("right"), padEdge("a"), padEdge("b")
    local back = false
    if focused then
      if vh.key_pressed("UP") or up then s.hot = nextRow(s, s.hot, -1) end
      if vh.key_pressed("DOWN") or down then s.hot = nextRow(s, s.hot, 1) end
      lft, rgt = vh.key_pressed("LEFT") or lft, vh.key_pressed("RIGHT") or rgt
      a = vh.key_pressed("RETURN") or a
      back = vh.key_pressed("ESCAPE") or vh.key_pressed("BACK") or b
      for _, k in ipairs({"UP", "DOWN", "LEFT", "RIGHT", "RETURN", "ESCAPE", "BACK"}) do vh.block_input(k) end
      vh.block_input("pad")
    end
    vh.draw.rect(s.x, s.y, width, h, C.bg)
    vh.draw.rect(s.x, s.y, width, barH, focused and C.accent or C.bar)
    vh.draw.text(title, s.x + PAD, s.y + (barH - SIZE) / 2, SIZE, C.text)
    w = {s = s, title = title, x = s.x, y = s.y + barH, width = width, x0 = s.x, width0 = width, rows = 0, i = 0,
         items = {}, m = m, moved = moved,
         click = click, focused = focused, enter = a, left = lft, right = rgt}
    local ok, err = pcall(fn)
    s.n, s.rows, s.items = w.i, w.rows, w.items
    if s.n > 0 and not s.items[s.hot] then s.hot = nextRow(s, s.hot, 1) end
    w = nil
    if not ok then error(err, 0) end
    if back then focus = nil end
    return not back
  end

  -- Which window the keys and pad steer (nil: none, so they go to the game). A click on a window gives it them too.
  function ui.focus(title) focus = title end

  -- A line across the window, in a row of its own.
  function ui.separator()
    local _, y = row(false)
    vh.draw.rect(w.x + PAD, y + ROW / 2, w.width - 2 * PAD, 0.002, C.box)
  end

  -- The next widget goes in the right half of the row before it: best after a short label or a button.
  function ui.same_line()
    if not w then error("vh.ui widgets go inside vh.ui.window's function", 2) end
    w.same = true
  end

  -- One of the colours (bg, bar, hot, accent, text, dim, box) for what is drawn after, until pop_color.
  local pushed = {}
  function ui.push_color(name, rgba)
    if C[name] == nil or math.type(rgba) ~= "integer" then
      error("vh.ui.push_color(name, rgba): name is bg, bar, hot, accent, text, dim or box", 2)
    end
    pushed[#pushed + 1] = {name, C[name]}
    C[name] = rgba
  end
  function ui.pop_color(count)
    for _ = 1, count or 1 do
      local p = table.remove(pushed)
      if not p then break end
      C[p[1]] = p[2]
    end
  end

  function ui.label(text, color)
    local _, y = row(false)
    label(text, y, color or C.dim)
  end

  function ui.button(text)
    local _, y, _, used = row(true)
    label(text, y)
    return used
  end

  function ui.checkbox(text, on)
    local _, y, _, used = row(true)
    if used then on = not on end
    label(text, y)
    local bx = w.x + w.width - PAD - ROW * 0.55
    vh.draw.rect(bx, y + ROW * 0.2, ROW * 0.55, ROW * 0.6, C.box)
    if on then vh.draw.rect(bx + ROW * 0.12, y + ROW * 0.32, ROW * 0.31, ROW * 0.36, C.accent) end
    return on and true or false
  end

  -- A number from MIN to MAX, in steps of STEP (a twentieth of the range by default): left and right, or a drag.
  function ui.slider(text, value, min, max, step)
    step = step or (max - min) / 20
    local i, y, hot, _, over = row(true)
    local s, m = w.s, w.m
    local x0, x1 = w.x + w.width * 0.45, w.x + w.width - PAD
    if over and w.click and m.x >= x0 then s.slide = i end
    if s.slide == i then
      if m and m.left then value = min + (m.x - x0) / (x1 - x0) * (max - min) else s.slide = nil end
    end
    if hot and w.focused then
      if w.left then value = value - step end
      if w.right then value = value + step end
    end
    if step > 0 then value = min + math.floor((value - min) / step + 0.5) * step end
    value = math.max(min, math.min(max, value))
    label(text, y)
    vh.draw.rect(x0, y + ROW * 0.45, x1 - x0, ROW * 0.1, C.box)
    local f = max > min and (value - min) / (max - min) or 0
    vh.draw.rect(x0, y + ROW * 0.45, (x1 - x0) * f, ROW * 0.1, C.accent)
    vh.draw.rect(x0 + (x1 - x0) * f - ROW * 0.08, y + ROW * 0.25, ROW * 0.16, ROW * 0.5, C.text)
    vh.draw.text(string.format(math.type(value) == "integer" and "%d" or "%.2f", value), x0 - PAD, y + (ROW - SIZE) / 2,
                 SIZE, C.dim, 2)
    return value
  end

  -- Text the player types on ViceMenu's name page (vh.ask_text), opened by Enter, A or a click.
  function ui.text_input(text, value)
    local i, y, _, used = row(true)
    local key = w.title .. "\0" .. i
    if typed[key] then value, typed[key] = typed[key], nil end
    if used then vh.ask_text(text, value or "", function(t) typed[key] = t end) end
    label(text, y)
    right((value == nil or value == "") and "..." or value, y, C.dim)
    return value
  end

  -- A list of OPTIONS (texts), one row each; returns the index picked (Enter, A or a click), else INDEX.
  function ui.list(text, options, index)
    local _, ly = row(false)
    label(text, ly, C.dim)
    for k, o in ipairs(options) do
      local _, y, _, used = row(true)
      if used then index = k end
      if k == index then vh.draw.rect(w.x, y, PAD * 0.5, ROW, C.accent) end
      label(o, y, k == index and C.text or C.dim)
    end
    return index
  end

  vh.ui = ui

  -- A box's outline: THICK a fraction of the window's height, the sides as thick in pixels.
  function vh.draw.outline(x, y, width, height, thick, color)
    local sw, sh = vh.screen()
    local tx = thick * ((sw and sw > 0) and sh / sw or 9 / 16)
    vh.draw.rect(x, y, width, thick, color)
    vh.draw.rect(x, y + height - thick, width, thick, color)
    vh.draw.rect(x, y, tx, height, color)
    vh.draw.rect(x + width - tx, y, tx, height, color)
  end

  -- vh.settings{...}: a settings page from one table, values kept with vh.store (its "settings" key) and shown on
  -- ViceMenu's Lua mods page under the mod. Each entry: key, label, default, and for a choice options = {...}, for a
  -- number min, max and step. A boolean is ON/OFF, a string is typed (vh.ask_text). Returns the values by key; the
  -- menu changes them, and on_change(key, value) is told.
  function vh.settings(list, on_change)
    if type(list) ~= "table" then error("vh.settings{...}: a list of settings", 2) end
    local saved = vh.store.get("settings", {})
    if type(saved) ~= "table" then saved = {} end
    local values = {}
    for i, it in ipairs(list) do
      local t = type(it.default)
      if type(it.key) ~= "string" or it.key == "" or type(it.label) ~= "string" then
        error("vh.settings entry " .. i .. ": a key and a label", 2)
      end
      if it.options then
        if type(it.options) ~= "table" or #it.options == 0 then error("vh.settings " .. it.key .. ": options is a list", 2) end
      elseif t == "number" then
        if type(it.min) ~= "number" or type(it.max) ~= "number" or not (it.max > it.min) then
          error("vh.settings " .. it.key .. ": a number needs min and max", 2)
        end
      elseif t ~= "boolean" and t ~= "string" then
        error("vh.settings " .. it.key .. ": the default is a boolean, a number, a string or one of options", 2)
      end
      local v = saved[it.key]
      local ok = type(v) == t
      if ok and it.options then
        ok = false
        for _, o in ipairs(it.options) do if o == v then ok = true end end
      elseif ok and t == "number" then ok = v >= it.min and v <= it.max end
      values[it.key] = ok and v or it.default
    end
    local page = vh.page((vh.mod and vh.mod.name or "Mod") .. " settings", "settings")  -- once every entry is good
    local build
    local function set(key, v)
      values[key], saved[key] = v, v
      vh.store.set("settings", saved)
      if on_change then on_change(key, v) end
    end
    function build()
      page:clear()
      for _, it in ipairs(list) do
        local key, v = it.key, values[it.key]
        if it.options then
          local at = 1
          for k, o in ipairs(it.options) do if o == v then at = k end end
          local shown = {}
          for k, o in ipairs(it.options) do shown[k] = tostring(o) end
          page:choice(it.label, shown, at, function(k) set(key, it.options[k]) end)
        elseif type(it.default) == "boolean" then
          page:toggle(it.label, v, function(on) set(key, on) end)
        elseif type(it.default) == "number" then
          local step = it.step or (it.max - it.min) / 10
          local steps, at = {}, 1
          for k = 0, math.floor((it.max - it.min) / step + 0.5) do
            local n = it.min + k * step
            steps[#steps + 1] = n
            if math.abs(n - v) < step / 2 then at = #steps end
          end
          local shown = {}
          for k, n in ipairs(steps) do shown[k] = math.type(n) == "integer" and tostring(n) or string.format("%.2f", n) end
          page:choice(it.label, shown, at, function(k) set(key, steps[k]) end)
        else
          page:action(it.label .. ": " .. v, function()
            vh.ask_text(it.label, values[key], function(text) set(key, text) build() end)
          end)
        end
      end
    end
    build()
    return values
  end
end
