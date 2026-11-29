#include "game/ui/sprite_scan.h"

#include <cmath>

namespace obl::sprite_scan {

bool FindFirstOpaque(const uint8_t* frame, int width, int height, Opaque* result)
{
    const uint8_t* p = frame;
    for (int row = 0; row < height; ++row) {
        for (int column = 0; column < width;) {
            const int control = static_cast<int8_t>(*p++);
            if (control < 0) {
                column -= control;
                continue;
            }
            p += control;
            column += control;
            if (*p != 0) {
                result->x = column;
                result->y = row;
                return true;
            }
        }
    }
    return false;
}

bool HitTest(const uint8_t* frame, int width, int x, int y, bool maskOnly)
{
    const uint8_t* p = frame;
    for (; y > 0; --y) {
        for (int column = 0; column < width;) {
            const int control = static_cast<int8_t>(*p++);
            if (control < 0) {
                column -= control;
            } else {
                column += control;
                if (!maskOnly) p += control;
            }
        }
    }
    if (x <= 0) return false;
    for (int column = 0;;) {
        const int control = static_cast<int8_t>(*p++);
        if (control >= 0) {
            column += control;
            if (!maskOnly) p += control;
            if (x <= column) return true;
        } else {
            column -= control;
            if (x <= column) return false;
        }
    }
}

bool HitTestScaled(const uint8_t* frame, int width, int height, int x, int y, double scale, bool maskOnly)
{
    if (!frame || width <= 0 || height <= 0 || scale <= 0.0) return false;
    const int texX = static_cast<int>(std::floor((static_cast<double>(x) + 0.5) * scale));
    const int texY = static_cast<int>(std::floor((static_cast<double>(y) + 0.5) * scale));
    if (texX < 0 || texX >= width || texY < 0 || texY >= height) return false;
    // HitTest uses 1-based column coordinates (column c tests 0-based pixel c - 1).
    return HitTest(frame, width, texX + 1, texY, maskOnly);
}

} // namespace obl::sprite_scan
