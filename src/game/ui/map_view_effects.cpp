#include "core/frame_profiler.h"

#include "game/ui/renderer_api.h"
#include "game/ui/map_view.h"

#include "game/map/grid_state.h"
#include "game/map/grid_cell.h"
#include "core/log.h"
#include "game/ui/map_effects.h"
#include "game/ui/map_view_access.h"
#include "game/ui/map_view_math.h"
#include "game/ui/render_geometry.h"
#include "game/map/water_anim.h"
#include "game/ui/renderer_types.h"
#include "core/rect.h"
#include "core/call_counter.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace obl::ui {
namespace {

using ui::MapView;
using ui::Renderer;

test::CallCounter g_calls("ui.map-effects");
test::CallCounter g_callsDarken("ui.map-view.darken-by-depth");
test::CallCounter g_callsSea("ui.map-view.draw-sea");

uint16_t& HalfMask()
{
    return game::GetBlitHalfMask();
}

uint8_t*& WaterSource()
{
    return WaterBlockImage().m_pixels;
}

map_effects::SceneBuffer SceneOf(const Renderer* renderer)
{
    return {renderer->m_workBuffer, renderer->m_width, renderer->m_height};
}

void DarkenScene(MapView* view)
{
    map_effects::DarkenByDepth(
            SceneOf(game::GetRenderer()), view->m_cameraY, view->m_depthPlaneOffset, view->m_depthSlantOffset, HalfMask());
}

map_effects::TileHighlight HighlightInput(MapView* view, uint32_t tileX, uint32_t tileY, uint32_t color)
{
    map::Grid* grid = game::GetGrid();
    map_effects::TileHighlight h{};
    h.tileSize = static_cast<uint32_t>(grid->m_tileSize);
    h.tile[0] = tileX;
    h.tile[1] = tileY;
    const grid_math::TileXY neighbour2 = grid->GetNeighbour(tileX, tileY, 2);
    h.neighbour2[0] = neighbour2.x;
    h.neighbour2[1] = neighbour2.y;
    const grid_math::TileXY neighbour3 = grid->GetNeighbour(tileX, tileY, 3);
    h.neighbour3[0] = neighbour3.x;
    h.neighbour3[1] = neighbour3.y;
    const grid_math::WorldPoint origin = grid->TileToWorldOrigin(tileX, tileY);
    h.origin[0] = origin.x;
    h.origin[1] = origin.y;
    h.origin[2] = origin.z;
    h.cameraX = view->m_cameraX;
    h.cameraY = view->m_cameraY;
    h.zoomLevel = view->m_renderer->m_zoomLevel;
    h.zoomScale = game::GetRenderer()->m_zoomScale;
    h.planeOffset = view->m_depthPlaneOffset;
    h.slant = view->m_depthSlantOffset;
    h.color = static_cast<uint16_t>(color);
    return h;
}

void HighlightTile(MapView* view, uint32_t tileX, uint32_t tileY, uint32_t color, const map_effects::SceneBuffer& scene,
        map_effects::HighlightStats* stats = nullptr)
{
    const TerrainView terrain(view);
    map_effects::DrawTileHighlight(scene, terrain.terrain, HighlightInput(view, tileX, tileY, color), stats);
}

struct TerrainCacheKey {
    const MapView* view = nullptr;
    int32_t cameraX = 0;
    int32_t cameraY = 0;
    int32_t viewWidth = 0;
    int32_t viewHeight = 0;
    int32_t rendererWidth = 0;
    int32_t rendererHeight = 0;
    int32_t rendererView[4] = {};
    int32_t zoomLevel = 0;
    float zoomScale = 0.0f;
    int32_t blockSize = 0;
    int32_t blocksPerRow = 0;
    int32_t blocksPerColumn = 0;
    const MapBlock* blocks = nullptr;
    map_blocks::BlockRange visibleBlocks{};
    uint64_t blockFrame = 0;
    uint8_t waterLoaded = 0;
    uint8_t waterEnabled = 0;
    int32_t waterFrame = -1;
    uint16_t halfMask = 0;
    uint16_t quarterMask = 0;
    uint16_t waterQuarterWhite = 0;
    uint16_t waterHalfWhite = 0;
    uint16_t waterThreeQuarterWhite = 0;
};

struct TerrainCache {
    bool valid = false;
    bool hasWaterBlocks = false;
    TerrainCacheKey key{};
    size_t copyBytes = 0;
    std::vector<uint32_t> pixels;
};

TerrainCache g_terrainCache;

TerrainCacheKey BuildTerrainCacheKey(const MapView* view, const Renderer* renderer)
{
    TerrainCacheKey key{};
    key.view = view;
    key.cameraX = view->m_cameraX;
    key.cameraY = view->m_cameraY;
    key.viewWidth = view->m_viewWidth;
    key.viewHeight = view->m_viewHeight;
    key.rendererWidth = renderer->m_width;
    key.rendererHeight = renderer->m_height;
    std::memcpy(key.rendererView, renderer->m_view, sizeof(key.rendererView));
    key.zoomLevel = renderer->m_zoomLevel;
    key.zoomScale = renderer->m_zoomScale;
    key.blockSize = view->m_blockSize;
    key.blocksPerRow = view->m_blocksPerRow;
    key.blocksPerColumn = view->m_blocksPerColumn;
    key.blocks = view->m_blocks.get();
    key.visibleBlocks = view->m_visibleBlocks;
    key.blockFrame = view->m_blockFrame;
    if (renderer->m_waterAnim) {
        key.waterLoaded = renderer->m_waterAnim->m_loaded;
        key.waterEnabled = renderer->m_waterAnim->m_enabled;
        key.waterFrame = renderer->m_waterAnim->m_lastFrame;
    }
    key.halfMask = game::GetBlitHalfMask();
    key.quarterMask = game::GetBlitQuarterMask();
    key.waterQuarterWhite = game::GetBlitWaterQuarterWhite();
    key.waterHalfWhite = game::GetBlitWaterHalfWhite();
    key.waterThreeQuarterWhite = game::GetBlitWaterThreeQuarterWhite();
    return key;
}

bool SameTerrainCacheKey(const TerrainCacheKey& a, const TerrainCacheKey& b, bool checkWater)
{
    if (a.view != b.view || a.cameraX != b.cameraX || a.cameraY != b.cameraY || a.viewWidth != b.viewWidth ||
            a.viewHeight != b.viewHeight || a.rendererWidth != b.rendererWidth || a.rendererHeight != b.rendererHeight ||
            std::memcmp(a.rendererView, b.rendererView, sizeof(a.rendererView)) != 0 || a.zoomLevel != b.zoomLevel ||
            a.zoomScale != b.zoomScale || a.blockSize != b.blockSize || a.blocksPerRow != b.blocksPerRow ||
            a.blocksPerColumn != b.blocksPerColumn || a.blocks != b.blocks ||
            std::memcmp(&a.visibleBlocks, &b.visibleBlocks, sizeof(a.visibleBlocks)) != 0 || a.blockFrame != b.blockFrame) {
        return false;
    }
    if (!checkWater) return true;
    return a.waterLoaded == b.waterLoaded && a.waterEnabled == b.waterEnabled && a.waterFrame == b.waterFrame && a.halfMask == b.halfMask &&
            a.quarterMask == b.quarterMask && a.waterQuarterWhite == b.waterQuarterWhite && a.waterHalfWhite == b.waterHalfWhite &&
            a.waterThreeQuarterWhite == b.waterThreeQuarterWhite;
}

void DrawSeaBlocks(MapView* view)
{
    if (!view->m_blocks || view->m_blocksPerRow <= 0 || view->m_blocksPerColumn <= 0) return;
    Renderer* renderer = game::GetRenderer();
    const bool canCache = renderer && view->m_renderer == renderer && renderer->m_workBuffer && renderer->m_width > 0 &&
            renderer->m_height > 0 && view->m_viewHeight > 0;
    const size_t copyRows = canCache ? static_cast<size_t>(std::clamp(view->m_viewHeight, 0, renderer->m_height)) : 0;
    const size_t copyPixels = canCache ? copyRows * static_cast<size_t>(renderer->m_width) : 0;
    const size_t copyBytes = copyPixels * sizeof(uint32_t);
    TerrainCacheKey cacheKey{};
    if (canCache) {
        cacheKey = BuildTerrainCacheKey(view, renderer);
        if (g_terrainCache.valid && g_terrainCache.copyBytes == copyBytes &&
                SameTerrainCacheKey(g_terrainCache.key, cacheKey, g_terrainCache.hasWaterBlocks)) {
            std::memcpy(renderer->m_workBuffer, g_terrainCache.pixels.data(), copyBytes);
            screen::Rect dirty{};
            while (ui::renderer::PopDirtyRect(renderer, &dirty)) {}
            return;
        }
    }

    const map_effects::SeaRange range = map_effects::VisibleSeaBlocks(
            view->m_cameraX, view->m_cameraY, view->m_viewWidth, view->m_viewHeight, view->m_blockSize, renderer->m_zoomScale);
    const bool extendsPastMap =
            range.firstRow < 0 || range.endRow > view->m_blocksPerColumn || range.firstColumn < 0 || range.endColumn > view->m_blocksPerRow;
    if (extendsPastMap && renderer->m_workBuffer && renderer->m_width > 0 && renderer->m_height > 0) {
        // Wide/tall zoomed-out viewports extend past the 4096x4096 map; clear the viewport before drawing valid blocks so
        // the area outside the map stays clean black instead of showing stale frames or wrapping into neighbouring rows.
        const int clearHeight = std::clamp(view->m_viewHeight, 0, renderer->m_height);
        std::memset(
                renderer->m_workBuffer, 0, static_cast<size_t>(clearHeight) * static_cast<size_t>(renderer->m_width) * sizeof(uint32_t));
    }
    const int firstRow = std::max(range.firstRow, 0);
    const int endRow = std::min(range.endRow, view->m_blocksPerColumn);
    const int firstColumn = std::max(range.firstColumn, 0);
    const int endColumn = std::min(range.endColumn, view->m_blocksPerRow);
    bool hasWaterBlocks = false;
    for (int row = firstRow; row < endRow; ++row) {
        for (int column = firstColumn; column < endColumn; ++column) {
            const ui::MapBlock& block = view->m_blocks[view->m_blocksPerRow * row + column];
            if (!view->IsBlockActive(column, row)) continue;
            const map_effects::SeaBlockOrigin origin =
                    map_effects::BlockOrigin(view->m_blockSize, column, row, view->m_cameraX, view->m_cameraY);
            int pos[2] = {origin.x, origin.y};
            uint32_t rect[4] = {0, 0, 0, 0};
            const void* image = &WaterBlockImage();
            const int useMask = block.m_usesWaterMask != 0 ? 1 : 0;
            if (useMask) hasWaterBlocks = true;
            WaterSource() = reinterpret_cast<uint8_t*>(block.m_pixels);
            ui::renderer::DrawWaterBlock(view->m_renderer, column, row, pos, rect, const_cast<void*>(image), 8, 0, useMask);
        }
    }

    screen::Rect dirty{};
    while (ui::renderer::PopDirtyRect(renderer, &dirty)) {}
    WaterSource() = nullptr;

    if (canCache) {
        g_terrainCache.pixels.resize(copyPixels);
        std::memcpy(g_terrainCache.pixels.data(), renderer->m_workBuffer, copyBytes);
        g_terrainCache.key = cacheKey;
        g_terrainCache.hasWaterBlocks = hasWaterBlocks;
        g_terrainCache.copyBytes = copyBytes;
        g_terrainCache.valid = true;
    }
}

} // namespace

void InvalidateTerrainCache()
{
    g_terrainCache.valid = false;
}

void MapView::DarkenByDepth()
{
    g_calls.Count();
    g_callsDarken.Count();
    DarkenScene(this);
}

bool MapView::DrawSea()
{
    OBL_PROFILE_SCOPE("draw.terrain");
    g_calls.Count();
    g_callsSea.Count();
    DrawSeaBlocks(this);
    return true;
}

bool MapView::DrawTileHighlight(uint32_t tileX, uint32_t tileY, uint32_t color)
{
    g_calls.Count();

    HighlightTile(this, tileX, tileY, color, SceneOf(game::GetRenderer()));
    return true;
}

} // namespace obl::ui
