local reported = false

function on_frame()
  if reported or not obl.game.in_world() then return end
  reported = true

  obl.sound.play("beep")
  local ok, err = pcall(obl.sound.play, "no such sound")
  assert(not ok and string.find(err, "no sound named", 1, true))
  obl.log("played beep and refused an unrecognized sound")
end
