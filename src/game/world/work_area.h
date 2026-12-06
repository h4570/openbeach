#pragma once

#include <cstdint>

// A work area (experimental, docs/modding/reference/script-commands.md#staff-work-areas): the tile rectangle a mod assigns to a built-in
// cleaner or mechanic. While a member has one, the jobs it picks on its own come from objects whose tile lies inside the rectangle, edges
// included; an urgent job (the player's call-cleaner or call-repair) and a send-staff order ignore it.
namespace obl::world {

struct WorkArea {
    int32_t left = 0;
    int32_t top = 0;
    int32_t right = 0;
    int32_t bottom = 0;

    bool Contains(int32_t x, int32_t y) const { return x >= left && x <= right && y >= top && y <= bottom; }
    bool operator==(const WorkArea&) const = default;
};

} // namespace obl::world
