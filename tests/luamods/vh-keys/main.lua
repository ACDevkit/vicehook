-- ViceHookTest's "keys" part (tests/vhtest.cpp) claims F7 first, then starts this mod with a "vhkeys.start" event.
-- The mod claims F7 too and reports, as "vhkeys.check" events ("1" or "0", a tab, what, a tab, detail), that ViceHook
-- named the plugin's claim as a conflict.
local function report(what, ok, detail)
  vh.emit("vhkeys.check", (ok and "1" or "0") .. "\t" .. what .. "\t" .. tostring(detail or ""))
end

vh.on("vhkeys.start", function()
  local id, with = vh.input_claim({0x76}, "lua: spawn a car")
  report("B26 lua: vh.input_claim of F7 names ViceHookTest's claim of it", id ~= nil and with:find("ViceHookTest", 1, true) ~= nil,
    tostring(id) .. ": " .. tostring(with))
  local list = vh.input_claims()
  report("B26 lua: vh.input_claims lists both claims of F7",
    list:find("F7: lua: spawn a car (ViceHookTest key checks)", 1, true) ~= nil and list:find("F7: test: spawn a car (ViceHookTest", 1, true) ~= nil,
    list:sub(1, 300))
  vh.emit("vhkeys.ready", "")
end)
