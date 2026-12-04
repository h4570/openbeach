local function values()
  local marker = obl.game_store.get("marker")
  if marker == nil then return "store empty" end
  return "marker=" .. tostring(marker) .. " count=" .. tostring(obl.game_store.get("count")) ..
      " flag=" .. tostring(obl.game_store.get("flag"))
end

function on_start()
  obl.log("start: " .. values())
end

function on_setting(id, value)
  if id == "write" and value then
    obl.game_store.set("marker", "beach")
    obl.game_store.set("count", 7)
    obl.game_store.set("flag", true)
    obl.game_store.set("ratio", 0.25)
    obl.game_store.set("ratio", nil)
    obl.log("wrote: " .. values())
  elseif id == "report" then
    obl.log("report " .. value .. ": " .. values())
  end
end
