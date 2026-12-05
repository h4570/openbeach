#pragma once

#include "core/ascii_case.h"
#include "game/objects/object_building.h"

#include "core/code_page.h"
#include "game/tables/world_params_leaves.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

// The experimental per-instance stats of one building (docs/modding/reference/world-scripts.md#instance-stats):
// a sparse record beside the catalog definition. A stat is a delta (`capacity`, `queue`) or a percentage of the
// definition's value (`appeal`, `income`, `cost`, `breakdown`). A field that no mod set is absent, the record itself is
// absent until the first field, and an absent field reads exactly the definition's value.
namespace obl::building_upgrade {

using object::Building;
using object::BuildingUpgrade;
using object::BuildingUpgradeField;

enum class Stat { Capacity, Queue, Appeal, Income, Cost, Breakdown };

constexpr int32_t kCapacityMin = -32;
constexpr int32_t kCapacityMax = 64;
constexpr int32_t kQueueMin = -32;
constexpr int32_t kQueueMax = 64;
constexpr int32_t kPercentMin = -50;
constexpr int32_t kPercentMax = 100;

// The number that applies `pct` percent to `base`: (base * (100 + pct)) / 100 in 64-bit arithmetic, truncated towards zero.
inline int64_t Percent(int64_t base, int32_t pct)
{
    return base * (100 + static_cast<int64_t>(pct)) / 100;
}

// The stat a script or save key names, ignoring ASCII case.
inline std::optional<Stat> ParseStat(std::string_view name)
{
    if (ascii::EqualsNoCase(name, "capacity")) return Stat::Capacity;
    if (ascii::EqualsNoCase(name, "queue")) return Stat::Queue;
    if (ascii::EqualsNoCase(name, "appeal")) return Stat::Appeal;
    if (ascii::EqualsNoCase(name, "income")) return Stat::Income;
    if (ascii::EqualsNoCase(name, "cost")) return Stat::Cost;
    if (ascii::EqualsNoCase(name, "breakdown")) return Stat::Breakdown;
    return std::nullopt;
}

inline const char* StatName(Stat stat)
{
    switch (stat) {
    case Stat::Capacity: return "capacity";
    case Stat::Queue: return "queue";
    case Stat::Appeal: return "appeal";
    case Stat::Income: return "income";
    case Stat::Cost: return "cost";
    case Stat::Breakdown: return "breakdown";
    }
    return "";
}

// Why `value` is not a value of `stat`, or null. Zero always removes the field.
inline const char* CheckValue(Stat stat, int64_t value)
{
    if (value == 0) return nullptr;
    const int64_t low = stat == Stat::Capacity || stat == Stat::Queue ? kCapacityMin : kPercentMin;
    const int64_t high = stat == Stat::Capacity || stat == Stat::Queue ? kCapacityMax : kPercentMax;
    if (value < low || value > high) return "the value is outside the stat's range";
    return nullptr;
}

inline std::optional<BuildingUpgradeField>& Field(BuildingUpgrade& upgrade, Stat stat)
{
    switch (stat) {
    case Stat::Capacity: return upgrade.capacity;
    case Stat::Queue: return upgrade.queue;
    case Stat::Appeal: return upgrade.appeal;
    case Stat::Income: return upgrade.income;
    case Stat::Cost: return upgrade.cost;
    case Stat::Breakdown: return upgrade.breakdown;
    }
    return upgrade.capacity;
}

inline const std::optional<BuildingUpgradeField>& Field(const BuildingUpgrade& upgrade, Stat stat)
{
    switch (stat) {
    case Stat::Capacity: return upgrade.capacity;
    case Stat::Queue: return upgrade.queue;
    case Stat::Appeal: return upgrade.appeal;
    case Stat::Income: return upgrade.income;
    case Stat::Cost: return upgrade.cost;
    case Stat::Breakdown: return upgrade.breakdown;
    }
    return upgrade.capacity;
}

inline bool IsEmpty(const BuildingUpgrade& upgrade)
{
    return !upgrade.capacity && !upgrade.queue && !upgrade.appeal && !upgrade.income && !upgrade.cost && !upgrade.breakdown &&
            !upgrade.look && !upgrade.name;
}

constexpr size_t kBuildingNameUnits = 31;
constexpr size_t kBuildingNameBytes = kBuildingNameUnits * 3;

inline const char* CheckName(std::string_view value)
{
    if (value.size() > kBuildingNameBytes) return "name exceeds 31 UTF-16 code units";
    const auto text = code_page::Utf8ToUtf16(value);
    if (text.size() > kBuildingNameUnits) return "name exceeds 31 UTF-16 code units";
    if (code_page::Utf16ToUtf8(text) != value) return "name must be valid UTF-8";
    for (char16_t ch : text)
        if (ch < 0x20 || (ch >= 0x7f && ch <= 0x9f)) return "name contains a control character";
    return nullptr;
}

inline void ApplyText(
        Building& building, std::optional<object::BuildingUpgradeText> BuildingUpgrade::* field, std::string value, std::string mod)
{
    if (!value.empty()) {
        if (!building.m_upgrade) building.m_upgrade = std::make_unique<BuildingUpgrade>();
        building.m_upgrade.get()->*field = object::BuildingUpgradeText{std::move(value), std::move(mod)};
    } else if (building.m_upgrade) {
        (building.m_upgrade.get()->*field).reset();
        if (IsEmpty(*building.m_upgrade)) building.m_upgrade.reset();
    }
}

void RefreshLook(Building& building);

// Writes one stat into the sparse record; zero removes it and, when no field is left, the record itself.
inline void Apply(Building& building, Stat stat, int32_t value, std::string mod)
{
    if (!building.m_upgrade) {
        if (value == 0) return;
        building.m_upgrade = std::make_unique<BuildingUpgrade>();
    }
    std::optional<BuildingUpgradeField>& field = Field(*building.m_upgrade, stat);
    if (value == 0) {
        field.reset();
        if (IsEmpty(*building.m_upgrade)) building.m_upgrade.reset();
        return;
    }
    field = BuildingUpgradeField{value, std::move(mod)};
}

// The override a mod stored for one stat, or 0 when the field is unset. This is the raw value SetBuildingStat wrote, not
// the effective value the stat produces from the definition.
inline int32_t Value(const Building& building, Stat stat)
{
    if (!building.m_upgrade) return 0;
    const std::optional<BuildingUpgradeField>& field = Field(*building.m_upgrade, stat);
    return field ? field->value : 0;
}

// The accessors below are the simulation reads of the delta and percentage stats. A building without an override gets
// exactly the definition's value, so an unmodded world stays byte-identical.
inline int32_t GuestCapacity(const Building& building)
{
    const int32_t base = building.m_definition->m_GuestCapacity;
    if (!building.m_upgrade || !building.m_upgrade->capacity) return base;
    return std::clamp(base + building.m_upgrade->capacity->value, 1, 255);
}

inline int32_t MaxQueue(const Building& building)
{
    const int32_t base = building.m_definition->m_MaxQueue;
    if (!building.m_upgrade || !building.m_upgrade->queue) return base;
    return std::clamp(base + building.m_upgrade->queue->value, 0, 255);
}

// Whether a building can break at all: its definition gives a non-zero base chance. A percentage of zero stays zero,
// so a breakdown override does not make a building without a failure chance fail.
inline bool HasBreakdownChance(const Building& building)
{
    return building.m_definition->m_FailPercent != 0;
}

// The breakdown chance: FailAge * BuildingAge + FailPercent in the definition's unsigned arithmetic, the breakdown
// percentage applied to it, then capped at 90. Without an override this is the definition's own calculation.
inline uint32_t FailChance(const Building& building)
{
    const tables::BuildingDef& def = *building.m_definition;
    uint32_t chance =
            static_cast<uint32_t>(def.m_FailAge) * static_cast<uint32_t>(building.m_BuildingAge) + static_cast<uint32_t>(def.m_FailPercent);
    if (!building.m_upgrade || !building.m_upgrade->breakdown) {
        if (chance > 90) chance = 90;
        return chance;
    }
    const int64_t scaled = Percent(static_cast<int64_t>(chance), building.m_upgrade->breakdown->value);
    return static_cast<uint32_t>(std::clamp<int64_t>(scaled, 0, 90));
}

// The provider score after the appeal percentage. The score path is float; the percentage itself is integer, so only
// the one multiplication and division round.
inline float AppealScore(const Building& building, float score)
{
    if (!building.m_upgrade || !building.m_upgrade->appeal) return score;
    return static_cast<float>(static_cast<double>(score) * (100 + building.m_upgrade->appeal->value) / 100.0);
}

inline double AppealScore(const Building& building, double score)
{
    if (!building.m_upgrade || !building.m_upgrade->appeal) return score;
    return score * (100 + building.m_upgrade->appeal->value) / 100.0;
}

// A booked money amount after its percentage: the amount becomes cents, the percentage runs in 64-bit integers, and
// the result goes back to the float the books use. Without an override the amount is returned unchanged.
inline float BookedMoney(float amount, const BuildingUpgradeField* field)
{
    if (!field) return amount;
    const double cents = std::round(static_cast<double>(amount) * 100.0);
    if (!std::isfinite(cents) || cents < static_cast<double>(std::numeric_limits<int64_t>::min()) ||
            cents > static_cast<double>(std::numeric_limits<int64_t>::max()))
        return amount;
    return static_cast<float>(static_cast<double>(Percent(static_cast<int64_t>(cents), field->value)) / 100.0);
}

inline float BookedIncome(const Building& building, float amount)
{
    if (!building.m_upgrade || !building.m_upgrade->income) return amount;
    return BookedMoney(amount, &*building.m_upgrade->income);
}

inline float BookedCost(const Building& building, float amount)
{
    if (!building.m_upgrade || !building.m_upgrade->cost) return amount;
    return BookedMoney(amount, &*building.m_upgrade->cost);
}

// Applies a stat named by a script or save; false with `error` for a stat it cannot name or a value out of bounds.
bool Set(Building& building, std::string_view stat, int32_t value, std::string mod, std::string& error);

// Brings an existing queue's limit to the building's current MaxQueue. Called after a queue stat changes and after a
// load that had upgrade records; waiters stay and new guests are refused when the queue shrank.
void SyncQueue(Building& building);

} // namespace obl::building_upgrade
