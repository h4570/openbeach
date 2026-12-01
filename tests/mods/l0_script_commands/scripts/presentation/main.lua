local key_down = false

function on_input(event)
  if event.kind ~= "key" or event.key ~= "F9" or not obl.game.in_world() then
    return
  end
  event:consume()
  if event.phase == "up" then
    key_down = false
    return
  end
  if key_down then
    return
  end
  key_down = true
  local kiosk, home
  for _, building in ipairs(obl.game.buildings()) do
    local key = building.key:lower()
    if key == "kiosk" then
      kiosk = building.id
    elseif key == "cleanershack" then
      home = building.id
    end
  end
  assert(kiosk and home, "the L0 management test needs the kiosk and cleaners' home")
  obl.command("call-repair", {building = kiosk})
  obl.command("hire-staff", {profession = "Cleaner", home = kiosk})
  obl.command("hire-staff", {profession = "Cleaner", home = home})
end
