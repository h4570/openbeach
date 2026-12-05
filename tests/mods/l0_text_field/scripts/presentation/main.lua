-- The TextField edits the "name" presentation value; on Enter the field's own mod gets the text event.
function on_start()
  obl.gui.set_value("echo", "waiting")
end

function on_input(e)
  if e.kind == "text" and e.phase == "confirm" then
    local value = obl.gui.value(e.name)
    obl.gui.set_value("echo", e.name .. "=" .. e.text .. "/" .. tostring(value))
    e:consume()
  end
end

function on_input_observe(e)
  if e.kind == "text" and e.phase == "confirm" then
    local value = obl.gui.value(e.name)
    obl.gui.set_value("echo", e.name .. "=" .. e.text .. "/" .. tostring(value) .. "/" .. tostring(e.consumed_by))
  end
end
