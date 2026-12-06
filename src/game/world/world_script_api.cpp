#include "game/world/world_script_api.h"

#include "core/ascii_case.h"
#include "game/world/world_control_logic.h"

#include <cstddef>
#include <span>

namespace obl::world_script_parse {
namespace {

struct NamedRow {
    int id;
    const char* name;
};

// The numbers of world::CallScriptFunction (world_control_logic.h); Debug is parsed but never passed (the interpreter skips it).
const NamedRow kFunctions[] = {
        {world_control::kFunctionPauseGame, "PauseGame"},
        {world_control::kFunctionUnpauseGame, "ResumeGame"},
        {world_control::kFunctionLockCamera, "LockMap"},
        {world_control::kFunctionUnlockCamera, "UnlockMap"},
        {world_control::kFunctionBreakdownsOff, "NoBreakDowns"},
        {world_control::kFunctionBreakdownsOn, "AllowBreakDowns"},
        {world_control::kFunctionCompleteScenario, "UnlockNextScenario"},
        {world_control::kFunctionDebug, "Debug"},
        {world_control::kFunctionNoLitter, "NoLitter"},
};

const NamedRow kValues[] = {
        {185, "GuestCount"},
        {186, "BreakdownCount"},
        {187, "VandalismCount"},
        {189, "CleanerCount"},
        {190, "MechanicCount"},
        {191, "SecurityCount"},
        {192, "LifeGuardCount"},
        {193, "RepCount"},
        {197, "DemoTime"},
        {199, "SandBox"},
        {200, "LitterCount"},
        {201, "UnHappyLeavers"},
        {202, "ProfitToday"},
        {203, "ConstructCount"},
        {204, "AllBuildingsOperating"},
        {205, "GuestPartyCount"},
        {206, "GuestTottyLevel"},
        {207, "GuestBeautyLevel"},
        {208, "DiffConstructCount"},
        {209, "BuildTreeExist"},
        {214, "GuestsEaten"},
        {215, "GuestsDrowned"},
        {216, "FinesCollected"},
        {217, "GuestShagCount"},
        {218, "GuestPissedCount"},
        {219, "WeatherDayOffset"},
        {220, "IncomeToday"},
        {221, "GuestSafetyLevel"},
        {222, "BarsBuilt"},
        {223, "DisasterDayOffset"},
        {226, "Me"},
        {234, "GameTime"},
        {236, "ResortRating"},
        {237, "GameDay"},
        {238, "PlayerCash"},
        {world_script::kScriptValueEventKey, "EventKey"},
        {world_script::kScriptValueEventObjectId, "EventObjectId"},
        {world_script::kScriptValueEventValue, "EventValue"},
        {world_script::kScriptValueArrivalBonus, "ArrivalBonus"},
        {world_script::kScriptValueArrivalGenderBias, "ArrivalGenderBias"},
        {world_script::kScriptValueEventObjectId2, "EventObjectId2"},
        {world_script::kScriptValueEventDetailKey, "EventDetailKey"},
        {world_script::kScriptValueEventLeaveReason, "EventLeaveReason"},
        {world_script::kScriptValueEventText, "EventText"},
};

const NamedRow kModFunctions[] = {
        {kSelectGuests, "SelectGuests"},
        {kSelectGuestsAround, "SelectGuestsAround"},
        {kChangeSelectedGuestsHappiness, "ChangeSelectedGuestsHappiness"},
        {kChangeSelectedGuestsDesire, "ChangeSelectedGuestsDesire"},
        {kBreakBuilding, "BreakBuilding"},
        {kDamageBuildings, "DamageBuildings"},
        {kBookIncome, "BookIncome"},
        {kBookCost, "BookCost"},
        {kNotifyPlayer, "NotifyPlayer"},
        {kCreateGuest, "CreateGuest"},
        {kCountGuests, "CountGuests"},
        {kSelectGuestsInWater, "SelectGuestsInWater"},
        {kPlayEffectAt, "PlayEffectAt"},
        {kPlayEffectOn, "PlayEffectOn"},
        {kTintScreen, "TintScreen"},
        {kFlashScreen, "FlashScreen"},
        {kChangeSelectedGuestsOpinion, "ChangeSelectedGuestsOpinion"},
        {kGetGuestHappiness, "GetGuestHappiness"},
        {kGetGuestOpinion, "GetGuestOpinion"},
        {kGetObjectParam, "GetObjectParam"},
        {kMakeGuestsIll, "MakeGuestsIll"},
        {kSpawnLitter, "SpawnLitter"},
        {kFindBuildingByKey, "FindBuildingByKey"},
        {kDamageRandomBuildings, "DamageRandomBuildings"},
        {kSetBuildingPrice, "SetBuildingPrice"},
        {kSetBeerPrice, "SetBeerPrice"},
        {kAllowBuilding, "AllowBuilding"},
        {kUnlockAllBuildings, "UnlockAllBuildings"},
        {kDisableBuildTree, "DisableBuildTree"},
        {kPlayMusic, "PlayMusic"},
        {kStartDisaster, "StartDisaster"},
        {kSuppressDisaster, "SuppressDisaster"},
        {kSetWeather, "SetWeather"},
        {kSetWeatherPaused, "SetWeatherPaused"},
        {kSpawnArrival, "SpawnArrival"},
        {kSetArrivalsPaused, "SetArrivalsPaused"},
        {kCureSelectedGuests, "CureSelectedGuests"},
        {kSoberSelectedGuests, "SoberSelectedGuests"},
        {kCureGuest, "CureGuest"},
        {kSoberGuest, "SoberGuest"},
        {kRepairBuilding, "RepairBuilding"},
        {kCleanDirtyToilet, "CleanDirtyToilet"},
        {kEmptyBin, "EmptyBin"},
        {kSetBuildingStat, "SetBuildingStat"},
        {kSetBuildingLook, "SetBuildingLook"},
        {kSetBuildingName, "SetBuildingName"},
        {kGetGuestDesire, "GetGuestDesire"},
        {kGetBuildingStat, "GetBuildingStat"},
        {kSetObjectParam, "SetObjectParam"},
        {kRandomInt, "RandomInt"},
        {kScheduleShow, "ScheduleShow"},
        {kCancelShow, "CancelShow"},
};

const NamedRow kModValues[] = {
        {kScriptValueArg1, "Arg1"},
        {kScriptValueArg1 + 1, "Arg2"},
        {kScriptValueArg1 + 2, "Arg3"},
        {kScriptValueArg4, "Arg4"},
        {kScriptValueResult, "Result"},
};

const WorldEventInfo kWorldEvents[] = {
        {world_script::WorldEvent::DayStarted, "DayStarted"},
        {world_script::WorldEvent::HourStarted, "HourStarted"},
        {world_script::WorldEvent::NightStarted, "NightStarted"},
        {world_script::WorldEvent::DayLightStarted, "DayLightStarted"},
        {world_script::WorldEvent::BuildingFinished, "BuildingFinished"},
        {world_script::WorldEvent::BuildingBroken, "BuildingBroken"},
        {world_script::WorldEvent::BuildingRepaired, "BuildingRepaired"},
        {world_script::WorldEvent::BuildingDemolished, "BuildingDemolished"},
        {world_script::WorldEvent::Vandalism, "Vandalism"},
        {world_script::WorldEvent::GuestArrived, "GuestArrived"},
        {world_script::WorldEvent::GuestLeft, "GuestLeft"},
        {world_script::WorldEvent::GuestDrowned, "GuestDrowned"},
        {world_script::WorldEvent::GuestEaten, "GuestEaten"},
        {world_script::WorldEvent::WeatherChanged, "WeatherChanged"},
        {world_script::WorldEvent::DisasterStarted, "DisasterStarted"},
        {world_script::WorldEvent::DisasterFinished, "DisasterFinished"},
        {world_script::WorldEvent::StaffHired, "StaffHired"},
        {world_script::WorldEvent::StaffFired, "StaffFired"},
        {world_script::WorldEvent::FerryArrived, "FerryArrived"},
        {world_script::WorldEvent::BusArrived, "BusArrived"},
        {world_script::WorldEvent::ShowStarted, "ShowStarted"},
        {world_script::WorldEvent::BeerChanged, "BeerChanged"},
        {world_script::WorldEvent::ModAction, "ModAction"},
        {world_script::WorldEvent::VehicleLoading, "VehicleLoading"},
        {world_script::WorldEvent::CoupleFormed, "CoupleFormed"},
        {world_script::WorldEvent::FightStarted, "FightStarted"},
        {world_script::WorldEvent::FightEnded, "FightEnded"},
        {world_script::WorldEvent::Purchase, "Purchase"},
};

constexpr std::string_view kWorldValuePrefixes[] = {kModOptionPrefix, kSetVarPrefix, kModVarPrefix, kArrivalWeightPrefix, kRandDwordPrefix,
        kRandomPrefix, kFlagPrefix, kVarPrefix, kScenarioObjectPrefix, kBeerActivePrefix, kDefaultBeerPrefix, kBuildingCountPrefix,
        kEventActivePrefix};

constexpr const char* kWeatherKindNames[] = {"heat_wave", "normal", "overcast", "light_rain", "heavy_rain", "thunderstorm"};
constexpr const char* kWeatherKindAliases[] = {"HeatWave", "Normal", "Overcast", "LightRain", "HeavyRain", "Thunderstorm"};
constexpr const char* kDisasterKindNames[] = {"sharks", "water_contamination", "beer_shortage", "lightning", "strike"};
constexpr const char* kDisasterKindAliases[] = {"Sharks", "WaterContamination", "BeerShortage", "Lightning", "Strike"};

std::optional<size_t> FindNamedKind(std::string_view key, std::span<const char* const> canonical, std::span<const char* const> aliases)
{
    for (size_t i = 0; i < canonical.size(); ++i)
        if (ascii::EqualsNoCase(canonical[i], key) || ascii::EqualsNoCase(aliases[i], key)) return i;
    return std::nullopt;
}

// Dialogs that announce a scenario win or loss (bot::OutcomeOfDialog). A mod world script may not open them.
constexpr std::string_view kRefusedModMenus[] = {"ScenarioWon", "GameWon", "ScenarioLost"};

std::vector<NamedId> Table(std::span<const NamedRow> rows)
{
    std::vector<NamedId> out;
    out.reserve(rows.size());
    for (const NamedRow& row : rows) out.push_back({row.id, row.name});
    return out;
}

} // namespace

const std::vector<NamedId>& EngineFunctions()
{
    static const std::vector<NamedId> kTable = Table(kFunctions);
    return kTable;
}

const std::vector<NamedId>& EngineValues()
{
    static const std::vector<NamedId> kTable = Table(kValues);
    return kTable;
}

const std::vector<NamedId>& ModFunctions()
{
    static const std::vector<NamedId> kTable = Table(kModFunctions);
    return kTable;
}

const std::vector<NamedId>& ModValues()
{
    static const std::vector<NamedId> kTable = Table(kModValues);
    return kTable;
}

std::span<const WorldEventInfo> WorldEvents()
{
    return kWorldEvents;
}

std::span<const std::string_view> WorldValuePrefixes()
{
    return kWorldValuePrefixes;
}

std::vector<WorldKindAlias> WorldKindAliases()
{
    std::vector<WorldKindAlias> aliases;
    aliases.reserve(std::size(kWeatherKindAliases) + std::size(kDisasterKindAliases));
    for (size_t i = 0; i < std::size(kWeatherKindAliases); ++i)
        if (!ascii::EqualsNoCase(kWeatherKindAliases[i], kWeatherKindNames[i]))
            aliases.push_back({"weather", kWeatherKindAliases[i], kWeatherKindNames[i]});
    for (size_t i = 0; i < std::size(kDisasterKindAliases); ++i)
        if (!ascii::EqualsNoCase(kDisasterKindAliases[i], kDisasterKindNames[i]))
            aliases.push_back({"disaster", kDisasterKindAliases[i], kDisasterKindNames[i]});
    return aliases;
}

std::optional<world_script::WorldEvent> FindWorldEvent(std::string_view name)
{
    for (const WorldEventInfo& info : kWorldEvents)
        if (name == info.name) return info.event;
    return std::nullopt;
}

const char* WorldEventName(world_script::WorldEvent event)
{
    for (const WorldEventInfo& info : kWorldEvents)
        if (info.event == event) return info.name;
    return "";
}

const char* WeatherKindName(uint32_t state)
{
    return state < std::size(kWeatherKindNames) ? kWeatherKindNames[state] : "";
}

const char* DisasterKindName(int kind)
{
    return kind >= 0 && static_cast<size_t>(kind) < std::size(kDisasterKindNames) ? kDisasterKindNames[kind] : "";
}

std::optional<uint32_t> FindWeatherKind(std::string_view key)
{
    const auto index = FindNamedKind(key, kWeatherKindNames, kWeatherKindAliases);
    return index ? std::optional<uint32_t>(static_cast<uint32_t>(*index)) : std::nullopt;
}

std::optional<int> FindBuiltinDisasterKind(std::string_view key)
{
    const auto index = FindNamedKind(key, kDisasterKindNames, kDisasterKindAliases);
    return index ? std::optional<int>(static_cast<int>(*index)) : std::nullopt;
}

bool MatchesWorldEventFilter(world_script::WorldEvent event, std::string_view filter, std::string_view key)
{
    if (filter.empty() || ascii::EqualsNoCase(filter, key)) return true;
    if (event == world_script::WorldEvent::WeatherChanged) {
        const auto expected = FindWeatherKind(filter);
        return expected && expected == FindWeatherKind(key);
    }
    if (event == world_script::WorldEvent::DisasterStarted || event == world_script::WorldEvent::DisasterFinished) {
        const auto expected = FindBuiltinDisasterKind(filter);
        return expected && expected == FindBuiltinDisasterKind(key);
    }
    return false;
}

bool IsRefusedModFunction(int functionId)
{
    return functionId == world_control::kFunctionCompleteScenario;
}

bool IsRefusedModMenu(std::string_view dialog)
{
    for (std::string_view refused : kRefusedModMenus)
        if (ascii::EqualsNoCase(dialog, refused)) return true;
    return false;
}

} // namespace obl::world_script_parse
