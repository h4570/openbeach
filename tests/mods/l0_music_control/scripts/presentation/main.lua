local reported = false

function on_frame()
  if reported or not obl.game.in_world() then return end

  local tracks = obl.music.tracks()
  if #tracks < 2 then return end

  local day, night = 0, 0
  for _, track in ipairs(tracks) do
    assert(type(track.name) == "string" and #track.name > 0)
    if track.mode == "day" then day = day + 1
    elseif track.mode == "night" then night = night + 1
    else error("unexpected track mode " .. tostring(track.mode)) end
  end
  assert(day > 0 and night > 0)

  obl.music.play(tracks[1].name)
  obl.music.next()
  obl.music.previous()
  obl.music.set_mode("day")
  local current = obl.music.current()
  assert(current == nil or current.mode == "day")
  obl.music.set_mode("night")
  current = obl.music.current()
  assert(current == nil or current.mode == "night")
  obl.music.set_mode("auto")
  current = obl.music.current()
  assert(current == nil or current.mode == "auto")

  obl.log("tracks=" .. #tracks .. " day=" .. day .. " night=" .. night)
  obl.log("playlist requests completed")
  reported = true
end
