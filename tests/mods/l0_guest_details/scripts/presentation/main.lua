local checked = false
function on_frame()
  if checked or not obl.game.in_world() then return end

  local guests = obl.game.guests({ limit = 20 })
  for _, listed in ipairs(guests) do
    assert(type(listed.name) == "string" and listed.name == "Milo Tide")
    assert(type(listed.thoughts) == "table")

    local guest = obl.game.guest(listed.id)
    assert(guest and guest.name == listed.name)
    assert(type(guest.thoughts) == "table")
    if guest.leave_reason ~= nil then
      assert(guest.leave_reason == "holiday_over" or guest.leave_reason == "unhappy" or guest.leave_reason == "no_bed" or
          guest.leave_reason == "safety" or guest.leave_reason == "other")
    end

    for _, thought in ipairs(guest.thoughts) do
      assert(type(thought.key) == "string" and #thought.key > 0)
      assert(type(thought.text) == "string" and #thought.text > 0)
    end

    obl.log("checked guest names and thoughts")
    checked = true
    return
  end
end
