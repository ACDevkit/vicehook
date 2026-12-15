-- Runs the mod's tests offline with stock Lua 5.4:   lua tools/test.lua [tests/test_main.lua ...]
-- Without arguments it runs every tests/*.lua. A test file calls test("what it checks", function() ... end); each
-- test starts with a fresh fake game (tools/fake-game.lua, the global `fake`). Prints pass/FAIL lines and a total;
-- the exit code is 1 when a test failed.
local here = (debug.getinfo(1, "S").source:match("^@(.*[/\\])") or "./")
fake = dofile(here .. "fake-game.lua")

local passed, failed, tests = 0, 0, {}
function test(name, f) tests[#tests + 1] = {name = name, f = f} end
function eq(got, want, what)
  if got ~= want then error((what or "value") .. ": got " .. tostring(got) .. ", want " .. tostring(want), 2) end
end
function ok(cond, what) if not cond then error(what or "check failed", 2) end end
-- Fails unless f raises an error whose text has PATTERN (plain text).
function fails(f, pattern)
  local good, err = pcall(f)
  if good then error("no error, want one with: " .. pattern, 2) end
  if not tostring(err):find(pattern, 1, true) then error("error \"" .. tostring(err) .. "\" lacks: " .. pattern, 2) end
end

local files = {...}
if #files == 0 then
  local list = package.config:sub(1, 1) == "\\" and io.popen('dir /b /on tests\\*.lua 2>nul') or io.popen("ls tests/*.lua 2>/dev/null")
  for line in list:lines() do files[#files + 1] = line:find("[/\\]") and line or "tests/" .. line end
  list:close()
end
for _, file in ipairs(files) do
  tests = {}
  dofile(file)
  for _, t in ipairs(tests) do
    fake.reset()
    local good, err = xpcall(t.f, debug.traceback)
    if good then passed = passed + 1 print("pass " .. t.name)
    else failed = failed + 1 print("FAIL " .. t.name .. "\n  " .. tostring(err):gsub("\n", "\n  ")) end
  end
end
print(string.format("%s: %d passed, %d failed", failed == 0 and passed > 0 and "PASS" or "FAIL", passed, failed))
os.exit(failed == 0 and passed > 0 and 0 or 1)
