-- The test mod of tests/l0_mod_script_world_state.txt (docs/modding/reference/scripting.md): it reads finances, resort, every building,
-- the guests (a page and one by id), the staff and a shared mod variable every frame. A missing field is an error, which switches the
-- mod off; reading must not change the world, so a replay with this mod keeps its world hashes.
local frames = 0

local function need(t, name, kind)
  if type(t) ~= "table" or type(t[name]) ~= kind then
    error("missing " .. name .. " (" .. kind .. ")")
  end
  return t[name]
end

function on_frame(dt)
  local fin = obl.game.finances()
  if not fin then
    return
  end
  frames = frames + 1
  need(fin, "money", "number")
  need(need(fin, "today", "table"), "income", "number")
  need(need(fin.today, "income_by", "table"), "retail", "number")
  need(need(fin.today, "costs_by", "table"), "wages", "number")
  need(need(fin, "yesterday", "table"), "profit", "number")
  need(fin, "average_profit", "number")

  local resort = obl.game.resort()
  need(resort, "rating", "number")
  need(need(resort, "opinions", "table"), "cleanliness", "number")
  need(need(resort, "unhappy_leavers", "table"), "today", "number")
  need(resort, "litter", "number")
  need(resort, "disasters", "table")
  need(resort, "objectives", "table")

  local buildings = obl.game.buildings()
  for _, b in ipairs(buildings) do
    local info = obl.game.building(b.id)
    need(info, "open", "boolean")
    need(info, "construction", "number")
    need(info, "repair_state", "number")
    need(info, "broken", "boolean")
    need(info, "queue", "number")
    need(info, "guests_inside", "number")
    need(info, "prices", "table")
    need(info, "income_today", "number")
    need(info, "power", "number")
    need(info, "staff", "table")
  end
  local missing = obl.game.building(999999)
  if missing ~= nil then
    error("a building that does not exist must be nil")
  end

  local guests = obl.game.guests({ limit = 20 })
  for _, g in ipairs(guests) do
    need(g, "happiness", "number")
    need(g, "opinions", "table")
    need(g, "ill", "boolean")
    need(g, "leaving", "boolean")
    local again = obl.game.guest(g.id)
    need(again, "type", "string")
  end
  obl.game.guests({ ill = true })

  local staff = obl.game.staff()
  for _, s in ipairs(staff) do
    need(s, "profession", "string")
    need(s, "home", "number")
    need(s, "wage", "number")
    need(s, "shift_start", "number")
  end

  local tax = obl.game.mod_var("l0_world_vars_a", "tax_rate")
  if frames % 100 == 1 then
    obl.log(string.format("world frame %d: rating %d buildings %d guests %d staff %d tax_rate %s", frames, resort.rating,
      #buildings, #guests, #staff, tostring(tax)))
  end
end
