#pragma once

#include <cstdint>
#include "core/rect.h"
#include "game/ui/surface_clip.h"

namespace obl::blit {

struct ColorTexture {
    const uint32_t* pixels = nullptr;
    bool rgb555 = false;

    uint16_t Blend(uint32_t argb, uint16_t background, bool half = false) const;
};

struct RleRect {
    int pitch, x, y, width, height, left, top, right, bottom;
    ColorTexture rgba;
};

struct Masks {
    uint16_t half, quarter;
};

// Source clip bounds are exclusive. A uint32_t destination is the scene, whose origin the caller has already clipped. A uint16_t
// destination is a surface of the given size: its writers draw only inside it, wherever the rectangle puts the sprite.
void Ui(uint16_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect rect, surface_clip::Extent surface);
void Ui(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect rect);
// Scaled UI sprite draw: rect.width/height are texture pixels; rect.left/top/right/bottom are logical clip bounds.
void UiScaled(uint16_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect rect, double scale, surface_clip::Extent surface);
void UiScaled(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect rect, double scale);
// Type2 retains depth and marks the first literal after each gap with the source width.
void Type2(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect rect);
void Type2Scaled(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect rect, double scale);
// Type2 at zoom level 2: the destination is the half-size scene (even rows and columns only, origin halved), so a sprite
// placed in zoomed-out coordinates stays inside it. scale 1 for unscaled sprites.
void Type2ZoomOut(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect rect, double scale);
// Byte RLE takes max(dst, int(sample)-24), without wrapping negative samples.
void RleToBytes(uint8_t* dst, const uint8_t* rle, RleRect rect, bool zoom);
void RleToBytesScaled(uint8_t* dst, const uint8_t* rle, RleRect rect, bool zoom, double scale);
// Positive controls clear bytes; there is no literal payload.
void RleClear(uint8_t* dst, const uint8_t* runs, RleRect rect);
void RleClearScaled(uint8_t* dst, const uint8_t* runs, RleRect rect, double scale);
void MaxBytes(uint8_t* dst, const uint8_t* src, RleRect rect);
void Translucent(uint16_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect rect, Masks masks, surface_clip::Extent surface);
void Translucent(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect rect, Masks masks);
// Translucent at zoom level 2: the destination is the half-size scene (even rows and columns only, origin halved), so a sprite
// placed in zoomed-out coordinates stays inside it. scale 1 for unscaled sprites.
void TranslucentZoomOut(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect rect, Masks masks, double scale);
void TranslucentScaled(
        uint16_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect rect, Masks masks, double scale, surface_clip::Extent surface);
void TranslucentScaled(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect rect, Masks masks, double scale);
uint16_t Blend(uint8_t index, uint16_t background, const uint16_t* palette, Masks masks);

// depthFrame follows encoded RLE offsets, including control bytes and literal payloads.
void Ramp(uint32_t* dst, const uint8_t* rle, const uint8_t* depthFrame, const uint16_t* palette, RleRect rect, uint32_t depth,
        float depthPerPixel, Masks masks, bool ghost, bool zoom);
// Scaled depth-ramp draw: rect.width/height are color texture pixels; depthWidth/depthHeight are depth texture pixels
// (null depthFrame or zero dimensions fall back to depth sample 0); rect.left/top/right/bottom are logical clip bounds.
void RampScaled(uint32_t* dst, const uint8_t* rle, const uint8_t* depthFrame, int depthWidth, int depthHeight, const uint16_t* palette,
        RleRect rect, uint32_t depth, float depthPerPixel, Masks masks, bool ghost, bool zoom, double scale);
// Shadow runs have no literal payload, unlike the palette-based RLE families.
void Shadow(uint32_t* dst, const uint8_t* runs, RleRect rect, uint32_t depth, Masks masks, bool zoom);
void ShadowScaled(uint32_t* dst, const uint8_t* runs, RleRect rect, uint32_t depth, Masks masks, bool zoom, double scale);

struct WaterColors {
    uint16_t quarterWhite, halfWhite, threeQuarterWhite;
};
struct WaterRect {
    uint32_t srcPitch, srcX, srcY, width, height;
    int dstPitch, dstX, dstY;
};
// Mask uses source pitch/origin; sampled bytes must be 0..4 (game animations emit 0/1).
// Source/destination may overlap: masked/HalfRes walk forward, unmasked Full
// walks bottom-up and loads pixel pairs before storing. Mask storage is separate.
// HalfRes drops source depth for water pixels only.
void Water(uint32_t* dst, const uint32_t* src, const uint8_t* mask, WaterRect rect, Masks masks, WaterColors colors, bool halfRes);

enum class DepthKind { Actor, Keyline, Type12, Lit };

// Light pitch is independent of color pitch. Zoom coordinates are still in source-scale pixels.
void Depth(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect rect, uint32_t depth, int slant, Masks masks, DepthKind kind,
        bool zoom = false, uint16_t keyline = 0, uint8_t* light = nullptr, int lightPitch = 0);
// Scaled depth-tested draw: rect.width/height are texture pixels; rect.left/top/right/bottom and slant are in logical coordinates.
void DepthScaled(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, RleRect rect, uint32_t depth, int slant, Masks masks,
        DepthKind kind, double scale, bool zoom = false, uint16_t keyline = 0, uint8_t* light = nullptr, int lightPitch = 0);

struct BitmapRect {
    int srcPitch, dstPitch, srcX, srcY, dstX, dstY, width, height;
};

void Bitmap(uint32_t* dst, const uint8_t* src, const uint16_t* palette, BitmapRect rect, bool keyed, uint16_t colorMask = 0xffff);
void Bitmap(uint16_t* dst, const uint8_t* src, const uint16_t* palette, BitmapRect rect);

struct ScaledBitmapRect {
    int srcWidth, srcHeight, logicalWidth, logicalHeight;
    int dstPitch, srcX, srcY, dstX, dstY, width, height;
};

void BitmapScaled(
        uint32_t* dst, const uint8_t* src, const uint16_t* palette, ScaledBitmapRect rect, bool keyed, uint16_t colorMask = 0xffff);
void BitmapScaled(uint16_t* dst, const uint8_t* src, const uint16_t* palette, ScaledBitmapRect rect);

} // namespace obl::blit

namespace obl::ui {
bool RegisterBlitDrivers();
// Pixel primitives; counters and renderer state are shared by all native callers.
namespace pixel_primitives {
void DrawActorSpriteRgb16Depth16(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, int pitch, int x, int y, int w, int h, int l,
        int t, int r, int b, uint32_t z, int slant, char lit, char unused, char keyline);
void DrawLitSpriteRgb16Depth16(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, int pitch, int x, int y, int w, int h, int l,
        int t, int r, int b, uint32_t z, int slant);
void DrawTranslucentSpriteRgb16Depth16(
        uint32_t* dst, const uint8_t* rle, const uint16_t* palette, int pitch, int x, int y, int w, int h, int l, int t, int r, int b);
void Type2(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, int pitch, int x, int y, int w, int h, int l, int t, int r, int b);
void RleToBytes8(uint8_t* dst, const uint8_t* src, uint32_t unused, int pitch, int x, int y, int w, int h, int l, int t, int r, int b);
void RleToBytes8ZoomOut(
        uint8_t* dst, const uint8_t* src, uint32_t unused, int pitch, int x, int y, int w, int h, int l, int t, int r, int b);
void MaxBytes8(uint8_t* dst, const uint8_t* src, uint32_t unusedArg2, int pitch, int x, int y, int sourcePitch, int unusedHeight, int l,
        int t, int r, int b);
void RleCopy32(uint8_t* dst, const uint8_t* src, int pitch, int x, int y, int w, int h, screen::Rect clip);
uint16_t GetRgb16HalfBlendMask();
uint16_t GetRgb16QuarterBlendMask();
void Ui16(uint16_t* dst, const uint8_t* rle, const uint16_t* palette, int pitch, int x, int y, int width, int height, int left, int top,
        int right, int bottom, surface_clip::Extent surface);
void Ui32(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, int pitch, int x, int y, int width, int height, int left, int top,
        int right, int bottom);
void DrawTranslucentRleRgb16(uint16_t* dst, const uint8_t* rle, const uint16_t* palette, int pitch, int x, int y, int width, int height,
        int left, int top, int right, int bottom, surface_clip::Extent surface);
void DrawTranslucentRleRgb16Depth16(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, int pitch, int x, int y, int width,
        int height, int left, int top, int right, int bottom);
void DrawKeyedBitmapRgb16(
        const uint8_t* src, int sp, uint16_t* dst, int dp, int sx, int sy, int dx, int dy, int width, int height, const uint16_t* palette);
void DrawOpaqueBitmapRgb16Depth16(
        const uint8_t* src, int sp, uint32_t* dst, int dp, int sx, int sy, int dx, int dy, int width, int height, const uint16_t* palette);
void DrawKeyedBitmapRgb16Depth16(
        const uint8_t* src, int sp, uint32_t* dst, int dp, int sx, int sy, int dx, int dy, int width, int height, const uint16_t* palette);
void DrawMaskedKeyedBitmapRgb16Depth16(const uint8_t* src, int sp, uint32_t* dst, int dp, int sx, int sy, int dx, int dy, int width,
        int height, const uint16_t* palette, uint16_t mask);
void DrawDepthTestedActorRgb16Depth16(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, int pitch, int x, int y, int width,
        int height, int left, int top, int right, int bottom, uint32_t depth, int slant);
void DrawDepthTestedKeylineRgb16Depth16(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, int pitch, int x, int y, int width,
        int height, int left, int top, int right, int bottom, uint32_t depth, int slant);
void DrawDepthTestedActorZoomOutRgb16Depth16(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, int pitch, int x, int y, int width,
        int height, int left, int top, int right, int bottom, uint32_t depth, int slant);
void DrawDepthTestedFixedSlopeRgb16Depth16(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, int pitch, int x, int y, int width,
        int height, int left, int top, int right, int bottom, uint32_t depth);
void DrawDepthTestedFixedSlopeZoomOutRgb16Depth16(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, int pitch, int x, int y,
        int width, int height, int left, int top, int right, int bottom, uint32_t depth);
void DrawDepthTestedLitRgb16Depth16(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, int pitch, int x, int y, int width,
        int height, int left, int top, int right, int bottom, uint32_t depth, int slant);
void DrawDepthTestedLitZoomOutRgb16Depth16(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, int pitch, int x, int y, int width,
        int height, int left, int top, int right, int bottom, uint32_t depth, int slant);
void DrawDepthRampRgb16Depth16(uint32_t* dst, const uint8_t* rle, const uint8_t* frame, const uint16_t* palette, int pitch, int x, int y,
        int w, int h, int l, int t, int r, int b, uint32_t z, float slope);
void DrawGhostDepthRampRgb16Depth16(uint32_t* dst, const uint8_t* rle, const uint8_t* frame, const uint16_t* palette, int pitch, int x,
        int y, int w, int h, int l, int t, int r, int b, uint32_t z, float slope);
void DrawDepthRampZoomOutRgb16Depth16(uint32_t* dst, const uint8_t* rle, const uint8_t* frame, const uint16_t* palette, int pitch, int x,
        int y, int w, int h, int l, int t, int r, int b, uint32_t z, float slope);
void DrawGhostDepthRampZoomOutRgb16Depth16(uint32_t* dst, const uint8_t* rle, const uint8_t* frame, const uint16_t* palette, int pitch,
        int x, int y, int w, int h, int l, int t, int r, int b, uint32_t z, float slope);
void DrawShadowRgb16Depth16(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, int pitch, int x, int y, int w, int h, int l, int t,
        int r, int b, uint32_t z);
void DrawShadowZoomOutRgb16Depth16(uint32_t* dst, const uint8_t* rle, const uint16_t* palette, int pitch, int x, int y, int w, int h, int l,
        int t, int r, int b, uint32_t z);
void WaterHalfRes(const uint32_t* src, uint32_t sp, uint32_t* dst, int dp, uint32_t sx, uint32_t sy, int dx, int dy, uint32_t w, uint32_t h,
        const uint8_t* mask);
void WaterFullRes(const uint32_t* src, uint32_t sp, uint32_t* dst, int dp, uint32_t sx, uint32_t sy, int dx, int dy, uint16_t w, uint16_t h,
        const uint8_t* mask);
} // namespace pixel_primitives
} // namespace obl::ui
