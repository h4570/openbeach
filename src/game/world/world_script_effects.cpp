// The functions of mod world scripts (world_script_effects.h) over the game state.
#include "game/world/world_script_effects.h"

#include "core/ascii_case.h"
#include "core/log.h"
#include "core/mod_names.h"
#include "game/events/event_manager.h"
#include "game/ferry/ferry_state.h"
#include "game/weather/weather_state.h"
#include "game/feedback/feedback_manager.h"
#include "game/game/command_ranges.h"
#include "game/game/game_accessors.h"
#include "game/game/rng.h"
#include "game/map/grid_state.h"
#include "game/map/path_tiles.h"
#include "game/objects/building_methods.h"
#include "game/objects/building_api.h"
#include "game/objects/building_events.h"
#include "game/objects/building_events_state.h"
#include "game/objects/building_set_variable.h"
#include "game/objects/building_upgrade.h"
#include "game/objects/guest_lookups.h"
#include "game/objects/mod_script_functions.h"
#include "game/objects/object_building.h"
#include "game/objects/object_create_params.h"
#include "game/objects/object_guest.h"
#include "game/objects/object_registry_api.h"
#include "game/objects/scenery_names.h"
#include "game/objects/script_text.h"
#include "game/objects/script_value_convert.h"
#include "game/mods/script_runtime.h"
#include "game/tables/world_params_leaves.h"
#include "game/tables/world_params_tables.h"
#include "game/ui/gui_manager_types.h"
#include "game/ui/text_table.h"
#include "game/world/object_params.h"
#include "game/world/mod_script_helpers.h"
#include "game/world/world_create.h"
#include "game/world/world_effects.h"
#include "game/world/world_params.h"
#include "game/world/world_params_queries.h"
#include "game/world/world_script_api.h"
#include "game/world/world_queries.h"
#include "game/world/world_state.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace obl::world_script_effects {
namespace {

namespace api = world_script_parse;
using object::Base;
using script::ScriptValue;
using world::World;

using mod_script_helpers::Given;
using mod_script_helpers::Int;
using mod_script_helpers::kTypeFloat;
using mod_script_helpers::kTypeInt;
using mod_script_helpers::kTypeText;
using mod_script_helpers::Number;
using mod_script_helpers::Text;
constexpr int kMaxScriptLitter = 20;
constexpr int kMaxRandomBreakdowns = 16;
constexpr int kMaxRandomIntCount = 32768;
mods::MusicControl* g_musicControl = nullptr;

bool IsCount(double value, int max)
{
    return value >= 0.0 && value <= max && std::floor(value) == value;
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

bool IsSelectedGuest(const GuestSelection& selection, const Base& guest)
{
    return IsType(guest, selection.type) && (!selection.inWater || InWater(guest)) &&
            (!selection.around || InRadius(guest, selection.x, selection.y, selection.radius));
}

// Applies `change` to each selected guest; counts the ones it returns true for.
template<class Change> int32_t ForSelectedGuests(const GuestSelection& selection, Change&& change)
{
    int32_t changed = 0;
    for (Base* object : game::GetObjectManager()->m_guests) {
        if (IsSelectedGuest(selection, *object) && change(*static_cast<object::Guest*>(object))) ++changed;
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

std::string TreatSelectedGuests(Registers& r, bool sober)
{
    if (std::string error = mod_script::CheckWorkCount(r.arg[0], "Arg1"); !error.empty()) return error;
    if (sober)
        if (std::string error = mod_script::CheckSoberAmount(r.arg[1], "Arg2"); !error.empty()) return error;
    const int limit = static_cast<int>(Number(r.arg[0]));
    auto guests = game::GetObjectManager()->m_guests;
    std::sort(guests.begin(), guests.end(), [](const Base* a, const Base* b) { return a->m_id < b->m_id; });
    const auto amount = static_cast<float>(sober ? Number(r.arg[1]) : 0);
    int count = 0;
    for (Base* object : guests) {
        if (!IsSelectedGuest(r.guests, *object)) continue;
        auto& guest = static_cast<object::Guest&>(*object);
        const bool changed = sober ? mod_script::SoberGuest(guest, amount) : mod_script::CureGuest(guest);
        if (changed && ++count == limit) break;
    }
    r.result = Int(count);
    return {};
}

std::string WorkOnTarget(Registers& r, int id)
{
    mod_script::Registers work;
    std::copy(std::begin(r.arg), std::end(r.arg), std::begin(work.arg));
    std::string error = mod_script::WorkOnTarget(nullptr, id, work);
    r.result = work.result;
    return error;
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
    r.result = {kTypeFloat, std::bit_cast<int32_t>(value)};
    return {};
}

// One guest's desire or need, like the object function of the same name.
std::string ReadGuestDesire(Registers& r)
{
    Base* target = ObjectOf(r.arg[0]);
    if (!target || target->m_type != object::ObjectType::Guest) return "Arg1 is not a guest";
    const int number = mod_script::DesireNumber(Text(r.arg[1]));
    if (number < 0) return std::string("Arg2 ") + mod_script::kDesireKeyError;
    const float* field = mod_script::DesireField(*static_cast<object::Guest*>(target), number);
    const float value = field ? *field : 0.0f;
    r.result = {kTypeFloat, std::bit_cast<int32_t>(value)};
    return {};
}

// The override a SetBuildingStat call stored, or 0 when the field is unset (the catalog value still applies).
std::string ReadBuildingStat(Registers& r)
{
    const Base* target = ObjectOf(r.arg[0]);
    if (!target || target->m_type != object::ObjectType::Building) return "Arg1 is not a building";
    const char* stat = Text(r.arg[1]);
    if (!stat || !*stat) return "Arg2 must be a building stat key";
    const auto parsed = building_upgrade::ParseStat(stat);
    if (!parsed) return "Arg2 is not a building stat key (capacity, queue, appeal, income, cost, breakdown)";
    r.result = Int(building_upgrade::Value(static_cast<const object::Building&>(*target), *parsed));
    return {};
}

// Sets one object parameter named by Arg1 (the target), Arg2 (the mod id), Arg3 (the key) and Arg4 (the value).
std::string SetObjectParam(Registers& r)
{
    Base* target = ObjectOf(r.arg[0]);
    if (!target) return "Arg1 is not an object";
    const char* mod = Text(r.arg[1]);
    if (!mod || !*mod) return "Arg2 must be the id of the mod that declares the parameter";
    const char* key = Text(r.arg[2]);
    if (!key || !*key) return "Arg3 must be the key of the parameter";
    const double value = Number(r.arg[3]);
    if (!std::isfinite(value) || value != std::floor(value) || value < -2147483648.0 || value > 2147483647.0)
        return "Arg4 must be a whole number";
    if (const char* reason = object_params::Set(*target, mod, key, static_cast<int64_t>(value), false))
        return std::string("Arg4: ") + reason;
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

bool MatchesWorkingBuilding(const object::Building& building, const char* key)
{
    return building.m_definition && building.m_state == 0 && building.m_RepairState < 3 && !building.m_waitingForDeath &&
            (!key || ascii::EqualsNoCase(building.m_definition->m_key, key));
}

bool IsBuildingKey(const char* key)
{
    if (!key || !*key) return false;
    for (const auto& building : game::GetWorldParams()->m_buildings)
        if (ascii::EqualsNoCase(building.m_key, key)) return true;
    return false;
}

void CloseBuildPanel()
{
    // Its widgets were built for the previous pool. Reopening rebuilds the list and its selection together.
    if (auto* gui = game::GetGuiManager()) gui->CloseDialog("BuildPanel");
}

std::string AllowBuilding(World& world, Registers& r)
{
    const char* key = Text(r.arg[0]);
    if (!key || !*key) return "Arg1 must be a building catalog key";
    const int id = world_params_queries::FindBuildingId(*world.m_worldParams, key);
    if (id == world_params_queries::kNotFound) return "Arg1 must be a building catalog key";
    const bool added = world_queries::AddBuildingToScenario(world, id);
    if (added) CloseBuildPanel();
    r.result = Int(added);
    return {};
}

std::string UnlockAllBuildings(World& world, Registers& r)
{
    const auto& catalog = *world.m_worldParams;
    int32_t added = 0;
    for (int id = 0; id < catalog.m_numBuildings; ++id) {
        const auto& def = catalog.m_buildings[id];
        if (def.m_Category == 3 || def.m_Tree.empty() || ascii::EqualsNoCase(def.m_Tree, world_queries::kTreeNone)) continue;
        if (world_queries::AddBuildingToScenario(world, id)) ++added;
    }
    if (added != 0) CloseBuildPanel();
    r.result = Int(added);
    return {};
}

std::string DisableBuildTree(World& world, Registers& r)
{
    if (!world.m_buildTreeNone && !world.m_scriptDisabledBuildTree) CloseBuildPanel();
    world.m_scriptDisabledBuildTree = true;
    r.result = Int(0);
    return {};
}

std::string FindBuildingByKey(Registers& r)
{
    const char* key = Text(r.arg[0]);
    if (!IsBuildingKey(key)) return "Arg1 must be a building catalog key";
    const Base* found = nullptr;
    for (const Base* object : game::GetObjectManager()->m_buildings)
        if (MatchesWorkingBuilding(static_cast<const object::Building&>(*object), key) && (!found || object->m_id < found->m_id))
            found = object;
    // A number, not a whole number: world scripts compare whole numbers unsigned, so only this -1 is below 0.
    r.result = {kTypeFloat, std::bit_cast<int32_t>(found ? static_cast<float>(found->m_id) : -1.0f)};
    return {};
}

std::string DamageRandomBuildings(Registers& r)
{
    const double count = Number(r.arg[0]);
    if (!IsCount(count, kMaxRandomBreakdowns)) return "Arg1 must be a whole number from 0 to 16";
    const char* key = nullptr;
    if (Given(r.arg[1])) {
        key = Text(r.arg[1]);
        if (!IsBuildingKey(key)) return "Arg2 must be a building catalog key";
    }
    std::vector<object::Building*> buildings;
    for (Base* object : game::GetObjectManager()->m_buildings) {
        auto* building = static_cast<object::Building*>(object);
        if (MatchesWorkingBuilding(*building, key)) buildings.push_back(building);
    }
    std::sort(buildings.begin(), buildings.end(), [](const Base* a, const Base* b) { return a->m_id < b->m_id; });
    const auto attempts = std::min(static_cast<size_t>(count), buildings.size());
    int32_t broken = 0;
    for (size_t i = 0; i < attempts; ++i) {
        const size_t selected = i + static_cast<size_t>(game::Rand()) % (buildings.size() - i);
        std::swap(buildings[i], buildings[selected]);
        if (object::BuildingBreakDown(buildings[i])) ++broken;
    }
    r.result = Int(broken);
    return {};
}

std::string RandomInt(Registers& r)
{
    const double count = Number(r.arg[0]);
    if (!IsCount(count, kMaxRandomIntCount) || count == 0.0) return "Arg1 must be a whole number from 1 to 32768";
    r.result = Int(game::Rand() % static_cast<int>(count));
    return {};
}

struct BeerPriceEnv {
    const char* CommodityDisplayName(int id) const { return world::world_params::GetCommodityDisplayName(game::GetWorldParams(), id); }
};

std::string SetPrice(Registers& r, bool beer)
{
    Base* target = ObjectOf(r.arg[0]);
    if (!target || target->m_type != object::ObjectType::Building) return "Arg1 is not a building";
    auto& building = static_cast<object::Building&>(*target);
    int slot = 0;
    if (beer) {
        BeerPriceEnv env;
        slot = building_set_variable::BeerSlot(building, env);
        if (slot < 0) return "Arg1 is not a building with a beer slot";
    } else {
        const double value = Number(r.arg[1]);
        if (!IsCount(value, building.m_definition->m_NumCommodities - 1)) return "Arg2 must be a commodity slot of the building";
        slot = static_cast<int>(value);
    }
    const double price = Number(r.arg[beer ? 1 : 2]);
    // Match the price controls, including their upper bound after conversion to the stored float.
    if (!command::GuiNumber(static_cast<float>(price))) return std::string(beer ? "Arg2" : "Arg3") + " must be a price from 0 to 999.99";
    building_set_variable::PriceWord(building, slot) = static_cast<float>(price);
    return {};
}

// Experimental: sets one instance stat of a building. The arguments are the building id, the stat key and the value;
// zero removes the field and restores the definition. The bounds are those of building_upgrade.h, and an out-of-bounds
// value stops the script (the caller names the line).
std::string SetBuildingStat(Registers& r, const std::string& mod)
{
    Base* target = ObjectOf(r.arg[0]);
    if (!target || target->m_type != object::ObjectType::Building) return "Arg1 is not a building";
    const char* stat = Text(r.arg[1]);
    if (!stat || !*stat) return "Arg2 must be a building stat key";
    const double value = Number(r.arg[2]);
    if (!std::isfinite(value) || std::trunc(value) != value || value < -2147483648.0 || value > 2147483647.0)
        return "Arg3 must be a whole number";
    std::string error;
    if (!building_upgrade::Set(static_cast<object::Building&>(*target), stat, static_cast<int32_t>(value), mod, error)) return error;
    return {};
}

std::string SetBuildingPresentation(Registers& r, const std::string& mod, bool look)
{
    Base* target = ObjectOf(r.arg[0]);
    if (!target || target->m_type != object::ObjectType::Building) return "Arg1 is not a building";
    const char* text = Text(r.arg[1]);
    if (!text) return "Arg2 must be text";
    auto& building = static_cast<object::Building&>(*target);
    if (look) {
        if (*text && !building.m_definition->m_variants.contains(text)) return "Arg2 is not a variant of this building";
        const bool changed = building.m_upgrade && building.m_upgrade->look ? building.m_upgrade->look->value != text : *text != 0;
        building_upgrade::ApplyText(building, &object::BuildingUpgrade::look, text, mod);
        if (changed) building_upgrade::RefreshLook(building);
    } else {
        if (const char* reason = building_upgrade::CheckName(text)) return reason;
        building_upgrade::ApplyText(building, &object::BuildingUpgrade::name, text, mod);
    }
    return {};
}

std::string SpawnLitter(World& world, Registers& r)
{
    const double count = Number(r.arg[0]);
    if (!IsCount(count, kMaxScriptLitter)) return "Arg1 must be a whole number from 0 to 20";
    r.result = Int(0);
    const bool explicitTile = Given(r.arg[1]) || Given(r.arg[2]);
    int x = 0, y = 0;
    if (explicitTile) {
        if (std::string error = ReadTile(r.arg[1], r.arg[2], "Arg2", "Arg3", x, y); !error.empty()) return error;
    }
    const bool explicitKey = Given(r.arg[3]);
    const char* wanted = Text(r.arg[3]);
    object::SceneryCreateParams params{};
    for (const auto& scenery : game::GetWorldParams()->m_scenery) {
        if (scenery.m_key.size() >= sizeof(params.m_key) ||
                !(scenery_names::HasLitterInName(scenery.m_key) || scenery_names::IsLitter(scenery.m_Name)))
            continue;
        if (explicitKey && (!wanted || !ascii::EqualsNoCase(scenery.m_key, wanted))) continue;
        std::strcpy(params.m_key, scenery.m_key.c_str());
        break;
    }
    if (!*params.m_key && explicitKey) return "Arg4 must be a litter scenery key";
    if (!*params.m_key || !world.m_allowLitter || count == 0) return {};

    const map::Grid& grid = *game::GetGrid();
    std::vector<std::pair<int, int>> tiles;
    auto addTile = [&](int tx, int ty) {
        if (static_cast<uint32_t>(tx) >= grid.m_width || static_cast<uint32_t>(ty) >= grid.m_height) return;
        const auto flags = grid.Cell(tx, ty).m_flags;
        if ((flags & (path::kTileOccupied | path::kTileBlocked)) == 0 && (path::IsLandTile(flags) || path::IsPavementTile(flags)))
            tiles.emplace_back(tx, ty);
    };
    if (explicitTile) {
        for (int dy = -1; dy <= 1; ++dy)
            for (int dx = -1; dx <= 1; ++dx) addTile(x + dx, y + dy);
    } else {
        for (const Base* guest : game::GetObjectManager()->m_guests) {
            if (guest->m_waitingForDeath) continue;
            const auto tile = grid.WorldPointToTile(guest->m_WorldXYZ[0], guest->m_WorldXYZ[1]);
            addTile(tile.x, tile.y);
        }
        std::sort(tiles.begin(), tiles.end());
        tiles.erase(std::unique(tiles.begin(), tiles.end()), tiles.end());
    }
    if (tiles.empty()) return {};

    std::strcpy(params.m_name, "Litter");
    params.m_ownerBuildId = -2;
    params.m_setDirection = 1;
    int32_t created = 0;
    for (int i = 0; i < static_cast<int>(count); ++i) {
        const auto [tx, ty] = tiles[static_cast<size_t>(game::Rand()) % tiles.size()];
        params.m_tile[0] = static_cast<uint32_t>(tx);
        params.m_tile[1] = static_cast<uint32_t>(ty);
        params.m_direction = static_cast<uint8_t>(game::Rand() % guest_lookup::kLitterRotations);
        // Use the normal scenery factory for litter accounting and the global cap.
        if (!world::CreateObject(world, object::ObjectType::Scenery, &params)) break;
        ++created;
    }
    r.result = Int(created);
    return {};
}

// A key of the text table that names something the player reads; the error text otherwise.
std::string CheckTextKey(const ScriptValue& value)
{
    const char* key = Text(value);
    if (!key || !*key) return "must be a text key";
    if (!mod_names::IsTextKey(key)) return std::string("\"") + key + "\" is not a text key (ASCII letters, digits and _ only)";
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
    const std::string incomeName = std::string(kFinanceIncomePrefix) + label;
    const std::string costName = std::string(kFinanceCostPrefix) + label;
    if (!vars.contains(incomeName) && !vars.contains(costName)) {
        // Every income entry represents one label, as does each cost with no matching income.
        const std::string_view costPrefix = kFinanceCostPrefix;
        int lines = 0;
        for (const auto& [key, value] : vars) {
            if (key.starts_with(kFinanceIncomePrefix)) {
                ++lines;
            } else if (key.starts_with(costPrefix) && !vars.contains(kFinanceIncomePrefix + key.substr(costPrefix.size()))) {
                ++lines;
            }
        }
        if (lines >= kMaxFinanceLines) return "the limit of " + std::to_string(kMaxFinanceLines) + " money lines a day is reached";
    }
    auto& total = vars[income ? incomeName : costName];
    total = SaturatedAdd(total, std::llround(amount * 100.0));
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

std::string ControlDisaster(World& world, Registers& registers, bool suppress)
{
    const char* key = Text(registers.arg[0]);
    int kind = -1;
    if (key) {
        if (const auto builtin = api::FindBuiltinDisasterKind(key)) {
            kind = *builtin;
        } else if (const auto* params = game::GetWorldParams()) {
            const int kindCount = tables::kFirstModDisaster + static_cast<int>(params->m_disasters.size());
            for (int candidate = tables::kFirstModDisaster; candidate < kindCount; ++candidate) {
                if (ascii::EqualsNoCase(disaster::event_facade::KindKey(candidate), key)) {
                    kind = candidate;
                    break;
                }
            }
        }
    }
    if (kind < 0) return "Arg1 must name a disaster kind";

    auto& manager = *world.m_eventManager;
    const double value = Number(registers.arg[1]);
    if (suppress) {
        if (!IsCount(value, 1)) return "Arg2 must be 0 or 1";
        if (value == 1)
            manager.suppressedKinds.insert(kind);
        else
            manager.suppressedKinds.erase(kind);
        return {};
    }
    if (!(value > 0 && value <= disaster::kMaxRuntimeDisasterHours)) return "Arg2 must be above 0 and at most 720 game hours";
    const bool queued = !manager.suppressedKinds.contains(kind) &&
            std::none_of(manager.active.begin(), manager.active.end(), [&](int index) { return manager.schedule[index].type == kind; }) &&
            manager.runtimeEvents.try_emplace(kind, disaster::RuntimeEvent{static_cast<float>(value), {}}).second;
    registers.result = Int(queued ? 1 : 0);
    return {};
}

std::string SetWeather(World& world, Registers& registers)
{
    const char* key = Text(registers.arg[0]);
    const auto kind = key ? api::FindWeatherKind(key) : std::nullopt;
    if (!kind) return "Arg1 must name a weather kind";
    const double hours = Number(registers.arg[1]);
    if (!(hours > 0 && hours <= weather::kMaxOverrideHours)) return "Arg2 must be above 0 and at most 720 game hours";
    world.m_weather->m_pendingOverride = weather::WeatherOverride{*kind, static_cast<float>(hours)};
    return {};
}

std::string SetSchedulePaused(Registers& registers, bool& paused)
{
    const double value = Number(registers.arg[0]);
    if (!IsCount(value, 1)) return "Arg1 must be 0 or 1";
    paused = value == 1;
    return {};
}

std::string SpawnArrival(World& world, Registers& registers)
{
    const double guests = Number(registers.arg[0]);
    if (!IsCount(guests, ferry::kMaxArrivalGuests) || guests == 0) return "Arg1 must be a guest count from 1 to 300";
    auto& arrivals = world.m_ferryManager->scriptArrivals;
    const bool queued = arrivals.size() < ferry::kMaxPendingScriptArrivals;
    if (queued) arrivals.push_back(static_cast<int>(guests));
    registers.result = Int(queued ? 1 : 0);
    return {};
}

std::string PlayMusic(Registers& r)
{
    const char* name = Text(r.arg[0]);
    if (!name) return "Arg1 must be a track filename";
    if (!g_musicControl || !g_musicControl->Current()) return {};
    const std::string_view trackName(name);
    const std::vector<mods::MusicTrack> tracks = g_musicControl->Tracks();
    if (tracks.empty()) return {};
    const size_t matches = static_cast<size_t>(
            std::count_if(tracks.begin(), tracks.end(), [&](const mods::MusicTrack& track) { return track.name == trackName; }));
    // A name that matches no track, or several, is ignored rather than an error: the playlist exists only with audio, and a script must run
    // the same way headless, in replays and with sound.
    if (matches == 1) g_musicControl->Play(trackName);
    return {};
}

const tables::EventDef* FindShow(std::string_view key)
{
    tables::WorldParams* params = game::GetWorldParams();
    for (uint32_t i = 0; i < static_cast<uint32_t>(params->m_numEvents); ++i) {
        const tables::EventDef* definition = world::world_params::GetEventDefinition(params, static_cast<int>(i));
        if (definition && ascii::EqualsNoCase(definition->m_key, key)) return definition;
    }
    return nullptr;
}

object::Building* BuildingById(World& world, int32_t id)
{
    Base* candidate = object::object_manager::ObjectById(world.m_objectManager, static_cast<uint32_t>(id));
    return candidate && candidate->m_type == object::ObjectType::Building ? static_cast<object::Building*>(candidate) : nullptr;
}

void LogShowBookingRefusal(const world_script::ModWorldScript& mod, const char* function, std::string_view reason)
{
    OBL_LOG("world script %s/%s: %s refused: %.*s", mod.modId.c_str(), mod.scriptName.c_str(), function, static_cast<int>(reason.size()),
            reason.data());
}

bool Overlaps(float start, float otherStart, float otherDuration)
{
    if (!std::isfinite(otherStart) || !std::isfinite(otherDuration) || otherDuration < 0.0f) return true;
    const double end = static_cast<double>(start) + building_events::kShowDuration;
    const double otherEnd = static_cast<double>(otherStart) + otherDuration;
    return static_cast<double>(start) <= otherEnd && static_cast<double>(otherStart) <= end;
}

std::string ScheduleShow(World& world, world_script::ModWorldScript& mod, Registers& r)
{
    const double buildingValue = Number(r.arg[0]);
    const char* showKey = Text(r.arg[1]);
    const double dayValue = Number(r.arg[2]);
    const double startValue = Number(r.arg[3]);
    auto refuse = [&](std::string_view reason) {
        LogShowBookingRefusal(mod, "ScheduleShow", reason);
        r.result = Int(0);
        return std::string();
    };
    if (!std::isfinite(buildingValue) || buildingValue < 0.0 || buildingValue > std::numeric_limits<int32_t>::max() ||
            std::floor(buildingValue) != buildingValue)
        return refuse("Arg1 must be a building object id");
    object::Building* building = BuildingById(world, static_cast<int32_t>(buildingValue));
    if (!building || !building->m_definition || building->m_definition->m_Behavior != BuildingBehavior::Stage || !building->m_events ||
            object::building_api::HasBuildJob(building))
        return refuse("Arg1 must name a finished stage building");
    if (building->m_waitingForDeath != 0 || object::building_api::HasDemolishJob(building))
        return refuse("the stage building is being demolished");
    if (!showKey || showKey[0] == '\0') return refuse("Arg2 must be an available catalog show key");
    const tables::EventDef* show = FindShow(showKey);
    if (!show || show->m_available == 0) return refuse("Arg2 must be an available catalog show key");
    if (!std::isfinite(dayValue) || dayValue < 0.0 || dayValue > std::numeric_limits<int32_t>::max() || std::floor(dayValue) != dayValue)
        return refuse("Arg3 must be a non-negative in-game day");
    if (!std::isfinite(startValue) || startValue < 0.0 || startValue + building_events::kShowDuration >= 24.0)
        return refuse("Arg4 must be a start hour whose 2.5-hour show ends before midnight");
    const int32_t day = static_cast<int32_t>(dayValue);
    const float start = static_cast<float>(startValue);
    if (!std::isfinite(start) || static_cast<double>(start) + building_events::kShowDuration >= 24.0)
        return refuse("Arg4 must remain before midnight at the stored precision");
    if (day < world.m_gameDay || (day == world.m_gameDay && start <= world.m_gameDayTime))
        return refuse("the requested show time must be in the future");

    const object::BuildingEvents& events = *building->m_events;
    for (const object::EventSlot& slot : events.m_slots)
        if (Overlaps(start, slot.m_start, slot.m_duration)) return refuse("the requested time conflicts with the venue's regular schedule");
    for (const world::RuntimeShowBooking& booking : world.m_showBookings) {
        if (booking.building == static_cast<int32_t>(building->m_id) && booking.day == day &&
                Overlaps(start, booking.start, building_events::kShowDuration))
            return refuse("the requested time conflicts with another show at the venue");
    }
    if (world.m_nextShowBookingId <= 0 || world.m_nextShowBookingId == std::numeric_limits<int32_t>::max())
        return refuse("the booking id range is exhausted");

    const int32_t bookingId = world.m_nextShowBookingId++;
    world.m_showBookings.push_back({bookingId, static_cast<int32_t>(building->m_id), show->m_id, day, start, false});
    r.result = Int(bookingId);
    return {};
}

std::string CancelShow(World& world, world_script::ModWorldScript& mod, Registers& r)
{
    const double bookingValue = Number(r.arg[0]);
    auto refuse = [&](std::string_view reason) {
        LogShowBookingRefusal(mod, "CancelShow", reason);
        r.result = Int(0);
        return std::string();
    };
    if (!std::isfinite(bookingValue) || bookingValue <= 0.0 || bookingValue > std::numeric_limits<int32_t>::max() ||
            std::floor(bookingValue) != bookingValue)
        return refuse("Arg1 must be a positive booking id");
    const int32_t bookingId = static_cast<int32_t>(bookingValue);
    auto booking = std::find_if(world.m_showBookings.begin(), world.m_showBookings.end(),
            [&](const world::RuntimeShowBooking& candidate) { return candidate.id == bookingId; });
    if (booking == world.m_showBookings.end()) return refuse("the booking is unknown or has already started");
    if (booking->started) return refuse("the booking has already started");
    object::Building* building = BuildingById(world, booking->building);
    if (!building || !building->m_events || building->m_waitingForDeath != 0 || object::building_api::HasDemolishJob(building)) {
        world.m_showBookings.erase(booking);
        return refuse("the booking venue is no longer available");
    }
    building->m_events->CancelBookedShow(bookingId);
    world.m_showBookings.erase(booking);
    r.result = Int(1);
    return {};
}

} // namespace

void SetMusicControl(mods::MusicControl* music)
{
    g_musicControl = music;
}

std::string Call(World& world, world_script::ModWorldScript& mod, int id, Registers& registers)
{
    switch (id) {
    case api::kSelectGuests: return SelectGuests(registers, false);
    case api::kSelectGuestsAround: return SelectGuests(registers, true);
    case api::kChangeSelectedGuestsHappiness: return ChangeGuests(registers, false);
    case api::kChangeSelectedGuestsDesire: return ChangeGuests(registers, true);
    case api::kChangeSelectedGuestsOpinion: return ChangeGuestsOpinion(registers);
    case api::kGetGuestHappiness: return ReadGuest(registers, false);
    case api::kGetGuestOpinion: return ReadGuest(registers, true);
    case api::kGetGuestDesire: return ReadGuestDesire(registers);
    case api::kGetObjectParam: return GetObjectParam(registers);
    case api::kSetObjectParam: return SetObjectParam(registers);
    case api::kGetBuildingStat: return ReadBuildingStat(registers);
    case api::kCureSelectedGuests: return TreatSelectedGuests(registers, false);
    case api::kSoberSelectedGuests: return TreatSelectedGuests(registers, true);
    case api::kCureGuest: return WorkOnTarget(registers, mod_script::kCureGuest);
    case api::kSoberGuest: return WorkOnTarget(registers, mod_script::kSoberGuest);
    case api::kRepairBuilding: return WorkOnTarget(registers, mod_script::kRepairBuilding);
    case api::kCleanDirtyToilet: return WorkOnTarget(registers, mod_script::kCleanDirtyToilet);
    case api::kEmptyBin: return WorkOnTarget(registers, mod_script::kEmptyBin);
    case api::kSetBuildingStat: return SetBuildingStat(registers, mod.modId);
    case api::kSetBuildingLook: return SetBuildingPresentation(registers, mod.modId, true);
    case api::kSetBuildingName: return SetBuildingPresentation(registers, mod.modId, false);
    case api::kMakeGuestsIll: return MakeGuestsIll(registers);
    case api::kSpawnLitter: return SpawnLitter(world, registers);
    case api::kFindBuildingByKey: return FindBuildingByKey(registers);
    case api::kDamageRandomBuildings: return DamageRandomBuildings(registers);
    case api::kRandomInt: return RandomInt(registers);
    case api::kScheduleShow: return ScheduleShow(world, mod, registers);
    case api::kCancelShow: return CancelShow(world, mod, registers);
    case api::kSetBuildingPrice: return SetPrice(registers, false);
    case api::kSetBeerPrice: return SetPrice(registers, true);
    case api::kAllowBuilding: return AllowBuilding(world, registers);
    case api::kUnlockAllBuildings: return UnlockAllBuildings(world, registers);
    case api::kDisableBuildTree: return DisableBuildTree(world, registers);
    case api::kPlayMusic: return PlayMusic(registers);
    case api::kStartDisaster: return ControlDisaster(world, registers, false);
    case api::kSuppressDisaster: return ControlDisaster(world, registers, true);
    case api::kSetWeather: return SetWeather(world, registers);
    case api::kSetWeatherPaused: return SetSchedulePaused(registers, world.m_weather->m_schedulePaused);
    case api::kSpawnArrival: return SpawnArrival(world, registers);
    case api::kSetArrivalsPaused: return SetSchedulePaused(registers, world.m_ferryManager->arrivalsPaused);
    case api::kBreakBuilding: return BreakBuilding(registers);
    case api::kDamageBuildings: return DamageBuildings(registers);
    case api::kBookIncome: return Pay(world, mod, registers, true);
    case api::kBookCost: return Pay(world, mod, registers, false);
    case api::kNotifyPlayer: return Notify(world, registers);
    case api::kCreateGuest: return Create(registers);
    case api::kCountGuests: return Count(world, registers);
    case api::kSelectGuestsInWater: return SelectGuests(registers, false, true);
    case api::kPlayEffectAt: return PlayAtTile(registers);
    case api::kPlayEffectOn: return PlayOnObject(registers);
    case api::kTintScreen: return world_effects::StartScreen(false, registers.arg[0], registers.arg[1], registers.arg[2]);
    case api::kFlashScreen: return world_effects::StartScreen(true, registers.arg[0], registers.arg[1], registers.arg[2]);
    default: return "no such function";
    }
}

void UpdateShowBookings(World& world)
{
    std::vector<int32_t> bookingIds;
    bookingIds.reserve(world.m_showBookings.size());
    for (const world::RuntimeShowBooking& booking : world.m_showBookings) bookingIds.push_back(booking.id);
    for (int32_t bookingId : bookingIds) {
        auto current = std::find_if(world.m_showBookings.begin(), world.m_showBookings.end(),
                [&](const world::RuntimeShowBooking& booking) { return booking.id == bookingId; });
        if (current == world.m_showBookings.end()) continue;
        const world::RuntimeShowBooking booking = *current;
        object::Building* building = BuildingById(world, booking.building);
        const bool demolition = building && (building->m_waitingForDeath != 0 || object::building_api::HasDemolishJob(building));
        if (!building || !building->m_events || (demolition && !booking.started)) {
            if (building && building->m_events) building->m_events->CancelBookedShow(booking.id);
            OBL_LOG("world show booking %d dropped because its venue is unavailable", booking.id);
            world.m_showBookings.erase(current);
            continue;
        }
        if (booking.started) continue;
        if (booking.day < world.m_gameDay) {
            building->m_events->CancelBookedShow(booking.id);
            OBL_LOG("world show booking %d dropped because its start time passed", booking.id);
            world.m_showBookings.erase(current);
            continue;
        }
        if (booking.day == world.m_gameDay && world.m_gameDayTime >= booking.start) {
            object::BuildingEvents* events = building->m_events;
            if (static_cast<double>(world.m_gameDayTime) > static_cast<double>(booking.start) + building_events::kShowDuration) {
                events->CancelBookedShow(booking.id);
                OBL_LOG("world show booking %d dropped because its start window passed", booking.id);
                world.m_showBookings.erase(current);
                continue;
            }
            if (events->RuntimeBookingId() != booking.id && !events->PrepareBookedShow(booking.event, booking.start, booking.id)) {
                continue;
            }
            if (events->RuntimeBookingId() == booking.id) events->StartBookedShow();
        }
    }
}

} // namespace obl::world_script_effects
