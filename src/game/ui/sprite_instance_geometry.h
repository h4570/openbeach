#pragma once

#include "core/rect.h"
#include "game/ui/map_view.h"
#include "game/ui/sprite.h"

#include <cstdint>

namespace obl::map {
struct GridCell;
}

namespace obl::ui {
const map::GridCell& ActorTile(const float* world);
int ActorSurfaceHeight(const float* world);
} // namespace obl::ui
