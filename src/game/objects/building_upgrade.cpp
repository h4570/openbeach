#include "game/objects/building_upgrade.h"

#include "game/objects/building_queue.h"

#include <utility>

namespace obl::building_upgrade {

bool Set(Building& building, std::string_view statName, int32_t value, std::string mod, std::string& error)
{
    const std::optional<Stat> stat = ParseStat(statName);
    if (!stat) {
        error = "no such building stat \"" + std::string(statName) + "\"";
        return false;
    }
    if (const char* reason = CheckValue(*stat, value)) {
        error = std::string(StatName(*stat)) + ": " + reason;
        return false;
    }
    Apply(building, *stat, value, std::move(mod));
    if (*stat == Stat::Queue) SyncQueue(building);
    return true;
}

void SyncQueue(Building& building)
{
    if (!building.m_queue) return;
    object::BuildingQueueSetMaxLength(building.m_queue, static_cast<uint32_t>(MaxQueue(building)));
}

} // namespace obl::building_upgrade
