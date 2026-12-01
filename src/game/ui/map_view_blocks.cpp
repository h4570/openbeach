#include "game/ui/map_cache.h"
#include "game/ui/renderer_api.h"
#include "game/ui/map_view_blocks.h"

#include "core/config.h"
#include "core/frame_profiler.h"
#include "core/log.h"
#include "game/ui/map_blocks.h"
#include "game/ui/map_view_access.h"
#include "core/watchdog.h"

#include <atomic>
#include <cstdint>
#include <cstring>
#include <vector>

namespace obl::ui {
namespace {

// Keep the composited terrain across same-map world reloads.
std::vector<uint32_t> g_backgroundPixels;

void BuildMapCache(MapCache& cache, int blocksPerRow, int blocksPerColumn, size_t pixels, float fade)
{
    OBL_PROFILE_SCOPE("load.map_blocks");
    WatchdogLongCommand building(true);
    const size_t rowPixels = pixels * static_cast<size_t>(blocksPerRow);
    std::vector<uint16_t> row(rowPixels * 2);
    std::vector<uint16_t> column(map_cache::kBlocksPerSide * map_blocks::kColumnBlockBytes / sizeof(uint16_t));
    const auto* columnBytes = reinterpret_cast<const uint8_t*>(column.data());
    const int total = blocksPerColumn * blocksPerRow;
    uint32_t done = 0;
    for (int y = 0; y < blocksPerColumn; ++y) {
        cache.LoadColumn(y, column.data());
        for (int x = 0; x < blocksPerRow; ++x) {
            map_blocks::InterleaveColumnRow(columnBytes + static_cast<size_t>(x) * map_blocks::kColumnBlockBytes, 1, pixels,
                    row.data() + static_cast<size_t>(x) * pixels * 2);
            if ((++done & 7) == 0) ui::renderer::DrawLoadingBar(game::GetRenderer(), map_blocks::TempMapProgress(done, total, fade));
        }
        std::memcpy(g_backgroundPixels.data() + static_cast<size_t>(y) * rowPixels, row.data(), rowPixels * sizeof(uint32_t));
    }
}

std::atomic<bool> g_fadeSeen{false}, g_fadeLoadingSave{false};
std::atomic<float> g_startupFade{0.0f};

void RecordStartupFade(float fade)
{
    const world_data::World* world = game::GetWorld();
    if (!world || !world->m_startup) return;
    g_startupFade = fade;
    g_fadeLoadingSave = world->m_loadingSave != 0;
    g_fadeSeen = true;
}

} // namespace

bool MapView::BuildTempMap(int blocksPerRow, int blocksPerColumn, int blockSize, float fade)
{
    RecordStartupFade(fade);

    if (m_blocks) ClearBlocks();
    m_mapWidth = blocksPerRow * blockSize;
    m_mapHeight = blocksPerColumn * blockSize;
    m_blocksPerRow = blocksPerRow;
    m_blocksPerColumn = blocksPerColumn;
    m_blockSize = blockSize;
    m_visibleBlocks = {0, 0, -1, -1};
    m_blockFrame = 1;
    InvalidateTerrainCache();

    const size_t count = static_cast<size_t>(blocksPerRow) * static_cast<size_t>(blocksPerColumn);
    const size_t blockPixels = static_cast<size_t>(blockSize) * static_cast<size_t>(blockSize);
    const bool headless = config::Get().headless;
    uint32_t* pixels = nullptr;
    if (headless) {
        // Headless writers only need a scratch block for transition renders.
        static std::vector<uint32_t> scratch;
        if (scratch.size() < blockPixels) scratch.resize(blockPixels);
        pixels = scratch.data();
    } else {
        const size_t totalPixels = count * blockPixels;
        if (!m_reuseTempMap || g_backgroundPixels.size() != totalPixels) {
            g_backgroundPixels.resize(totalPixels);
            BuildMapCache(*static_cast<MapCache*>(m_mapCache), blocksPerRow, blocksPerColumn, blockPixels, fade);
        }
        OBL_LOG("Map cache: in-memory background (%zu bytes)", totalPixels * sizeof(uint32_t));
        pixels = g_backgroundPixels.data();
    }

    m_blocks = std::make_unique_for_overwrite<MapBlock[]>(count);
    for (size_t index = 0; index < count; ++index) m_blocks[index] = {0, 0, pixels + (headless ? 0 : index * blockPixels)};
    return true;
}

void MapView::LoadBlockPair(uint32_t x, uint32_t y)
{
    MapBlock& block = m_blocks[map_blocks::BlockIndex(m_blocksPerRow, static_cast<int>(x), static_cast<int>(y))];
    block.m_lastWriteFrame = m_blockFrame;
    InvalidateTerrainCache();
    const auto* depth = static_cast<MapCache*>(m_mapCache)->GetDepthBlock(x, y);
    const auto* colour = static_cast<MapCache*>(m_mapCache)->GetColourBlock(x, y);
    const int pixels = m_blockSize * m_blockSize;
    for (int i = 0; i < pixels; ++i) block.m_pixels[i] = static_cast<uint32_t>(colour[i]) | (static_cast<uint32_t>(depth[i]) << 16);
}

void MapView::ClearBlocks()
{
    m_cameraX = 0;
    m_cameraY = 0;
    m_mapWidth = 0;
    m_mapHeight = 0;
    m_blockSize = 0;
    m_cameraPositionX = 0;
    m_cameraPositionY = 0;
    m_velocityX = 0;
    m_velocityY = 0;
    m_blocks.reset();
    InvalidateTerrainCache();
}

void MapView::UpdateVisibleBlocks()
{
    m_visibleBlocks = map_blocks::ViewBlockRange(m_cameraX, m_cameraY, m_blockSize, static_cast<uint32_t>(m_viewWidth),
            static_cast<uint32_t>(m_viewHeight), m_renderer->m_zoomLevel);
    ++m_blockFrame;
}

void MapView::ResetVisibleBlocks()
{
    m_visibleBlocks = {0, 0, -1, -1};
    ++m_blockFrame;
}

bool MapView::IsBlockActive(int x, int y) const
{
    // A rebuild or restore can touch blocks outside the viewport between camera updates.
    return !map_blocks::IsOutside(m_visibleBlocks, x, y) ||
            m_blocks[map_blocks::BlockIndex(m_blocksPerRow, x, y)].m_lastWriteFrame == m_blockFrame;
}

bool GetStartupFade(float& fade, bool& loadingSave)
{
    fade = g_startupFade;
    loadingSave = g_fadeLoadingSave;
    return g_fadeSeen;
}

} // namespace obl::ui
