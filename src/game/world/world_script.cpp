#include "game/game/rng.h"
#include "game/ui/gui_manager_dialogs.h"
#include "game/ui/music_player.h"
#include "game/ui/sound_types.h"
#include "game/ui/sound_api.h"
#include "game/objects/script_value_convert.h"
#include "game/game/game_api.h"
#include "game/game/diagnostics.h"
#include "game/weather/weather_state.h"
#include "game/world/world_script.h"
#include "game/world/world_script_machine.h"
#include "game/objects/script_text.h"
#include "game/world/world_queries.h"
#include "game/objects/building_api.h"
#include "game/objects/building_upgrade.h"
#include "game/objects/object_registry_api.h"
#include "game/world/world_queries_api.h"
#include "game/events/event_manager.h"
#include "game/weather/weather.h"

#include "game/map/grid_areas.h"
#include "game/map/grid_state.h"
#include "game/game/game_accessors.h"
#include "game/world/world_script_host_game.h"
#include "game/world/world_script_api.h"
#include "game/world/world_script_effects.h"
#include "game/ferry/ferry.h"
#include "game/map/path_queries.h"
#include "game/repair/repair_state.h"
#include "game/game/scenario_outcome.h"
#include "game/ui/font.h"
#include "game/ui/gui_manager_types.h"
#include "game/ui/gui_types.h"
#include "game/ui/sprite.h"
#include "game/objects/object_moving.h"
#include "game/objects/object_guest.h"
#include "game/objects/guest_leave_reason.h"
#include "game/tables/world_params_leaves.h"
#include "game/world/world_script_types.h"
#include "game/objects/object_building.h"
#include "game/objects/object_scenery.h"
#include "core/ascii_case.h"
#include "core/log.h"
#include "game/objects/script_arith.h"
#include "game/objects/script_message.h"
#include "game/world/world_script_delegate.h"
#include "core/call_counter.h"
#include "game/messages/message_handler.h"
#include "game/world/world_params.h"
#include "game/tables/building_behavior.h"
#include "game/objects/object_manager_queries.h"
#include "game/world/world_control.h"
#include "game/world/world_receive.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <deque>
#include <initializer_list>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include "game/ui/map_view_math.h"
#include "game/ui/map_view.h"

namespace obl::world {
namespace {

using object::Building;
using object::Guest;
using script::ScriptValue;
using world_data::World;

// Active mod world script context while running a mod's scripts/world/*.wsc command list.
// Null when the scenario's own world.wsc is executing (all Flag<n>/Var<n>/ChangeState route to World).
struct ActiveModScript {
    world_script::ModWorldScript* mod = nullptr;
    uint32_t index = 0;
};
ActiveModScript g_activeMod;
const world_script::WorldEventContext* g_activeEvent = nullptr;
// Script text ids refer to addresses. Reuse one buffer for the duration of a handler.
std::array<char, building_upgrade::kBuildingNameBytes + 1> g_eventText{};

void SetEventText(const world_script::WorldEventContext* context)
{
    const std::string_view text = context ? std::string_view(context->text) : std::string_view{};
    const size_t count = std::min(text.size(), g_eventText.size() - 1);
    std::copy_n(text.begin(), count, g_eventText.begin());
    g_eventText[count] = 0;
}
// The registers (Arg1..Arg4, Result) and the guest selection of the mod world functions for the run in progress.
world_script_effects::Registers g_modRegisters;

class ScopedModScript {
public:
    // Each run of a mod script starts with empty registers; a run inside another one (an event a function raises) leaves the outer run's alone.
    ScopedModScript(world_script::ModWorldScript* mod, uint32_t index) : m_previous(g_activeMod), m_registers(std::move(g_modRegisters))
    {
        g_activeMod = {mod, index};
        g_modRegisters = {};
    }
    ~ScopedModScript()
    {
        g_activeMod = m_previous;
        g_modRegisters = std::move(m_registers);
    }
    ScopedModScript(const ScopedModScript&) = delete;
    ScopedModScript& operator=(const ScopedModScript&) = delete;

private:
    ActiveModScript m_previous;
    world_script_effects::Registers m_registers;
};

class ScopedEventContext {
public:
    explicit ScopedEventContext(const world_script::WorldEventContext* context) : m_previous(g_activeEvent)
    {
        g_activeEvent = context;
        SetEventText(context);
    }
    ~ScopedEventContext()
    {
        g_activeEvent = m_previous;
        SetEventText(m_previous);
    }
    ScopedEventContext(const ScopedEventContext&) = delete;
    ScopedEventContext& operator=(const ScopedEventContext&) = delete;

private:
    const world_script::WorldEventContext* m_previous;
};

bool SplitSharedModVar(const char* raw, std::string& modId, std::string& varName)
{
    if (!raw) return false;
    const char* dot = std::strchr(raw, '.');
    if (!dot || dot == raw || dot[1] == '\0') return false;
    modId.assign(raw, static_cast<size_t>(dot - raw));
    varName.assign(dot + 1);
    return true;
}

// Types of a script value (Entity::getValue uses the same numbers).
constexpr int32_t kByte = 0, kString = 1, kInt = 2, kFloat = 3;

// Class bytes of object_manager::CountByClass behind CleanerCount ... RepCount.
constexpr char kClassCleaner = 0xb, kClassMechanic = 8, kClassSecurity = 0xc, kClassLifeguard = 7, kClassRep = 9;
// RepairState of a broken building that waits for a mechanic; AllBuildingsOperating looks for it.
constexpr int kRepairStateBroken = 3;
// Guest states counted by GuestPartyCount (party / dancing states).
constexpr int kGuestStateParty1 = 0x1e, kGuestStateParty2 = 0x3f;
using BuildingJobTest = bool (*)(const Building*);
const BuildingJobTest kHasBuildJob{&object::building_api::HasBuildJob};
const BuildingJobTest kHasDemolishJob{&object::building_api::HasDemolishJob};

int32_t FloatBits(float value)
{
    int32_t bits;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

// A byte result leaves the upper three bytes as they were in the `data` argument slot; the interpreter
// only reads the low byte; preserve the full result for callers that observe the entire word.
int32_t ByteResult(bool value, const int32_t* data)
{
    return static_cast<int32_t>((reinterpret_cast<uintptr_t>(data) & ~uintptr_t{0xff}) | (value ? 1u : 0u));
}

Building* BuildingAt(const object::Manager& objects, uint32_t i)
{
    return static_cast<Building*>(objects.m_buildings[i]);
}

Guest* GuestAt(const object::Manager& objects, uint32_t i)
{
    return static_cast<Guest*>(objects.m_guests[i]);
}

// Finished buildings of a list: neither under construction nor being demolished. `onlyBuiltByUser` is the BarsBuilt variant that also
// requires the player to have built it.
int CountReady(object::Base* const* list, uint32_t count, bool onlyBuiltByUser)
{
    int ready = 0;
    for (uint32_t i = 0; i < count; ++i) {
        auto* building = static_cast<Building*>(list[i]);
        if (kHasBuildJob(building) || kHasDemolishJob(building)) continue;
        if (onlyBuiltByUser && !building->m_builtByUser) continue;
        ++ready;
    }
    return ready;
}

// Finished instances of one building name (a script's key).
int CountReady(const char* name, bool onlyBuiltByUser)
{
    const auto list = object::object_manager::FindObjectsByName(game::GetObjectManager(), name);
    return CountReady(list.data(), static_cast<uint32_t>(list.size()), onlyBuiltByUser);
}

// Average of one opinion slot over all guests, double style: the sum and the quotient are 53-bit values rounded to float on
// the store. The result is also cached in the World (the GUI reads the cache), even when there are no guests.
float AverageOpinion(const object::Manager& objects, int slot)
{
    double sum = 0.0;
    for (uint32_t i = 0; i < objects.m_guests.size(); ++i) sum += GuestAt(objects, i)->m_opinion[slot];
    if (objects.m_guests.size() != 0) sum = sum / static_cast<int32_t>(objects.m_guests.size());
    return static_cast<float>(sum);
}

ScriptValue Average(World& world, int slot, float& cache)
{
    cache = AverageOpinion(*world.m_objectManager, slot);
    return {kFloat, FloatBits(cache)};
}

// ResortRating (and world::GetResortRating): mean happiness x 100 truncated, 100 from 96 up. The unsigned comparison sends
// negative results to 100 as well.
int ResortRating(const object::Manager& objects)
{
    if (objects.m_guests.size() == 0) return 0;
    double sum = 0.0;
    for (uint32_t i = 0; i < objects.m_guests.size(); ++i) sum += GuestAt(objects, i)->m_happiness;
    double scaled = sum / static_cast<int32_t>(objects.m_guests.size()) * 100.0f;
    uint32_t rating = static_cast<uint32_t>(static_cast<int32_t>(static_cast<int64_t>(scaled)));
    return rating >= 0x60u ? 100 : static_cast<int>(rating);
}

ScriptValue AllBuildingsOperating(const World& world, const int32_t* data)
{
    const object::Manager& objects = *world.m_objectManager;
    bool operating = true;
    for (uint32_t i = 0; operating && i < objects.m_buildings.size(); ++i)
        operating = BuildingAt(objects, i)->m_RepairState != kRepairStateBroken;
    return {kByte, ByteResult(operating, data)};
}

// DiffConstructCount: distinct definitions among the buildings the player built.
ScriptValue DiffConstructCount(World& world)
{
    const object::Manager& objects = *world.m_objectManager;
    std::set<const void*> definitions;
    for (uint32_t i = 0; i < objects.m_buildings.size(); ++i) {
        const Building* building = BuildingAt(objects, i);
        if (building->m_builtByUser) definitions.insert(building->m_definition);
    }
    world.m_diffBuildingsConstructed = static_cast<int>(definitions.size());
    return {kInt, world.m_diffBuildingsConstructed};
}

// BuildTreeExist: every allowed building type has a finished instance. The number of missing types is cached.
ScriptValue BuildTreeExist(World& world, const int32_t* data)
{
    const tables::WorldParams* params = game::GetWorldParams();
    bool allExist = true;
    int present = 0;
    for (int i = 0; i < world.m_numValidBuildings; ++i) {
        const tables::BuildingDef& def = params->m_buildings[world.m_validBuildingIDs[i]];
        if (CountReady(def.m_key.c_str(), false) == 0)
            allExist = false;
        else
            ++present;
    }
    world.m_buildingsLeftToBuild = world.m_numValidBuildings - present;
    return {kByte, ByteResult(allExist, data)};
}

ScriptValue BarsBuilt(World& world)
{
    int total = 0;
    // Every building with the counts_as_bar trait (pack bars and mod bars), in list order.
    const auto list = obl::object_manager::FindBuildingsByTrait(*game::GetObjectManager(), &BuildingTraits::countsAsBar);
    total += CountReady(list.data(), static_cast<uint32_t>(list.size()), true);
    world.m_barsConstructed = total;
    return {kInt, total};
}

ScriptValue GuestPartyCount(World& world)
{
    const object::Manager& objects = *world.m_objectManager;
    int count = 0;
    for (uint32_t i = 0; i < objects.m_guests.size(); ++i) {
        int state = GuestAt(objects, i)->m_state;
        if (state == kGuestStateParty1 || state == kGuestStateParty2) ++count;
    }
    world.m_partyCount = count;
    return {kInt, count};
}

ScriptValue GuestPissedCount(World& world)
{
    const object::Manager& objects = *world.m_objectManager;
    int count = 0;
    for (uint32_t i = 0; i < objects.m_guests.size(); ++i)
        if (GuestAt(objects, i)->m_drunk > 0.5f) ++count;
    world.m_pissedCount = count;
    return {kInt, count};
}

} // namespace

ScriptValue GetScriptValue(World& world, int key, const int32_t* data)
{
    object::Manager* objects = world.m_objectManager;
    // Flag<n>/Var<n>/ScenarioObj<n> index with the parsed number and no range check; the scripts keep it in range.
    auto index = [data]() { return *data; };
    switch (key) {
    case 0x36: return {kString, script::text::Id(reinterpret_cast<const char*>(data))}; // "text": the data is the text, the value its id
    case 0xb9: return {kInt, world.m_numGuests}; // GuestCount
    case 0xba: return {kInt, world.m_repairManager->breakdownCount};
    case 0xbb: return {kInt, world.m_repairManager->vandalismCount};
    case 0xbc: { // Flag<n>
        const int32_t flags = g_activeMod.mod ? g_activeMod.mod->scriptFlags : world.m_scriptFlags;
        return {kInt, flags & static_cast<int32_t>(1u << (index() & 31))};
    }
    case 0xbd: return {kInt, object::object_manager::CountByClass(objects, kClassCleaner)};
    case 0xbe: return {kInt, object::object_manager::CountByClass(objects, kClassMechanic)};
    case 0xbf: return {kInt, object::object_manager::CountByClass(objects, kClassSecurity)};
    case 0xc0: return {kInt, object::object_manager::CountByClass(objects, kClassLifeguard)};
    case 0xc1: return {kInt, object::object_manager::CountByClass(objects, kClassRep)};
    case 0xc2: { // Var<n>
        const int32_t n = index();
        if (g_activeMod.mod) return {kInt, (n >= 0 && n < world_script::kWorldScriptVarCount) ? g_activeMod.mod->scriptVars[n] : 0};
        return {kInt, (world.m_scriptVars + 0)[n]};
    }
    case 0xc5: return {kFloat, FloatBits(world.m_demoTime)}; // DemoTime
    case 0xc6: return {kInt, static_cast<int32_t>((world.m_objectiveStatus + 0)[index()])}; // ScenarioObj<n>
    case 0xc7: return {kByte, game::GetGame()->m_sandbox}; // SandBox
    case 0xc8: return {kInt, world.m_numLitter};
    case 0xc9: return {kInt, world.m_totalGuestUnhappyDepart[1] + world.m_totalGuestUnhappyDepart[0]};
    case 0xca: return {kFloat, FloatBits(world.m_incomeToday - world.m_costsToday)}; // ProfitToday
    case 0xcb: return {kInt, world.m_buildingsConstructed};
    case 0xcc: return AllBuildingsOperating(world, data);
    case 0xcd: return GuestPartyCount(world);
    case 0xce: return Average(world, 2, world.m_averageTotty); // GuestTottyLevel
    case 0xcf: return Average(world, 0, world.m_averageBeauty); // GuestBeautyLevel
    case 0xd0: return DiffConstructCount(world);
    case 0xd1: return BuildTreeExist(world, data);
    case 0xd4: return {kInt, CountReady(reinterpret_cast<const char*>(data), false)}; // BuildingCount<BUILDING>
    case 0xd6: return {kInt, world.m_guestsEaten};
    case 0xd7: return {kInt, world.m_guestsDrowned};
    case 0xd8: return {kFloat, FloatBits(world.m_totalFines)};
    case 0xd9: return {kInt, world.m_shagCount};
    case 0xda: return GuestPissedCount(world);
    case 0xdc: return {kFloat, FloatBits(world.m_incomeToday)};
    case 0xdd: return Average(world, 6, world.m_averageSafety); // GuestSafetyLevel
    case 0xde: return BarsBuilt(world);
    case 0xe2: return {kInt, -2}; // Me
    case 0xe8: return {kFloat, *data}; // a number: the float's bits
    case 0xea: return {kFloat, FloatBits(world.m_gameDayTime)}; // GameTime
    case 0xec: return {kInt, ResortRating(*objects)};
    case 0xed: return {kInt, world.m_gameDay};
    case 0xee: return {kFloat, FloatBits(world.m_player->m_cash)}; // PlayerCash
    case world_script::kScriptValueEventKey: return {kString, script::text::Id(g_activeEvent ? g_activeEvent->key.c_str() : "")};
    case world_script::kScriptValueEventObjectId: return {kInt, g_activeEvent ? g_activeEvent->objectId : -1};
    case world_script::kScriptValueEventObjectId2: return {kInt, g_activeEvent ? g_activeEvent->objectId2 : -1};
    case world_script::kScriptValueEventDetailKey:
        return {kString, script::text::Id(g_activeEvent ? g_activeEvent->detailKey.c_str() : "")};
    case world_script::kScriptValueEventText: return {kString, script::text::Id(g_eventText.data())};
    case world_script::kScriptValueEventValue: return {kInt, g_activeEvent ? g_activeEvent->value : 0};
    case world_script::kScriptValueEventLeaveReason: {
        const char* reason = g_activeEvent && g_activeEvent->leaveReason != 0
                ? guest_leave_reason::Name(static_cast<guest_leave_reason::Reason>(g_activeEvent->leaveReason))
                : "";
        return {kString, script::text::Id(reason)};
    }
    case world_script_parse::kScriptValueArg1:
    case world_script_parse::kScriptValueArg1 + 1:
    case world_script_parse::kScriptValueArg1 + 2:
    case world_script_parse::kScriptValueArg4:
    case world_script_parse::kScriptValueResult: {
        if (!g_activeMod.mod) return {kInt, 0};
        const script::ScriptValue value = key == world_script_parse::kScriptValueResult
                ? g_modRegisters.result
                : g_modRegisters.arg[key - world_script_parse::kScriptValueArg1];
        return {value.type, value.bits};
    }
    case world_script::kScriptValueModVar: {
        if (!g_activeMod.mod || !data) return {kInt, 0};
        const auto it = g_activeMod.mod->namedVars.find(reinterpret_cast<const char*>(data));
        return {kInt, it != g_activeMod.mod->namedVars.end() ? it->second : 0};
    }
    case world_script::kScriptValueModOption: // a scenario's own script has no mod and reads 0
        if (!g_activeMod.mod || !data || !world.m_worldScriptHost) return {kInt, 0};
        return {kInt, world.m_worldScriptHost->ModOption(g_activeMod.mod->modId, reinterpret_cast<const char*>(data))};
    case world_script::kScriptValueSharedModVar: {
        std::string modId, varName;
        if (!world.m_worldScriptHost || !SplitSharedModVar(reinterpret_cast<const char*>(data), modId, varName)) return {kInt, 0};
        return {kInt, world.m_worldScriptHost->GetSharedModVar(modId, varName)};
    }
    case world_script::kScriptValueSetVar:
        if (!data || !world.m_worldScriptHost) return {kInt, 0};
        return {kInt, world.m_worldScriptHost->GetSetVar(reinterpret_cast<const char*>(data))};
    case world_script::kScriptValueArrivalWeight: {
        if (!data) return {kInt, 0};
        const char* name = reinterpret_cast<const char*>(data);
        const tables::WorldParams* params = game::GetWorldParams();
        for (const tables::GuestDef& guest : params->m_guests) {
            if (!ascii::EqualsNoCase(guest.m_key, name)) continue;
            const int32_t weight = world.m_worldScriptHost ? world.m_worldScriptHost->ArrivalWeight(guest.m_key, guest.m_ArrivalWeight)
                                                           : guest.m_ArrivalWeight;
            return {kInt, weight};
        }
        return {kInt, 0};
    }
    case world_script::kScriptValueArrivalGenderBias:
        return {kInt, world.m_worldScriptHost ? world.m_worldScriptHost->ArrivalGenderBias() : 0};
    case world_script::kScriptValueArrivalBonus: return {kInt, world.m_worldScriptHost ? world.m_worldScriptHost->ArrivalBonus() : 0};
    default: return {key, static_cast<int32_t>(reinterpret_cast<uintptr_t>(data))};
    }
}

namespace {

// The conversion helpers of the script interpreter (shared with ScriptProgram, src/game/objects/script_value_convert.h):
// ToInt(type, bits) is 0 for kinds other than byte/int/float, a float is truncated; ToFloat converts an int as unsigned.
int32_t ToInt(int type, int32_t bits)
{
    return script_value::ToInt(type, static_cast<uint32_t>(bits));
}

float ToFloat(int type, int32_t bits)
{
    return static_cast<float>(script_value::ToFloat(type, static_cast<uint32_t>(bits)));
}

float BitsToFloat(int32_t bits)
{
    float value;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

// Name -> id lookups of WorldParams; an unknown name is a FatalError of the game, as before.

constexpr float kOneOverTwentyFour = 0.041666668f; // 1/24 as a float, not double: the float rounding is part of the world hashes
constexpr float kNightStartHour = 19.0f;

// GameTime: only while the scenario's STATE_WORLD_STARTUP runs. The day length scales the script's hour to game
// seconds; the night test uses the unrounded double product, the stored fields are rounded to float.
void SetGameTime(World& world, int32_t bits)
{
    auto* script = g_activeMod.mod ? g_activeMod.mod->script.get() : static_cast<world_script::WorldScript*>(world.m_worldScript);
    const uint32_t current = script->m_currentState;
    if (current != static_cast<uint32_t>(WorldScriptFindState(*script, "STATE_WORLD_STARTUP"))) return;
    int32_t dayLength = 0;
    game::game_parameters::GetInt(game::game_parameters::Current(), &dayLength, "iDAY_LENGTH_IN_SECONDS");
    double day = dayLength;
    double seconds = day * kOneOverTwentyFour * BitsToFloat(bits);
    world.m_gameTime = static_cast<float>(seconds);
    double hour = 24.0f / day * seconds;
    float hourStored = static_cast<float>(hour);
    world.m_gameDayTime = hourStored;
    world.m_previousDayTime = hourStored;
    world.m_lastGameDayTime = hourStored;
    static_cast<audio::MusicPlayer*>(game::GetGuiManager()->m_musicPlayer)->SetNight(hour >= kNightStartHour ? 1 : 0);
}

} // namespace

void SetScriptValue(World& world, int key, const void* index, int type, int32_t bits)
{
    tables::WorldParams* params = game::GetWorldParams();
    // Flag<n>/Var<n>/ScenarioObj<n> index with the parsed number and no range check.
    auto number = [index]() { return *static_cast<const int32_t*>(index); };
    switch (key) {
    case 0xbc: { // Flag<n>: the raw bits are compared as a float, so integer 0 and 0.0 both clear it, NaN clears too
        int32_t bit = static_cast<int32_t>(1u << (number() & 31));
        float value = BitsToFloat(bits);
        int32_t& flags = g_activeMod.mod ? g_activeMod.mod->scriptFlags : world.m_scriptFlags;
        if (value < 0.0f || value > 0.0f)
            flags |= bit;
        else
            flags &= ~bit;
        break;
    }
    case 0xc2: { // Var<n>
        int32_t n = number();
        if (g_activeMod.mod) {
            if (n >= 0 && n < world_script::kWorldScriptVarCount) g_activeMod.mod->scriptVars[n] = ToInt(type, bits);
        } else {
            (world.m_scriptVars + 0)[n] = ToInt(type, bits);
        }
        break;
    }
    case 0xc5: // DemoTime
        world.m_demoTime = ToFloat(type, bits);
        world.m_demoTimeSet = 1;
        break;
    case 0xc6: { // ScenarioObj<n>
        int32_t n = number();
        int32_t status = ToInt(type, bits);
        if (static_cast<int32_t>((world.m_objectiveStatus + 0)[n]) != status) {
            (world.m_objectiveStatus + 0)[n] = static_cast<uint32_t>(status);
            game::GetGuiManager()->InvalidateScenarioObjectives();
        }
        break;
    }
    case 0xd2: { // BeerActive<BEER>
        int beer = world_params::GetBeerId(params, static_cast<const char*>(index));
        params->m_beers[beer].m_scriptFlag = ToInt(type, bits) != 0 ? 1 : 0;
        break;
    }
    case 0xd3: { // DefaultBeer<BUILDING>: the value is the beer's name here, not a number
        int beer = world_params::GetBeerId(params, script::text::Of(bits));
        int building = world_params::GetBuildingId(params, static_cast<const char*>(index));
        params->m_buildings[building].m_DefaultBeer = beer;
        break;
    }
    case 0xd5: { // EventActive<SHOW>
        int event = world_params::GetEventId(params, static_cast<const char*>(index));
        params->m_events[event].m_available = ToInt(type, bits) != 0 ? 1 : 0;
        break;
    }
    case 0xdb: // WeatherDayOffset
        game::GetWeather()->m_dayOffset = ToInt(type, bits);
        break;
    case 0xdf: // DisasterDayOffset
        disaster::event_facade::Current()->dayOffset = ToInt(type, bits);
        break;
    case 0xea: // GameTime
        SetGameTime(world, bits);
        break;
    case 0xee: // PlayerCash
        world.m_player->m_cash = ToFloat(type, bits);
        break;
    case world_script_parse::kScriptValueArg1:
    case world_script_parse::kScriptValueArg1 + 1:
    case world_script_parse::kScriptValueArg1 + 2:
    case world_script_parse::kScriptValueArg4:
    case world_script_parse::kScriptValueResult:
        if (g_activeMod.mod) {
            script::ScriptValue& reg = key == world_script_parse::kScriptValueResult
                    ? g_modRegisters.result
                    : g_modRegisters.arg[key - world_script_parse::kScriptValueArg1];
            reg = {type, bits};
        }
        break;
    case world_script::kScriptValueModVar:
        if (g_activeMod.mod && index) g_activeMod.mod->namedVars[static_cast<const char*>(index)] = ToInt(type, bits);
        break;
    case world_script::kScriptValueSharedModVar: {
        std::string modId, varName;
        if (world.m_worldScriptHost && SplitSharedModVar(static_cast<const char*>(index), modId, varName))
            world.m_worldScriptHost->SetSharedModVar(modId, varName, ToInt(type, bits));
        break;
    }
    case world_script::kScriptValueSetVar:
        if (index && world.m_worldScriptHost && !world.m_worldScriptHost->ScenarioSetId().empty())
            world.m_worldScriptHost->SetSetVar(static_cast<const char*>(index), ToInt(type, bits));
        break;
    case world_script::kScriptValueArrivalWeight: {
        if (!world.m_worldScriptHost || !index) break;
        const char* name = static_cast<const char*>(index);
        for (const tables::GuestDef& guest : params->m_guests) {
            if (!ascii::EqualsNoCase(guest.m_key, name)) continue;
            const int32_t clamped = std::clamp(ToInt(type, bits), 0, ferry::kMaxArrivalWeight);
            world.m_worldScriptHost->SetArrivalWeight(guest.m_key, clamped, guest.m_ArrivalWeight);
            break;
        }
        break;
    }
    case world_script::kScriptValueArrivalBonus: {
        if (!world.m_worldScriptHost) break;
        const int32_t clamped = std::clamp(ToInt(type, bits), ferry::kMinArrivalBonus, ferry::kMaxArrivalBonus);
        world.m_worldScriptHost->SetArrivalBonus(clamped);
        break;
    }
    case world_script::kScriptValueArrivalGenderBias:
        if (world.m_worldScriptHost)
            world.m_worldScriptHost->SetArrivalGenderBias(
                    std::clamp(ToInt(type, bits), -ferry::kMaxArrivalGenderBias, ferry::kMaxArrivalGenderBias));
        break;
    default: break;
    }
}

namespace {

// The condition operator numbers of the parser (the `op` of EvalCondition; `&&` and `||` are the first two).
constexpr int32_t kOpAnd = 0, kOpOr = 1, kOpGreater = 2, kOpLess = 3, kOpEqual = 4, kOpLessEqual = 5, kOpGreaterEqual = 6, kOpNotEqual = 7;
// Right-hand keys with a meaning of their own: a quoted text (the same key 0x36 GetScriptValue answers with the text)
// and "no right operand" for a bare `If ( value )`.
constexpr int32_t kTextKey = 0x36, kNoRightOperand = 0x110;

// A script value read as a float comes back without rounding (an int is loaded as an unsigned 64-bit value), and the
// interpreter keeps the right-hand operand of a comparison at that width; a double holds every such value exactly.
double ToFloatWide(int type, int32_t bits)
{
    return script_value::ToFloat(type, static_cast<uint32_t>(bits));
}

// Compare of the right value against the stored left float: below = right < left, equal = right == left; an
// unordered pair sets both, so a NaN counts as "less" and as "equal" for the tests below.
struct Ordering {
    bool below, equal;
};

Ordering Compare(double right, float left)
{
    if (std::isnan(right) || std::isnan(left)) return {true, true};
    return {right < left, right == left};
}

} // namespace

bool EvalCondition(World& world, int32_t leftKey, int32_t* leftData, int32_t rightKey, int32_t* rightData, int32_t op)
{
    if (rightKey == kNoRightOperand) { // `If ( value )`: true for a non-zero byte/int/float, never for a string
        const ScriptValue value = GetScriptValue(world, leftKey, leftData);
        switch (value.type) {
        case kByte: return static_cast<uint8_t>(value.bits) != 0;
        case kInt: return value.bits != 0;
        case kFloat: return !Compare(0.0, BitsToFloat(value.bits)).equal; // a compare with 0.0
        default: return false;
        }
    }
    if (rightKey == kTextKey) { // a quoted text on the right: only == and != exist, the left side's bits are the text's id
        if (op != kOpEqual && op != kOpNotEqual) return false;
        const ScriptValue left = GetScriptValue(world, leftKey, leftData);
        const bool same = ascii::EqualsNoCase(script::text::Of(left.bits), reinterpret_cast<const char*>(rightData));
        return op == kOpEqual ? same : !same;
    }
    if (op < kOpAnd || op > kOpNotEqual) return false;
    // Both sides are evaluated first (the queries cache values in the World), then compared.
    const ScriptValue left = GetScriptValue(world, leftKey, leftData);
    const ScriptValue right = GetScriptValue(world, rightKey, rightData);
    if (op == kOpAnd) return ToInt(left.type, left.bits) != 0 && ToInt(right.type, right.bits) != 0;
    if (op == kOpOr) return ToInt(left.type, left.bits) != 0 || ToInt(right.type, right.bits) != 0;
    const Ordering c = Compare(ToFloatWide(right.type, right.bits), ToFloat(left.type, left.bits));
    switch (op) {
    case kOpGreater: return c.below;
    case kOpLess: return !c.below && !c.equal;
    case kOpEqual: return c.equal;
    case kOpLessEqual: return !c.below;
    case kOpGreaterEqual: return c.below || c.equal;
    default: return !c.equal; // kOpNotEqual
    }
}

namespace {

test::CallCounter g_getCalls("world.get-script-value");

// World fields a query writes besides its answer (the GUI and the scenario read them later), as raw words.
using Caches = std::array<int32_t, 8>;

Caches ReadCaches(const World& w)
{
    Caches c;
    std::memcpy(&c[0], &w.m_diffBuildingsConstructed, 4);
    std::memcpy(&c[1], &w.m_barsConstructed, 4);
    std::memcpy(&c[2], &w.m_buildingsLeftToBuild, 4);
    std::memcpy(&c[3], &w.m_partyCount, 4);
    std::memcpy(&c[4], &w.m_pissedCount, 4);
    std::memcpy(&c[5], &w.m_averageTotty, 4);
    std::memcpy(&c[6], &w.m_averageBeauty, 4);
    std::memcpy(&c[7], &w.m_averageSafety, 4);
    return c;
}

void WriteCaches(World& w, const Caches& c)
{
    std::memcpy(&w.m_diffBuildingsConstructed, &c[0], 4);
    std::memcpy(&w.m_barsConstructed, &c[1], 4);
    std::memcpy(&w.m_buildingsLeftToBuild, &c[2], 4);
    std::memcpy(&w.m_partyCount, &c[3], 4);
    std::memcpy(&w.m_pissedCount, &c[4], 4);
    std::memcpy(&w.m_averageTotty, &c[5], 4);
    std::memcpy(&w.m_averageBeauty, &c[6], 4);
    std::memcpy(&w.m_averageSafety, &c[7], 4);
}

// Returns `out` (the interpreter reads the result through the returned pointer).
int32_t* ReadScriptValueEntry(World* world, int32_t* out, int key, int32_t* data)
{
    g_getCalls.Count();
    ScriptValue value = GetScriptValue(*world, key, data);
    out[0] = value.type;
    out[1] = value.bits;
    return out;
}

// ---- world::SetScriptValue --------------------------------------------------------------------------------------------

test::CallCounter g_setCalls("world.set-script-value");

// Everything world::SetScriptValue can write, as raw words: the World's script/objective/clock fields, the cash, the two
// day offsets, and the beer/show/default-beer tables of WorldParams.
using SetState = std::vector<int32_t>;

// The day/night flag of the music player (MusicPlayer::SetNight stores it first); a stand-in when the GUI has none.
audio::MusicPlayer* MusicPlayerOf()
{
    static audio::MusicPlayer none{};
    auto* gui = game::GetGuiManager();
    return gui && gui->m_musicPlayer ? static_cast<audio::MusicPlayer*>(gui->m_musicPlayer) : &none;
}

// The selected object of the GUI (MoveCamera clears it); a stand-in when the GUI does not exist.
ui::GuiManager* GuiSelectionOf()
{
    static ui::GuiManager none{};
    auto* gui = game::GetGuiManager();
    return gui ? gui : &none;
}

SetState CaptureSetState(const World& w)
{
    SetState s;
    s.push_back(w.m_scriptFlags);
    s.insert(s.end(), w.m_scriptVars, w.m_scriptVars + 0x20);
    s.push_back(FloatBits(w.m_demoTime));
    s.push_back(w.m_demoTimeSet);
    for (uint32_t status : w.m_objectiveStatus) s.push_back(static_cast<int32_t>(status));
    for (float time : {w.m_gameTime, w.m_gameDayTime, w.m_previousDayTime, w.m_lastGameDayTime}) s.push_back(FloatBits(time));
    s.push_back(FloatBits(w.m_player->m_cash));
    s.push_back(game::GetWeather()->m_dayOffset);
    s.push_back(disaster::event_facade::Current()->dayOffset);
    const tables::WorldParams* params = game::GetWorldParams();
    for (const tables::BeerDef& beer : params->m_beers) s.push_back(beer.m_scriptFlag);
    for (const tables::EventDef& event : params->m_events) s.push_back(event.m_available);
    for (const tables::BuildingDef& building : params->m_buildings) s.push_back(building.m_DefaultBeer);
    s.push_back(MusicPlayerOf()->night);
    s.push_back(GuiSelectionOf()->m_selection);
    return s;
}

void RestoreSetState(World& w, const SetState& s)
{
    size_t i = 0;
    auto bits = [&]() { return s[i++]; };
    auto real = [&]() { return BitsToFloat(s[i++]); };
    w.m_scriptFlags = bits();
    for (int32_t& var : w.m_scriptVars) var = bits();
    w.m_demoTime = real();
    w.m_demoTimeSet = static_cast<uint8_t>(bits());
    for (uint32_t& status : w.m_objectiveStatus) status = static_cast<uint32_t>(bits());
    w.m_gameTime = real();
    w.m_gameDayTime = real();
    w.m_previousDayTime = real();
    w.m_lastGameDayTime = real();
    w.m_player->m_cash = real();
    game::GetWeather()->m_dayOffset = bits();
    disaster::event_facade::Current()->dayOffset = bits();
    tables::WorldParams* params = game::GetWorldParams();
    for (tables::BeerDef& beer : params->m_beers) beer.m_scriptFlag = static_cast<uint8_t>(bits());
    for (tables::EventDef& event : params->m_events) event.m_available = static_cast<uint8_t>(bits());
    for (tables::BuildingDef& building : params->m_buildings) building.m_DefaultBeer = bits();
    MusicPlayerOf()->night = bits();
    GuiSelectionOf()->m_selection = bits();
}

void WriteScriptValueEntry(World* world, int key, const void* index, int type, int32_t value)
{
    g_setCalls.Count();
    SetScriptValue(*world, key, index, type, value);
}

// ---- EvalCondition ----------------------------------------------------------------------------------------------------

test::CallCounter g_evalCalls("world.script-eval-condition");

// A member function of the WorldScript (unused), five arguments: the left key/data, the right key/data and the operator, all taken from the `If`
// command's payload.
bool EvaluateConditionEntry(
        world_script::WorldScript*, int32_t leftKey, int32_t* leftData, int32_t rightKey, int32_t* rightData, int32_t op)
{
    g_evalCalls.Count();
    return EvalCondition(*game::GetWorld(), leftKey, leftData, rightKey, rightData, op);
}

// ---- ExecuteCommand --------------------------------------------------------------------------------------

// `ExecuteCommandEntry(ScriptCommand*)` takes the command node as its argument. The `If` command and the runners (RunOnUpdateList, DispatchMessage, Start*) call it for every node.
// Commands the dispatcher executed.
test::CallCounter g_execCalls("world.script-execute-command");

// The two queues the message commands feed (Post delivers at once unless the world is paused, PostDelayed waits `delay` seconds).

int32_t Truncate(int32_t floatBits)
{
    return ToInt(kFloat, floatBits);
}

// The interpreter's queries, writes and conditions, counted like the entry points.
ScriptValue Query(World& world, int key, void* data)
{
    g_getCalls.Count();
    return GetScriptValue(world, key, static_cast<const int32_t*>(data));
}

void Store(World& world, int key, const void* index, ScriptValue value)
{
    g_setCalls.Count();
    SetScriptValue(world, key, index, value.type, value.bits);
}

bool Condition(World& world, const world_script::ScriptIfData& data)
{
    g_evalCalls.Count();
    return EvalCondition(world, data.m_leftKey, data.m_leftData, data.m_rightKey, data.m_rightData, data.m_op);
}

// Add/Minus/Divide/Multiply <variable> <value>: read both sides, combine by the left value's kind, write the left side back.
void ExecuteArithmetic(World& world, script::Arith op, const world_script::ScriptAssignData& data)
{
    const ScriptValue left = Query(world, data.m_leftKey, data.m_leftData);
    const ScriptValue right = Query(world, data.m_rightKey, data.m_rightData);
    Store(world, data.m_leftKey, data.m_leftData, script::Arithmetic(op, left, right, Truncate));
}

// Posts a script message through the game's queues (the entry points). The message words that are not set are zero.
void PostScriptMessage(const script::BuiltMessage& built, const script::SendPlan& plan)
{
    messages::Message message{};
    message.sender = built.sender;
    message.receiver = built.receiver;
    message.type = built.type;
    message.flags = built.flags;
    message.data = built.data;
    auto* handler = messages::message_facade::Current();
    if (plan.delayed)
        messages::message_facade::PostDelayed(handler, &message, plan.delay);
    else
        messages::message_facade::Post(handler, &message);
}

// `Message MT_x <receiver> <data> <flags> [Time t] [MaxTime t]`: three operands become the message (script::BuildMessage), the delay is
// drawn from [Time, MaxTime] when there is a MaxTime.
void ExecuteMessage(World& world, const world_script::WorldScriptMessageData& data)
{
    const ScriptValue receiver = Query(world, data.m_receiver.m_kind, data.m_receiver.m_data);
    const ScriptValue payload = Query(world, data.m_data.m_kind, data.m_data.m_data);
    const ScriptValue flags = Query(world, data.m_flags.m_kind, data.m_flags.m_data);
    const script::BuiltMessage built = script::BuildMessage(data.m_messageId, receiver, payload, flags);
    PostScriptMessage(built, script::PlanMessageSend(data.m_time, data.m_maxTime, game::Rand));
}

// `ChangeState <state> [Time t]`: the state's index (by name, case-sensitive, -1 when the script has no such state) goes to the world script
// as MT_STATECHANGE. The world's silence byte (not the pause flag Post looks at) silences the command while it is set.
void ExecuteChangeState(World& world, const world_script::ScriptChangeStateData& data)
{
    if (world.m_loadingSave) return;
    const auto* script =
            g_activeMod.mod ? g_activeMod.mod->script.get() : static_cast<const world_script::WorldScript*>(world.m_worldScript);
    const int32_t flags = g_activeMod.mod ? static_cast<int32_t>(g_activeMod.index + 1) : 0;
    const script::BuiltMessage message{
            -2, -2, script::kMessageTypeStateChange, flags, script::FindStateIndex(script->m_stateNames, script->m_numStates, data.m_name)};
    PostScriptMessage(message, script::PlanChangeStateSend(data.m_time));
}
} // namespace

int32_t ChangeWorldScriptState(World& world, const char* state)
{
    const auto* script = static_cast<const world_script::WorldScript*>(world.m_worldScript);
    if (!script) return -2;
    if (world.m_loadingSave) return -3;
    const int32_t index = script::FindStateIndex(script->m_stateNames, script->m_numStates, state);
    PostScriptMessage({-2, -2, script::kMessageTypeStateChange, 0, index}, script::PlanChangeStateSend(0.0f));
    return index;
}

namespace {

// The sound the commands play: full volume, flags 1 (a one-shot), no fade-in.
constexpr float kSoundVolume = 1.0f, kSoundFade = 0.0f;
constexpr uint32_t kSoundFlags = 1;
// The dialog opens modal and without a provider.
constexpr uint32_t kMenuModal = 1;

// The hand-over commands call the implementations of the ferry and world modules.
// The world-setup commands' callees: the world's place handler (Create), the object-script host (LoadScript) and the grid's setters (Area, Boat*).
uint32_t* WorldToTile(uint32_t* tile, const float* point)
{
    return ui::MapView::WorldToTile(tile, point);
}

// `PlaySound <name>;`
void ExecutePlaySound(const world_script::ScriptSoundData& data)
{
    audio::CurrentSound()->PlayScaled(data.m_name, kSoundVolume, kSoundFlags, kSoundFade);
}

// `MoveCamera x y <seconds>;`: the GUI drops its selection (the camera leaves the selected object behind), then the map scrolls to the point.
// The selection is real state in the dry run too (the dry-run check compares it); the scroll itself is only logged there.
void ExecuteMoveCamera(const world_script::ScriptCameraData& data)
{
    GuiSelectionOf()->m_selection = -1;
    ui::GetMapView()->ScrollToWorldPoint(data.m_x, data.m_y, data.m_z, data.m_seconds);
}

// `ShowMenu <dialog> [text key];`
void ExecuteShowMenu(const world_script::ScriptMenuData& data)
{
    game::NoteScriptDialog(data.m_name); // the campaign scripts announce a win or loss with this dialog
    game::GetGuiManager()->ShowDialogWithText(data.m_name, data.m_textKey, nullptr, kMenuModal != 0);
}

// ---- hand-over commands (BoatEvent, CircuitPoint, Disaster, Weather) ---------------------------------------------------------
// Each translates its payload (src/game/world/world_script_delegate.h) and calls the owner of the data. No gate byte, no draws, no messages of
// their own: the dry run only logs the call it would make.

// `CircuitPoint <JetSki|PowerBoat> x y;`
void ExecuteCircuitPoint(World& world, const world_script::WorldScriptCircuitData& data)
{
    const script::CircuitCall call = script::CircuitPointCall(data);
    world.AddCircuitPoint(call.circuit, call.x, call.y);
}

// `BoatEvent ...;`: the record goes to the FerryManager, which copies it.
void ExecuteBoatEvent(World& world, const world_script::WorldScriptBoatEventData& data)
{
    const ferry::Boat record = script::BoatEventRecord(data);
    ferry::ferry_facade::AddBoatEvent(world.m_ferryManager, &record);
}

// `Disaster ...;`: the EventManager copies the target's name into the event it keeps.
void ExecuteDisaster(World& world, const world_script::WorldScriptDisasterData& data)
{
    disaster::Event event = script::DisasterEventRecord(data);
    if (event.type >= tables::kFirstModDisaster) {
        // A save keeps the running events by their place in the schedule, which a load rebuilds from the start-up state alone.
        const auto* running =
                g_activeMod.mod ? g_activeMod.mod->script.get() : static_cast<world_script::WorldScript*>(world.m_worldScript);
        if (!running || static_cast<int>(running->m_currentState) != WorldScriptFindState(*running, "STATE_WORLD_STARTUP"))
            game::FatalError(
                    "A world script schedules the disaster %s outside STATE_WORLD_STARTUP", disaster::event_facade::KindKey(event.type));
        const auto& kind = game::GetWorldParams()->m_disasters.at(static_cast<size_t>(event.type - tables::kFirstModDisaster));
        if (event.duration <= 0) event.duration = kind.m_duration;
    }
    disaster::event_facade::AddEvent(disaster::event_facade::Current(), event);
}

// `Weather ...;`
void ExecuteWeather(const world_script::WorldScriptWeatherData& data)
{
    const weather::WeatherEntry entry = script::WeatherEntryRecord(data);
    weather::runtime::InsertEntry(game::GetWeather(), entry);
}

// ---- world-setup commands (Create, LoadScript, Area, BoatPoint, BoatEntry, BoatExit) -----------------------------------------------
// The scenario's start builds the map with them; each ends in one call per object or point (src/game/world/world_script_delegate.h).

void Place(const messages::Message& message, world_script::ScriptPlacement& placement)
{
    messages::Message copy = message; // the callee stamps the time into it
    world::PostPlaceCommand(copy, &placement);
}

// `Create <Scenery|Building|Guest> <type> ...;`
void ExecuteCreate(World& world, const world_script::WorldScriptCreateData& data)
{
    if (world.m_loadingSave) return;
    const messages::Message message = script::CreateMessage(data.m_class);
    world_script::ScriptPlacement placement = script::CreatePlacement(data);
    if (data.m_class == script::kCreateBuilding) {
        Place(message, placement);
        return;
    }
    if (data.m_class != script::kCreateScenery && data.m_class != script::kCreateGuest) {
        game::FatalError("The world script asked to create an unrecognized kind of object"); // the game ends here
        return;
    }
    const map::Grid& grid = *game::GetGrid();
    for (int32_t i = 0; i < data.m_number; ++i) {
        if (script::IsRandomCreate(data)) {
            script::CreatePoint point;
            uint32_t tile[2];
            do {
                point = script::RandomCreatePoint(game::Rand);
                const float position[3] = {point.x, point.y, 0.0f};
                WorldToTile(tile, position);
            } while (!script::IsCreateTile(grid.Cell(tile[0], tile[1]).m_flags));
            if (data.m_class == script::kCreateScenery) { // scenery stands on the tile, a guest at the point
                placement.m_x = static_cast<int32_t>(tile[0]);
                placement.m_y = static_cast<int32_t>(tile[1]);
            } else {
                std::memcpy(&placement.m_x, &point.x, sizeof(point.x));
                std::memcpy(&placement.m_y, &point.y, sizeof(point.y));
            }
        }
        Place(message, placement);
    }
}

// `LoadScript <logic> <path>;`
void ExecuteLoadScript(const world_script::WorldScriptTwoTextsData& data)
{
    game::GetWorldScriptHost()->AddScript(data.m_first, data.m_second);
}

// `Area <Beach|Sea> ...;`: a new area appended to the grid's beach or sea list.
void ExecuteArea(const world_script::WorldScriptAreaData& data)
{
    const world_script::WorldScriptPoint* r = data.m_rectangle;
    const int32_t integers[] = {r[0].m_x, r[0].m_y, r[1].m_x, r[1].m_y, r[2].m_x, r[2].m_y, r[3].m_x, r[3].m_y, script::kAreaLastArgument};
    map::Area area = grid_areas::MakeArea(reinterpret_cast<const uint32_t*>(data.m_points), static_cast<uint32_t>(data.m_count), integers);
    if (data.m_kind == script::kAreaBeach)
        game::GetGrid()->AddBeachArea(std::move(area));
    else
        game::GetGrid()->AddSeaArea(std::move(area));
}

// `BoatPoint x y [Unload|Destroy];`
void ExecuteBoatPoint(const world_script::WorldScriptBoatPointData& data)
{
    game::GetGrid()->AddBoatPoint(data.m_x, data.m_y, data.m_z, data.m_flags);
}

// `BoatEntry x y n dx dy;` / `BoatExit ...`
void ExecuteBoatEnd(bool entry, const world_script::WorldScriptBoatEndpointData& data)
{
    if (entry)
        game::GetGrid()->SetBoatEntry(data.m_x, data.m_y, data.m_z, data.m_number, data.m_dx, data.m_dy);
    else
        game::GetGrid()->SetBoatExit(data.m_x, data.m_y, data.m_z, data.m_number, data.m_dx, data.m_dy);
}

// `Path x y n <direction>;` / `Grass ...`: a run of n tiles.
void ExecuteTiles(World& world, const world_script::WorldScriptTileData& data, uint32_t flags)
{
    if (world.m_loadingSave) return;
    map::Grid* grid = game::GetGrid();
    uint32_t tile[2] = {static_cast<uint32_t>(data.m_x), static_cast<uint32_t>(data.m_y)};
    for (int32_t i = 0; i < data.m_layer; ++i) {
        grid->Cell(tile[0], tile[1]).m_flags |= flags;
        game::GetPathTiles()->RebuildTile(tile[0], tile[1], 0);

        const grid_math::TileXY next = grid->GetNeighbour(tile[0], tile[1], data.m_direction);
        tile[0] = next.x;
        tile[1] = next.y;
    }
}

// The functions of mod world scripts (world_script_effects.h). A load of a save runs the start-up state again, so they do nothing then.
void ExecuteModFunction(World& world, const world_script::ScriptFunctionData& data)
{
    const char* name = "?";
    for (const auto& row : world_script_parse::ModFunctions())
        if (row.id == data.m_function) name = row.name.c_str();
    if (!g_activeMod.mod)
        game::FatalError("A world script failed at line %d: Function %s is for the world scripts of mods", data.m_line, name);
    if (world.m_loadingSave) return;
    const std::string error = world_script_effects::Call(world, *g_activeMod.mod, data.m_function, g_modRegisters);
    if (error.empty()) return;
    game::FatalError("A mod world script failed at line %d: %s scripts/world/%s: Function %s: %s", data.m_line,
            g_activeMod.mod->modId.c_str(), g_activeMod.mod->scriptName.c_str(), name, error.c_str());
}

// Executes one command.
void Execute(World& world, script::ScriptCommand& command)
{
    switch (command.m_opcode) {
    case world_script::kScriptOpFunction: {
        const auto& data = *static_cast<const world_script::ScriptFunctionData*>(command.m_data);
        if (world_script_parse::IsModFunction(data.m_function))
            ExecuteModFunction(world, data);
        else if (data.m_function != world_script::kScriptFunctionDebug)
            world::CallScriptFunction(world, data.m_function);
        break;
    }
    case world_script::kScriptOpMessage:
        ExecuteMessage(world, *static_cast<const world_script::WorldScriptMessageData*>(command.m_data));
        break;
    case world_script::kScriptOpChangeState:
        ExecuteChangeState(world, *static_cast<const world_script::ScriptChangeStateData*>(command.m_data));
        break;
    case world_script::kScriptOpIf: {
        const auto& data = *static_cast<const world_script::ScriptIfData*>(command.m_data);
        const bool holds = Condition(world, data);
        for (script::ScriptCommand* node = holds ? data.m_true : data.m_false; node; node = node->m_next) Execute(world, *node);
        break;
    }
    case world_script::kScriptOpAdd:
    case world_script::kScriptOpMinus:
    case world_script::kScriptOpDivide:
    case world_script::kScriptOpMultiply: {
        const auto& data = *static_cast<const world_script::ScriptAssignData*>(command.m_data);
        // Opcodes 6, 7, 8, 9 are Add, Minus, Divide, Multiply.
        static constexpr script::Arith kOps[] = {script::Arith::Add, script::Arith::Minus, script::Arith::Divide, script::Arith::Multiply};
        ExecuteArithmetic(world, kOps[command.m_opcode - world_script::kScriptOpAdd], data);
        break;
    }
    case world_script::kScriptOpSet: {
        const auto& data = *static_cast<const world_script::ScriptAssignData*>(command.m_data);
        Store(world, data.m_leftKey, data.m_leftData, Query(world, data.m_rightKey, data.m_rightData));
        break;
    }
    case world_script::kScriptOpPlaySound: ExecutePlaySound(*static_cast<const world_script::ScriptSoundData*>(command.m_data)); break;
    case world_script::kScriptOpMoveCamera: ExecuteMoveCamera(*static_cast<const world_script::ScriptCameraData*>(command.m_data)); break;
    case world_script::kScriptOpPath:
        ExecuteTiles(world, *static_cast<const world_script::WorldScriptTileData*>(command.m_data), script::kPathFlags);
        break;
    case world_script::kScriptOpGrass:
        ExecuteTiles(world, *static_cast<const world_script::WorldScriptTileData*>(command.m_data), script::kGrassFlags);
        break;
    case world_script::kScriptOpBoatEvent:
        ExecuteBoatEvent(world, *static_cast<const world_script::WorldScriptBoatEventData*>(command.m_data));
        break;
    case world_script::kScriptOpCircuitPoint:
        ExecuteCircuitPoint(world, *static_cast<const world_script::WorldScriptCircuitData*>(command.m_data));
        break;
    case world_script::kScriptOpDisaster:
        ExecuteDisaster(world, *static_cast<const world_script::WorldScriptDisasterData*>(command.m_data));
        break;
    case world_script::kScriptOpWeather: ExecuteWeather(*static_cast<const world_script::WorldScriptWeatherData*>(command.m_data)); break;
    case world_script::kScriptOpShowMenu: ExecuteShowMenu(*static_cast<const world_script::ScriptMenuData*>(command.m_data)); break;
    case world_script::kScriptOpCreate:
        ExecuteCreate(world, *static_cast<const world_script::WorldScriptCreateData*>(command.m_data));
        break;
    case world_script::kScriptOpLoadScript:
        ExecuteLoadScript(*static_cast<const world_script::WorldScriptTwoTextsData*>(command.m_data));
        break;
    case world_script::kScriptOpArea: ExecuteArea(*static_cast<const world_script::WorldScriptAreaData*>(command.m_data)); break;
    case world_script::kScriptOpBoatPoint:
        ExecuteBoatPoint(*static_cast<const world_script::WorldScriptBoatPointData*>(command.m_data));
        break;
    case world_script::kScriptOpBoatEntry:
    case world_script::kScriptOpBoatExit:
        ExecuteBoatEnd(command.m_opcode == world_script::kScriptOpBoatEntry,
                *static_cast<const world_script::WorldScriptBoatEndpointData*>(command.m_data));
        break;
    case world_script::kScriptOpUndefined: game::FatalError("The world script ran an unrecognized command"); break;
    default: // 3, 5 and anything above 26 (as unsigned) do nothing
        break;
    }
    g_execCalls.Count();
}

} // namespace

void WorldScriptExecute(script::ScriptCommand& command)
{
    Execute(*game::GetWorld(), command);
}

ScenarioScriptScope::ScenarioScriptScope()
    : m_previousMod(g_activeMod.mod), m_previousIndex(g_activeMod.index), m_previousRegisters(std::move(g_modRegisters))
{
    g_activeMod = {};
    g_modRegisters = {};
}

ScenarioScriptScope::~ScenarioScriptScope()
{
    g_activeMod = {m_previousMod, m_previousIndex};
    g_modRegisters = std::move(m_previousRegisters);
}

namespace {
// Runs `run(script)` for each mod world script in load order, with that script's Flag<n>/Var<n>/ChangeState in scope.
template<class Callback> void ForEachMod(World& world, Callback&& run)
{
    if (!world.m_worldScriptHost) return;
    world.m_worldScriptHost->ForEachModWorldScript([&](world_script::WorldScript& script, world_script::ModWorldScript* mod, size_t index) {
        ScopedModScript scope(mod, static_cast<uint32_t>(index));
        run(script);
    });
}
} // namespace

void StartModWorldScripts(World& world)
{
    ForEachMod(world, [](world_script::WorldScript& script) { WorldScriptStartLoadedGame(script); });
}

void RunWorldScriptsOnUpdate(World& world)
{
    if (!world.m_worldScriptHost) {
        WorldScriptRunOnUpdate(*world.m_worldScript);
        return;
    }
    world.m_worldScriptHost->ForEachWorldScript([](world_script::WorldScript& script, world_script::ModWorldScript* mod, size_t index) {
        ScopedModScript scope(mod, static_cast<uint32_t>(index));
        WorldScriptRunOnUpdate(script);
    });
}

bool HasModWorldEventHandlers(const World& world, world_script::WorldEvent event)
{
    return !world.m_loadingSave && world.m_worldScriptHost && world.m_worldScriptHost->HasEventHandlers(event);
}

bool HasModWorldEventHandlers(const World& world, world_script::WorldEvent event, std::string_view key)
{
    if (!HasModWorldEventHandlers(world, event)) return false;
    const auto& host = *world.m_worldScriptHost;
    for (size_t i = 0; i < host.ModWorldScriptCount(); ++i) {
        const auto& script = *host.ModWorldScriptAt(i).script;
        if (!script::CurrentStateInRange(script)) continue;
        for (const auto& handler : script::OnEventHandlers(script, script.m_currentState))
            if (handler.event == event && handler.commands && world_script_parse::MatchesWorldEventFilter(event, handler.filter, key))
                return true;
    }
    return false;
}

void DispatchModWorldEvent(World& world, world_script::WorldEvent event, const world_script::WorldEventContext& context)
{
    if (!world.m_worldScriptHost || world.m_worldScriptHost->ModWorldScriptCount() == 0) return;
    ScopedEventContext eventScope(&context);
    ForEachMod(world, [event, &context](world_script::WorldScript& script) { WorldScriptDispatchEvent(script, event, context); });
}

bool DispatchModWorldEventTo(
        World& world, std::string_view modId, world_script::WorldEvent event, const world_script::WorldEventContext& context)
{
    if (!world.m_worldScriptHost || world.m_worldScriptHost->ModWorldScriptCount() == 0) return false;
    ScopedEventContext eventScope(&context);
    bool delivered = false;
    world.m_worldScriptHost->ForEachModWorldScript([&](world_script::WorldScript& script, world_script::ModWorldScript* mod, size_t index) {
        if (!mod || mod->modId != modId) return;
        ScopedModScript scope(mod, static_cast<uint32_t>(index));
        WorldScriptDispatchEvent(script, event, context);
        delivered = true;
    });
    return delivered;
}

void DispatchModWorldMessage(World& world, const messages::Message& message)
{
    ForEachMod(world, [&message](world_script::WorldScript& script) { WorldScriptDispatch(script, message); });
}

bool ChangeModWorldScriptState(World& world, uint32_t modIndex, uint32_t state)
{
    if (!world.m_worldScriptHost || modIndex >= world.m_worldScriptHost->ModWorldScriptCount()) return false;
    world_script::ModWorldScript& mod = world.m_worldScriptHost->ModWorldScriptAt(modIndex);
    if (!mod.script) return false;
    ScopedModScript scope(&mod, modIndex);
    WorldScriptRunOnExit(*mod.script);
    WorldScriptEnterState(*mod.script, state);
    return true;
}

} // namespace obl::world
