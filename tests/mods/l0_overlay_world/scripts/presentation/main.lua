-- The test mod of tests/l0_mod_script_overlay_world.txt (docs/modding/reference/scripting.md): it centres the camera on the kiosk (at the
-- zoomed-out level on a tile of open land, where no building is in view), fills that tile and labels the kiosk in the world layer, and
-- logs what the camera calls answer.
local centred_at = nil -- the zoom and width the camera was centred for
local last = ""

local function kiosk()
  for _, b in ipairs(obl.game.buildings()) do
    if b.key == "kiosk" then
      return b
    end
  end
end

function on_frame(dt)
  if not obl.game.in_world() then
    return
  end
  local b = kiosk()
  if not b then
    return
  end
  local zoom = obl.camera.zoom()
  local sw, sh = obl.screen.size()
  local tile_x, tile_y = b.x, b.y
  if zoom < 1 then
    tile_x, tile_y = 90, 90
  end
  local tx, ty = obl.camera.tile_to_screen(tile_x, tile_y)

  local key = zoom .. "x" .. sw
  if centred_at ~= key then
    centred_at = key
    local cx, cy = obl.camera.position()
    obl.camera.set_position(cx + (tx - sw // 2) // zoom, cy + (ty - sh // 2) // zoom)
    return
  end

  -- Under the GUI: the tile, the label above the kiosk, and a bar over the whole bottom edge (the HUD bar is drawn over it).
  obl.overlay.layer("world")
  obl.overlay.tile(tile_x, tile_y, 0xFFFF00FF)
  local ox, oy = obl.camera.object_to_screen(b.id)
  if ox then
    local w, h = obl.overlay.measure(b.key, "guifont8b")
    obl.overlay.rect(ox - w // 2 - 2, oy - 60, w + 4, h + 4, 0xFF000000)
    obl.overlay.text(ox - w // 2, oy - 58, b.key, "guifont8b", 0xFFFFFF00)
  end
  obl.overlay.rect(0, sh - 120, sw, 120, 0xFF00FF00)
  -- Over everything.
  obl.overlay.layer("screen")
  obl.overlay.rect(0, 0, 10, 10, 0xFFFF0000)

  local rx, ry = obl.camera.screen_to_tile(tx, ty)
  local line = string.format("zoom %s tile %d,%d at %s,%s object %s,%s back %s,%s far %s",
    tostring(zoom), tile_x, tile_y, tostring(tx), tostring(ty), tostring(ox), tostring(oy), tostring(rx), tostring(ry),
    tostring(obl.camera.tile_to_screen(-1, 0)))
  if line ~= last then
    obl.log(line)
    last = line
  end
end
