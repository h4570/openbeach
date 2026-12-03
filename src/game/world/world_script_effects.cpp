// The functions of mod world scripts (world_script_effects.h) over the game state.
#include "game/world/world_script_effects.h"

#include "core/ascii_case.h"
#include "game/feedback/feedback_manager.h"
#include "game/game/game_accessors.h"
#include "game/game/rng.h"
#include "game/map/grid_state.h"
#include "game/map/path_tiles.h"
#include "game/objects/building_methods.h"
#include "game/objects/mod_script_functions.h"
#include "game/objects/object_building.h"
#include "game/objects/object_guest.h"
#include "game/objects/object_registry_api.h"
#include "game/objects/script_text.h"
#include "game/objects/script_value_convert.h"
#include "game/tables/world_params_leaves.h"
#include "game/tables/world_params_tables.h"
#include "game/ui/text_table.h"
#include "game/world/object_params.h"
#include "game/world/world_effects.h"
#include "game/world/world_script_api.h"
#include "game/world/world_state.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <iterator>
#include <string>
#include <vector>

namespace obl::world_script_effects {
namespace {

namespace api = world_script_parse;
using object::Base;
using script::ScriptValue;
using world::World;

constexpr int32_t kTypeText = 1, kTypeInt = 2;

double Number(const ScriptValue& value)
{
    return script_value::ToFloat(value.type, static_cast<uint32_t>(value.bits));
}

const char* Text(const ScriptValue& value)
{
    return value.type == kTypeText ? script::text::Of(value.bits) : nullptr;
}

// A register a script did not set: the integer zero every run starts with. (A written `0` is a number, so it counts as given.)
bool Given(const ScriptValue& value)
{
    return value.type != kTypeInt || value.bits != 0;
}

ScriptValue Int(int32_t value)
{
    return {kTypeInt, value};
}

// A guest type key as the catalog spells it, or "" when the register is not a text naming a guest type.
std::string GuestTypeKey(const ScriptValue& value)
{
    const char* key = Text(value);
    if (!key) return {};
    for (const auto& row : game::GetWorldParams()->m_guests)
        if (ascii::EqualsNoCase(row.m_key, key)) return row.m_key;
    return {};
}

bool IsType(const Base& guest, const std::string& type)
{
    const auto* definition = static_cast<const object::Guest&>(guest).m_definition;
    return type.empty() || (definition && ascii::EqualsNoCase(definition->m_key, type));
}

// The tile an x and a y register name; the error text when it lies off the map.
std::string ReadTile(const ScriptValue& x, const ScriptValue& y, const char* nameX, const char* nameY, int& tx, int& ty)
{
    const map::Grid& grid = *game::GetGrid();
    const double px = Number(x), py = Number(y);
    if (!std::isfinite(px) || px < 0 || px >= static_cast<double>(grid.m_width))
        return std::string(nameX) + " must be a tile column of the map";
    if (!std::isfinite(py) || py < 0 || py >= static_cast<double>(grid.m_height))
        return std::string(nameY) + " must be a tile row of the map";
    tx = static_cast<int>(px);
    ty = static_cast<int>(py);
    return {};
}

bool InRadius(const Base& object, int tx, int ty, int radius)
{
    const grid_math::TileXY tile = game::GetGrid()->WorldPointToTile(object.m_WorldXYZ[0], object.m_WorldXYZ[1]);
    const double dx = static_cast<double>(tile.x) - tx, dy = static_cast<double>(tile.y) - ty;
    return dx * dx + dy * dy <= static_cast<double>(radius) * radius;
}

bool InWater(const Base& object)
{
    const map::Grid& grid = *game::GetGrid();
    const grid_math::TileXY tile = game::GetGrid()->WorldPointToTile(object.m_WorldXYZ[0], object.m_WorldXYZ[1]);
    if (static_cast<uint32_t>(tile.x) >= static_cast<uint32_t>(grid.m_width) ||
            static_cast<uint32_t>(tile.y) >= static_cast<uint32_t>(grid.m_height))
        return false;
    return obl::path::IsSeaTile(game::GetGrid()->Cell(tile.x, tile.y).m_flags);
}

std::string SelectGuests(Registers& r, bool around, bool inWater = false)
{
    GuestSelection selection;
    selection.around = around;
    selection.inWater = inWater;
    const int typeArg = around ? 3 : 0;
    if (around) {
        if (std::string error = ReadTile(r.arg[0], r.arg[1], "Arg1", "Arg2", selection.x, selection.y); !error.empty()) return error;
        if (std::string error = mod_script::CheckRadius(Number(r.arg[2])); !error.empty()) return "Arg3: " + error;
        selection.radius = static_cast<int>(Number(r.arg[2]));
    }
    if (Given(r.arg[typeArg])) {
        selection.type = GuestTypeKey(r.arg[typeArg]);
        if (selection.type.empty()) return std::string("Arg") + std::to_string(typeArg + 1) + " must be the key of a guest type";
    }
    r.guests = std::move(selection);
    return {};
}

// Applies `change` to each selected guest; counts the ones it returns true for.
template<class Change> int32_t ForSelectedGuests(const GuestSelection& selection, Change&& change)
{
    int32_t changed = 0;
    for (Base* object : game::GetObjectManager()->m_guests) {
        if (!IsType(*object, selection.type)) continue;
        if (selection.inWater && !InWater(*object)) continue;
        if (selection.around && !InRadius(*object, selection.x, selection.y, selection.radius)) continue;
        if (change(*static_cast<object::Guest*>(object))) ++changed;
    }
    return changed;
}

std::string ChangeGuests(Registers& r, bool desire)
{
    int number = -1;
    if (desire) {
        number = mod_script::DesireNumber(Text(r.arg[0]));
        if (number < 0) return std::string("Arg1 ") + mod_script::kDesireKeyError;
    }
    const double delta = Number(r.arg[desire ? 1 : 0]);
    if (std::string error = mod_script::CheckUnitDelta(delta); !error.empty()) return std::string(desire ? "Arg2: " : "Arg1: ") + error;
    r.result = Int(ForSelectedGuests(r.guests, [&](object::Guest& guest) {
        float* field = desire ? mod_script::DesireField(guest, number) : &guest.m_happiness;
        if (!field) return false;
        *field = mod_script::AddClamped(*field, static_cast<float>(delta));
        return true;
    }));
    return {};
}

Base* ObjectOf(const ScriptValue& value)
{
    const double id = Number(value);
    if (!std::isfinite(id) || id < 0 || id > 2147483647.0) return nullptr;
    return object::object_manager::ObjectById(game::GetObjectManager(), static_cast<uint32_t>(id));
}

std::string ChangeGuestsOpinion(Registers& r)
{
    const int opinion = mod_script::OpinionNumber(Text(r.arg[0]));
    if (opinion < 0) return std::string("Arg1 ") + mod_script::kOpinionKeyError;
    const double delta = Number(r.arg[1]);
    if (std::string error = mod_script::CheckUnitDelta(delta); !error.empty()) return "Arg2: " + error;
    r.result = Int(ForSelectedGuests(r.guests, [&](object::Guest& guest) {
        guest.m_opinion[opinion] = mod_script::AddClamped(guest.m_opinion[opinion], static_cast<float>(delta));
        return true;
    }));
    return {};
}

std::string MakeGuestsIll(Registers& r)
{
    r.result = Int(ForSelectedGuests(r.guests, [](object::Guest& guest) {
        if (guest.m_imIll != 0 || guest.m_waitingForDeath != 0) return false;
        guest.m_foodIll = 1.0f;
        guest.m_imIll = 1;
        return true;
    }));
    return {};
}

std::string ReadGuest(Registers& r, bool readOpinion)
{
    const Base* target = ObjectOf(r.arg[0]);
    if (!target || target->m_type != object::ObjectType::Guest) return "Arg1 is not a guest";
    const auto& guest = static_cast<const object::Guest&>(*target);
    float value = guest.m_happiness;
    if (readOpinion) {
        const int opinion = mod_script::OpinionNumber(Text(r.arg[1]));
        if (opinion < 0) return std::string("Arg2 ") + mod_script::kOpinionKeyError;
        value = guest.m_opinion[opinion];
    }
    r.result = {3, std::bit_cast<int32_t>(value)};
    return {};
}

std::string GetObjectParam(Registers& r)
{
    const Base* target = ObjectOf(r.arg[0]);
    if (!target) return "Arg1 is not an object";
    const char* mod = Text(r.arg[1]);
    if (!mod || !*mod) return "Arg2 must be the id of the mod that declares the parameter";
    const char* key = Text(r.arg[2]);
    if (!key || !*key) return "Arg3 must be the key of the parameter";
    const auto value = object_params::Get(*target, mod, key);
    if (!value) return std::string("the mod \"") + mod + "\" declares no parameter \"" + key + "\" for that object";
    r.result = Int(*value);
    return {};
}

std::string BreakBuilding(Registers& r)
{
    Base* object = ObjectOf(r.arg[0]);
    if (!object || object->m_type != object::ObjectType::Building) return "Arg1 is not a building";
    r.result = Int(object::BuildingBreakDown(static_cast<object::Building*>(object)) ? 1 : 0);
    return {};
}

std::string DamageBuildings(Registers& r)
{
    int tx = 0, ty = 0;
    if (std::string error = ReadTile(r.arg[0], r.arg[1], "Arg1", "Arg2", tx, ty); !error.empty()) return error;
    if (std::string error = mod_script::CheckRadius(Number(r.arg[2])); !error.empty()) return "Arg3: " + error;
    const double chance = Number(r.arg[3]);
    if (std::string error = CheckChance(chance); !error.empty()) return "Arg4: " + error;
    const int radius = static_cast<int>(Number(r.arg[2]));
    // In the order of the ids, so the draws fall on the same buildings after a save was loaded (the list's own order depends on how it was built).
    std::vector<Base*> buildings;
    for (Base* object : game::GetObjectManager()->m_buildings)
        if (InRadius(*object, tx, ty, radius)) buildings.push_back(object);
    std::sort(buildings.begin(), buildings.end(), [](const Base* a, const Base* b) { return a->m_id < b->m_id; });
    int32_t broken = 0;
    for (Base* object : buildings) {
        const bool hit = static_cast<double>(game::Rand() % 10000) < chance * 10000.0;
        if (hit && object::BuildingBreakDown(static_cast<object::Building*>(object))) ++broken;
    }
    r.result = Int(broken);
    return {};
}

// A key of the text table that names something the player reads; the error text otherwise.
std::string CheckTextKey(const ScriptValue& value)
{
    const char* key = Text(value);
    if (!key || !*key) return "must be a text key";
    for (const char* c = key; *c; ++c) {
        const bool ok = (*c >= 'A' && *c <= 'Z') || (*c >= 'a' && *c <= 'z') || (*c >= '0' && *c <= '9') || *c == '_';
        if (!ok) return std::string("\"") + key + "\" is not a text key (letters, digits and _ only)";
    }
    const Char16* text = ui::text_table::Lookup(key);
    if (!text || !*text) return std::string("the text key \"") + key + "\" has no text";
    return {};
}

bool IsFinanceVar(const std::string& name)
{
    return name.rfind("fin.", 0) == 0;
}

int32_t SaturatedAdd(int32_t a, int64_t b)
{
    return static_cast<int32_t>(std::clamp<int64_t>(a + b, 0, INT32_MAX));
}

// Books the amount on the line of the label for today, in the mod script's own named variables (so they are saved when used and not otherwise).
std::string BookLine(World& world, world_script::ModWorldScript& mod, bool income, const char* label, double amount)
{
    auto& vars = mod.namedVars;
    const auto day = vars.find(kFinanceDayVar);
    if (day == vars.end() || day->second != world.m_gameDay) {
        for (auto it = vars.begin(); it != vars.end();) it = IsFinanceVar(it->first) ? vars.erase(it) : std::next(it);
        vars[kFinanceDayVar] = world.m_gameDay;
    }
    const std::string name = std::string(income ? kFinanceIncomePrefix : kFinanceCostPrefix) + label;
    if (vars.find(name) == vars.end()) {
        // Income and cost of one label are two entries but one line.
        int lines = 0;
        for (const auto& [key, value] : vars) lines += IsFinanceVar(key) && key != kFinanceDayVar;
        const std::string other = std::string(income ? kFinanceCostPrefix : kFinanceIncomePrefix) + label;
        if (vars.find(other) != vars.end()) --lines;
        if (lines >= kMaxFinanceLines) return "the limit of " + std::to_string(kMaxFinanceLines) + " money lines a day is reached";
    }
    vars[name] = SaturatedAdd(vars[name], std::llround(amount * 100.0));
    return {};
}

// Income goes to the cash and to the day's income (as attractions); a cost to the cash and the day's costs, like the object functions. The label
// names the line in the day's books of the script's mod.
std::string Pay(World& world, world_script::ModWorldScript& mod, Registers& r, bool income)
{
    const double amount = Number(r.arg[0]);
    if (std::string error = mod_script::CheckMoney(amount); !error.empty()) return "Arg1: " + error;
    if (std::string error = CheckTextKey(r.arg[1]); !error.empty()) return "Arg2 " + error;
    if (std::string error = BookLine(world, mod, income, Text(r.arg[1]), amount); !error.empty()) return error;
    const float money = static_cast<float>(amount);
    if (income) {
        world.m_player->m_cash += money;
        world.m_incomeToday += money;
        world.m_attractIncomeToday += money;
    } else {
        world.m_player->m_cash -= money;
        world.m_costsToday += money;
    }
    return {};
}

std::string Notify(World& world, Registers& r)
{
    if (std::string error = CheckTextKey(r.arg[0]); !error.empty()) return "Arg1 " + error;
    int32_t objectId = -2; // no object: the message list does not jump anywhere
    if (Given(r.arg[1])) {
        const Base* object = ObjectOf(r.arg[1]);
        if (!object) return "Arg2 is not an object";
        objectId = static_cast<int32_t>(object->m_id);
    }
    feedback::Feedback(world.m_feedbackManager).AddKey(Text(r.arg[0]), objectId, 1);
    return {};
}

// The point guests step off the bus or the ferry: the unload point of the grid's boat route (the bus drives the same route when the map has no wharf).
const float* ArrivalPoint()
{
    const map::BoatRoute& route = game::GetGrid()->m_boat;
    if (route.m_numPoints <= 0 || route.m_unloadPointIndex < 0 || route.m_unloadPointIndex >= route.m_numPoints) return nullptr;
    return &route.m_points[static_cast<size_t>(route.m_unloadPointIndex)].x;
}

std::string Create(Registers& r)
{
    const std::string key = GuestTypeKey(r.arg[0]);
    if (key.empty()) return "Arg1 must be the key of a guest type with script or extend_script";
    float point[3] = {};
    if (!Given(r.arg[1]) && !Given(r.arg[2])) {
        const float* arrival = ArrivalPoint();
        if (!arrival) return "the map has no arrival point (give the tile in Arg2 and Arg3)";
        for (int i = 0; i < 3; ++i) point[i] = arrival[i];
    } else {
        int tx = 0, ty = 0;
        if (std::string error = ReadTile(r.arg[1], r.arg[2], "Arg2", "Arg3", tx, ty); !error.empty()) return error;
        const grid_math::WorldPoint centre = game::GetGrid()->TileToWorldPoint(static_cast<uint32_t>(tx), static_cast<uint32_t>(ty), 1);
        point[0] = centre.x;
        point[1] = centre.y;
        point[2] = centre.z;
    }
    int32_t id = -1;
    if (std::string error = mod_script::CreateModGuest(key.c_str(), point, id); !error.empty()) return error;
    r.result = Int(id);
    return {};
}

std::string Count(World& world, Registers& r)
{
    std::string type;
    if (Given(r.arg[0])) {
        type = GuestTypeKey(r.arg[0]);
        if (type.empty()) return "Arg1 must be the key of a guest type";
    }
    if (type.empty()) {
        r.result = Int(world.m_numGuests);
        return {};
    }
    GuestSelection ofType;
    ofType.type = type;
    r.result = Int(ForSelectedGuests(ofType, [](object::Guest&) { return true; }));
    return {};
}

std::string PlayAtTile(Registers& r)
{
    int tx = 0, ty = 0;
    if (std::string error = ReadTile(r.arg[1], r.arg[2], "Arg2", "Arg3", tx, ty); !error.empty()) return error;
    return world_effects::StartAtTile(r.arg[0], tx, ty, r.arg[3], "Arg4");
}

std::string PlayOnObject(Registers& r)
{
    const Base* object = ObjectOf(r.arg[1]);
    if (!object) return "Arg2 is not an object";
    return world_effects::StartOnObject(r.arg[0], *object, r.arg[2], "Arg3");
}

} // namespace

std::string Call(World& world, world_script::ModWorldScript& mod, int id, Registers& registers)
{
    switch (id) {
    case api::kSelectGuests: return SelectGuests(registers, false);
    case api::kSelectGuestsAround: return SelectGuests(registers, true);
    case api::kChangeGuestsHappiness: return ChangeGuests(registers, false);
    case api::kChangeGuestsDesire: return ChangeGuests(registers, true);
    case api::kChangeGuestsOpinion: return ChangeGuestsOpinion(registers);
    case api::kGetGuestHappiness: return ReadGuest(registers, false);
    case api::kGetGuestOpinion: return ReadGuest(registers, true);
    case api::kGetObjectParam: return GetObjectParam(registers);
    case api::kMakeGuestsIll: return MakeGuestsIll(registers);
    case api::kBreakBuilding: return BreakBuilding(registers);
    case api::kDamageBuildings: return DamageBuildings(registers);
    case api::kPayMoney: return Pay(world, mod, registers, true);
    case api::kChargeMoney: return Pay(world, mod, registers, false);
    case api::kNotifyPlayer: return Notify(world, registers);
    case api::kCreateObject: return Create(registers);
    case api::kCountGuests: return Count(world, registers);
    case api::kSelectGuestsInWater: return SelectGuests(registers, false, true);
    case api::kPlayEffect: return PlayAtTile(registers);
    case api::kPlayEffectOn: return PlayOnObject(registers);
    case api::kTintScreen: return world_effects::StartScreen(false, registers.arg[0], registers.arg[1], registers.arg[2]);
    case api::kFlashScreen: return world_effects::StartScreen(true, registers.arg[0], registers.arg[1], registers.arg[2]);
    default: return "no such function";
    }
}

} // namespace obl::world_script_effects
