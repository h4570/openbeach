#include "blit.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>

namespace obl::blit {

uint16_t ColorTexture::Blend(uint32_t argb, uint16_t background, bool half) const
{
    const unsigned alpha = (argb >> 24) / (half ? 2 : 1);
    const auto channel = [&](int sourceShift, int destShift, int bits) {
        const unsigned mask = (1u << bits) - 1;
        const unsigned source = (argb >> sourceShift) & 255;
        const unsigned packed = (background >> destShift) & mask;
        const unsigned dest = (packed << (8 - bits)) | (packed >> (2 * bits - 8));
        return ((source * alpha + dest * (255 - alpha)) / 255 >> (8 - bits)) << destShift;
    };
    return static_cast<uint16_t>(channel(16, rgb555 ? 10 : 11, 5) | channel(8, 5, rgb555 ? 5 : 6) | channel(0, 0, 5));
}

namespace {

// `surface` is the size of a surface destination, null for the scene.
template<class Pixel>
void DrawRle(Pixel* dst, const uint8_t* rle, const uint16_t* palette, RleRect r, bool translucent, Masks masks,
        const surface_clip::Extent* surface)
{
    // Ui32's left-clipped branch consumes the stream but never writes; Ui16 still draws.
    if constexpr (sizeof(Pixel) == 4) {
        if (!translucent && r.left > 0) return;
    }
    const bool full = r.left <= 0 && r.top <= 0 && r.width <= r.right && r.height <= r.bottom;
    const int firstRow = std::max(0, r.top);
    const int rows = full ? r.height : r.bottom - r.top;
    const int left = std::max(0, r.left);
    // Every branch that draws with a positive left bound ignores the right bound.
    const int right = full || left > 0 ? r.width : r.right;
    if (rows <= 0 || r.width <= 0) return;
    // The source columns and rows that are written; source (left, firstRow) lands at (r.x, r.y).
    screen::Rect drawn{left, firstRow, right, firstRow + rows};
    if (surface) {
        const auto window = surface_clip::Clip(drawn, r.x, r.y, *surface);
        if (window.IsEmpty()) return;
        drawn = window.source;
    }
    for (int row = 0; row < drawn.bottom; ++row) {
        int x = 0;
        while (x < r.width) {
            const int run = static_cast<int8_t>(*rle++);
            if (run <= 0) {
                x -= run;
                continue;
            }
            for (int i = 0; i < run; ++i, ++x) {
                const uint8_t index = *rle++;
                if (row < drawn.top || x < drawn.left || x >= drawn.right) continue;
                Pixel& out = dst[(r.y + row - firstRow) * r.pitch + r.x + x - left];
                const uint16_t color = translucent ? Blend(index, static_cast<uint16_t>(out), palette, masks) : palette[index];
                if constexpr (sizeof(Pixel) == 4)
                    out = 0xffff0000u | color;
                else
                    out = color;
            }
        }
    }
}

} // namespace

uint16_t Blend(uint8_t index, uint16_t background, const uint16_t* palette, Masks masks)
{
    const uint16_t color = palette[index & 63];
    const auto half = [masks](uint16_t v) { return (v & masks.half) >> 1; };
    const auto quarter = [masks](uint16_t v) { return (v & masks.quarter) >> 2; };
    switch (index >> 6) {
    case 0: return color;
    case 1: return static_cast<uint16_t>(half(color) + quarter(color) + quarter(background));
    case 2: return static_cast<uint16_t>(half(color) + half(background));
    default: return static_cast<uint16_t>(half(background) + quarter(color) + quarter(background));
    }
}

void Ui(uint16_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect r, surface_clip::Extent surface)
{
    DrawRle(dst, rle, palette, r, false, {}, &surface);
}

void Ui(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect r)
{
    DrawRle(dst, rle, palette, r, false, {}, nullptr);
}

namespace {

std::vector<uint16_t> DecodeRle(const uint8_t* rle, int width, int height)
{
    // 0 = transparent, 0x100 | index = opaque pixel with palette/depth payload byte.
    std::vector<uint16_t> tex(static_cast<size_t>(width) * static_cast<size_t>(height), 0);
    for (int row = 0; row < height; ++row) {
        int x = 0;
        uint16_t* rowOut = tex.data() + static_cast<size_t>(row) * static_cast<size_t>(width);
        while (x < width) {
            const int run = static_cast<int8_t>(*rle++);
            if (run <= 0) {
                x -= run;
                continue;
            }
            for (int i = 0; i < run; ++i, ++x) {
                const uint8_t index = *rle++;
                if (x < width) rowOut[x] = static_cast<uint16_t>(0x100u | index);
            }
        }
    }
    return tex;
}

std::vector<uint8_t> DecodeMaskRle(const uint8_t* runs, int width, int height)
{
    std::vector<uint8_t> mask(static_cast<size_t>(width) * static_cast<size_t>(height), 0);
    for (int row = 0; row < height; ++row) {
        int x = 0;
        uint8_t* rowOut = mask.data() + static_cast<size_t>(row) * static_cast<size_t>(width);
        while (x < width) {
            const int run = static_cast<int8_t>(*runs++);
            if (run <= 0) {
                x -= run;
                continue;
            }
            for (int i = 0; i < run; ++i, ++x) {
                if (x < width) rowOut[x] = 1;
            }
        }
    }
    return mask;
}

template<class Pixel>
void DrawRleScaled(Pixel* dst, const uint8_t* rle, const uint16_t* palette, RleRect r, double scale, bool translucent, Masks masks,
        bool retainDepth, const surface_clip::Extent* surface)
{
    if (!dst || (!r.rgba.pixels && !rle) || !palette || r.width <= 0 || r.height <= 0 || scale <= 0.0) return;
    const int logicalW = std::max(1, static_cast<int>(std::lround(static_cast<double>(r.width) / scale)));
    const int logicalH = std::max(1, static_cast<int>(std::lround(static_cast<double>(r.height) / scale)));
    const int clipL = std::max(0, r.left);
    const int clipT = std::max(0, r.top);
    const int clipR = std::min(logicalW, r.right);
    const int clipB = std::min(logicalH, r.bottom);
    if (clipL >= clipR || clipT >= clipB) return;
    // Logical (clipL, clipT) lands at (r.x, r.y).
    surface_clip::Window drawn{{clipL, clipT, clipR, clipB}, r.x, r.y};
    if (surface) drawn = surface_clip::Clip(drawn.source, r.x, r.y, *surface);
    if (drawn.IsEmpty()) return;

    const auto tex = r.rgba.pixels ? std::vector<uint16_t>{} : DecodeRle(rle, r.width, r.height);
    for (int ly = drawn.source.top; ly < drawn.source.bottom; ++ly) {
        const int sy = std::clamp(static_cast<int>((static_cast<double>(ly) + 0.5) * scale), 0, r.height - 1);
        const size_t rowOffset = static_cast<size_t>(sy) * r.width;
        const uint32_t* rgba = r.rgba.pixels ? r.rgba.pixels + rowOffset : nullptr;
        const uint16_t* srcRow = rgba ? nullptr : tex.data() + static_cast<size_t>(sy) * static_cast<size_t>(r.width);
        Pixel* dstRow = dst + (drawn.y + ly - drawn.source.top) * r.pitch + drawn.x;
        for (int lx = drawn.source.left; lx < drawn.source.right; ++lx) {
            const int sx = std::clamp(static_cast<int>((static_cast<double>(lx) + 0.5) * scale), 0, r.width - 1);
            const uint16_t cell = rgba ? 0 : srcRow[sx];
            if (rgba ? !(rgba[sx] >> 24) : !cell) continue;
            const uint8_t index = static_cast<uint8_t>(cell & 0xffu);
            Pixel& out = dstRow[lx - drawn.source.left];
            const uint16_t color = rgba ? r.rgba.Blend(rgba[sx], static_cast<uint16_t>(out), translucent)
                    : translucent       ? Blend(index, static_cast<uint16_t>(out), palette, masks)
                                        : palette[index];
            if constexpr (sizeof(Pixel) == 4)
                out = (retainDepth ? (out & 0xffff0000u) : 0xffff0000u) | color;
            else
                out = color;
        }
    }
}

} // namespace

void UiScaled(uint16_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect r, double scale, surface_clip::Extent surface)
{
    DrawRleScaled(dst, rle, palette, r, scale, false, {}, false, &surface);
}

void UiScaled(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect r, double scale)
{
    DrawRleScaled(dst, rle, palette, r, scale, false, {}, false, nullptr);
}

void Type2Scaled(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect r, double scale)
{
    DrawRleScaled(dst, rle, palette, r, scale, false, {}, true, nullptr);
}

void TranslucentScaled(
        uint16_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect r, Masks masks, double scale, surface_clip::Extent surface)
{
    DrawRleScaled(dst, rle, palette, r, scale, true, masks, false, &surface);
}

void TranslucentScaled(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect r, Masks masks, double scale)
{
    DrawRleScaled(dst, rle, palette, r, scale, true, masks, false, nullptr);
}

void Translucent(uint16_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect r, Masks masks, surface_clip::Extent surface)
{
    DrawRle(dst, rle, palette, r, true, masks, &surface);
}

void Type2(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect r)
{
    if (!(r.left <= 0 && r.top <= 0 && r.width <= r.right && r.height <= r.bottom)) {
        Ui(dst, rle, palette, r);
        return;
    }
    for (int row = 0; row < r.height; ++row) {
        bool connected = false;
        int x = 0;
        while (x < r.width) {
            const int run = static_cast<int8_t>(*rle++);
            if (run < 0) {
                x -= run;
                connected = false;
                continue;
            }
            // Legal Type2 streams contain positive literals, never zero controls.
            for (int i = 0; i < run; ++i, ++x) {
                const uint16_t color = i == 0 && !connected ? static_cast<uint16_t>(r.width) : palette[*rle];
                ++rle;
                auto& out = dst[(r.y + row) * r.pitch + r.x + x];
                out = (out & 0xffff0000u) | color;
            }
            connected = true;
        }
    }
}

void Type2ZoomOut(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect r, double scale)
{
    if (!dst || (!r.rgba.pixels && !rle) || !palette || r.width <= 0 || r.height <= 0 || scale <= 0.0) return;
    const int logicalW = std::max(1, static_cast<int>(std::lround(static_cast<double>(r.width) / scale)));
    const int logicalH = std::max(1, static_cast<int>(std::lround(static_cast<double>(r.height) / scale)));
    const int clipL = std::max(0, r.left);
    const int clipT = std::max(0, r.top);
    const int clipR = std::min(logicalW, r.right);
    const int clipB = std::min(logicalH, r.bottom);
    if (clipL >= clipR || clipT >= clipB) return;

    const auto tex = r.rgba.pixels ? std::vector<uint16_t>{} : DecodeRle(rle, r.width, r.height);
    for (int ly = clipT; ly < clipB; ++ly) {
        const int local = ly - clipT;
        // The destination is the half-size scene: only the rows and columns of even destination parity are sampled.
        if (((r.y + local) & 1) != 0) continue;
        const int sy = std::clamp(static_cast<int>((static_cast<double>(ly) + 0.5) * scale), 0, r.height - 1);
        const size_t rowOffset = static_cast<size_t>(sy) * r.width;
        const uint32_t* rgba = r.rgba.pixels ? r.rgba.pixels + rowOffset : nullptr;
        const uint16_t* srcRow = rgba ? nullptr : tex.data() + static_cast<size_t>(sy) * static_cast<size_t>(r.width);
        uint32_t* dstRow = dst + (r.y / 2 + local / 2) * r.pitch + r.x / 2;
        for (int lx = clipL; lx < clipR; ++lx) {
            if (((r.x + (lx - clipL)) & 1) != 0) continue;
            const int sx = std::clamp(static_cast<int>((static_cast<double>(lx) + 0.5) * scale), 0, r.width - 1);
            const uint16_t cell = rgba ? 0 : srcRow[sx];
            if (rgba ? !(rgba[sx] >> 24) : !cell) continue;
            // Unscaled sprites keep Type2's width marker on the first literal after a gap.
            const bool marker = !rgba && scale == 1.0 && (sx == 0 || !srcRow[sx - 1]);
            uint32_t& out = dstRow[(lx - clipL) / 2];
            const uint16_t color = rgba ? r.rgba.Blend(rgba[sx], static_cast<uint16_t>(out))
                    : marker            ? static_cast<uint16_t>(r.width)
                                        : palette[cell & 0xffu];
            out = (out & 0xffff0000u) | color;
        }
    }
}

void TranslucentZoomOut(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect r, Masks masks, double scale)
{
    if (!dst || (!r.rgba.pixels && !rle) || !palette || r.width <= 0 || r.height <= 0 || scale <= 0.0) return;
    const int logicalW = std::max(1, static_cast<int>(std::lround(static_cast<double>(r.width) / scale)));
    const int logicalH = std::max(1, static_cast<int>(std::lround(static_cast<double>(r.height) / scale)));
    const int clipL = std::max(0, r.left);
    const int clipT = std::max(0, r.top);
    const int clipR = std::min(logicalW, r.right);
    const int clipB = std::min(logicalH, r.bottom);
    if (clipL >= clipR || clipT >= clipB) return;

    const auto tex = r.rgba.pixels ? std::vector<uint16_t>{} : DecodeRle(rle, r.width, r.height);
    for (int ly = clipT; ly < clipB; ++ly) {
        const int local = ly - clipT;
        // The destination is the half-size scene: only the rows and columns of even destination parity are sampled.
        if (((r.y + local) & 1) != 0) continue;
        const int sy = std::clamp(static_cast<int>((static_cast<double>(ly) + 0.5) * scale), 0, r.height - 1);
        const size_t rowOffset = static_cast<size_t>(sy) * static_cast<size_t>(r.width);
        const uint32_t* rgba = r.rgba.pixels ? r.rgba.pixels + rowOffset : nullptr;
        const uint16_t* srcRow = rgba ? nullptr : tex.data() + rowOffset;
        uint32_t* dstRow = dst + (r.y / 2 + local / 2) * r.pitch + r.x / 2;
        for (int lx = clipL; lx < clipR; ++lx) {
            if (((r.x + (lx - clipL)) & 1) != 0) continue;
            const int sx = std::clamp(static_cast<int>((static_cast<double>(lx) + 0.5) * scale), 0, r.width - 1);
            const uint16_t cell = rgba ? 0 : srcRow[sx];
            if (rgba ? !(rgba[sx] >> 24) : !cell) continue;
            uint32_t& out = dstRow[(lx - clipL) / 2];
            const uint16_t color = rgba ? r.rgba.Blend(rgba[sx], static_cast<uint16_t>(out))
                                        : Blend(static_cast<uint8_t>(cell & 0xffu), static_cast<uint16_t>(out), palette, masks);
            // The 1:1 draw of the scene leaves the depth word at 0xffff; the half-size scene keeps that.
            out = 0xffff0000u | color;
        }
    }
}

void RleToBytes(uint8_t* dst, const uint8_t* rle, RleRect r, bool zoom)
{
    const bool full = r.left <= 0 && r.top <= 0 && r.width <= r.right && r.height <= r.bottom;
    const int first = std::max(0, r.top), rows = full ? r.height : r.bottom - r.top;
    for (int row = 0; row < first + rows; ++row) {
        int x = 0, outX = 0, skip = std::max(0, r.left);
        const int local = row - first;
        const bool draw = row >= first && (!zoom || ((r.y + local) & 1) == 0);
        const int outY = zoom ? r.y / 2 + local / 2 : r.y + local;
        while (x < r.width) {
            const int run = static_cast<int8_t>(*rle++);
            const int length = std::abs(run);
            for (int i = 0; i < length; ++i, ++x) {
                const int value = run > 0 ? static_cast<int>(*rle++) - 24 : 0;
                if (row < first) continue;
                if (skip > 0) {
                    --skip;
                    continue;
                }
                const bool sample = draw && (!zoom || ((r.x + x) & 1) == 0);
                if (run < 0) {
                    // Left-clipped gaps ignore right; unzoomed right-only gaps
                    // advance the whole run when its start is before right.
                    if (sample && (zoom || r.left > 0 || full || x - i < r.right)) ++outX;
                } else if (full || x < r.right) {
                    if (sample) {
                        auto& out = dst[outY * r.pitch + (zoom ? r.x / 2 : r.x) + outX];
                        if (out < value) out = static_cast<uint8_t>(value);
                        ++outX;
                    }
                }
            }
        }
    }
}

void RleToBytesScaled(uint8_t* dst, const uint8_t* rle, RleRect r, bool zoom, double scale)
{
    if (!dst || !rle || r.width <= 0 || r.height <= 0 || scale <= 0.0) return;
    const int logicalW = std::max(1, static_cast<int>(std::lround(static_cast<double>(r.width) / scale)));
    const int logicalH = std::max(1, static_cast<int>(std::lround(static_cast<double>(r.height) / scale)));
    const int clipL = std::max(0, r.left);
    const int clipT = std::max(0, r.top);
    const int clipR = std::min(logicalW, r.right);
    const int clipB = std::min(logicalH, r.bottom);
    if (clipL >= clipR || clipT >= clipB) return;

    const auto tex = DecodeRle(rle, r.width, r.height);
    for (int ly = clipT; ly < clipB; ++ly) {
        const int local = ly - clipT;
        if (zoom && ((r.y + local) & 1) != 0) continue;
        const int outY = zoom ? r.y / 2 + local / 2 : r.y + local;
        const int sy = std::clamp(static_cast<int>((static_cast<double>(ly) + 0.5) * scale), 0, r.height - 1);
        const uint16_t* srcRow = tex.data() + static_cast<size_t>(sy) * static_cast<size_t>(r.width);
        uint8_t* dstRow = dst + outY * r.pitch + (zoom ? r.x / 2 : r.x);
        for (int lx = clipL; lx < clipR; ++lx) {
            if (zoom && ((r.x + lx) & 1) != 0) continue;
            const int sx = std::clamp(static_cast<int>((static_cast<double>(lx) + 0.5) * scale), 0, r.width - 1);
            const uint16_t cell = srcRow[sx];
            if (!cell) continue;
            const int value = static_cast<int>(cell & 0xffu) - 24;
            uint8_t& out = dstRow[zoom ? (lx - clipL) / 2 : (lx - clipL)];
            if (out < value) out = static_cast<uint8_t>(value);
        }
    }
}

void RleClear(uint8_t* dst, const uint8_t* runs, RleRect r)
{
    const bool full = r.left <= 0 && r.top <= 0 && r.width <= r.right && r.height <= r.bottom;
    const int first = std::max(0, r.top), rows = full ? r.height : r.bottom - r.top;
    for (int row = 0; row < first + rows; ++row) {
        int x = 0, outX = 0, skip = std::max(0, r.left);
        while (x < r.width) {
            const int run = static_cast<int8_t>(*runs++);
            for (int i = 0; i < std::abs(run); ++i, ++x) {
                if (row < first) continue;
                if (skip > 0) {
                    --skip;
                    continue;
                }
                if (run < 0) {
                    if (r.left > 0 || full || x - i < r.right) ++outX;
                } else if (full || x < r.right) {
                    dst[(r.y + row - first) * r.pitch + r.x + outX++] = 0;
                }
            }
        }
    }
}

void RleClearScaled(uint8_t* dst, const uint8_t* runs, RleRect r, double scale)
{
    if (!dst || !runs || r.width <= 0 || r.height <= 0 || scale <= 0.0) return;
    const int logicalW = std::max(1, static_cast<int>(std::lround(static_cast<double>(r.width) / scale)));
    const int logicalH = std::max(1, static_cast<int>(std::lround(static_cast<double>(r.height) / scale)));
    const int clipL = std::max(0, r.left);
    const int clipT = std::max(0, r.top);
    const int clipR = std::min(logicalW, r.right);
    const int clipB = std::min(logicalH, r.bottom);
    if (clipL >= clipR || clipT >= clipB) return;

    const auto mask = DecodeMaskRle(runs, r.width, r.height);
    for (int ly = clipT; ly < clipB; ++ly) {
        const int sy = std::clamp(static_cast<int>((static_cast<double>(ly) + 0.5) * scale), 0, r.height - 1);
        const uint8_t* srcRow = mask.data() + static_cast<size_t>(sy) * static_cast<size_t>(r.width);
        uint8_t* dstRow = dst + (r.y + ly - clipT) * r.pitch + r.x;
        for (int lx = clipL; lx < clipR; ++lx) {
            const int sx = std::clamp(static_cast<int>((static_cast<double>(lx) + 0.5) * scale), 0, r.width - 1);
            if (srcRow[sx]) dstRow[lx - clipL] = 0;
        }
    }
}

void MaxBytes(uint8_t* dst, const uint8_t* src, RleRect r)
{
    for (int row = 0; row < r.bottom - r.top; ++row)
        for (int x = r.left; x < r.right; ++x) {
            auto& out = dst[(r.y + row) * r.pitch + r.x + x - r.left];
            out = std::max(out, src[(r.top + row) * r.width + x]);
        }
}

void Translucent(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect r, Masks masks)
{
    DrawRle(dst, rle, palette, r, true, masks, nullptr);
}

void Depth(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect r, uint32_t depth, int slant, Masks masks, DepthKind kind,
        bool zoom, uint16_t keyline, uint8_t* light, int lightPitch)
{
    const bool full = r.left <= 0 && r.top <= 0 && r.width <= r.right && r.height <= r.bottom;
    const bool type12 = kind == DepthKind::Type12;
    const bool lit = kind == DepthKind::Lit;
    const bool actor = kind == DepthKind::Actor;
    const int firstRow = std::max(0, r.top);
    const int rows = full ? r.height : r.bottom - r.top;
    if (rows <= 0 || r.width <= 0) return;
    // Use unsigned arithmetic to reproduce the game's wrapping high-word depth accumulator.
    if (zoom && actor && (r.y & 1)) depth += 8;
    uint32_t z = ((depth & 0xffffu) - (type12 ? r.height * 16u : slant * 8u)) << 16;
    for (int row = 0; row < firstRow + rows; ++row, ++slant) {
        z += type12 || slant >= 0 ? 0x100000u : 0xfff80000u;
        const int localRow = row - firstRow;
        const bool drawRow = row >= firstRow && (!zoom || ((localRow & 1) == (full && actor ? 0 : 1)));
        int outX = 0, x = 0, skip = std::max(0, r.left);
        const int outY = zoom ? r.y / 2 + localRow / 2 : r.y + localRow;
        auto write = [&](uint8_t index, bool endpoint) {
            uint32_t& out = dst[outY * r.pitch + (zoom ? r.x / 2 : r.x) + outX];
            const uint32_t oldZ = out & 0xffff0000u;
            if (oldZ > z) {
                if (kind == DepthKind::Keyline && full && endpoint) out = keyline;
                return;
            }
            uint32_t newZ = z;
            // Actor and non-zoom Type12 blends retain background depth. Actor ZoomOut
            // also retains it for opaque pixels after the slant crosses zero.
            if (!lit && kind != DepthKind::Keyline && ((!zoom && (index & 0xc0)) || (zoom && actor && ((index & 0xc0) || slant >= 0))))
                newZ = oldZ;
            out = newZ | Blend(index, static_cast<uint16_t>(out), palette, masks);
            if (lit) light[outY * lightPitch + (zoom ? r.x / 2 : r.x) + outX] = full && !zoom && endpoint ? 4 : 2;
        };
        while (x < r.width) {
            const int run = static_cast<int8_t>(*rle++);
            if (run <= 0) {
                int length = -run;
                if (row < firstRow) {
                    x += length;
                    continue;
                }
                const int clipped = std::min(skip, length);
                skip -= clipped;
                x += clipped;
                length -= clipped;
                if (!zoom) {
                    if (r.left > 0 || full || x < r.right) outX += length;
                } else if (type12) {
                    if (drawRow && (r.left > 0 || full || x < r.right)) outX += length / 2 + (full ? 0 : (x & 1));
                } else if (full && actor) {
                    if (drawRow) outX += (length + (x & 1)) / 2;
                } else if (r.left > 0 || full || x < r.right) {
                    outX += length / 2;
                }
                x += length;
                continue;
            }
            int parity = x & 1;
            for (int i = 0; i < run; ++i, ++x) {
                const uint8_t index = *rle++;
                if (row < firstRow) continue;
                if (skip > 0) {
                    --skip;
                    continue;
                }
                const bool inRight = full || (r.left > 0 && !(!zoom && actor)) || x < r.right;
                if (!inRight) continue;
                bool sample = drawRow;
                if (zoom) {
                    if (type12 && full)
                        sample = drawRow && (i % 2 == 0);
                    else if (type12 || (full && actor))
                        sample = drawRow && (x & 1);
                    else {
                        sample = drawRow && parity;
                        if (drawRow) parity ^= 1;
                    }
                }
                if (sample) write(index, i == 0 || (run > 1 && i == run - 1));
                if (!zoom || sample) ++outX;
            }
        }
    }
}

void DepthScaled(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect r, uint32_t depth, int slant, Masks masks,
        DepthKind kind, double scale, bool zoom, uint16_t keyline, uint8_t* light, int lightPitch)
{
    if (!dst || (!r.rgba.pixels && !rle) || !palette || r.width <= 0 || r.height <= 0 || scale <= 0.0) return;
    const int logicalW = std::max(1, static_cast<int>(std::lround(static_cast<double>(r.width) / scale)));
    const int logicalH = std::max(1, static_cast<int>(std::lround(static_cast<double>(r.height) / scale)));
    const int clipL = std::max(0, r.left);
    const int clipT = std::max(0, r.top);
    const int clipR = std::min(logicalW, r.right);
    const int clipB = std::min(logicalH, r.bottom);
    if (clipL >= clipR || clipT >= clipB) return;

    const auto tex = r.rgba.pixels ? std::vector<uint16_t>{} : DecodeRle(rle, r.width, r.height);
    const bool full = r.left <= 0 && r.top <= 0 && logicalW <= r.right && logicalH <= r.bottom;
    const bool type12 = kind == DepthKind::Type12;
    const bool lit = kind == DepthKind::Lit;
    const bool actor = kind == DepthKind::Actor;

    if (zoom && actor && (r.y & 1)) depth += 8;
    uint32_t z = ((depth & 0xffffu) - (type12 ? logicalH * 16u : slant * 8u)) << 16;
    for (int ly = 0; ly < clipB; ++ly, ++slant) {
        z += type12 || slant >= 0 ? 0x100000u : 0xfff80000u;
        if (ly < clipT) continue;
        const int localRow = ly - clipT;
        const bool drawRow = !zoom || ((localRow & 1) == (full && actor ? 0 : 1));
        if (!drawRow) continue;
        const int outY = zoom ? r.y / 2 + localRow / 2 : r.y + localRow;
        const int sy = std::clamp(static_cast<int>((static_cast<double>(ly) + 0.5) * scale), 0, r.height - 1);
        const size_t rowOffset = static_cast<size_t>(sy) * r.width;
        const uint32_t* rgba = r.rgba.pixels ? r.rgba.pixels + rowOffset : nullptr;
        const uint16_t* srcRow = rgba ? nullptr : tex.data() + static_cast<size_t>(sy) * static_cast<size_t>(r.width);
        const auto isOpaque = [&](int lx) {
            if (lx < clipL || lx >= clipR) return false;
            const int sx = std::clamp(static_cast<int>((static_cast<double>(lx) + 0.5) * scale), 0, r.width - 1);
            return rgba ? (rgba[sx] >> 24) != 0 : srcRow[sx] != 0;
        };
        for (int lx = clipL; lx < clipR; ++lx) {
            const int localCol = lx - clipL;
            if (zoom && ((localCol & 1) != (full && actor ? 0 : 1))) continue;
            const int sx = std::clamp(static_cast<int>((static_cast<double>(lx) + 0.5) * scale), 0, r.width - 1);
            const uint16_t cell = rgba ? 0 : srcRow[sx];
            if (rgba ? !(rgba[sx] >> 24) : !cell) continue;
            const uint8_t index = static_cast<uint8_t>(cell & 0xffu);
            const int outX = zoom ? r.x / 2 + localCol / 2 : r.x + localCol;
            uint32_t& out = dst[outY * r.pitch + outX];
            const uint32_t oldZ = out & 0xffff0000u;
            if (oldZ > z) {
                if (kind == DepthKind::Keyline && full && (!isOpaque(lx - 1) || !isOpaque(lx + 1))) out = keyline;
                continue;
            }
            uint32_t newZ = z;
            if (!lit && kind != DepthKind::Keyline && ((!zoom && (index & 0xc0)) || (zoom && actor && ((index & 0xc0) || slant >= 0))))
                newZ = oldZ;
            out = newZ |
                    (rgba ? r.rgba.Blend(rgba[sx], static_cast<uint16_t>(out)) : Blend(index, static_cast<uint16_t>(out), palette, masks));
            if (lit && light) light[outY * lightPitch + outX] = full && !zoom && (!isOpaque(lx - 1) || !isOpaque(lx + 1)) ? 4 : 2;
        }
    }
}

void Bitmap(uint32_t* dst, const uint8_t* src, const uint16_t* palette, BitmapRect r, bool keyed, uint16_t colorMask)
{
    for (int y = r.height - 1; y >= 0; --y) {
        for (int x = 0; x < r.width; ++x) {
            const uint8_t index = src[(r.srcY + y) * r.srcPitch + r.srcX + x];
            if (keyed && index == 0) continue;
            uint32_t& out = dst[(r.dstY + y) * r.dstPitch + r.dstX + x];
            out = (out & 0xffff0000u) | (palette[index] & colorMask);
        }
    }
}

void Bitmap(uint16_t* dst, const uint8_t* src, const uint16_t* palette, BitmapRect r)
{
    for (int y = r.height - 1; y >= 0; --y) {
        for (int x = 0; x < r.width; ++x) {
            const uint8_t index = src[(r.srcY + y) * r.srcPitch + r.srcX + x];
            if (index != 0) dst[y * (static_cast<unsigned>(r.dstPitch) >> 1) + r.dstX + x] = palette[index];
        }
    }
}

void Ramp(uint32_t* dst, const uint8_t* rle, const uint8_t* depthFrame, const uint16_t* palette, RleRect r, uint32_t depth,
        float depthPerPixel, Masks masks, bool ghost, bool zoom)
{
    const bool full = r.left <= 0 && r.top <= 0 && r.width <= r.right && r.height <= r.bottom;
    const int first = std::max(0, r.top), rows = full ? r.height : r.bottom - r.top;
    if (rows <= 0 || r.width <= 0) return;
    // RampZoom aligns an odd top clip by shifting the destination origin up.
    const int originY = zoom ? (r.y - (!ghost && (r.top & 1) ? 1 : 0)) / 2 : r.y;
    for (int row = 0; row < first + rows; ++row) {
        const int local = row - first;
        const bool draw = row >= first && (!zoom || ((ghost ? local : full ? row + r.top : row) & 1));
        int x = 0, outX = 0, skip = std::max(0, r.left);
        const int y = zoom ? originY + local / 2 : originY + local;
        while (x < r.width) {
            const int run = static_cast<int8_t>(*rle++);
            ++depthFrame;
            if (run <= 0) {
                for (int i = 0; i < -run; ++i, ++x) {
                    if (row < first) continue;
                    if (skip > 0) {
                        --skip;
                        continue;
                    }
                    // Left-clipped transparent runs keep advancing beyond right.
                    if ((!zoom || (draw && (x & 1))) && (r.left > 0 || full || x < r.right)) ++outX;
                }
            } else {
                for (int i = 0; i < run; ++i, ++x) {
                    const uint8_t index = *rle++, sample = *depthFrame++;
                    if (row < first) continue;
                    if (skip > 0) {
                        --skip;
                        continue;
                    }
                    if ((!full && x >= r.right) || !draw || (zoom && !(x & 1))) continue;
                    uint32_t& out = dst[y * r.pitch + (zoom ? r.x / 2 : r.x) + outX++];
                    // The game multiplies in double without rounding to float, then the result is truncated.
                    const auto delta =
                            static_cast<int64_t>((static_cast<double>(sample) + (full ? 0 : 1)) * static_cast<double>(depthPerPixel));
                    const uint32_t z = (depth + static_cast<uint32_t>(delta)) << 16;
                    if ((out & 0xffff0000u) <= z) {
                        const uint16_t color = ghost
                                ? static_cast<uint16_t>(((out & masks.half) >> 1) + ((palette[index] & masks.half) >> 1))
                                : palette[index];
                        out = z | color;
                    }
                }
            }
        }
    }
}

void RampScaled(uint32_t* dst, const uint8_t* rle, const uint8_t* depthFrame, int depthWidth, int depthHeight, const uint16_t* palette,
        RleRect r, uint32_t depth, float depthPerPixel, Masks masks, bool ghost, bool zoom, double scale)
{
    if (!dst || (!r.rgba.pixels && !rle) || !palette || r.width <= 0 || r.height <= 0 || scale <= 0.0) return;
    const int logicalW = std::max(1, static_cast<int>(std::lround(static_cast<double>(r.width) / scale)));
    const int logicalH = std::max(1, static_cast<int>(std::lround(static_cast<double>(r.height) / scale)));
    const int clipL = std::max(0, r.left);
    const int clipT = std::max(0, r.top);
    const int clipR = std::min(logicalW, r.right);
    const int clipB = std::min(logicalH, r.bottom);
    if (clipL >= clipR || clipT >= clipB) return;

    const auto colorTex = r.rgba.pixels ? std::vector<uint16_t>{} : DecodeRle(rle, r.width, r.height);
    const bool hasDepth = depthFrame && depthWidth > 0 && depthHeight > 0;
    const auto depthTex = hasDepth ? DecodeRle(depthFrame, depthWidth, depthHeight) : std::vector<uint16_t>{};

    const bool sameDepthSize = hasDepth && depthWidth == r.width && depthHeight == r.height;
    const bool full = r.left <= 0 && r.top <= 0 && logicalW <= r.right && logicalH <= r.bottom;
    const int originY = zoom ? (r.y - (!ghost && (r.top & 1) ? 1 : 0)) / 2 : r.y;
    for (int ly = clipT; ly < clipB; ++ly) {
        const int local = ly - clipT;
        const bool draw = !zoom || ((ghost ? local : full ? ly + r.top : ly) & 1);
        if (!draw) continue;
        const int y = zoom ? originY + local / 2 : originY + local;
        const int sy = std::clamp(static_cast<int>((static_cast<double>(ly) + 0.5) * scale), 0, r.height - 1);
        const size_t rowOffset = static_cast<size_t>(sy) * r.width;
        const uint32_t* rgba = r.rgba.pixels ? r.rgba.pixels + rowOffset : nullptr;
        const uint16_t* colorRow = rgba ? nullptr : colorTex.data() + static_cast<size_t>(sy) * static_cast<size_t>(r.width);
        const uint16_t* depthRow = nullptr;
        if (hasDepth) {
            const int dy = sameDepthSize
                    ? sy
                    : std::clamp(static_cast<int>((static_cast<double>(ly) + 0.5) * depthHeight / logicalH), 0, depthHeight - 1);
            depthRow = depthTex.data() + static_cast<size_t>(dy) * static_cast<size_t>(depthWidth);
        }
        for (int lx = clipL; lx < clipR; ++lx) {
            if (zoom && !(lx & 1)) continue;
            const int sx = std::clamp(static_cast<int>((static_cast<double>(lx) + 0.5) * scale), 0, r.width - 1);
            const uint16_t colorCell = rgba ? 0 : colorRow[sx];
            if (rgba ? !(rgba[sx] >> 24) : !colorCell) continue;
            const uint8_t index = static_cast<uint8_t>(colorCell & 0xffu);
            uint8_t sample = 0;
            if (depthRow) {
                const int dx = sameDepthSize
                        ? sx
                        : std::clamp(static_cast<int>((static_cast<double>(lx) + 0.5) * depthWidth / logicalW), 0, depthWidth - 1);
                if (const uint16_t depthCell = depthRow[dx]) sample = static_cast<uint8_t>(depthCell & 0xffu);
            }
            const int outX = zoom ? r.x / 2 + (lx - clipL) / 2 : r.x + (lx - clipL);
            uint32_t& out = dst[y * r.pitch + outX];
            const auto delta = static_cast<int64_t>((static_cast<double>(sample) + (full ? 0 : 1)) * static_cast<double>(depthPerPixel));
            const uint32_t z = (depth + static_cast<uint32_t>(delta)) << 16;
            if ((out & 0xffff0000u) <= z) {
                const uint16_t color = rgba ? r.rgba.Blend(rgba[sx], static_cast<uint16_t>(out), ghost)
                        : ghost             ? static_cast<uint16_t>(((out & masks.half) >> 1) + ((palette[index] & masks.half) >> 1))
                                            : palette[index];
                out = z | color;
            }
        }
    }
}

void Shadow(uint32_t* dst, const uint8_t* runs, RleRect r, uint32_t depth, Masks masks, bool zoom)
{
    const bool full = r.left <= 0 && r.top <= 0 && r.width <= r.right && r.height <= r.bottom;
    const int first = std::max(0, r.top), rows = full ? r.height : r.bottom - r.top;
    if (rows <= 0 || r.width <= 0) return;
    uint32_t z = (depth - r.height * 16u) << 16;
    for (int row = 0; row < first + rows; ++row) {
        z += 0x100000u;
        const int local = row - first;
        int x = 0, outX = 0, skip = std::max(0, r.left);
        const bool draw = row >= first && (!zoom || (local & 1));
        const int y = zoom ? r.y / 2 + local / 2 : r.y + local;
        while (x < r.width) {
            const int run = static_cast<int8_t>(*runs++);
            if (row < first) {
                x += std::abs(run);
                continue;
            }
            int remainder = run;
            if (run > 0) {
                const int n = zoom ? (run + 1) / 2 : run;
                remainder = run - n * (zoom ? 2 : 1);
                for (int i = 0; i < n; ++i, x += zoom ? 2 : 1) {
                    if (skip > 0) {
                        skip -= zoom ? 2 : 1;
                        continue;
                    }
                    if (draw && (full || x < r.right)) {
                        uint32_t& out = dst[y * r.pitch + (zoom ? r.x / 2 : r.x) + outX++];
                        if ((out & 0xffff0000u) <= z) out = z | ((out & masks.half) >> 1);
                    }
                }
            }
            int length = -remainder;
            while (skip > 0 && length > 0) {
                --skip;
                --length;
                ++x;
            }
            const bool advance = r.left > 0 || (full ? draw : x < r.right);
            if (advance) outX += zoom ? length / 2 : length;
            x += length;
        }
    }
}

void ShadowScaled(uint32_t* dst, const uint8_t* runs, RleRect r, uint32_t depth, Masks masks, bool zoom, double scale)
{
    if (!dst || !runs || r.width <= 0 || r.height <= 0 || scale <= 0.0) return;
    const int logicalW = std::max(1, static_cast<int>(std::lround(static_cast<double>(r.width) / scale)));
    const int logicalH = std::max(1, static_cast<int>(std::lround(static_cast<double>(r.height) / scale)));
    const int clipL = std::max(0, r.left);
    const int clipT = std::max(0, r.top);
    const int clipR = std::min(logicalW, r.right);
    const int clipB = std::min(logicalH, r.bottom);
    if (clipL >= clipR || clipT >= clipB) return;

    const auto mask = DecodeMaskRle(runs, r.width, r.height);
    uint32_t z = (depth - static_cast<uint32_t>(logicalH) * 16u) << 16;
    for (int ly = 0; ly < clipB; ++ly) {
        z += 0x100000u;
        if (ly < clipT) continue;
        const int local = ly - clipT;
        if (zoom && !(local & 1)) continue;
        const int y = zoom ? r.y / 2 + local / 2 : r.y + local;
        const int sy = std::clamp(static_cast<int>((static_cast<double>(ly) + 0.5) * scale), 0, r.height - 1);
        const uint8_t* srcRow = mask.data() + static_cast<size_t>(sy) * static_cast<size_t>(r.width);
        for (int lx = clipL; lx < clipR; ++lx) {
            const int localX = lx - clipL;
            if (zoom && (localX & 1)) continue;
            const int sx = std::clamp(static_cast<int>((static_cast<double>(lx) + 0.5) * scale), 0, r.width - 1);
            if (!srcRow[sx]) continue;
            const int outX = zoom ? r.x / 2 + localX / 2 : r.x + localX;
            uint32_t& out = dst[y * r.pitch + outX];
            if ((out & 0xffff0000u) <= z) out = z | ((out & masks.half) >> 1);
        }
    }
}

void Water(uint32_t* dst, const uint32_t* src, const uint8_t* mask, WaterRect r, Masks masks, WaterColors colors, bool halfRes)
{
    if (!halfRes) {
        r.srcPitch &= 0xffff;
        r.srcX &= 0xffff;
        r.srcY &= 0xffff;
        r.width &= 0xffff;
        r.height &= 0xffff;
    }
    if ((!mask && !src) || !r.width || !r.height) return;
    const uint32_t rows = halfRes ? r.height / 2 : r.height;
    if (!halfRes && rows > 0) {
        const auto srcBegin = reinterpret_cast<uintptr_t>(src + static_cast<size_t>(r.srcY) * r.srcPitch + r.srcX);
        const auto srcEnd = reinterpret_cast<uintptr_t>(src + static_cast<size_t>(r.srcY + rows - 1) * r.srcPitch + r.srcX + r.width);
        const auto dstBegin = reinterpret_cast<uintptr_t>(dst + static_cast<ptrdiff_t>(r.dstY) * r.dstPitch + r.dstX);
        const auto dstEnd = reinterpret_cast<uintptr_t>(
                dst + static_cast<ptrdiff_t>(r.dstY + static_cast<int>(rows) - 1) * r.dstPitch + r.dstX + r.width);
        const bool disjoint = srcEnd <= dstBegin || dstEnd <= srcBegin;
        if (disjoint) {
            const size_t rowBytes = static_cast<size_t>(r.width) * sizeof(uint32_t);
            if (!mask) {
                for (uint32_t y = 0; y < rows; ++y) {
                    const uint32_t* in = src + static_cast<size_t>(r.srcY + y) * r.srcPitch + r.srcX;
                    uint32_t* out = dst + static_cast<ptrdiff_t>(r.dstY + static_cast<int>(y)) * r.dstPitch + r.dstX;
                    std::memcpy(out, in, rowBytes);
                }
                return;
            }
            auto applySparkle = [&](uint32_t& pixel, uint8_t m) {
                if (!m || (pixel & 0x10000u)) return;
                uint32_t color = pixel & 0xffffu;
                switch (m) {
                case 1: color = ((color & masks.half) >> 1) + ((color & masks.quarter) >> 2) + colors.quarterWhite; break;
                case 2: color = ((color & masks.half) >> 1) + colors.halfWhite; break;
                case 3: color = ((color & masks.quarter) >> 2) + colors.threeQuarterWhite; break;
                case 4: color = 0xffffu; break;
                }
                pixel = (pixel & 0xffff0000u) | (color & 0xffffu);
            };
            for (uint32_t y = 0; y < rows; ++y) {
                const size_t srcOffset = static_cast<size_t>(r.srcY + y) * r.srcPitch + r.srcX;
                const uint32_t* in = src + srcOffset;
                const uint8_t* maskRow = mask + srcOffset;
                uint32_t* out = dst + static_cast<ptrdiff_t>(r.dstY + static_cast<int>(y)) * r.dstPitch + r.dstX;
                std::memcpy(out, in, rowBytes);
                uint32_t x = 0;
                for (; x + 8 <= r.width; x += 8) {
                    uint64_t word = 0;
                    std::memcpy(&word, maskRow + x, sizeof(word));
                    if (word == 0) continue;
                    for (uint32_t k = 0; k < 8; ++k) applySparkle(out[x + k], maskRow[x + k]);
                }
                for (; x < r.width; ++x) applySparkle(out[x], maskRow[x]);
            }
            return;
        }
    }
    // The unmasked full copy traverses bottom-up, which matters for overlapping buffers.
    for (uint32_t i = 0; i < rows; ++i) {
        const uint32_t y = !mask && !halfRes ? rows - i - 1 : i;
        const uint32_t sy = r.srcY + y * (halfRes ? 2 : 1);
        const int dy = (halfRes ? static_cast<uint32_t>(r.dstY) >> 1 : r.dstY) + y;
        if (!mask && !halfRes) {
            // Match MMX: load both pixels before either store, including when
            // destination is one pixel ahead of source in the same allocation.
            const uint32_t* in = src + sy * r.srcPitch + r.srcX;
            uint32_t* out = dst + dy * r.dstPitch + r.dstX;
            uint32_t x = 0;
            for (; x + 1 < r.width; x += 2) {
                const uint32_t a = in[x], b = in[x + 1];
                out[x] = a;
                out[x + 1] = b;
            }
            if (x < r.width) out[x] = in[x];
            continue;
        }
        for (uint32_t x = 0; x < r.width; x += halfRes ? 2 : 1) {
            const auto offset = sy * r.srcPitch + r.srcX + x;
            uint32_t value = src[offset];
            if (mask && !(value & 0x10000)) {
                uint32_t color = value & 0xffff;
                switch (mask[offset]) {
                case 1: color = ((color & masks.half) >> 1) + ((color & masks.quarter) >> 2) + colors.quarterWhite; break;
                case 2: color = ((color & masks.half) >> 1) + colors.halfWhite; break;
                case 3: color = ((color & masks.quarter) >> 2) + colors.threeQuarterWhite; break;
                case 4: color = 0xffff; break;
                }
                value = (halfRes ? 0 : value & 0xffff0000u) | (color & 0xffff);
            }
            const int dx = (halfRes ? static_cast<uint32_t>(r.dstX) >> 1 : r.dstX) + (halfRes ? x / 2 : x);
            dst[dy * r.dstPitch + dx] = value;
        }
    }
}

void BitmapScaled(uint32_t* dst, const uint8_t* src, const uint16_t* palette, ScaledBitmapRect r, bool keyed, uint16_t colorMask)
{
    if (!dst || !src || !palette || r.srcWidth <= 0 || r.srcHeight <= 0 || r.logicalWidth <= 0 || r.logicalHeight <= 0 || r.width <= 0 ||
            r.height <= 0)
        return;
    for (int y = 0; y < r.height; ++y) {
        const int sy =
                std::clamp(static_cast<int>((static_cast<double>(r.srcY + y) + 0.5) * r.srcHeight / r.logicalHeight), 0, r.srcHeight - 1);
        const uint8_t* srcRow = src + static_cast<size_t>(sy) * static_cast<size_t>(r.srcWidth);
        uint32_t* dstRow = dst + (r.dstY + y) * r.dstPitch + r.dstX;
        for (int x = 0; x < r.width; ++x) {
            const int sx =
                    std::clamp(static_cast<int>((static_cast<double>(r.srcX + x) + 0.5) * r.srcWidth / r.logicalWidth), 0, r.srcWidth - 1);
            const uint8_t index = srcRow[sx];
            if (keyed && index == 0) continue;
            const uint16_t color = static_cast<uint16_t>(palette[index] & colorMask);
            dstRow[x] = (dstRow[x] & 0xffff0000u) | color;
        }
    }
}

void BitmapScaled(uint16_t* dst, const uint8_t* src, const uint16_t* palette, ScaledBitmapRect r)
{
    if (!dst || !src || !palette || r.srcWidth <= 0 || r.srcHeight <= 0 || r.logicalWidth <= 0 || r.logicalHeight <= 0 || r.width <= 0 ||
            r.height <= 0)
        return;
    for (int y = 0; y < r.height; ++y) {
        const int sy =
                std::clamp(static_cast<int>((static_cast<double>(r.srcY + y) + 0.5) * r.srcHeight / r.logicalHeight), 0, r.srcHeight - 1);
        const uint8_t* srcRow = src + static_cast<size_t>(sy) * static_cast<size_t>(r.srcWidth);
        uint16_t* dstRow = dst + (r.dstY + y) * r.dstPitch + r.dstX;
        for (int x = 0; x < r.width; ++x) {
            const int sx =
                    std::clamp(static_cast<int>((static_cast<double>(r.srcX + x) + 0.5) * r.srcWidth / r.logicalWidth), 0, r.srcWidth - 1);
            const uint8_t index = srcRow[sx];
            if (index == 0) continue;
            dstRow[x] = palette[index];
        }
    }
}

} // namespace obl::blit
