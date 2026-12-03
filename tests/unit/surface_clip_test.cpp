#include "game/ui/blit.h"
#include "game/ui/surface_clip.h"
#include "unit_test.h"

#include <array>
#include <cstdint>
#include <functional>
#include <vector>

using namespace obl;
using namespace obl::surface_clip;

namespace {

constexpr int kWidth = 6, kHeight = 5;
constexpr int kMargin = 16; // guard pixels around the surface, more than any sprite below reaches past it
constexpr int kCanvasWidth = kWidth + 2 * kMargin, kCanvasHeight = kHeight + 2 * kMargin;
constexpr uint16_t kUntouched = 0x2104;

// A sprite of 4 x 4 opaque pixels, one literal run per row.
constexpr uint8_t kSprite[]{4, 1, 2, 3, 4, 4, 5, 6, 7, 8, 4, 9, 10, 11, 12, 4, 13, 14, 15, 16};

std::array<uint16_t, 256> Palette()
{
    std::array<uint16_t, 256> palette{};
    for (size_t i = 0; i < palette.size(); ++i) palette[i] = static_cast<uint16_t>(0x4000 + i);
    return palette;
}

// `draw` puts the sprite at (x, y) of a surface of `extent` that starts at `bits`.
using Draw = std::function<void(uint16_t* bits, int x, int y, Extent extent)>;

// Draws once onto a surface far larger than the sprite's reach (nothing is cut) and once onto the small surface inside the same
// canvas: the small surface must hold the same pixels and everything around it must stay untouched.
bool StaysInside(const Draw& draw, int x, int y)
{
    std::vector<uint16_t> whole(kCanvasWidth * kCanvasHeight, kUntouched), cut = whole;
    draw(whole.data(), x + kMargin, y + kMargin, {kCanvasWidth, kCanvasHeight});
    draw(cut.data() + kMargin * kCanvasWidth + kMargin, x, y, {kWidth, kHeight});
    for (int row = 0; row < kCanvasHeight; ++row)
        for (int column = 0; column < kCanvasWidth; ++column) {
            const bool inside = row >= kMargin && row < kMargin + kHeight && column >= kMargin && column < kMargin + kWidth;
            const size_t at = static_cast<size_t>(row * kCanvasWidth + column);
            if (cut[at] != (inside ? whole[at] : kUntouched)) return false;
        }
    return true;
}

bool StaysInsideEverywhere(const Draw& draw)
{
    for (int y = -7; y <= kHeight + 2; ++y)
        for (int x = -7; x <= kWidth + 2; ++x)
            if (!StaysInside(draw, x, y)) return false;
    return true;
}

} // namespace

OBL_TEST_CASE("surface_clip.window_inside_is_unchanged_and_outside_is_cut")
{
    const Window inside = Clip({1, 2, 5, 6}, 3, 4, {10, 10});
    OBL_CHECK(!inside.IsEmpty());
    OBL_CHECK(inside.x == 3 && inside.y == 4);
    OBL_CHECK(inside.source.left == 1 && inside.source.top == 2 && inside.source.right == 5 && inside.source.bottom == 6);

    const Window corner = Clip({0, 0, 8, 8}, -3, -2, {4, 4});
    OBL_CHECK(corner.x == 0 && corner.y == 0);
    OBL_CHECK(corner.source.left == 3 && corner.source.top == 2 && corner.source.right == 7 && corner.source.bottom == 6);

    const Window past = Clip({0, 0, 8, 8}, 6, 7, {10, 10});
    OBL_CHECK(past.source.right == 4 && past.source.bottom == 3);

    OBL_CHECK(Clip({0, 0, 4, 4}, 0, -4, {10, 10}).IsEmpty());
    OBL_CHECK(Clip({0, 0, 4, 4}, 0, -400, {10, 10}).IsEmpty());
    OBL_CHECK(Clip({0, 0, 4, 4}, -4, 0, {10, 10}).IsEmpty());
    OBL_CHECK(Clip({0, 0, 4, 4}, 10, 0, {10, 10}).IsEmpty());
    OBL_CHECK(Clip({0, 0, 4, 4}, 0, 10, {10, 10}).IsEmpty());
    OBL_CHECK(Clip({0, 0, 4, 4}, 0, 0, {0, 0}).IsEmpty());
}

OBL_TEST_CASE("surface_clip.surface_sprite_writers_draw_only_inside_the_surface")
{
    const auto palette = Palette();
    const blit::Masks masks{0x7bde, 0x739c};
    const auto rect = [](int pitch, int x, int y, int left, int top) { return blit::RleRect{pitch, x, y, 4, 4, left, top, 4, 4}; };
    const auto pitchOf = [](Extent extent) { return extent.width == kWidth ? kCanvasWidth : extent.width; };
    // The whole sprite and a part of it (a partial draw skips its first column and row).
    for (const int skip : {0, 1}) {
        OBL_CHECK(StaysInsideEverywhere([&](uint16_t* bits, int x, int y, Extent extent) {
            blit::Ui(bits, kSprite, palette.data(), rect(pitchOf(extent), x, y, skip, skip), extent);
        }));
        OBL_CHECK(StaysInsideEverywhere([&](uint16_t* bits, int x, int y, Extent extent) {
            blit::Translucent(bits, kSprite, palette.data(), rect(pitchOf(extent), x, y, skip, skip), masks, extent);
        }));
        // At scale 2 the 4 x 4 texture covers 2 x 2 logical pixels, at scale 0.5 it covers 8 x 8.
        for (const double scale : {2.0, 0.5}) {
            const int logical = static_cast<int>(4 / scale);
            OBL_CHECK(StaysInsideEverywhere([&](uint16_t* bits, int x, int y, Extent extent) {
                blit::UiScaled(bits, kSprite, palette.data(), {pitchOf(extent), x, y, 4, 4, skip, skip, logical, logical}, scale, extent);
            }));
            OBL_CHECK(StaysInsideEverywhere([&](uint16_t* bits, int x, int y, Extent extent) {
                blit::TranslucentScaled(
                        bits, kSprite, palette.data(), {pitchOf(extent), x, y, 4, 4, skip, skip, logical, logical}, masks, scale, extent);
            }));
        }
    }
}

OBL_TEST_CASE("surface_clip.surface_sprite_far_above_the_surface_writes_nothing")
{
    const auto palette = Palette();
    std::vector<uint16_t> surface(kWidth * kHeight, kUntouched);
    const auto before = surface;
    // A control 300 rows above a bar surface: without the cut the index lies far before the pixels.
    blit::Ui(surface.data(), kSprite, palette.data(), {kWidth, 1, -300, 4, 4, 0, 0, 4, 4}, {kWidth, kHeight});
    blit::UiScaled(surface.data(), kSprite, palette.data(), {kWidth, 1, -300, 4, 4, 0, 0, 2, 2}, 2.0, {kWidth, kHeight});
    OBL_CHECK(surface == before);
}
