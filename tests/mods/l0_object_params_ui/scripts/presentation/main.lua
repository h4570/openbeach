-- The UI side of tests/l0_mod_object_params.txt: a control that edits the booth's "mode" through set-object-param and shows the value it
-- reads back with obl.game.object_param. The second command names a script-only parameter, which the executor refuses.
local MOD = "l0_object_params"
local sent = false
local reported = false

function on_frame(dt)
  if not obl.game.in_world() then
    return
  end
  local booth
  for _, building in ipairs(obl.game.buildings()) do
    if building.key:lower() == "param_booth" then
      booth = building.id
    end
  end
  if not booth then
    return
  end
  local mode = obl.game.object_param(booth, MOD, "mode")
  if mode == nil then
    error("the booth's mode parameter must be declared")
  end
  if obl.game.object_param(booth, MOD, "no_such_key") ~= nil then
    error("an undeclared parameter must read nil")
  end
  if not sent then
    obl.command("set-object-param", { object = booth, mod = MOD, key = "mode", value = 2 })
    obl.command("set-object-param", { object = booth, mod = MOD, key = "rounds", value = 7 })
    sent = true
  elseif mode == 2 and not reported then
    reported = true
    obl.log("object param mode is now " .. mode)
  end
end
