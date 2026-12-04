#include "unit_test.h"

#include "game/objects/building_upgrade.h"
#include "game/tables/world_params_leaves.h"

#include <cmath>
#include <memory>

using namespace obl;

namespace {

void MakeBuilding(object::Building& building, const tables::BuildingDef& def)
{
    building.m_definition = &def;
}

} // namespace

OBL_TEST_CASE("building_upgrade.values_follow_the_table_and_zero_removes")
{
    using building_upgrade::CheckValue;
    using building_upgrade::Stat;
    OBL_CHECK(CheckValue(Stat::Capacity, 0) == nullptr);
    OBL_CHECK(CheckValue(Stat::Capacity, -32) == nullptr);
    OBL_CHECK(CheckValue(Stat::Capacity, 64) == nullptr);
    OBL_CHECK(CheckValue(Stat::Capacity, -33) != nullptr);
    OBL_CHECK(CheckValue(Stat::Capacity, 65) != nullptr);
    OBL_CHECK(CheckValue(Stat::Queue, -32) == nullptr);
    OBL_CHECK(CheckValue(Stat::Queue, 64) == nullptr);
    OBL_CHECK(CheckValue(Stat::Queue, 65) != nullptr);
    for (Stat stat : {Stat::Appeal, Stat::Income, Stat::Cost, Stat::Breakdown}) {
        OBL_CHECK(CheckValue(stat, 0) == nullptr);
        OBL_CHECK(CheckValue(stat, -50) == nullptr);
        OBL_CHECK(CheckValue(stat, 100) == nullptr);
        OBL_CHECK(CheckValue(stat, -51) != nullptr);
        OBL_CHECK(CheckValue(stat, 101) != nullptr);
    }
}

OBL_TEST_CASE("building_upgrade.stat_keys_ignore_ascii_case")
{
    using building_upgrade::ParseStat;
    using building_upgrade::Stat;
    OBL_CHECK(ParseStat("CAPACITY") == Stat::Capacity);
    OBL_CHECK(ParseStat("Queue") == Stat::Queue);
    OBL_CHECK(ParseStat("appeal") == Stat::Appeal);
    OBL_CHECK(ParseStat("INCOME") == Stat::Income);
    OBL_CHECK(ParseStat("cost") == Stat::Cost);
    OBL_CHECK(ParseStat("BreakDown") == Stat::Breakdown);
    OBL_CHECK(!ParseStat("capacity "));
    OBL_CHECK(!ParseStat(""));
}

OBL_TEST_CASE("building_upgrade.percent_uses_integer_arithmetic_with_64_bit_intermediates")
{
    using building_upgrade::Percent;
    OBL_CHECK_EQ(Percent(200, 10), 220);
    OBL_CHECK_EQ(Percent(200, -50), 100);
    OBL_CHECK_EQ(Percent(1, -50), 0);
    OBL_CHECK_EQ(Percent(-1, 50), -1); // truncated towards zero
    OBL_CHECK_EQ(Percent(4'000'000'000LL, 100), 8'000'000'000LL);
    OBL_CHECK_EQ(Percent(3, 100), 6);
}

OBL_TEST_CASE("building_upgrade.accessors_return_the_definition_without_an_override")
{
    using namespace building_upgrade;
    tables::BuildingDef def{};
    def.m_GuestCapacity = 4;
    def.m_MaxQueue = 6;
    def.m_FailAge = 5;
    def.m_FailPercent = 10;
    object::Building building{};
    MakeBuilding(building, def);
    building.m_BuildingAge = 3;

    OBL_CHECK_EQ(GuestCapacity(building), 4);
    OBL_CHECK_EQ(MaxQueue(building), 6);
    OBL_CHECK_EQ(FailChance(building), 25u);
    OBL_CHECK_EQ(AppealScore(building, 0.5f), 0.5f);
    OBL_CHECK_EQ(BookedIncome(building, 2.0f), 2.0f);
    OBL_CHECK_EQ(BookedCost(building, 0.1f), 0.1f);
    OBL_CHECK(HasBreakdownChance(building));
    def.m_FailPercent = 0;
    OBL_CHECK(!HasBreakdownChance(building));
    OBL_CHECK(!building.m_upgrade);
}

OBL_TEST_CASE("building_upgrade.capacity_and_queue_read_the_delta_clamped_to_the_effective_range")
{
    using namespace building_upgrade;
    tables::BuildingDef def{};
    def.m_GuestCapacity = 4;
    def.m_MaxQueue = 6;
    object::Building building{};
    MakeBuilding(building, def);
    building.m_upgrade = std::make_unique<object::BuildingUpgrade>();
    building.m_upgrade->capacity = object::BuildingUpgradeField{2, "l0_building_upgrade"};
    building.m_upgrade->queue = object::BuildingUpgradeField{3, "l0_building_upgrade"};
    OBL_CHECK_EQ(GuestCapacity(building), 6);
    OBL_CHECK_EQ(MaxQueue(building), 9);

    building.m_upgrade->capacity->value = -32;
    building.m_upgrade->queue->value = -32;
    OBL_CHECK_EQ(GuestCapacity(building), 1);
    OBL_CHECK_EQ(MaxQueue(building), 0);

    def.m_GuestCapacity = 250;
    def.m_MaxQueue = 250;
    building.m_upgrade->capacity->value = 64;
    building.m_upgrade->queue->value = 64;
    OBL_CHECK_EQ(GuestCapacity(building), 255);
    OBL_CHECK_EQ(MaxQueue(building), 255);
}

OBL_TEST_CASE("building_upgrade.breakdown_percent_applies_to_the_definition_chance")
{
    using namespace building_upgrade;
    tables::BuildingDef def{};
    def.m_FailAge = 5;
    def.m_FailPercent = 10;
    object::Building building{};
    MakeBuilding(building, def);
    building.m_BuildingAge = 3;
    building.m_upgrade = std::make_unique<object::BuildingUpgrade>();
    building.m_upgrade->breakdown = object::BuildingUpgradeField{20, "l0_building_upgrade"};
    OBL_CHECK_EQ(FailChance(building), 30u);
    building.m_upgrade->breakdown->value = -50;
    OBL_CHECK_EQ(FailChance(building), 12u);
    building.m_upgrade->breakdown->value = 100;
    OBL_CHECK_EQ(FailChance(building), 50u);

    def.m_FailAge = 10;
    def.m_FailPercent = 10;
    building.m_BuildingAge = 8;
    OBL_CHECK_EQ(FailChance(building), 90u); // 90 * 200 / 100 = 180, capped
}

OBL_TEST_CASE("building_upgrade.booked_money_uses_cents_and_keeps_the_guest_price")
{
    using namespace building_upgrade;
    tables::BuildingDef def{};
    object::Building building{};
    MakeBuilding(building, def);
    building.m_upgrade = std::make_unique<object::BuildingUpgrade>();
    building.m_upgrade->income = object::BuildingUpgradeField{10, "l0_building_upgrade"};
    OBL_CHECK_EQ(BookedIncome(building, 2.0f), 2.2f);
    OBL_CHECK_EQ(BookedCost(building, 2.0f), 2.0f);
    building.m_upgrade->income->value = -50;
    OBL_CHECK_EQ(BookedIncome(building, 1.0f), 0.5f);
    building.m_upgrade->cost = object::BuildingUpgradeField{100, "l0_building_upgrade"};
    OBL_CHECK_EQ(BookedCost(building, 0.1f), 0.2f);

    building.m_upgrade->appeal = object::BuildingUpgradeField{20, "l0_building_upgrade"};
    OBL_CHECK(std::fabs(AppealScore(building, 0.5f) - 0.6f) < 1e-6f);
}
