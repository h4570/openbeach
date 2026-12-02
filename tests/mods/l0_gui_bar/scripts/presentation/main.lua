-- Centres the bottom bar at 1280x720, hides it and slides it away, clicking where it is and where it was.
local function wait(frames)
  for _ = 1, frames do coroutine.yield() end
end

local function click(x, y)
  -- A button enters its hovered state on a mouse move before it accepts a press.
  obl.input.move(x, y)
  wait(3)
  obl.input.click(x, y)
  wait(5)
end

local function close_front()
  assert(obl.gui.close("BuildPanel"))
  while obl.gui.front_dialog() do wait(1) end
end

local function run()
  while true do
    local width, height = obl.screen.size()
    local bar = obl.gui.bar_bounds()
    if width == 1280 and height == 720 and bar then break end
    wait(1)
  end
  wait(5)
  local y = 720 - 31
  local bar = obl.gui.bar_bounds()
  assert(bar.name == "MainItem" and bar.x == 0 and bar.y == 632 and bar.w == 800 and bar.h == 88 and bar.visible)
  local left = (1280 - bar.w) // 2
  assert(obl.gui.set_bar_offset(left, 0))
  bar = obl.gui.bar_bounds()
  assert(bar.x == 240 and bar.y == 632 and bar.w == 800 and bar.visible)
  local x = left + 58 -- the middle of the build list button
  assert(obl.gui.nearest_control(58, y, 0) == nil)
  assert(obl.gui.nearest_control(x, y, 0).name == "MainItem.Button.BuildList")
  click(58, y)
  assert(obl.gui.front_dialog() == nil)
  click(x, y)
  assert(obl.gui.front_dialog().name == "BuildPanel")
  close_front()
  obl.log("centred bar answers at its new place")

  -- Bring the free tile (60, 52) under the build list button.
  local tx, ty = obl.camera.tile_to_screen(60, 52)
  obl.camera.pan(tx - x, ty - y)
  wait(5)
  tx, ty = obl.camera.tile_to_screen(60, 52)
  assert(math.abs(tx - x) <= 1 and math.abs(ty - y) <= 1)

  -- Shown, the bar takes the click of the build tool.
  assert(obl.gui.place("scenery", "L0_WIND_MARKER"))
  wait(3)
  click(x, y)
  assert(obl.gui.front_dialog().name == "BuildPanel")
  obl.gui.cancel()
  close_front()

  -- Hidden, the same click builds on the map.
  assert(obl.gui.set_bar_visible(false))
  assert(not obl.gui.bar_bounds().visible)
  assert(obl.gui.nearest_control(x, y, 2000) == nil)
  assert(obl.gui.place("scenery", "L0_WIND_MARKER"))
  wait(3)
  click(x, y)
  assert(obl.gui.front_dialog() == nil)
  obl.gui.cancel()
  obl.log("hidden bar let the click through")

  -- Slid below the screen it is out of the way too, and an offset of nothing brings it home.
  assert(obl.gui.set_bar_visible(true))
  assert(obl.gui.set_bar_offset(left, 88))
  assert(obl.gui.bar_bounds().y == 720)
  assert(obl.gui.nearest_control(x, 719, 0) == nil)
  click(x, y)
  assert(obl.gui.front_dialog() == nil)
  assert(obl.gui.set_bar_offset(left, 20))
  click(x, y + 20)
  assert(obl.gui.front_dialog().name == "BuildPanel")
  close_front()
  assert(obl.gui.set_bar_offset(0, 0))
  assert(obl.gui.nearest_control(58, y, 0).name == "MainItem.Button.BuildList")
  click(58, y)
  assert(obl.gui.front_dialog().name == "BuildPanel")
  close_front()
  assert(obl.gui.set_bar_offset(left, 0))
  obl.input.move()
  obl.log("bar moved and returned")
end

local script = coroutine.create(run)

function on_frame()
  if coroutine.status(script) == "dead" then return end
  local ok, why = coroutine.resume(script)
  if not ok then error(why, 0) end
end
