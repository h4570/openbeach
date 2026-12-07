#include "game/ui/renderer_api.h"
#include "game/ui/sprite_anim.h"
#include "game/ui/blit.h"
#include "game/ui/sprite_instance_render.h"

#include "game/game/game_accessors.h"
#include "game/ui/sprite.h"
#include "game/ui/sprite_draw.h"
#include "game/ui/sprite_observer.h"
#include "core/call_counter.h"
#include "core/frame_profiler.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

namespace obl::ui {
namespace {

using Instance = ui::SpriteInstance;
using Anim = ui::SpriteAnim;
using sprite_draw::Blitter;

// Call counters (`call-report ui.sprite-instance`).
test::CallCounter g_calls("ui.sprite-instance");

struct Frame {
    Anim* anim;
    const uint8_t* rle;
    const uint16_t* palette;
    const uint32_t* rgba;
    int width, height;
};

Frame Gather(Instance* instance, bool hasVisual)
{
    Anim* anim = instance->m_sprite->m_anims[instance->m_animIndex];
    const auto* rgba = hasVisual ? GetRgbaFrame(anim, instance->m_frameIndex, instance->m_direction) : nullptr;
    auto* rle = rgba ? nullptr : anim->GetFrame(instance->m_frameIndex, instance->m_direction);
    const uint16_t* palette = instance->m_sprite->m_palettes[instance->m_paletteIndex];
    if (instance->m_overridePalette) palette = instance->m_overridePalette;
    return {anim, rle, palette, rgba, anim->m_width, anim->m_height};
}

Blitter ChooseFor(const Instance* instance, const Anim* anim, const ui::Renderer* renderer)
{
    return sprite_draw::Choose(
            {instance->m_sprite->m_type, instance->m_animIndex, anim->m_name, renderer->m_directMode != 0, renderer->m_zoomLevel});
}

void Draw(Instance* instance, int x, int y, int left, int top, int right, int bottom, uint32_t depth)
{
    ui::Renderer* renderer = game::GetRenderer();
    Instance visual;
    const bool hasVisual = instance->m_sprite->m_visual != nullptr;
    if (hasVisual) {
        visual = *instance;
        visual.m_sprite = instance->m_sprite->m_visual;
        instance->m_overridePalette = nullptr;
        instance = &visual;
    }
    const Frame f = Gather(instance, hasVisual);
    const blit::ColorTexture rgba{f.rgba, renderer->m_rgb555 != 0};
    uint32_t* dst = renderer->m_workBuffer;
    const int pitch = renderer->m_width;
    const Blitter blitter = ChooseFor(instance, f.anim, renderer);
    const bool scaled = instance->m_sprite->IsScaled();
    const double scale = instance->m_sprite->m_scale;
    // Past the frame load (sprite.load), so this is the blit alone; scaled sprites (HD packs, other zoom levels) cost more.
    OBL_PROFILE_FINE_SCOPE(scaled ? "sprite.blit.scaled" : "sprite.blit");
    const auto masks = []() { return blit::Masks{game::GetBlitHalfMask(), game::GetBlitQuarterMask()}; };
    // The size of the surface the direct mode draws on: a widget may lie partly or wholly outside it.
    const auto extent = [renderer]() {
        const auto* surface = ui::SurfaceAt(*renderer, renderer->m_activeSurface);
        return surface_clip::Extent{surface->m_width, surface->m_height};
    };
    switch (blitter) {
    case Blitter::Ui32:
        if (scaled)
            blit::UiScaled(dst, f.rle, f.palette, {pitch, x, y, f.width, f.height, left, top, right, bottom, rgba}, scale);
        else
            ui::pixel_primitives::Ui32(dst, f.rle, f.palette, pitch, x, y, f.width, f.height, left, top, right, bottom);
        break;
    case Blitter::Ui16Direct: {
        if (auto* bits = obl::ui::renderer::GetBackBufferBits(renderer)) {
            const uint32_t pitchBytes = obl::ui::renderer::GetSurfacePitch(renderer);
            int origin[2];
            obl::ui::renderer::GetSurfaceOrigin(renderer, origin);
            if (scaled)
                blit::UiScaled(bits, f.rle, f.palette,
                        {static_cast<int>(pitchBytes >> 1), x - origin[0], y - origin[1], f.width, f.height, left, top, right, bottom,
                                rgba},
                        scale, extent());
            else
                ui::pixel_primitives::Ui16(bits, f.rle, f.palette, pitchBytes >> 1, x - origin[0], y - origin[1], f.width, f.height, left,
                        top, right, bottom, extent());
            obl::ui::renderer::UnlockSurface(renderer);
        }
        break;
    }
    case Blitter::Type2:
        if (scaled)
            blit::Type2Scaled(dst, f.rle, f.palette, {pitch, x, y, f.width, f.height, left, top, right, bottom, rgba}, scale);
        else
            ui::pixel_primitives::Type2(dst, f.rle, f.palette, pitch, x, y, f.width, f.height, left, top, right, bottom);
        break;
    case Blitter::Type2ZoomOut:
        blit::Type2ZoomOut(dst, f.rle, f.palette, {pitch, x, y, f.width, f.height, left, top, right, bottom, rgba}, scaled ? scale : 1.0);
        break;
    case Blitter::Actor:
        if (scaled) {
            const bool zoom = renderer->m_zoomLevel == sprite_draw::kZoomOut;
            const auto kind = instance->m_lit ? blit::DepthKind::Lit
                    : zoom                    ? blit::DepthKind::Actor
                    : instance->m_keyline     ? blit::DepthKind::Keyline
                                              : blit::DepthKind::Actor;
            blit::DepthScaled(dst, f.rle, f.palette, {pitch, x, y, f.width, f.height, left, top, right, bottom, rgba}, depth,
                    instance->m_sprite->LogicalHotspotY(f.anim), masks(), kind, scale, zoom, game::GetBlitKeylineColor(),
                    kind == blit::DepthKind::Lit ? renderer->m_lightBuffer : nullptr, kind == blit::DepthKind::Lit ? renderer->m_width : 0);
        } else {
            ui::pixel_primitives::DrawActorSpriteRgb16Depth16(dst, f.rle, f.palette, pitch, x, y, f.width, f.height, left, top, right,
                    bottom, depth, f.anim->m_hotspotY, instance->m_lit, instance->m_actorRenderOption, instance->m_keyline);
        }
        break;
    case Blitter::Shadow:
    case Blitter::ShadowZoomOut:
        if (scaled) {
            blit::ShadowScaled(dst, f.rle, {pitch, x, y, f.width, f.height, left, top, right, bottom, rgba}, depth, masks(),
                    blitter == Blitter::ShadowZoomOut, scale);
        } else {
            (blitter == Blitter::Shadow ? ui::pixel_primitives::DrawShadowRgb16Depth16
                                        : ui::pixel_primitives::DrawShadowZoomOutRgb16Depth16)(
                    dst, f.rle, f.palette, pitch, x, y, f.width, f.height, left, top, right, bottom, depth);
        }
        break;
    case Blitter::Translucent:
        if (scaled) {
            if (!renderer->m_directMode) {
                blit::TranslucentScaled(
                        dst, f.rle, f.palette, {pitch, x, y, f.width, f.height, left, top, right, bottom, rgba}, masks(), scale);
            } else if (auto* bits = obl::ui::renderer::GetBackBufferBits(renderer)) {
                const uint32_t pitchBytes = obl::ui::renderer::GetSurfacePitch(renderer);
                int origin[2];
                obl::ui::renderer::GetSurfaceOrigin(renderer, origin);
                blit::TranslucentScaled(bits, f.rle, f.palette,
                        {static_cast<int>(pitchBytes >> 1), x - origin[0], y - origin[1], f.width, f.height, left, top, right, bottom,
                                rgba},
                        masks(), scale, extent());
                obl::ui::renderer::UnlockSurface(renderer);
            }
        } else {
            ui::pixel_primitives::DrawTranslucentSpriteRgb16Depth16(
                    dst, f.rle, f.palette, pitch, x, y, f.width, f.height, left, top, right, bottom);
        }
        break;
    case Blitter::TranslucentZoomOut:
        blit::TranslucentZoomOut(
                dst, f.rle, f.palette, {pitch, x, y, f.width, f.height, left, top, right, bottom, rgba}, masks(), scaled ? scale : 1.0);
        break;
    case Blitter::Type12:
    case Blitter::Type12ZoomOut:
        if (scaled) {
            blit::DepthScaled(dst, f.rle, f.palette, {pitch, x, y, f.width, f.height, left, top, right, bottom, rgba},
                    depth + sprite_draw::kType12DepthBias, 0, masks(), blit::DepthKind::Type12, scale, blitter == Blitter::Type12ZoomOut);
        } else {
            (blitter == Blitter::Type12 ? ui::pixel_primitives::DrawDepthTestedFixedSlopeRgb16Depth16
                                        : ui::pixel_primitives::DrawDepthTestedFixedSlopeZoomOutRgb16Depth16)(
                    dst, f.rle, f.palette, pitch, x, y, f.width, f.height, left, top, right, bottom, depth + sprite_draw::kType12DepthBias);
        }
        break;
    case Blitter::None: break;
    }
    instance->m_overridePalette = nullptr;
}

} // namespace

// Everything one draw may touch: from the destination origin through the last row, plus a guard pixel. Whole
Region TouchedRegion(const ui::Renderer& r, int x, int y, int width, int height, bool half)
{
    const long long pitch = r.m_width;
    const long long ox = half ? x / 2 : x, oy = half ? y / 2 : y;
    const long long rows = half ? height / 2 + 2 : height;
    long long start = oy * pitch + ox;
    long long end = start + (rows - 1) * pitch + width + 1;
    start = std::max(start, 0ll);
    end = std::min(end, pitch * r.m_height);
    return end > start ? Region{static_cast<size_t>(start), static_cast<size_t>(end - start)} : Region{};
}

void SpriteInstance::Draw(int x, int y, int left, int top, int right, int bottom, uint32_t depth)
{
    NotifySpriteDraw(this, x, y, left, top, right, bottom, depth);
    g_calls.Count();
    ::obl::ui::Draw(this, x, y, left, top, right, bottom, depth);
}

} // namespace obl::ui
