#pragma once

#include "game/mods/script_runtime.h"

#include <string>

// The world queries of presentation scripts (obl.game.finances, resort, building, guests, guest, staff, mod_var;
// docs/modding/reference/scripting.md). Each reads the game's records field by field after the tick and never calls into an object,
// so no counter, random number or message moves and a mod that reads cannot change the simulation. Nil data when there is no world.
namespace obl::mods {

ScriptData QueryFinances();
ScriptData QueryResort();
ScriptData QueryBuilding(uint32_t id);
ScriptData QueryGuests(const GuestQuery& query);
ScriptData QueryGuest(uint32_t id);
ScriptData QueryStaff();
ScriptData QuerySharks();
ScriptData QueryLitter(const QueryPage& page);
ScriptData QueryScenery(const QueryPage& page);
ScriptData QueryModVar(const std::string& mod, const std::string& name);

} // namespace obl::mods
