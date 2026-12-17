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
