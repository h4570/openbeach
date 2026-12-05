local saw_marker = false
local frames = 0

local function check_gender(guest)
  assert(guest.gender == "m" or guest.gender == "f")
end

local function check_position(object)
  assert(math.type(object.id) == "integer")
  assert(math.type(object.x) == "integer" and math.type(object.y) == "integer")
end

function on_frame()
  local resort = obl.game.resort()
  if not resort then
    return
  end
  assert(resort.gender_counts.male + resort.gender_counts.female == resort.guests)
  for _, key in ipairs(resort.shortage_beers) do
    assert(type(key) == "string")
  end
  for _, entry in ipairs(obl.game.buildings()) do
    local building = obl.game.building(entry.id)
    assert(building.kind == "building" and entry.kind == building.kind)
    assert(obl.game.guest(entry.id) == nil)
    assert(math.type(building.repair_interval) == "integer")
    if entry.key then assert(building.key == entry.key) end
    local wx, wy, wz = obl.camera.tile_to_world(entry.x, entry.y)
    assert(type(wx) == "number" and type(wy) == "number" and type(wz) == "number")
    if building.swimming_area ~= nil then
      assert(math.type(building.swimming_area) == "integer" and type(building.beach_open) == "boolean")
    end
    if building.beer_key then
      assert(type(building.beer_key) == "string")
      assert(type(building.beer_strength) == "number" and type(building.beer_price) == "number")
    end
  end
  for _, guest in ipairs(obl.game.guests({ limit = 20 })) do
    check_gender(guest)
    assert(type(guest.key) == "string" and guest.type == nil)
    local same = obl.game.guest(guest.id)
    check_gender(same)
    assert(same.key == guest.key)
    assert(obl.game.building(guest.id) == nil)
  end
  for _, shark in ipairs(obl.game.sharks()) do
    check_position(shark)
    local area = shark.area
    assert(math.type(area.left) == "integer" and math.type(area.top) == "integer")
    assert(math.type(area.right) == "integer" and math.type(area.bottom) == "integer")
    assert(area.left <= area.right and area.top <= area.bottom)
  end
  for _, litter in ipairs(obl.game.litter({ limit = 20 })) do
    check_position(litter)
  end
  for _, scenery in ipairs(obl.game.scenery({ limit = 500 })) do
    check_position(scenery)
    assert(type(scenery.key) == "string")
    assert(type(scenery.vandalised) == "boolean" and type(scenery.full) == "boolean")
    if scenery.key == "l0_wind_marker" and scenery.x == 60 and scenery.y == 52 then
      saw_marker = true
    end
  end
  frames = frames + 1
  if frames == 60 then
    assert(saw_marker)
    obl.log("checked presentation queries through frame 60")
  end
end
