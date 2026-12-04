function on_input(event)
  if event.kind == "text" and event.phase == "confirm" and event.name == "name" then
    local building = obl.game.selected()
    if building and building.kind == "building" then
      obl.command("mod-action", {mod = "l0_building_look", action = "rename", object = building.id, value = 0, text = event.text})
    end
  end
end
