local hud_checked = {}
local dialog_checked = {}
local moved = false
local click_x, click_y
local hover_frames = 0

function on_frame()
  if hover_frames > 0 then
    hover_frames = hover_frames - 1
    if hover_frames == 0 then obl.input.click(click_x, click_y) end
    return
  end

  local width, height = obl.screen.size()
  local size = width .. "x" .. height
  if size ~= "800x600" and size ~= "1280x720" then return end

  local dialog = obl.gui.front_dialog()
  if not dialog then
    if hud_checked[size] then return end
    local y = height - 31
    local button = obl.gui.nearest_control(12, y, 0)
    if not button or button.name ~= "MainItem.Button.BuildList" then return end
    assert(button.kind == "button" and button.x == 9 and button.y == y)
    assert(button.w == 99 and button.h == 23)
    assert(obl.gui.nearest_control(7, y, 1.99) == nil)
    assert(obl.gui.nearest_control(7, y, 2).name == button.name)
    obl.log("checked HUD at " .. size)
    hud_checked[size] = true
    return
  end

  if dialog.name ~= "BuildPanel" or dialog_checked[size] then return end
  local x, y = 210, 120
  if width == 1280 then
    if not moved then
      assert(obl.gui.move_dialog("BuildPanel", 60, 460))
      moved = true
      return
    end
    x, y = 60, 460
  end
  assert(dialog.x == x and dialog.y == y and dialog.w == 380 and dialog.h == 260)
  local button = assert(obl.gui.nearest_control(x + 290, y + 220, 0))
  assert(button.name == "BuildPanel.Button.ExitDialog" and button.kind == "button")
  assert(button.x == x + 261 and button.y == y + 211 and button.w == 99 and button.h == 23)
  if width == 800 then
    assert(obl.gui.nearest_control(12, height - 31, 0) == nil)
  else
    -- The front dialog covers the right half of the HUD button.
    assert(obl.gui.nearest_control(65, height - 31, 4) == nil)
    assert(obl.gui.nearest_control(65, height - 31, 5).name == "MainItem.Button.BuildList")
  end
  obl.log("checked dialog at " .. size)
  dialog_checked[size] = true
  click_x, click_y = button.x + button.w / 2, button.y + button.h / 2
  -- The button enters its hovered state on a mouse move before it accepts a press.
  obl.input.move(click_x, click_y)
  hover_frames = 2
end
