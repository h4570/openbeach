#include "game/mods/game_queries.h"

#include "game/construction/construction_queries.h"
#include "game/construction/construction_state.h"
#include "game/events/event_state.h"
#include "game/game/game_accessors.h"
#include "game/map/grid_areas.h"
#include "game/map/grid_math.h"
#include "game/map/grid_state.h"
#include "game/objects/building_queries.h"
#include "game/objects/building_queue_state.h"
#include "game/objects/building_upgrade.h"
#include "game/objects/guest_desire_names.h"
#include "game/objects/guest_leave_reason.h"
#include "game/objects/guest_query_details.h"
#include "game/objects/object_building.h"
#include "game/objects/object_guest.h"
#include "game/objects/object_manager_state.h"
#include "game/objects/object_scenery.h"
#include "game/objects/object_shark.h"
#include "game/objects/object_staff.h"
#include "game/objects/scenery_names.h"
#include "game/tables/text_load.h"
#include "game/tables/text_table.h"
#include "game/world/world_params_queries.h"
#include "game/world/world_queries.h"
#include "game/world/world_script_host.h"
#include "game/world/world_state.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <map>
#include <unordered_set>

namespace obl::mods {

namespace {

using D = ScriptData;

// The opinion order of Guest::m_opinion (tables::GuestOpinion).
constexpr const char* kOpinions[7] = {"beauty", "crowding", "attractiveness", "price", "variety", "cleanliness", "safety"};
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

std::string_view StaffProfession(const object::Staff& staff)
{
    using object::ObjectType;
    switch (staff.m_type) {
    case ObjectType::ServiceStaff: return "service";
    case ObjectType::Lifeguard: return "lifeguard";
    case ObjectType::Mechanic: return "mechanic";
    case ObjectType::Rep: return "rep";
    case ObjectType::Builder: return "builder";
    case ObjectType::Cleaner: return "cleaner";
    case ObjectType::SecurityGuard: return "security";
    case ObjectType::CustomStaff:
        if (staff.m_staffDefinition) {
            if (!staff.m_staffDefinition->m_ProfessionGroup.empty()) return staff.m_staffDefinition->m_ProfessionGroup;
            if (!staff.m_staffDefinition->m_key.empty()) return staff.m_staffDefinition->m_key;
        }
        return "custom";
    default: return "other";
    }
}

bool IsFemale(const object::Guest& guest)
{
    return guest.m_definition && guest.m_definition->m_Gender != 0;
}

D GuestInfo(const object::Guest& guest)
{
    D map = D::Map();
    map.Set("id", D::Number(guest.m_id));
    // The catalog key, as every other object query names it.
    map.Set("key", D::Text(guest.m_definition ? guest.m_definition->m_key : std::string()));
    map.Set("gender", D::Text(IsFemale(guest) ? "f" : "m"));
    // The text table holds the language's code-page bytes; scripts read UTF-8.
    const text::Table* texts = guest_leave_reason::TextTable();
    const bool polish = texts && text_load::IsPolish(*texts);
    map.Set("name", D::Text(guest_query_details::Name(guest.m_name, polish)));
    D thoughts = D::List();
    for (const guest_query_details::Thought& thought : guest_query_details::Thoughts(guest.m_Thoughts, texts, polish))
        thoughts.Add(D::Map().Set("key", D::Text(thought.key)).Set("text", D::Text(thought.text)));
    map.Set("thoughts", std::move(thoughts));
    const guest_leave_reason::Reason leaveReason = guest_leave_reason::ForQuery(guest);
    if (leaveReason != guest_leave_reason::Reason::None) map.Set("leave_reason", D::Text(guest_leave_reason::Name(leaveReason)));
    SetTile(map, guest);
    map.Set("happiness", D::Number(guest.m_happiness));
    // The strongest desire or mod need: the largest value above 0; ties go to the pack desire (matching StrongestNeed).
    std::string desireName;
    float desireValue = 0.0f;
    for (int i = 0; i < static_cast<int>(guest_search::kDesireCount); ++i) {
        if (guest.m_desires[i] > desireValue) {
            desireValue = guest.m_desires[i];
            desireName = guest_search::kDesireNames[i];
        }
    }
    if (guest.m_definition) {
        const auto& needs = guest.m_definition->m_Needs;
        for (size_t i = 0; i < needs.size() && i < static_cast<size_t>(tables::kMaxGuestNeeds); ++i) {
            if (needs[i].m_named && guest.m_needs[i] > desireValue) {
                desireValue = guest.m_needs[i];
                desireName = needs[i].m_key;
            }
        }
    }
    if (!desireName.empty()) {
        map.Set("desire", D::Text(std::move(desireName)));
        map.Set("desire_value", D::Number(desireValue));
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

void SetBeerInfo(D& map, const object::Building& building, const tables::WorldParams& params)
{
    if (building.m_BeerType < 0 || static_cast<size_t>(building.m_BeerType) >= params.m_beers.size()) return;
    const auto& def = *building.m_definition;
    const int slot = FindBeerSlot(std::clamp(def.m_NumCommodities, 0, tables::kBuildingCommoditySlots), [&](uint32_t i) {
        const int id = def.m_Commodity[i];
        return id >= 0 && static_cast<size_t>(id) < params.m_commodities.size() ? params.m_commodities[id].m_name.c_str() : "";
    });
    if (slot == kNoBeerSlot) return;
    map.Set("beer_key", D::Text(params.m_beers[building.m_BeerType].m_key));
    map.Set("beer_strength", D::Number(building.m_BeerStrength));
    map.Set("beer_price", D::Number(building.m_Commod_Price[slot]));
}

D QuerySceneryPage(const QueryPage& page, bool litter)
{
    const object::Manager* manager = game::GetObjectManager();
    if (!manager) return {};
    D list = D::List();
    int skip = page.offset;
    const int limit = std::clamp(page.limit, 0, kMaxQueryPage);
    for (const object::Base* base : manager->m_others) {
        if (static_cast<int>(list.items.size()) >= limit) break;
        if (!base || base->m_type != object::ObjectType::Scenery || scenery_names::IsLitter(base->m_Name) != litter) continue;
        if (skip > 0) {
            --skip;
            continue;
        }
        const auto& scenery = static_cast<const object::Scenery&>(*base);
        D map = D::Map();
        map.Set("id", D::Number(scenery.m_id));
        SetTile(map, scenery);
        if (!litter) {
            map.Set("key", D::Text(scenery.m_definition ? scenery.m_definition->m_key : scenery.m_ObjectName));
            map.Set("vandalised", D::Bool(scenery.m_vandalised != 0));
            map.Set("full",
                    D::Bool(scenery_names::IsBin(scenery.m_Name) && scenery.m_definition && scenery.m_definition->m_Capacity > 0 &&
                            scenery.m_NumItems >= scenery.m_definition->m_Capacity));
        }
        list.Add(std::move(map));
    }
    return list;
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
    int female = 0;
    for (const object::Base* base : manager->m_guests) {
        if (!base) continue;
        const auto& guest = static_cast<const object::Guest&>(*base);
        for (int i = 0; i < 7; ++i) sums[i] += guest.m_opinion[i];
        ++guests;
        female += IsFemale(guest);
    }
    D opinions = D::Map();
    for (int i = 0; i < 7; ++i) opinions.Set(kOpinions[i], D::Number(guests > 0 ? sums[i] / guests : 0.0));
    D map = D::Map();
    // World::ResortRating counts its calls for the tests, so the pure function behind it is used.
    map.Set("rating", D::Number(world_queries::GetResortRating(*world)));
    map.Set("guests", D::Number(guests));
    D genderCounts = D::Map();
    genderCounts.Set("male", D::Number(guests - female)).Set("female", D::Number(female));
    map.Set("gender_counts", std::move(genderCounts));
    map.Set("opinions", std::move(opinions));
    map.Set("litter", D::Number(world->m_numLitter));
    D unhappy = D::Map();
    unhappy.Set("today", D::Number(world->m_todayGuestUnhappyDepart[0] + world->m_todayGuestUnhappyDepart[1]));
    unhappy.Set("total", D::Number(world->m_totalGuestUnhappyDepart[0] + world->m_totalGuestUnhappyDepart[1]));
    map.Set("unhappy_leavers", std::move(unhappy));
    D disasters = D::List();
    D shortageBeers = D::List();
    std::unordered_set<int> beerIds;
    const tables::WorldParams* params = world->m_worldParams.get();
    const auto addDisaster = [&](int type, int beer) {
        if (type == 2 && params && beer >= 0 && static_cast<size_t>(beer) < params->m_beers.size() && beerIds.insert(beer).second)
            shortageBeers.Add(D::Text(params->m_beers[beer].m_key));
        const auto* mod = params ? world_params_queries::FindModDisaster(*params, type) : nullptr;
        disasters.Add(D::Text(type >= 0 && type < static_cast<int>(std::size(kDisasters)) ? kDisasters[type]
                        : mod && !mod->m_key.empty()                                      ? mod->m_key.c_str()
                                                                                          : "other"));
    };
    if (const disaster::Manager* events = world->m_eventManager) {
        for (const int index : events->active)
            if (index >= 0 && index < static_cast<int>(events->schedule.size())) {
                const disaster::Event& event = events->schedule[static_cast<size_t>(index)];
                addDisaster(event.type, event.beerType);
            }
        for (const auto& [type, event] : events->runtimeEvents) {
            if (!event.endHour) continue;
            const auto* scheduled = type == 2 ? events->FindScheduledKind(type) : nullptr;
            addDisaster(type, scheduled ? scheduled->beerType : 0);
        }
    }
    map.Set("disasters", std::move(disasters));
    map.Set("shortage_beers", std::move(shortageBeers));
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
    const object::Base* base = manager->Resolve(id);
    if (!base || base->m_id != id || base->m_type != object::ObjectType::Building) return {};
    const auto* building = static_cast<const object::Building*>(base);
    D map = D::Map();
    map.Set("id", D::Number(building->m_id));
    map.Set("kind", D::Text("building"));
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
    map.Set("repair_interval", D::Number(building->m_RepairInterval));
    if (building->m_definition && building->m_definition->m_Traits.ownsSwimmingArea) {
        const map::Grid* grid = game::GetGrid();
        bool valid = false;
        const bool open = grid && grid_areas::IsAreaOpen(*grid, grid_areas::kKindBoth, building->m_InfluenceArea, valid);
        map.Set("beach_open", D::Bool(open));
        if (valid && building->m_InfluenceArea >= 0) map.Set("swimming_area", D::Number(building->m_InfluenceArea));
    }
    if (building->m_definition && world->m_worldParams) SetBeerInfo(map, *building, *world->m_worldParams);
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
    // The instance stat overrides SetBuildingStat writes; a field no mod set is absent, as in the function.
    if (building->m_upgrade) {
        D stats = D::Map();
        for (const building_upgrade::Stat stat :
                {building_upgrade::Stat::Capacity, building_upgrade::Stat::Queue, building_upgrade::Stat::Appeal,
                        building_upgrade::Stat::Income, building_upgrade::Stat::Cost, building_upgrade::Stat::Breakdown}) {
            const int32_t value = building_upgrade::Value(*building, stat);
            if (value != 0) stats.Set(building_upgrade::StatName(stat), D::Number(value));
        }
        if (!stats.fields.empty()) map.Set("stats", std::move(stats));
    }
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
    const int limit = std::clamp(query.limit, 0, kMaxQueryPage);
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
    const object::Base* base = manager->Resolve(id);
    if (!base || base->m_id != id || base->m_type != object::ObjectType::Guest) return {};
    return GuestInfo(static_cast<const object::Guest&>(*base));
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
        map.Set("profession", D::Text(std::string(StaffProfession(staff))));
        map.Set("custom", D::Bool(staff.m_type == object::ObjectType::CustomStaff));
        map.Set("key", D::Text(staff.m_staffDefinition ? staff.m_staffDefinition->m_key : std::string()));
        map.Set("name", D::Text(staff.m_Name));
        SetTile(map, staff);
        if (staff.m_HomeID >= 0) map.Set("home", D::Number(staff.m_HomeID));
        map.Set("shift_start", D::Number(staff.m_StartTime)).Set("shift_end", D::Number(staff.m_EndTime));
        map.Set("wage", D::Number(staff.m_Wage));
        map.Set("happiness", D::Number(staff.m_happiness));
        map.Set("state", D::Number(staff.m_state));
        if (staff.m_DirectStaff && staff.m_GotoObject >= 0) map.Set("directed_to", D::Number(staff.m_GotoObject));
        // The tile rectangle of a work area a mod assigned (absent without one), as the set-staff-work-area command takes it.
        if (const world::World* world = game::GetWorld()) {
            if (const auto found = world->m_staffWorkAreas.find(staff.m_id); found != world->m_staffWorkAreas.end()) {
                D area = D::Map();
                area.Set("left", D::Number(found->second.left)).Set("top", D::Number(found->second.top));
                area.Set("right", D::Number(found->second.right)).Set("bottom", D::Number(found->second.bottom));
                map.Set("work_area", std::move(area));
            }
        }
        list.Add(std::move(map));
    }
    return list;
}

ScriptData QuerySharks()
{
    const object::Manager* manager = game::GetObjectManager();
    if (!manager) return {};
    D list = D::List();
    for (const object::Base* base : manager->m_others) {
        if (!base || base->m_type != object::ObjectType::Shark) continue;
        const auto& shark = static_cast<const object::Shark&>(*base);
        D map = D::Map();
        map.Set("id", D::Number(shark.m_id));
        SetTile(map, shark);
        // The swimming rectangle in the same tile space as x and y.
        const auto& bounds = shark.m_SwimCircleRect;
        if (const map::Grid* grid = game::GetGrid()) {
            const grid_math::TileXY leftTop =
                    grid_math::WorldPointToTile(grid->m_tileSize, grid->m_width, grid->m_height, bounds[0], bounds[1]);
            const grid_math::TileXY rightBottom =
                    grid_math::WorldPointToTile(grid->m_tileSize, grid->m_width, grid->m_height, bounds[2], bounds[3]);
            D area = D::Map();
            area.Set("left", D::Number(leftTop.x)).Set("top", D::Number(leftTop.y));
            area.Set("right", D::Number(rightBottom.x)).Set("bottom", D::Number(rightBottom.y));
            map.Set("area", std::move(area));
        }
        list.Add(std::move(map));
    }
    return list;
}

ScriptData QueryLitter(const QueryPage& page)
{
    return QuerySceneryPage(page, true);
}

ScriptData QueryScenery(const QueryPage& page)
{
    return QuerySceneryPage(page, false);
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

} // namespace obl::mods
