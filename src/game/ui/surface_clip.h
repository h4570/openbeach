#pragma once

#include "core/rect.h"

#include <algorithm>

// Every writer into a renderer surface cuts its draw here. A widget is drawn at its layout position into a surface that may be
// smaller than the screen (the bottom bar, a dialog, the cursor), and a layout can put it partly or wholly outside.
namespace obl::surface_clip {

// The size of a destination surface in pixels.
struct Extent {
    int width, height;
};

// The part of a draw that lands inside the destination: `source` is that part in source coordinates (right and bottom
// exclusive) and (x, y) is where its first pixel lands. An empty window may have right below left or bottom below top.
struct Window {
    screen::Rect source;
    int x, y;
    constexpr bool IsEmpty() const { return source.right <= source.left || source.bottom <= source.top; }
};

// Cuts a draw that puts the first pixel of `source` at (x, y) down to the surface. A draw inside it comes back unchanged.
constexpr Window Clip(const screen::Rect& source, int x, int y, Extent surface)
{
    const int skipX = std::max(0, -x), skipY = std::max(0, -y);
    return {{source.left + skipX, source.top + skipY, std::min(source.right, source.left + surface.width - x),
                    std::min(source.bottom, source.top + surface.height - y)},
            x + skipX, y + skipY};
}

} // namespace obl::surface_clip
