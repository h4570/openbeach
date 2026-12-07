-- The test mod of tests/l0_mod_pad_takeover.txt (docs/modding/reference/scripting.md): it takes over input.pad, so the stick no
-- longer moves the cursor, A no longer clicks and the D-pad no longer scrolls; the mod handles the Pad* keys and the pad axes
-- itself. PadB binds game.pause from a script (press-to-bind), and the left stick pans the camera, which shows the axis event
-- reached on_input with its normalised value.
function on_input(event)
  if event.kind == "key" and event.key == "PadA" then
    if event.phase == "down" then
      obl.log("pad A down")
    end
    event:consume()
  elseif event.kind == "key" and event.key == "PadB" and event.phase == "down" then
    local ok, why = obl.actions.bind("game.pause", event.key)
    obl.log("bind pause to " .. event.key .. ": ok=" .. tostring(ok) .. (ok and "" or (" " .. tostring(why))))
    event:consume()
  elseif event.kind == "pad" and event.axis == "PadLeftX" then
    obl.log(string.format("axis %s value %.2f", event.axis, event.value))
    obl.camera.pan(10, 0)
  end
end

function on_action(event)
  obl.log("action " .. event)
end
