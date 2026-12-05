-- The dialog's presentation value: "ready" until the player clicks, then "clicked".
function on_start()
  obl.gui.set_value("Status-2", "ready")
end

function on_input(e)
  if e.kind == "mouse" and e.phase == "down" then
    obl.gui.set_value("Status-2", "clicked")
  end
end
