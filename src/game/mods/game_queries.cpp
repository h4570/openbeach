#include "game/events/event_manager.h"
#include "game/mods/game_queries.h"

#include "game/construction/construction_queries.h"
#include "game/construction/construction_state.h"
#include "game/events/event_state.h"
#include "game/game/game_accessors.h"
#include "game/map/grid_math.h"
#include "game/map/grid_state.h"
#include "game/objects/building_queue_state.h"
#include "game/objects/guest_desire_names.h"
#include "game/objects/object_building.h"
#include "game/objects/object_guest.h"
#include "game/objects/object_manager_state.h"
#include "game/objects/object_staff.h"
#include "game/objects/object_registry_api.h"
#include "game/world/object_params.h"
#include "game/world/world_queries.h"
#include "game/world/world_script_host.h"
#include "game/world/world_state.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <optional>

namespace obl::mods {

namespace {

using D = ScriptData;

// The opinion order of Guest::m_opinion (tables::GuestOpinion).
constexpr const char* kOpinions[7] = {"beauty", "crowding", "totty", "price", "variety", "cleanliness", "safety"};
constexpr const char* kDisasters[] = {"sharks", "water_contamination", "beer_shortage", "lightning", "strike"};

// Adds the object's tile as "x" and "y".
void SetTile(D& map, const object::Base& object)
{
    // The pure grid math: Base::GetTilePosition and Grid::WorldPointToTile count their calls for the call-counter tests, and
    // MapView's conversion is a view-layer source the unit tests do not link.
    const map::Grid* grid = game::GetGrid();
    if (!grid) return;
    const grid_math::TileXY tile =
            grid_math::WorldPointToTile(grid->m_tileSize, grid->m_width, grid->m_height, object.m_WorldXYZ[0], object.m_WorldXYZ[1]);
    map.Set("x", D::Number(tile.x)).Set("y", D::Number(tile.y));
}

D Opinions(const object::Guest& guest)
{
    D map = D::Map();
    for (int i = 0; i < 7; ++i) map.Set(kOpinions[i], D::Number(guest.m_opinion[i]));
    return map;
}

bool IsStaff(const object::Base& object)
{
    using object::ObjectType;
    switch (object.m_type) {
    case ObjectType::ServiceStaff:
    case ObjectType::Lifeguard:
    case ObjectType::Mechanic:
    case ObjectType::Rep:
    case ObjectType::Builder:
    case ObjectType::Cleaner:
    case ObjectType::SecurityGuard:
    case ObjectType::CustomStaff: return true;
    default: return false;
    }
}

const char* Profession(object::ObjectType type)
{
    using object::ObjectType;
    switch (type) {
    case ObjectType::ServiceStaff: return "service";
    case ObjectType::Lifeguard: return "lifeguard";
    case ObjectType::Mechanic: return "mechanic";
    case ObjectType::Rep: return "rep";
    case ObjectType::Builder: return "builder";
    case ObjectType::Cleaner: return "cleaner";
    case ObjectType::SecurityGuard: return "security";
    case ObjectType::CustomStaff: return "custom";
    default: return "other";
    }
}

D GuestInfo(const object::Guest& guest)
{
    D map = D::Map();
    map.Set("id", D::Number(guest.m_id));
    map.Set("type", D::Text(guest.m_definition ? guest.m_definition->m_key : std::string()));
    SetTile(map, guest);
    map.Set("happiness", D::Number(guest.m_happiness));
    // The strongest desire: the largest of the 26 desire values; none while they are all zero.
    int strongest = -1;
    for (int i = 0; i < static_cast<int>(guest_search::kDesireCount); ++i)
        if (guest.m_desires[i] > 0 && (strongest < 0 || guest.m_desires[i] > guest.m_desires[strongest])) strongest = i;
    if (strongest >= 0) {
        map.Set("desire", D::Text(guest_search::kDesireNames[strongest]));
        map.Set("desire_value", D::Number(guest.m_desires[strongest]));
    }
    map.Set("opinions", Opinions(guest));
    map.Set("drunk", D::Number(guest.m_drunk));
    map.Set("ill", D::Bool(guest.m_imIll != 0));
    map.Set("leaving", D::Bool(guest.m_leavingEarly != 0));
    map.Set("cash", D::Number(guest.m_cash));
    return map;
}

bool Matches(const object::Guest& guest, const GuestQuery& query)
{
    return (!query.ill || guest.m_imIll) && (!query.drunk || guest.m_drunk > 0) && (!query.leaving || guest.m_leavingEarly);
}

const object::Building* FindBuilding(const object::Manager& manager, uint32_t id)
{
    for (const object::Base* building : manager.m_buildings)
        if (building && building->m_id == id) return static_cast<const object::Building*>(building);
    return nullptr;
}

} // namespace

ScriptData QueryFinances()
{
    const world::World* world = game::GetWorld();
    if (!world) return {};
    D today = D::Map();
    today.Set("income", D::Number(world->m_incomeToday));
    today.Set("costs", D::Number(world->m_costsToday));
    today.Set("profit", D::Number(static_cast<double>(world->m_incomeToday) - static_cast<double>(world->m_costsToday)));
    D income = D::Map(), costs = D::Map();
    income.Set("demolition", D::Number(world->m_demolishIncomeToday));
    income.Set("fines", D::Number(world->m_fineIncomeToday));
    income.Set("accommodation", D::Number(world->m_accomIncomeToday));
    income.Set("attractions", D::Number(world->m_attractIncomeToday));
    income.Set("retail", D::Number(world->m_retailIncomeToday));
    costs.Set("construction", D::Number(world->m_constructCostToday));
    costs.Set("scenery", D::Number(world->m_sceneryCostToday));
    costs.Set("wages", D::Number(world->m_wagesCostToday));
    costs.Set("stock", D::Number(world->m_stockCostToday));
    today.Set("income_by", std::move(income)).Set("costs_by", std::move(costs));
    // The day change keeps the finished day in record 0 (world_daily_stats.h); only its totals are kept, not its categories.
    D yesterday = D::Map();
    yesterday.Set("income", D::Number(world->m_incomeRecord[0]));
    yesterday.Set("costs", D::Number(world->m_costRecord[0]));
    yesterday.Set("profit", D::Number(world->m_profitRecord[0]));
    D map = D::Map();
    map.Set("money", D::Number(world->m_player ? world->m_player->m_cash : 0.0f));
    map.Set("today", std::move(today)).Set("yesterday", std::move(yesterday));
    map.Set("average_income", D::Number(world->m_averageIncome));
    map.Set("average_costs", D::Number(world->m_averageCost));
    map.Set("average_profit", D::Number(world->m_averageProfit));
    map.Set("total_fines", D::Number(world->m_totalFines));
    return map;
}

ScriptData QueryResort()
{
    const world::World* world = game::GetWorld();
    const object::Manager* manager = game::GetObjectManager();
    if (!world || !manager) return {};
    double sums[7] = {};
    int guests = 0;
    for (const object::Base* base : manager->m_guests) {
        if (!base) continue;
        const auto& guest = static_cast<const object::Guest&>(*base);
        for (int i = 0; i < 7; ++i) sums[i] += guest.m_opinion[i];
        ++guests;
    }
    D opinions = D::Map();
    for (int i = 0; i < 7; ++i) opinions.Set(kOpinions[i], D::Number(guests > 0 ? sums[i] / guests : 0.0));
    D map = D::Map();
    // World::ResortRating counts its calls for the tests, so the pure function behind it is used.
    map.Set("rating", D::Number(world_queries::GetResortRating(*world)));
    map.Set("guests", D::Number(guests));
    map.Set("opinions", std::move(opinions));
    map.Set("litter", D::Number(world->m_numLitter));
    D unhappy = D::Map();
    unhappy.Set("today", D::Number(world->m_todayGuestUnhappyDepart[0] + world->m_todayGuestUnhappyDepart[1]));
    unhappy.Set("total", D::Number(world->m_totalGuestUnhappyDepart[0] + world->m_totalGuestUnhappyDepart[1]));
    map.Set("unhappy_leavers", std::move(unhappy));
    D disasters = D::List();
    if (const disaster::Manager* events = world->m_eventManager)
        for (const int index : events->active)
            if (index >= 0 && index < static_cast<int>(events->schedule.size())) {
                const int type = events->schedule[static_cast<size_t>(index)].type;
                const char* mod = disaster::event_facade::KindKey(type);
                disasters.Add(D::Text(type >= 0 && type < static_cast<int>(std::size(kDisasters)) ? kDisasters[type]
                                : *mod                                                            ? mod
                                                                                                  : "other"));
            }
    map.Set("disasters", std::move(disasters));
    D objectives = D::List();
    for (const uint32_t status : world->m_objectiveStatus) objectives.Add(D::Bool(status == 1));
    map.Set("objectives", std::move(objectives));
    return map;
}

ScriptData QueryBuilding(uint32_t id)
{
    const world::World* world = game::GetWorld();
    const object::Manager* manager = game::GetObjectManager();
    if (!world || !manager) return {};
    const object::Building* building = FindBuilding(*manager, id);
    if (!building) return {};
    D map = D::Map();
    map.Set("id", D::Number(building->m_id));
    map.Set("key", D::Text(building->m_definition ? building->m_definition->m_key : std::string()));
    SetTile(map, *building);
    map.Set("state", D::Number(building->m_state));
    map.Set("open", D::Bool(building->m_OpenStatus == 0));
    map.Set("closed_by_player", D::Bool(building->m_userClose != 0));
    map.Set("closed_for_power", D::Bool(building->m_closedForPower != 0));
    // 0..1; 1 for a finished building, which has no job any more.
    const double progress =
            world->m_constructionManager ? construction::BuildProgress(*world->m_constructionManager, static_cast<int>(id)) : 1.0;
    map.Set("construction", D::Number(progress));
    map.Set("repair_state", D::Number(building->m_RepairState));
    map.Set("broken", D::Bool(building->m_RepairState == 3));
    const auto* queue = static_cast<const object::BuildingQueue*>(building->m_queue);
    map.Set("queue", D::Number(queue ? static_cast<double>(queue->m_qlQueue.size()) : 0.0));
    map.Set("guests_inside", D::Number(building->m_NumGuests));
    D prices = D::List();
    if (building->m_definition)
        for (int i = 0; i < std::min(building->m_definition->m_NumCommodities, 5); ++i) prices.Add(D::Number(building->m_Commod_Price[i]));
    map.Set("prices", std::move(prices));
    map.Set("income_today", D::Number(building->m_incomeToday));
    map.Set("costs_today", D::Number(building->m_costToday));
    map.Set("profit_today", D::Number(building->m_profitToday));
    // The catalog's power figure: what the building draws, negative for a generator's output.
    map.Set("power", D::Number(building->m_definition ? building->m_definition->m_Power : 0));
    D staff = D::List();
    const int serving = std::clamp(building->m_numMalestaff + building->m_numFemalestaff, 0, 10);
    for (int i = 0; i < serving; ++i) staff.Add(D::Number(building->m_staff[i]));
    for (int i = 0; i < std::clamp(building->m_NumNonServestaff, 0, 10); ++i) staff.Add(D::Number(building->m_NonServeStaff[i]));
    map.Set("staff", std::move(staff));
    return map;
}

ScriptData QueryGuests(const GuestQuery& query)
{
    const object::Manager* manager = game::GetObjectManager();
    if (!manager) return {};
    D list = D::List();
    int skip = query.offset;
    const int limit = std::clamp(query.limit, 0, kMaxGuestPage);
    for (const object::Base* base : manager->m_guests) {
        if (static_cast<int>(list.items.size()) >= limit) break;
        if (!base) continue;
        const auto& guest = static_cast<const object::Guest&>(*base);
        if (!Matches(guest, query)) continue;
        if (skip > 0) {
            --skip;
            continue;
        }
        list.Add(GuestInfo(guest));
    }
    return list;
}

ScriptData QueryGuest(uint32_t id)
{
    const object::Manager* manager = game::GetObjectManager();
    if (!manager) return {};
    for (const object::Base* base : manager->m_guests)
        if (base && base->m_id == id) return GuestInfo(static_cast<const object::Guest&>(*base));
    return {};
}

ScriptData QueryStaff()
{
    const object::Manager* manager = game::GetObjectManager();
    if (!manager) return {};
    D list = D::List();
    for (const object::Base* base : manager->m_others) {
        if (!base || !IsStaff(*base)) continue;
        const auto& staff = static_cast<const object::Staff&>(*base);
        D map = D::Map();
        map.Set("id", D::Number(staff.m_id));
        map.Set("profession", D::Text(Profession(staff.m_type)));
        map.Set("key", D::Text(staff.m_staffDefinition ? staff.m_staffDefinition->m_key : std::string()));
        map.Set("name", D::Text(staff.m_Name));
        SetTile(map, staff);
        map.Set("home", D::Number(staff.m_HomeID)); // the building's id, -1 for none
        map.Set("shift_start", D::Number(staff.m_StartTime)).Set("shift_end", D::Number(staff.m_EndTime));
        map.Set("wage", D::Number(staff.m_Wage));
        map.Set("happiness", D::Number(staff.m_happiness));
        map.Set("state", D::Number(staff.m_state));
        map.Set("directed_to", D::Number(staff.m_DirectStaff ? staff.m_GotoObject : 0));
        list.Add(std::move(map));
    }
    return list;
}

ScriptData QueryModVar(const std::string& mod, const std::string& name)
{
    const world::World* world = game::GetWorld();
    if (!world || !world->m_worldScriptHost) return {};
    const auto& vars = world->m_worldScriptHost->SharedModVars();
    const auto modIt = vars.find(mod);
    if (modIt == vars.end()) return {};
    const auto varIt = modIt->second.find(name);
    if (varIt == modIt->second.end()) return {};
    return D::Number(varIt->second);
}

ScriptData QueryObjectParam(uint32_t object, const std::string& mod, const std::string& key)
{
    const object::Manager* manager = game::GetObjectManager();
    if (!manager) return {};
    const object::Base* found = object::object_manager::ObjectById(const_cast<object::Manager*>(manager), object);
    if (!found) return {};
    const std::optional<int32_t> value = object_params::Get(*found, mod, key);
    return value ? D::Number(*value) : D();
}

} // namespace obl::mods
