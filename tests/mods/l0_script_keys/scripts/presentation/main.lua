local awaiting
local direction

function on_input(event)
  if event.kind ~= "key" or event.phase ~= "down" then return end
  assert(event.key ~= "Space" and event.key ~= "Escape" and event.key ~= "P")
  if event.key == "F9" then
    assert(obl.gui.placement() == nil)
    assert(obl.gui.place("building", "LOO"))
    awaiting = "start"
  elseif event.key == "F10" then
    obl.input.key_down("Space")
    awaiting = "rotate"
  elseif event.key == "F11" then
    obl.input.key_press("Escape")
    awaiting = "cancel"
  elseif event.key == "F8" then
    obl.input.key_press("P")
  end
end

function on_frame()
  local preview = obl.gui.placement()
  if awaiting == "start" and preview then
    assert(preview.kind == "building" and preview.key == "loo")
    direction = assert(preview.direction)
    awaiting = nil
    print("placement started")
  elseif awaiting == "rotate" then
    assert(preview and preview.direction == (direction + 1) % 4)
    obl.input.key_up("Space")
    awaiting = nil
    print("preview rotated")
  elseif awaiting == "cancel" and preview == nil then
    awaiting = nil
    print("placement cancelled")
  end
end
