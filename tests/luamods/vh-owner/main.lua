-- ViceHookTest's "entowner" part (tests/vhtest.cpp) spawns a car, tags it as its own and sends it here as
-- "vhowner.check" {a, b} (the handle's two cells as 0x hex). The mod reads the tag, tags the car as its own in turn,
-- and answers "vhowner.result" with what it read, what vh.entities_owned lists and whether its own tag took.
vh.on("vhowner.check", function(_, p)
  local b = vh.buffer(16)
  b:set_i64(0, tonumber(p.a)) b:set_i64(8, tonumber(p.b))
  local car = b:entity(0)
  local read = vh.entity_owner(car)
  local listed = #vh.entities_owned("ViceHookTest")
  local took = vh.entity_owner(car, "lua: vh-owner")
  vh.emit("vhowner.result", {read = tostring(read), listed = listed, took = took})
end)
