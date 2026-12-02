-- Lays out a stretched MainItem at 800 wide on a 1280x720 screen, centres it, clicks its right-anchored button and restores it.
local function wait(frames)
  for _ = 1, frames do coroutine.yield() end
end

local function click(x, y)
  obl.input.move(x, y)
  wait(3)
  obl.input.click(x, y)
  wait(5)
end

local function close_objectives()
  assert(obl.gui.close("Objectives"))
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

  -- Stretched to 1280: the BR-anchored button sits at x = 1280 - 108 = 1172 (sprite hit box starts +1, +1).
  local bar = obl.gui.bar_bounds()
  assert(bar.name == "MainItem" and bar.x == 0 and bar.y == 632 and bar.w == 1272 and bar.h == 88 and bar.visible)
  local wide_btn = obl.gui.nearest_control(1222, 700, 0)
  assert(wide_btn and wide_btn.name == "mod_right_btn" and wide_btn.x == 1173 and wide_btn.y == 689 and wide_btn.w == 99 and wide_btn.h == 23)

  -- Hide one control and move another; the reload below builds both anew and must keep what the script did.
  local function named(x, y, name)
    local found = obl.gui.nearest_control(x, y, 0)
    return found and found.name == name and found
  end
  assert(named(380, 652, "mod_hide_btn"))
  local before = named(490, 652, "mod_move_btn")
  assert(before)
  assert(obl.gui.hide("mod_hide_btn"))
  assert(obl.gui.move("mod_move_btn", 100, 660))
  local moved = named(150, 672, "mod_move_btn")
  assert(moved and obl.gui.nearest_control(490, 652, 0) == nil)
  local moved_x, moved_y = moved.x, moved.y

  local function kept(offset)
    assert(obl.gui.nearest_control(380 + offset, 652, 0) == nil, "hidden control came back")
    local now = named(150 + offset, 672, "mod_move_btn")
    assert(now and now.x == moved_x + offset and now.y == moved_y, "moved control lost its position")
  end

  -- Lay out the bar at 800 wide and centre it at x = 240.
  assert(obl.gui.set_bar_width(800))
  bar = obl.gui.bar_bounds()
  assert(bar.x == 0 and bar.w == 800 and bar.h == 88 and bar.visible)
  local left = (1280 - bar.w) // 2
  assert(left == 240)
  assert(obl.gui.set_bar_offset(left, 0))
  bar = obl.gui.bar_bounds()
  assert(bar.x == 240 and bar.w == 800 and bar.visible)
  kept(240)

  -- The right-anchored button moved from x = 1173 to x = 240 + (800 - 108) + 1 = 933.
  assert(obl.gui.nearest_control(1222, 700, 0) == nil)
  local narrow_btn = obl.gui.nearest_control(982, 700, 0)
  assert(narrow_btn and narrow_btn.name == "mod_right_btn" and narrow_btn.x == 933 and narrow_btn.y == 689 and narrow_btn.w == 99 and narrow_btn.h == 23)

  click(1222, 700)
  assert(obl.gui.front_dialog() == nil)
  click(982, 700)
  assert(obl.gui.front_dialog() and obl.gui.front_dialog().name == "Objectives")
  close_objectives()
  obl.log("right-anchored button answered at centred 800px layout")

  -- Clearing width and offset restores the 1280px layout.
  assert(obl.gui.set_bar_width(0))
  assert(obl.gui.set_bar_offset(0, 0))
  bar = obl.gui.bar_bounds()
  assert(bar.x == 0 and bar.w == 1272 and bar.visible)
  kept(0)
  local restored_btn = obl.gui.nearest_control(1222, 700, 0)
  assert(restored_btn and restored_btn.name == "mod_right_btn" and restored_btn.x == 1173)
  click(1222, 700)
  assert(obl.gui.front_dialog() and obl.gui.front_dialog().name == "Objectives")
  close_objectives()
  obl.input.move()
  obl.log("bar width restored to screen width")
end

local script = coroutine.create(run)

function on_frame()
  if coroutine.status(script) == "dead" then return end
  local ok, why = coroutine.resume(script)
  if not ok then error(why, 0) end
end
