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
#include <iterator>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace obl::world {
namespace {

using object::Building;
using object::Guest;
using script::ScriptValue;

constexpr int kRepairStateBroken = 3;
constexpr int kGuestStateParty1 = 0x1e;
constexpr int kGuestStateParty2 = 0x3f;

Guest* GuestAt(object::Manager& objects, uint32_t i)
{
    return static_cast<Guest*>(objects.m_guests[i]);
}

Building* BuildingAt(object::Manager& objects, uint32_t i)
{
    return static_cast<Building*>(objects.m_buildings[i]);
}

test::CallCounter g_driveGet("world.get-script-value.drive");
test::CallCounter g_driveSet("world.set-script-value.drive");
test::CallCounter g_driveEval("world.script-eval-condition-fixture");
test::CallCounter g_driveExec("world.script-execute-command-fixture");

constexpr int32_t kInt = 2, kFloat = 3;
constexpr int32_t kOpAnd = 0, kOpEqual = 4, kOpNotEqual = 7;

int32_t Truncate(int32_t floatBits)
{
    return script_value::ToInt(kFloat, static_cast<uint32_t>(floatBits));
}
constexpr int32_t kTextKey = 0x36, kNoRightOperand = 0x110;

int32_t FloatBits(float value)
{
    int32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

float BitsToFloat(int32_t bits)
{
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

audio::MusicPlayer* MusicPlayerOf()
{
    static audio::MusicPlayer none{};
    auto* gui = game::GetGuiManager();
    return gui && gui->m_musicPlayer ? static_cast<audio::MusicPlayer*>(gui->m_musicPlayer) : &none;
}

ui::GuiManager* GuiSelectionOf()
{
    static ui::GuiManager none{};
    auto* gui = game::GetGuiManager();
    return gui ? gui : &none;
}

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

using SetState = std::vector<int32_t>;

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

void ExecuteCommandEntry(script::ScriptCommand* command)
{
    WorldScriptExecute(*command);
}

int32_t* ReadScriptValueEntry(World* world, int32_t* out, int key, int32_t* data)
{
    const script::ScriptValue value = GetScriptValue(*world, key, data);
    out[0] = value.type;
    out[1] = value.bits;
    return out;
}

void WriteScriptValueEntry(World* world, int key, const void* data, int type, int32_t value)
{
    SetScriptValue(*world, key, data, type, value);
}

int EvaluateConditionEntry(world_script::WorldScript*, int leftKey, void* leftData, int rightKey, void* rightData, int op)
{
    return EvalCondition(*game::GetWorld(), leftKey, static_cast<int32_t*>(leftData), rightKey, static_cast<int32_t*>(rightData), op) ? 1
                                                                                                                                      : 0;
}

// ---- call-drive ----------------------------------------------------------------------------------------------
// A scenario asks for a handful of variables, so `call-drive` queries every key with every kind of argument against
// the living world, several rounds, each with the guests' and buildings' fields randomized (and restored afterwards;
// nothing runs in between, so the game never sees the changes).

struct GuestState {
    float happiness, drunk, opinion[7];
    int state;
};
struct BuildingState {
    int repairState;
    uint8_t builtByUser;
};

void Drive(int rounds)
{
    World* world = game::GetWorld();
    if (!world || !world->m_objectManager) {
        OBL_LOG("autotest: FAILED call-drive world.get-script-value: no world");
        return;
    }
    object::Manager& objects = *world->m_objectManager;
    const tables::WorldParams* params = game::GetWorldParams();
    std::vector<GuestState> guests(objects.m_guests.size());
    std::vector<BuildingState> buildings(objects.m_buildings.size());
    for (uint32_t i = 0; i < objects.m_guests.size(); ++i) {
        const Guest* g = GuestAt(objects, i);
        std::memcpy(guests[i].opinion, g->m_opinion, sizeof(guests[i].opinion));
        guests[i].happiness = g->m_happiness;
        guests[i].drunk = g->m_drunk;
        guests[i].state = g->m_state;
    }
    for (uint32_t i = 0; i < objects.m_buildings.size(); ++i) {
        buildings[i].repairState = BuildingAt(objects, i)->m_RepairState;
        buildings[i].builtByUser = BuildingAt(objects, i)->m_builtByUser;
    }
    const Caches savedCaches = ReadCaches(*world);

    uint32_t seed = 0x1234567;
    auto next = [&seed]() { return (seed = seed * 1664525u + 1013904223u) >> 8; };
    auto unit = [&next]() { return static_cast<float>(next() & 0xffff) / 65535.0f; };

    // Keys without an argument, then the ones that take an index, a number, a string or a building name.
    static const int plainKeys[] = {0xb9, 0xba, 0xbb, 0xbd, 0xbe, 0xbf, 0xc0, 0xc1, 0xc5, 0xc7, 0xc8, 0xc9, 0xca, 0xcb, 0xcc, 0xcd, 0xce,
            0xcf, 0xd0, 0xd1, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xdc, 0xdd, 0xde, 0xe2, 0xea, 0xec, 0xed, 0xee};
    static const int unlistedKeys[] = {
            0, 0x35, 0x37, 0xb8, 0xc3, 0xc4, 0xd2, 0xd3, 0xd5, 0xdb, 0xdf, 0xe3, 0xe4, 0xe9, 0xeb, 0xef, 0x1000, -1};
    std::vector<std::string> names = {"NO_SUCH_BUILDING", ""};
    for (int i = 0; i < params->m_numBuildings; ++i) names.push_back(params->m_buildings[i].m_key);
    for (const char* bar : {"BEACHBAR", "POOLBAR", "BAR1", "BAR2", "COCKTAIL"}) names.push_back(bar);

    for (int round = 0; round < rounds; ++round) {
        for (uint32_t i = 0; round > 0 && i < objects.m_guests.size(); ++i) {
            Guest* g = GuestAt(objects, i);
            g->m_happiness = round % 3 == 1 ? unit() * 1.2f - 0.1f : unit();
            g->m_drunk = unit();
            for (float& o : g->m_opinion) o = unit();
            uint32_t pick = next() % 4;
            g->m_state = pick == 0 ? kGuestStateParty1 : pick == 1 ? kGuestStateParty2 : guests[i].state;
        }
        for (uint32_t i = 0; round > 0 && i < objects.m_buildings.size(); ++i) {
            BuildingAt(objects, i)->m_builtByUser = round % 2 == 0 || (next() & 1);
            BuildingAt(objects, i)->m_RepairState = (round % 4 == 0 && i == 0) ? kRepairStateBroken : buildings[i].repairState;
        }
        int32_t out[2];
        for (int key : plainKeys) ReadScriptValueEntry(world, out, key, reinterpret_cast<int32_t*>(0x12345678));
        for (int key : unlistedKeys) ReadScriptValueEntry(world, out, key, reinterpret_cast<int32_t*>(0xcafe0000 + round));
        for (int n = 0; n < 34; ++n) {
            int32_t index = n;
            ReadScriptValueEntry(world, out, 0xbc, &index);
            if (n < 0x20) ReadScriptValueEntry(world, out, 0xc2, &index);
            if (n < 4) ReadScriptValueEntry(world, out, 0xc6, &index);
        }
        const float numbers[] = {0.0f, 1.5f, -3.25f, 100000.0f};
        for (float number : numbers) {
            int32_t bits = FloatBits(number);
            ReadScriptValueEntry(world, out, 0xe8, &bits);
        }
        ReadScriptValueEntry(world, out, 0x36, reinterpret_cast<int32_t*>(const_cast<char*>("a quoted text")));
        for (const std::string& name : names)
            ReadScriptValueEntry(world, out, 0xd4, reinterpret_cast<int32_t*>(const_cast<char*>(name.c_str())));
    }

    // ResortRating truncates mean happiness x 100 and saturates from 96: probe both sides of every step of that rule.
    for (float happiness : {-0.5f, 0.0f, 0.5f, 0.9499f, 0.9599f, 0.96f, 0.9601f, 0.9699f, 0.97f, 1.0f, 1.5f, 100.0f}) {
        for (uint32_t i = 0; i < objects.m_guests.size(); ++i) GuestAt(objects, i)->m_happiness = happiness;
        int32_t out[2];
        ReadScriptValueEntry(world, out, 0xec, nullptr);
    }

    for (uint32_t i = 0; i < objects.m_guests.size(); ++i) {
        Guest* g = GuestAt(objects, i);
        std::memcpy(g->m_opinion, guests[i].opinion, sizeof(guests[i].opinion));
        g->m_happiness = guests[i].happiness;
        g->m_drunk = guests[i].drunk;
        g->m_state = guests[i].state;
    }
    for (uint32_t i = 0; i < objects.m_buildings.size(); ++i) {
        BuildingAt(objects, i)->m_RepairState = buildings[i].repairState;
        BuildingAt(objects, i)->m_builtByUser = buildings[i].builtByUser;
    }
    WriteCaches(*world, savedCaches);
}

// Every writable key with every kind of value and index. GameTime needs STATE_WORLD_STARTUP, so the state pointer is
// swapped for the duration of those calls; everything the calls wrote is restored at the end.
void DriveSet(int rounds)
{
    World* world = game::GetWorld();
    if (!world || !world->m_worldScript || !game::GetWeather() || !disaster::event_facade::Current()) {
        OBL_LOG("autotest: FAILED call-drive world.set-script-value: no world");
        return;
    }
    const tables::WorldParams* params = game::GetWorldParams();
    const SetState saved = CaptureSetState(*world);
    auto* script = static_cast<world_script::WorldScript*>(world->m_worldScript);
    const uint32_t savedState = script->m_currentState;
    const uint32_t startup = static_cast<uint32_t>(WorldScriptFindState(*script, "STATE_WORLD_STARTUP"));

    struct Value {
        int type;
        int32_t bits;
    };
    static const char text[] = "text";
    const std::vector<Value> values = {
            {0, 0x1ff},
            {0, 0},
            {2, -5},
            {2, 7},
            {2, 0},
            {3, FloatBits(2.5f)},
            {3, FloatBits(0.0f)},
            {3, FloatBits(-0.0f)},
            {3, 0x7fc00000},
            {3, 1},
            {3, FloatBits(-3.7f)},
            {3, FloatBits(1e10f)},
            {3, FloatBits(9.0f)},
            {3, FloatBits(20.5f)},
            {1, script::text::Id(text)},
            {9, 5},
    };
    for (int round = 0; round < rounds; ++round) {
        for (const Value& v : values) {
            for (int32_t n = 0; n < 34; ++n) {
                WriteScriptValueEntry(world, 0xbc, &n, v.type, v.bits);
                if (n < 0x20) WriteScriptValueEntry(world, 0xc2, &n, v.type, v.bits);
                if (n < 4) WriteScriptValueEntry(world, 0xc6, &n, v.type, v.bits);
            }
            for (int key : {0xc5, 0xee, 0xdb, 0xdf, 0xea, 0xb9, 0xc3, 0xe3, 0x36, 0})
                WriteScriptValueEntry(world, key, nullptr, v.type, v.bits);
            for (int i = 0; i < params->m_numBeers; ++i)
                WriteScriptValueEntry(world, 0xd2, params->m_beers[i].m_key.c_str(), v.type, v.bits);
            for (int i = 0; i < params->m_numEvents; ++i)
                WriteScriptValueEntry(world, 0xd5, params->m_events[i].m_key.c_str(), v.type, v.bits);
        }
        // GameTime during the scenario's startup state.
        script->m_currentState = startup;
        for (float hour : {0.0f, 6.5f, 9.0f, 18.99f, 19.0f, 23.5f, 100.0f, -2.0f})
            WriteScriptValueEntry(world, 0xea, nullptr, 3, FloatBits(hour));
        // A sweep, so that the float rounding of the products is exercised on many different values.
        for (int k = 0; k < 480; ++k) WriteScriptValueEntry(world, 0xea, nullptr, 3, FloatBits(static_cast<float>(k) * 0.0517f - 1.3f));
        script->m_currentState = savedState;
        // DefaultBeer<BUILDING> takes the beer's name as the value.
        for (int b = 0; b < params->m_numBuildings; ++b)
            for (int i = 0; i < params->m_numBeers; ++i)
                WriteScriptValueEntry(
                        world, 0xd3, params->m_buildings[b].m_key.c_str(), 1, script::text::Id(params->m_beers[i].m_key.c_str()));
    }
    script->m_currentState = savedState;
    RestoreSetState(*world, saved);
}

// Every operand kind against every other under every operator (and a few invalid ones): keys with and without data, number
// literals including NaN/-0/infinity, and script variables holding values that round differently as a float (the
// right-hand side is kept unrounded, as a wider register would). The variables and flags are set for the run and restored afterwards.
void DriveEval(int rounds)
{
    World* world = game::GetWorld();
    if (!world || !world->m_objectManager || !world->m_worldScript) {
        OBL_LOG("autotest: FAILED call-drive world.script-eval-condition-fixture: no world");
        return;
    }
    auto* script = static_cast<world_script::WorldScript*>(world->m_worldScript);
    const tables::WorldParams* params = game::GetWorldParams();

    const int32_t savedFlags = world->m_scriptFlags;
    int32_t savedVars[4];
    std::memcpy(savedVars, world->m_scriptVars, sizeof(savedVars));
    const int32_t vars[4] = {0x01000001, -1, 0x7fffffff, 0};
    std::memcpy(world->m_scriptVars, vars, sizeof(vars));
    world->m_scriptFlags = 0x5;

    struct Operand {
        int32_t key;
        int32_t* data;
    };
    static int32_t indices[4] = {0, 1, 2, 3};
    static int32_t numbers[10];
    const float literals[] = {
            0.0f, -0.0f, 1.0f, 1.5f, -3.25f, 16777216.0f, 100000.0f, 4294967296.0f, BitsToFloat(0x7fc00000), BitsToFloat(0x7f800000)};
    for (size_t i = 0; i < std::size(literals); ++i) numbers[i] = FloatBits(literals[i]);
    static std::vector<std::string> names;
    names = {"NO_SUCH_BUILDING"};
    for (int i = 0; i < params->m_numBuildings && i < 3; ++i) names.push_back(params->m_buildings[i].m_key);

    std::vector<Operand> operands;
    for (int key : {0xb9, 0xba, 0xc5, 0xc7, 0xc8, 0xca, 0xcb, 0xcc, 0xcd, 0xce, 0xd0, 0xd1, 0xd8, 0xdc, 0xde, 0xe2, 0xea, 0xec, 0xed, 0xee,
                 0x1000})
        operands.push_back({key, reinterpret_cast<int32_t*>(0x12345678)});
    for (int key : {0xbc, 0xc2, 0xc6})
        for (int32_t& index : indices) operands.push_back({key, &index});
    for (int32_t& number : numbers) operands.push_back({0xe8, &number});
    for (const std::string& name : names) operands.push_back({0xd4, reinterpret_cast<int32_t*>(const_cast<char*>(name.c_str()))});
    // `RandDWORD<n>`/`Random<n>`: the parser keeps a pointer to the int n, the interpreter has no draw for them (no shipped scenario
    // uses one): GetScriptValue passes the pair through and the comparison reads it as a value of an unknown kind.
    static int32_t randomIndices[2] = {7, 0};
    operands.push_back({0xe3, &randomIndices[0]});
    operands.push_back({0xe4, &randomIndices[1]});

    for (int round = 0; round < rounds; ++round) {
        for (const Operand& left : operands) {
            for (const Operand& right : operands)
                for (int32_t op = -1; op <= 8; ++op) EvaluateConditionEntry(script, left.key, left.data, right.key, right.data, op);
            // A bare `If ( value )`: the operator and the right data are ignored.
            for (int32_t op : {0, 3, 7}) EvaluateConditionEntry(script, left.key, left.data, kNoRightOperand, nullptr, op);
        }
        // Text comparisons: the left side is a quoted text as well, so its bits are a valid string.
        static const char* const texts[] = {"Hello", "hello", "HELLO ", "", "Hellp", "hello world"};
        for (const char* left : texts)
            for (const char* right : texts)
                for (int32_t op = -1; op <= 8; ++op)
                    EvaluateConditionEntry(script, kTextKey, reinterpret_cast<int32_t*>(const_cast<char*>(left)), kTextKey,
                            reinterpret_cast<int32_t*>(const_cast<char*>(right)), op);
        // A text on the left against a number (never a string comparison on the right): evaluated as plain values.
        for (const char* left : texts)
            for (int32_t& number : numbers)
                for (int32_t op = kOpAnd; op <= kOpNotEqual; ++op)
                    EvaluateConditionEntry(script, kTextKey, reinterpret_cast<int32_t*>(const_cast<char*>(left)), 0xe8, &number, op);
    }

    world->m_scriptFlags = savedFlags;
    std::memcpy(world->m_scriptVars, savedVars, sizeof(savedVars));
}

// Command trees for `call-drive`: nodes the interpreter walks like the parser's.
class Tree {
public:
    script::ScriptCommand* Assign(int opcode, int leftKey, void* leftData, int rightKey, void* rightData)
    {
        m_assigns.push_back({leftKey, leftData, rightKey, rightData});
        return Node(opcode, &m_assigns.back());
    }
    script::ScriptCommand* Message(int type, int receiverKey, void* receiverData, int dataKey, void* dataData, int flagsKey,
            void* flagsData, float time, float maxTime)
    {
        world_script::WorldScriptMessageData data{};
        data.m_messageId = type;
        data.m_receiver = {receiverKey, receiverData};
        data.m_data = {dataKey, dataData};
        data.m_flags = {flagsKey, flagsData};
        data.m_time = time;
        data.m_maxTime = maxTime;
        m_messages.push_back(data);
        return Node(world_script::kScriptOpMessage, &m_messages.back());
    }
    script::ScriptCommand* ChangeState(const char* name, float time)
    {
        m_changes.push_back({name, time});
        return Node(world_script::kScriptOpChangeState, &m_changes.back());
    }
    script::ScriptCommand* Function(int function)
    {
        m_functions.push_back({function});
        return Node(world_script::kScriptOpFunction, &m_functions.back());
    }
    script::ScriptCommand* If(script::ScriptCommand* whenTrue, script::ScriptCommand* whenFalse, int leftKey, void* leftData, int rightKey,
            void* rightData, int op)
    {
        m_ifs.push_back({whenTrue, whenFalse, leftKey, static_cast<int32_t*>(leftData), rightKey, static_cast<int32_t*>(rightData), op, 0});
        return Node(world_script::kScriptOpIf, &m_ifs.back());
    }
    script::ScriptCommand* PlaySound(const char* name)
    {
        m_sounds.push_back({name});
        return Node(world_script::kScriptOpPlaySound, &m_sounds.back());
    }
    script::ScriptCommand* MoveCamera(float x, float y, float z, float seconds)
    {
        m_cameras.push_back({x, y, z, seconds});
        return Node(world_script::kScriptOpMoveCamera, &m_cameras.back());
    }
    script::ScriptCommand* ShowMenu(const char* name, const char* textKey)
    {
        m_menus.push_back({name, textKey});
        return Node(world_script::kScriptOpShowMenu, &m_menus.back());
    }
    script::ScriptCommand* Tiles(int opcode, int32_t x, int32_t y, int32_t count, int32_t direction)
    {
        m_tiles.push_back({x, y, direction, count});
        return Node(opcode, &m_tiles.back());
    }
    script::ScriptCommand* CircuitPoint(int32_t x, int32_t y, int32_t kind)
    {
        m_circuits.push_back({x, y, kind});
        return Node(world_script::kScriptOpCircuitPoint, &m_circuits.back());
    }
    script::ScriptCommand* BoatEvent(const world_script::WorldScriptBoatEventData& data)
    {
        m_boats.push_back(data);
        return Node(world_script::kScriptOpBoatEvent, &m_boats.back());
    }
    script::ScriptCommand* Disaster(const world_script::WorldScriptDisasterData& data)
    {
        m_disasters.push_back(data);
        return Node(world_script::kScriptOpDisaster, &m_disasters.back());
    }
    script::ScriptCommand* Weather(const world_script::WorldScriptWeatherData& data)
    {
        m_weathers.push_back(data);
        return Node(world_script::kScriptOpWeather, &m_weathers.back());
    }
    script::ScriptCommand* Create(const world_script::WorldScriptCreateData& data)
    {
        m_creates.push_back(data);
        return Node(world_script::kScriptOpCreate, &m_creates.back());
    }
    script::ScriptCommand* LoadScript(const char* name, const char* path)
    {
        m_texts.push_back({const_cast<char*>(name), const_cast<char*>(path)});
        return Node(world_script::kScriptOpLoadScript, &m_texts.back());
    }
    // The points are copied into the tree's own storage.
    script::ScriptCommand* Area(
            int32_t kind, std::vector<world_script::WorldScriptPoint> points, const world_script::WorldScriptPoint (&rectangle)[4])
    {
        m_points.push_back(std::move(points));
        world_script::WorldScriptAreaData data{kind, static_cast<int32_t>(m_points.back().size()), m_points.back().data(), {}};
        std::memcpy(data.m_rectangle, rectangle, sizeof(rectangle));
        m_areas.push_back(data);
        return Node(world_script::kScriptOpArea, &m_areas.back());
    }
    script::ScriptCommand* BoatPoint(const world_script::WorldScriptBoatPointData& data)
    {
        m_boatPoints.push_back(data);
        return Node(world_script::kScriptOpBoatPoint, &m_boatPoints.back());
    }
    script::ScriptCommand* BoatEnd(int opcode, const world_script::WorldScriptBoatEndpointData& data)
    {
        m_boatEnds.push_back(data);
        return Node(opcode, &m_boatEnds.back());
    }
    // Links the nodes into one list and returns its head.
    static script::ScriptCommand* Chain(std::initializer_list<script::ScriptCommand*> nodes)
    {
        script::ScriptCommand* head = nullptr;
        for (auto it = nodes.end(); it != nodes.begin();) {
            (*--it)->m_next = head;
            head = *it;
        }
        return head;
    }

private:
    script::ScriptCommand* Node(int opcode, void* data)
    {
        m_commands.push_back({nullptr, opcode, data});
        return &m_commands.back();
    }
    std::deque<script::ScriptCommand> m_commands;
    std::deque<world_script::ScriptAssignData> m_assigns;
    std::deque<world_script::ScriptFunctionData> m_functions;
    std::deque<world_script::WorldScriptMessageData> m_messages;
    std::deque<world_script::ScriptChangeStateData> m_changes;
    std::deque<world_script::ScriptIfData> m_ifs;
    std::deque<world_script::ScriptSoundData> m_sounds;
    std::deque<world_script::ScriptCameraData> m_cameras;
    std::deque<world_script::ScriptMenuData> m_menus;
    std::deque<world_script::WorldScriptTileData> m_tiles;
    std::deque<world_script::WorldScriptCircuitData> m_circuits;
    std::deque<world_script::WorldScriptBoatEventData> m_boats;
    std::deque<world_script::WorldScriptDisasterData> m_disasters;
    std::deque<world_script::WorldScriptWeatherData> m_weathers;
    std::deque<world_script::WorldScriptCreateData> m_creates;
    std::deque<world_script::WorldScriptTwoTextsData> m_texts;
    std::deque<std::vector<world_script::WorldScriptPoint>> m_points;
    std::deque<world_script::WorldScriptAreaData> m_areas;
    std::deque<world_script::WorldScriptBoatPointData> m_boatPoints;
    std::deque<world_script::WorldScriptBoatEndpointData> m_boatEnds;
};

// `Message` and `ChangeState` on synthetic trees. The commands post for real: only a receiver that does not exist (its entries are cleared
// afterwards) and `ChangeState` silenced by the gate byte.
void DriveMessages(World& world, int rounds)
{
    auto* script = static_cast<world_script::WorldScript*>(world.m_worldScript);
    const uint8_t savedGate = world.m_loadingSave;
    const uint32_t savedStates = script->m_numStates;
    const int32_t savedVar2 = world.m_scriptVars[2], savedVar3 = world.m_scriptVars[3];
    constexpr int32_t kNoReceiver = 0x7ffffff0;
    constexpr int kTypeNewDay = 38;

    static int32_t indices[4] = {0, 1, 2, 3};
    static int32_t numbers[6];
    const float literals[] = {0.0f, 1.5f, -3.25f, 1e10f, BitsToFloat(0x7fc00000), 300.0f};
    for (size_t i = 0; i < std::size(literals); ++i) numbers[i] = FloatBits(literals[i]);
    static const char text[] = "a text";
    struct Operand {
        int32_t key;
        void* data;
    };
    // Every kind of value: ints (Var), a byte (Flag), floats (number literals, cash), a string, a value computed by the world.
    const std::vector<Operand> operands = {{0xc2, &indices[0]}, {0xc2, &indices[1]}, {0xc2, &indices[2]}, {0xc2, &indices[3]},
            {0xbc, &indices[0]}, {0xe8, &numbers[0]}, {0xe8, &numbers[1]}, {0xe8, &numbers[2]}, {0xe8, &numbers[3]}, {0xe8, &numbers[4]},
            {0xe8, &numbers[5]}, {0x36, const_cast<char*>(text)}, {0xee, reinterpret_cast<void*>(0x12345678)},
            {0xb9, reinterpret_cast<void*>(0x12345678)}};
    struct Delay {
        float time, maxTime;
    };
    const float nan = BitsToFloat(0x7fc00000);
    const Delay delays[] = {{0.0f, 0.0f}, {1.5f, 0.0f}, {-2.0f, 0.0f}, {nan, 0.0f}, {-0.0f, 0.0f}, {0.0f, nan}, {0.0f, 0.25f}, {1.0f, 3.0f},
            {3.0f, 1.0f}, {2.5f, 2.5f}, {0.0f, 1e10f}, {nan, 2.0f}, {0.5f, 0.0f}};
    auto resetVariables = [&world]() {
        world.m_scriptVars[0] = 7;
        world.m_scriptVars[1] = -1;
        world.m_scriptVars[2] = 100;
        world.m_scriptVars[3] = kNoReceiver;
        world.m_scriptFlags = 0x5;
    };

    Tree tree;
    for (int round = 0; round < rounds; ++round) {
        resetVariables();
        for (const Delay& delay : delays)
            ExecuteCommandEntry(
                    tree.Message(kTypeNewDay, 0xc2, &indices[3], 0xe8, &numbers[1], 0xc2, &indices[2], delay.time, delay.maxTime));

        // ChangeState: every state of the script, a name it does not have, the case of an existing one, an empty name; every kind of delay.
        std::vector<std::string> names = {"NO_SUCH_STATE", ""};
        for (uint32_t i = 0; i < savedStates; ++i) {
            names.push_back(script->m_stateNames[i]);
            std::string lower = script->m_stateNames[i];
            for (char& c : lower) c = ascii::Lower(c);
            names.push_back(lower);
        }
        const float times[] = {0.0f, 1.5f, nan, -0.0f, 3.0f, -1.0f};
        for (uint8_t gate : {uint8_t{0}, uint8_t{1}}) {
            if (gate == 0) continue; // the gate shuts the command: the only form that is safe to run for real
            world.m_loadingSave = gate;
            for (const std::string& name : names)
                for (float time : times) ExecuteCommandEntry(tree.ChangeState(name.c_str(), time));
        }

        // Both commands inside an `If` (the walk is compared command by command).
        world.m_loadingSave = 1;
        script::ScriptCommand* body = Tree::Chain({tree.Message(kTypeNewDay, 0xc2, &indices[3], 0xe8, &numbers[1], 0xc2, &indices[2], 0.5f,
                                                           0.0f),
                tree.ChangeState(names[0].c_str(), 0.0f), tree.Assign(world_script::kScriptOpAdd, 0xc2, &indices[0], 0xe8, &numbers[1])});
        script::ScriptCommand* other =
                Tree::Chain({tree.Message(kTypeNewDay, 0xc2, &indices[3], 0xe8, &numbers[2], 0xc2, &indices[2], 0.0f, 2.0f)});
        ExecuteCommandEntry(tree.If(body, other, 0xc2, &indices[0], 0xc2, &indices[1], 2));
        ExecuteCommandEntry(tree.If(body, other, 0xc2, &indices[1], 0xc2, &indices[0], 2));
    }

    messages::message_facade::ClearDelayedForReceiver(messages::message_facade::Current(), kNoReceiver); // what the commands really posted
    world.m_loadingSave = savedGate;
    script->m_numStates = savedStates;
    world.m_scriptVars[2] = savedVar2;
    world.m_scriptVars[3] = savedVar3;
}

void DriveExec(int rounds)
{
    World* world = game::GetWorld();
    if (!world || !world->m_objectManager || !world->m_worldScript || !world->m_player) {
        OBL_LOG("autotest: FAILED call-drive world.script-execute-command-fixture: no world");
        return;
    }
    auto* script = static_cast<world_script::WorldScript*>(world->m_worldScript);
    const SetState saved = CaptureSetState(*world);
    const Caches savedCaches = ReadCaches(*world);
    const uint32_t savedState = script->m_currentState;

    static int32_t indices[4] = {0, 1, 2, 3};
    static int32_t numbers[12];
    const float literals[] = {0.0f, -0.0f, 1.0f, -1.5f, 3.25f, 0.1f, 1e10f, 16777217.0f, 4294967296.0f, -7.0f, BitsToFloat(0x7fc00000),
            BitsToFloat(0x7f800000)};
    for (size_t i = 0; i < std::size(literals); ++i) numbers[i] = FloatBits(literals[i]);
    static const char text[] = "text";
    struct Operand {
        int32_t key;
        void* data;
    };
    std::vector<Operand> targets, values;
    for (int32_t& index : indices) {
        targets.push_back({0xc2, &index}); // Var<n>
        targets.push_back({0xbc, &index}); // Flag<n>
        targets.push_back({0xc6, &index}); // ScenarioObj<n>
        values.push_back({0xc2, &index});
    }
    values.push_back({0xbc, &indices[0]});
    values.push_back({0xbc, &indices[2]});
    for (int key : {0xee, 0xc5, 0xdb, 0x1000}) // PlayerCash, DemoTime, a key with no value of its own, an unknown key
        targets.push_back({key, reinterpret_cast<void*>(0x12345678)});
    for (int key : {0xee, 0xc5, 0xea, 0xb9, 0xc7, 0xcc, 0xed, 0x1000}) // ... GameTime, GuestCount, SandBox, a byte, GameDay
        values.push_back({key, reinterpret_cast<void*>(0x12345678)});
    for (int32_t& number : numbers) values.push_back({0xe8, &number});
    values.push_back({0x36, const_cast<char*>(text)});
    // `RandDWORD<n>`/`Random<n>` have no draw in the scenario interpreter (see DriveEval): operands of unknown kind. They only join the
    // assignments below; `values` keeps the positions the conditions pick from.
    static int32_t randomIndices[2] = {7, 0};
    const Operand randoms[] = {{0xe3, &randomIndices[0]}, {0xe4, &randomIndices[1]}};
    std::vector<Operand> assignTargets = targets, assignValues = values;
    assignTargets.insert(assignTargets.end(), std::begin(randoms), std::end(randoms));
    assignValues.insert(assignValues.end(), std::begin(randoms), std::end(randoms));

    auto read = [world](const Operand& operand) { return GetScriptValue(*world, operand.key, static_cast<const int32_t*>(operand.data)); };
    auto divisor = [](ScriptValue value) { return value.type == kFloat ? Truncate(value.bits) : value.bits; };
    auto resetVariables = [world]() {
        const int32_t vars[4] = {7, -1, 0x01000001, 100};
        std::memcpy(world->m_scriptVars, vars, sizeof(vars));
        world->m_scriptFlags = 0x5;
        world->m_player->m_cash = 1234.5f;
        world->m_demoTime = 2.5f;
    };

    Tree tree;
    for (int round = 0; round < rounds; ++round) {
        resetVariables();
        for (const Operand& target : assignTargets) {
            for (const Operand& value : assignValues) {
                for (int opcode = world_script::kScriptOpAdd; opcode <= world_script::kScriptOpSet; ++opcode) {
                    if (opcode == world_script::kScriptOpDivide && read(target).type == kInt && divisor(read(value)) == 0) continue;
                    ExecuteCommandEntry(tree.Assign(opcode, target.key, target.data, value.key, value.data));
                }
            }
            resetVariables(); // the operations push the variables to extremes; every target starts from ordinary values
        }

        // GameTime only changes during the scenario's startup state (the hour is the number operand).
        script->m_currentState = static_cast<uint32_t>(WorldScriptFindState(*script, "STATE_WORLD_STARTUP"));
        for (int32_t& number : numbers)
            for (int opcode :
                    {world_script::kScriptOpAdd, world_script::kScriptOpMinus, world_script::kScriptOpMultiply, world_script::kScriptOpSet})
                ExecuteCommandEntry(tree.Assign(opcode, 0xea, nullptr, 0xe8, &number));
        script->m_currentState = savedState;

        // `If`: operands over all operators, each with a body that writes and a nested branch, and with one branch empty.
        resetVariables();
        // (A quoted text only ever meets a text: the left value's bits would be read as a string pointer otherwise.)
        const Operand conditionOperands[] = {values[0], values[1], values[4], values[8], values[10], values[12], values[14],
                values[values.size() - 8], values[values.size() - 2]};
        for (const Operand& left : conditionOperands) {
            for (const Operand& right : conditionOperands) {
                for (int op = -1; op <= 8; ++op) {
                    script::ScriptCommand* inner =
                            tree.If(Tree::Chain({tree.Assign(world_script::kScriptOpMultiply, 0xc2, &indices[3], 0xe8, &numbers[4])}),
                                    Tree::Chain({tree.Function(world_script::kScriptFunctionDebug)}), 0xc2, &indices[1], kNoRightOperand,
                                    nullptr, 0);
                    script::ScriptCommand* whenTrue =
                            Tree::Chain({tree.Assign(world_script::kScriptOpAdd, 0xc2, &indices[0], 0xe8, &numbers[2]),
                                    tree.Assign(world_script::kScriptOpSet, 0xee, nullptr, 0xc2, &indices[0])});
                    script::ScriptCommand* whenFalse =
                            Tree::Chain({tree.Assign(world_script::kScriptOpMinus, 0xc2, &indices[2], 0xe8, &numbers[2]), inner});
                    ExecuteCommandEntry(tree.If(whenTrue, whenFalse, left.key, left.data, right.key, right.data, op));
                    ExecuteCommandEntry(tree.If(whenTrue, nullptr, left.key, left.data, right.key, right.data, op));
                    ExecuteCommandEntry(tree.If(nullptr, whenFalse, left.key, left.data, right.key, right.data, op));
                }
            }
            for (int op : {0, 3, 7}) // a bare `If ( value )`
                ExecuteCommandEntry(tree.If(Tree::Chain({tree.Assign(world_script::kScriptOpAdd, 0xc2, &indices[0], 0xe8, &numbers[2])}),
                        nullptr, left.key, left.data, kNoRightOperand, nullptr, op));
            resetVariables();
        }
        for (const Operand& left : randoms)
            for (const Operand& right : {randoms[0], randoms[1], values[0], values[14]})
                for (int op = -1; op <= 8; ++op)
                    ExecuteCommandEntry(
                            tree.If(Tree::Chain({tree.Assign(world_script::kScriptOpAdd, 0xc2, &indices[0], 0xe8, &numbers[2])}),
                                    Tree::Chain({tree.Assign(world_script::kScriptOpMinus, 0xc2, &indices[0], 0xe8, &numbers[2])}),
                                    left.key, left.data, right.key, right.data, op));
        resetVariables();
        static const char* const texts[] = {"Hello", "hello", "HELLO ", ""};
        for (const char* left : texts)
            for (const char* right : texts)
                for (int op = kOpEqual; op <= kOpNotEqual; ++op)
                    ExecuteCommandEntry(
                            tree.If(Tree::Chain({tree.Assign(world_script::kScriptOpAdd, 0xc2, &indices[0], 0xe8, &numbers[2])}), nullptr,
                                    kTextKey, const_cast<char*>(left), kTextKey, const_cast<char*>(right), op));
        ExecuteCommandEntry(tree.Function(world_script::kScriptFunctionDebug));
    }

    DriveMessages(*world, rounds);
    script->m_currentState = savedState;
    RestoreSetState(*world, saved);
    WriteCaches(*world, savedCaches);
}

} // namespace

bool RegisterWorldScriptDrivers()
{
    g_driveGet.SetDriver(&Drive);
    g_driveSet.SetDriver(&DriveSet);
    g_driveEval.SetDriver(&DriveEval);
    g_driveExec.SetDriver(&DriveExec);
    return true;
}

} // namespace obl::world
