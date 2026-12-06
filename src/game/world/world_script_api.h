#pragma once

// The script API of the world scripts: the built-in functions (`Function <name>;`) and the values of conditions the engine
// implements, each with the number the parser stores and the world script machine dispatches on (world_control_logic.h, world_script.cpp).
// The names are the tokens of the scripts; the parser compares them ignoring ASCII case. Messages come from
// scripts/world_vocabulary.json of the pack.

#include "game/world/world_script_parse.h"
#include "game/world/world_script_types.h"

#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace obl::world_script_parse {

inline constexpr std::string_view kModOptionPrefix = "ModOption.";
inline constexpr std::string_view kSetVarPrefix = "SetVar.";
inline constexpr std::string_view kModVarPrefix = "ModVar.";
inline constexpr std::string_view kArrivalWeightPrefix = "ArrivalWeight";
inline constexpr std::string_view kRandDwordPrefix = "RandDWORD";
inline constexpr std::string_view kRandomPrefix = "Random";
inline constexpr std::string_view kFlagPrefix = "Flag";
inline constexpr std::string_view kVarPrefix = "Var";
inline constexpr std::string_view kScenarioObjectPrefix = "ScenarioObj";
inline constexpr std::string_view kBeerActivePrefix = "BeerActive";
inline constexpr std::string_view kDefaultBeerPrefix = "DefaultBeer";
inline constexpr std::string_view kBuildingCountPrefix = "BuildingCount";
inline constexpr std::string_view kEventActivePrefix = "EventActive";

// The functions of mod world scripts (`Function <name>;` with the Arg1..Arg4 / Result registers; docs/modding/reference/world-scripts.md). They sit
// above the scenario functions of EngineFunctions(), and only a mod world script may call them (the start-up check refuses them in a mod
// scenario's script).
constexpr int kFirstModFunction = 1000;
constexpr int kSelectGuests = 1000, kSelectGuestsAround = 1001, kChangeSelectedGuestsHappiness = 1002, kChangeSelectedGuestsDesire = 1003,
              kBreakBuilding = 1004, kDamageBuildings = 1005, kBookIncome = 1006, kBookCost = 1007, kNotifyPlayer = 1008,
              kCreateGuest = 1009, kCountGuests = 1010, kSelectGuestsInWater = 1011, kPlayEffectAt = 1012, kPlayEffectOn = 1013,
              kTintScreen = 1014, kFlashScreen = 1015, kChangeSelectedGuestsOpinion = 1016, kGetGuestHappiness = 1017,
              kGetGuestOpinion = 1018, kGetObjectParam = 1019, kMakeGuestsIll = 1020, kSpawnLitter = 1021, kFindBuildingByKey = 1022,
              kDamageRandomBuildings = 1023, kSetBuildingPrice = 1024, kSetBeerPrice = 1025, kAllowBuilding = 1026,
              kUnlockAllBuildings = 1027, kDisableBuildTree = 1028, kPlayMusic = 1029, kStartDisaster = 1030, kSuppressDisaster = 1031,
              kSetWeather = 1032, kSetWeatherPaused = 1033, kSpawnArrival = 1034, kSetArrivalsPaused = 1035, kCureSelectedGuests = 1036,
              kSoberSelectedGuests = 1037, kCureGuest = 1038, kSoberGuest = 1039, kRepairBuilding = 1040, kCleanDirtyToilet = 1041,
              kEmptyBin = 1042, kSetBuildingStat = 1043, kSetBuildingLook = 1044, kSetBuildingName = 1045, kGetGuestDesire = 1046,
              kGetBuildingStat = 1047, kSetObjectParam = 1048, kRandomInt = 1049, kScheduleShow = 1050, kCancelShow = 1051,
              kLastModFunction = kCancelShow;
// The register values (read and written like a variable).
constexpr int kScriptValueArg1 = 0xf8, kScriptValueArg4 = 0xfb, kScriptValueResult = 0xfc;
inline bool IsModFunction(int id)
{
    return id >= kFirstModFunction && id <= kLastModFunction;
}
inline bool IsModRegister(int key)
{
    return key >= kScriptValueArg1 && key <= kScriptValueResult;
}
const std::vector<NamedId>& ModFunctions();
const std::vector<NamedId>& ModValues();

struct WorldEventInfo {
    world_script::WorldEvent event;
    const char* name;
};

// Sorted by number.
const std::vector<NamedId>& EngineFunctions();
const std::vector<NamedId>& EngineValues();

// World events available to `OnEvent <Name> [Filter] ... End` blocks in world scripts.
std::span<const WorldEventInfo> WorldEvents();
std::span<const std::string_view> WorldValuePrefixes();
struct WorldKindAlias {
    std::string_view domain;
    std::string_view name;
    std::string_view replacement;
};
std::vector<WorldKindAlias> WorldKindAliases();
std::optional<world_script::WorldEvent> FindWorldEvent(std::string_view name);
const char* WorldEventName(world_script::WorldEvent event);
const char* WeatherKindName(uint32_t state);
const char* DisasterKindName(int kind);
std::optional<uint32_t> FindWeatherKind(std::string_view key);
std::optional<int> FindBuiltinDisasterKind(std::string_view key);
bool MatchesWorldEventFilter(world_script::WorldEvent event, std::string_view filter, std::string_view key);

// Calls that a mod world script is not allowed to make (the scenario keeps the last word on winning and losing).
bool IsRefusedModFunction(int functionId);
bool IsRefusedModMenu(std::string_view dialog);

} // namespace obl::world_script_parse
