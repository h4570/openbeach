-- The dialog's presentation value: "Pick an hour" until the player clicks inside the dialog.
function on_start()
  obl.gui.set_value("status", "Pick an hour")
end

function on_input(e)
  if e.kind == "mouse" and e.phase == "down" then
    local dialog = obl.gui.front_dialog()
    if dialog and dialog.name == "PartyDialog" then
      obl.gui.set_value("status", "Booked")
    end
  end
end
