#include "game/objects/building_upgrade.h"

#include "game/objects/building_queue.h"
#include "game/ui/map_view_access.h"
#include "game/ui/renderer_types.h"
#include "game/ui/sprite.h"
#include "game/ui/sprite_bank.h"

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

void RefreshLook(Building& building)
{
    const auto& def = *building.m_definition;
    const auto* variant =
            building.m_upgrade && building.m_upgrade->look ? std::addressof(def.m_variants.at(building.m_upgrade->look->value)) : nullptr;
    auto* bank = static_cast<ui::SpriteBank*>(ui::GetSpriteBank());
    auto* previous = static_cast<ui::SpriteInstance*>(building.m_sprite);
    auto* sprite = bank->CreateObservedInstance(variant ? variant->sprite.c_str() : def.m_Sprite.c_str());
    sprite->m_direction = previous->m_direction;
    sprite->m_keyline = previous->m_keyline;
    sprite->m_paletteIndex = variant ? variant->palette : 0;
    bank->ReleaseInstance(previous);
    building.m_sprite = sprite;
    building.m_burn = 1;
    if (auto* renderer = game::GetRenderer()) {
        renderer->m_lightsDirty = 1;
        renderer->m_lightsDirtyFrom = 0;
    }
    // A variant can uncover pixels that the previous sprite baked into the background.
    if (auto* view = ui::GetMapView()) {
        const auto& cells = building.m_rScrExtents;
        view->QueueBlockRebuild(cells.left, cells.top, cells.right - cells.left, cells.bottom - cells.top);
    }
}

void SyncQueue(Building& building)
{
    if (!building.m_queue) return;
    object::BuildingQueueSetMaxLength(building.m_queue, static_cast<uint32_t>(MaxQueue(building)));
}

} // namespace obl::building_upgrade
