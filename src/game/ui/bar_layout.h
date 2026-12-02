#pragma once

#include <algorithm>
#include <optional>
#include <string>

// Where a presentation mod put the bottom bar (obl.gui.set_bar_offset and set_bar_visible). The bar's widgets keep their layout
// positions: the picture is moved when it is drawn, and the pointer is moved back before the bar reads it. With nothing set,
// every function here leaves the game as it is. Presentation only; the simulation never reads it.
namespace obl::bar_layout {

struct State {
    int dx = 0, dy = 0;
    bool hidden = false;
    std::string owner; // the mod that set it last; the bar returns when that mod stops
};

inline State& Current()
{
    static State state;
    return state;
}

inline void Reset()
{
    Current() = {};
}

inline bool Overridden()
{
    const State& state = Current();
    return state.dx || state.dy || state.hidden;
}

// A point no widget of the bar contains.
inline constexpr int kNowhere = -(1 << 24);

// A screen point in the bar's layout coordinates; a hidden bar is nowhere under the pointer.
inline void ToBar(int& x, int& y)
{
    const State& state = Current();
    if (state.hidden) {
        x = y = kNowhere;
        return;
    }
    x -= state.dx;
    y -= state.dy;
}

// The rows at the bottom of the screen the map leaves to the bar: none once the bar was moved or hidden, so the map shows
// wherever the bar is not.
inline int MapTrim(int barTrim)
{
    return Overridden() ? 0 : barTrim;
}

struct Blit {
    int dst[2]; // the screen point
    int src[4]; // left, top, right, bottom (exclusive) in a screen-sized picture of the bar
};

// The part of a screen-sized picture that stays on the screen when moved by (dx, dy); nullopt when none does.
inline std::optional<Blit> Clip(int width, int height, int dx, int dy)
{
    if (dx <= -width || dx >= width || dy <= -height || dy >= height) return std::nullopt;
    return Blit{{std::max(0, dx), std::max(0, dy)},
            {std::max(0, -dx), std::max(0, -dy), std::min(width, width - dx), std::min(height, height - dy)}};
}

} // namespace obl::bar_layout
