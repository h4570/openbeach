-- UTF-8 bytes of the texts the mod's text patch supplies; the JSON keeps the letters.
local expected_name = "Jos\195\169 M\195\188ller"
local expected_thought = "Sch\195\182ne Gr\195\188\195\159e von der K\195\188ste"
local name_checked = false
local thought_checked = false
local name_logged = false
local thought_logged = false

function on_frame()
  if not obl.game.in_world() then return end

  for _, listed in ipairs(obl.game.guests({ limit = 20 })) do
    if not name_checked then
      assert(type(listed.name) == "string" and listed.name == expected_name)
      name_checked = true
    end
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
      if thought.key:match("^GUEST_THOUGHT_THIS_IS_CRAP") then
        assert(thought.text == expected_thought)
        thought_checked = true
      end
    end
  end

  if name_checked and not name_logged then
    name_logged = true
    obl.log("checked guest names")
  end
  if thought_checked and not thought_logged then
    thought_logged = true
    obl.log("checked guest thoughts")
  end
end
