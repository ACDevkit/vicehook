-- ViceHookTest's "shapes" part (tests/vhtest.cpp) starts this mod with a "vhshapes.start" event. Until "vhshapes.stop"
-- it draws, every frame along the bottom of the screen: a gradient from magenta to cyan, left to right, and an
-- orange rectangle much wider than its clip box, so orange shows only inside the box. A clip left open at the end of
-- the frame's function is ended by the host: the part's own drawing after it still shows.
local drawing = false
vh.on("vhshapes.start", function()
  drawing = true
  vh.emit("vhshapes.ready", "")
end)
vh.on("vhshapes.stop", function() drawing = false end)
vh.on_frame(function()
  if not drawing then return end
  vh.draw.gradient(0.05, 0.72, 0.35, 0.10, 0xFF00FFFF, 0x00FFFFFF, true)
  vh.draw.clip(0.55, 0.72, 0.20, 0.10)
  vh.draw.rect(0.45, 0.66, 0.50, 0.22, 0xFF8020FF)
end)
