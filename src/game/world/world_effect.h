#pragma once

#include <cstdint>
#include <string>

namespace obl::world_effects {

// The limit of effects running at once.
constexpr int kMaxEffects = 64;

// One effect a script started (PlayEffect, TintScreen, FlashScreen; docs/modding/reference/disasters.md#effects-in-the-world). That it runs
// is simulation state: it is saved and ends at a game time. How it looks is presentation (world_effects.h).
struct Effect {
    enum class Kind : int32_t { Sprite = 0, Tint = 1, Flash = 2 };
    Kind kind = Kind::Sprite;
    std::string sprite; // Sprite: the pack sprite
    int32_t object = -1; // Sprite: the object it follows, -1 for a fixed point
    float position[3] = {}; // Sprite without an object: the world point
    uint32_t color = 0; // Tint, Flash: 0xRRGGBB
    float strength = 0; // Tint, Flash: 0..1
    double start = 0, end = 0; // game minutes since day 0, 0:00
    friend bool operator==(const Effect&, const Effect&) = default;
};

} // namespace obl::world_effects
