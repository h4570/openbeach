#pragma once

#include <algorithm>
#include <optional>
#include <string>

// Where a presentation mod put the bottom bar (obl.gui.set_bar_offset, set_bar_visible and set_bar_width). The bar's widgets
// keep their layout positions when only offset is set: the picture is moved when it is drawn, and the pointer is moved back
// before the bar reads it. When width is set, MainItem's anchors are resolved for that width (clamped to the screen width).
// With nothing set, every function here leaves the game as it is. Presentation only; the simulation never reads it.
namespace obl::bar_layout {

struct State {
    int dx = 0, dy = 0;
    int width = 0; // 0: screen width; > 0: anchor width for MainItem (clamped to screen width)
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
    return state.dx || state.dy || state.hidden || state.width > 0;
}

// The width MainItem's anchors resolve against: the requested width (never wider than the screen) or the screen width.
inline int LayoutWidth(int screenWidth)
{
    const int w = Current().width;
    return w > 0 ? std::min(w, screenWidth) : screenWidth;
}

// How far a message balloon follows the ticker strip when a new width moves it: a scrolling one keeps its distance to the
// edge it entered from, a resting one stays at the left edge.
inline int BalloonShift(int oldLeft, int oldRight, int newLeft, int newRight, bool scrolling)
{
    return scrolling ? newRight - oldRight : newLeft - oldLeft;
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
