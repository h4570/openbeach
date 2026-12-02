#include "core/frame_profiler.h"

#include "game/ui/map_view.h"
#include "game/objects/object_base.h"
#include "game/objects/object_building.h"
#include "game/objects/object_manager_state.h"
#include "game/ui/sprite_instance_geometry.h"

#include "game/map/grid_state.h"
#include "game/ui/sprite.h"
#include "game/ui/sprite_anim.h"
#include "core/log.h"
#include "game/ui/map_culling.h"
#include "game/ui/map_view_access.h"
#include "game/ui/map_view_math.h"
#include "game/ui/render_geometry.h"
#include "game/ui/renderer_ops.h"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <span>
#include <vector>

namespace obl::ui {
namespace {

using map_culling::RectQuery;
using ui::MapView;
using ui::Renderer;
using ui::SpriteAnim;
using ui::SpriteInstance;

renderer_ops::VisibleView ViewOf(const Renderer& r)
{
    renderer_ops::VisibleView view;
    view.x = r.m_view[0];
    view.y = r.m_view[1];
    view.width = r.m_view[2];
    view.height = r.m_view[3];
    view.zoomLevel = r.m_zoomLevel;
    view.directMode = r.m_directMode != 0;
    view.overlay = r.m_renderVisibleObjects != 0;
    return view;
}

bool IsRectVisible(Renderer* renderer, const RectQuery& query)
{
    int x = query.x, y = query.y, srcX = query.srcX, srcY = query.srcY;
    uint32_t width = query.width, height = query.height;

    return renderer_ops::IsRectVisible(
            ViewOf(*renderer), x, y, srcX, srcY, width, height, static_cast<int>(reinterpret_cast<uintptr_t>(&x)));
}

double TerrainHeight(MapView* view, int mapX, int mapY)
{
    return view->GetTerrainHeight(mapX, mapY);
}

RectQuery QueryOf(MapView* view, const object::Base* object)
{
    const int mapX = render_geometry::WorldToMapX(object->m_WorldXYZ[0]);
    const int mapY = render_geometry::WorldToMapY(object->m_WorldXYZ[1]);
    const int terrainHeight = render_geometry::FloatToIntWrap(TerrainHeight(view, mapX, mapY));
    auto* instance = static_cast<SpriteInstance*>(object->m_sprite);
    const int offsetX = (instance)->GetDrawOffsetX();
    const SpriteAnim* anim = instance->m_sprite->m_anims[instance->m_animIndex];
    return map_culling::ObjectQuery(mapX, mapY, terrainHeight, view->m_cameraX, view->m_cameraY, offsetX,
            instance->m_sprite->LogicalHotspotY(anim), instance->m_sprite->LogicalWidth(anim), instance->m_sprite->LogicalHeight(anim));
}

bool CullQuery(MapView* view, const object::Base* object)
{
    return IsRectVisible(view->m_renderer, QueryOf(view, object));
}

// ---- sprite prefetch (sprite_anim.h) -------------------------------------------------------------------------------------------------
// Presentation state only: the camera's recent motion and the warm-up cadence. Nothing here reaches the simulation.
struct CameraTrack {
    bool valid = false;
    int x = 0, y = 0, zoomLevel = 0;
    std::chrono::steady_clock::time_point time;
    float vx = 0, vy = 0; // map pixels per second, smoothed
    int warmCountdown = 0;
};
CameraTrack g_cameraTrack;
std::vector<const SpriteAnim*> g_drawnAnims; // kept between frames for its capacity

// How far ahead of its travel the near window reaches (at most one view more), and draws between two map-wide warm-up passes.
constexpr float kLookAheadSeconds = 0.5f;
constexpr int kWarmInterval = 30;

void TrackCamera(const MapView* view, const renderer_ops::VisibleView& visible)
{
    CameraTrack& track = g_cameraTrack;
    const auto now = std::chrono::steady_clock::now();
    const float seconds = std::chrono::duration<float>(now - track.time).count();
    const int dx = view->m_cameraX - track.x, dy = view->m_cameraY - track.y;
    const bool zoomChanged = track.zoomLevel != visible.zoomLevel;
    // A jump (a minimap click, a script, a zoom re-centring) gives no direction of travel.
    const bool jump = !track.valid || zoomChanged || std::abs(dx) > visible.width || std::abs(dy) > visible.height;
    if (jump || !(seconds > 0)) {
        track.vx = track.vy = 0;
    } else {
        track.vx = track.vx * 0.6f + static_cast<float>(dx) / seconds * 0.4f;
        track.vy = track.vy * 0.6f + static_cast<float>(dy) / seconds * 0.4f;
    }
    if (track.valid && (dx != 0 || dy != 0 || zoomChanged)) NoteSpritePrefetchCameraMotion(zoomChanged);
    track.x = view->m_cameraX;
    track.y = view->m_cameraY;
    track.zoomLevel = visible.zoomLevel;
    track.time = now;
    track.valid = true;
}

// The view widened by half a view on every side (scrolling may bring that in next, and it covers the view one zoom level out),
// and further ahead in the direction the camera travels.
renderer_ops::VisibleView NearWindow(const renderer_ops::VisibleView& visible)
{
    renderer_ops::VisibleView around = visible;
    const int marginX = around.width / 2, marginY = around.height / 2;
    // The test reaches width * 2 map pixels at zoom level 2 and width / 2 at level 0 (renderer_ops::IsRectVisible).
    const float perMapPixel = visible.zoomLevel == 2 ? 0.5f : visible.zoomLevel == 0 ? 2.0f : 1.0f;
    const auto ahead = [&](float velocity, int size) {
        return static_cast<int>(std::clamp(velocity * kLookAheadSeconds, -static_cast<float>(size), static_cast<float>(size)));
    };
    const int aheadX = ahead(g_cameraTrack.vx, around.width), aheadY = ahead(g_cameraTrack.vy, around.height);
    around.x -= marginX + std::max(-aheadX, 0);
    around.y -= marginY + std::max(-aheadY, 0);
    around.width += 2 * marginX + static_cast<int>(static_cast<float>(std::abs(aheadX)) * perMapPixel);
    around.height += 2 * marginY + static_cast<int>(static_cast<float>(std::abs(aheadY)) * perMapPixel);
    return around;
}

bool InWindow(const renderer_ops::VisibleView& window, const RectQuery& query)
{
    int stray = query.x;
    return renderer_ops::IsRectVisible(window, query.x, query.y, query.srcX, query.srcY, query.width, query.height,
            static_cast<int>(reinterpret_cast<uintptr_t>(&stray)));
}

double VisibleTileRange(MapView* view)
{
    const Renderer* renderer = game::GetRenderer();
    map::Grid* grid = game::GetGrid();
    const int width = map_culling::ScaledViewSize(static_cast<uint32_t>(view->m_viewWidth), renderer->m_zoomScale);
    const int height = map_culling::ScaledViewSize(static_cast<uint32_t>(view->m_viewHeight), renderer->m_zoomScale);
    auto worldToTile = [grid](const map_culling::WorldPoint& point, uint32_t out[2]) {
        const grid_math::TileXY tile = grid->WorldPointToTile(point.x, point.y);
        out[0] = tile.x;
        out[1] = tile.y;
    };
    uint32_t topLeft[2], bottomRight[2];
    const int maxX = view->m_mapWidth > 0 ? view->m_mapWidth : 1;
    const int maxY = view->m_mapHeight > 0 ? view->m_mapHeight : 1;
    const int leftX = std::clamp(view->m_cameraX, 0, maxX - 1);
    const int topY = std::clamp(view->m_cameraY, 0, maxY - 1);
    const int rightX = std::clamp(view->m_cameraX + width, leftX + 1, maxX);
    const int bottomY = std::clamp(view->m_cameraY + height, topY + 1, maxY);
    worldToTile(map_culling::ViewTopLeft(leftX, topY), topLeft);
    worldToTile(map_culling::ViewBottomRight(leftX, topY, rightX - leftX, bottomY - topY), bottomRight);
    const map_culling::TileRange range = map_culling::FixTileRange(topLeft, bottomRight);
    const int sea = map_culling::CountSeaTiles(grid->m_cells.data(), grid->m_width, grid->m_height, range.x0, range.y0,
            static_cast<int>(range.x1), static_cast<int>(range.y1));
    return map_culling::SeaShare(sea, range);
}

bool HasCurrentAnimation(const SpriteInstance* instance)
{
    return instance && instance->m_sprite && instance->m_animIndex >= 0 && instance->m_animIndex < instance->m_sprite->m_animCount;
}

// Calls `use` with each animation `object` may draw.
template<class Use> void ForEachObjectAnim(const object::Base* object, const SpriteInstance* instance, Use use)
{
    const auto* sprite = instance->m_sprite;
    // A small sprite may draw several planes together. Actors with large banks only need the animation they are playing.
    if (sprite->m_animCount <= 8)
        for (int i = 0; i < sprite->m_animCount; ++i) use(sprite->m_anims[i]);
    else
        use(sprite->m_anims[instance->m_animIndex]);

    if (object->m_type == object::ObjectType::Building) {
        // Moving and zooming can reveal these parts even when the main building sprite is already loaded.
        const auto& building = *static_cast<const object::Building*>(object);
        for (const auto* part : building.m_animSprites)
            if (HasCurrentAnimation(part)) use(part->m_sprite->m_anims[part->m_animIndex]);
    }
}

// Queues the animations of the objects in `list` near the view or ahead of the camera, and on a warm pass those of the rest of
// the map; collects in `drawn` those of the objects in view.
void PrefetchObjects(MapView* view, std::span<object::Base* const> list, const renderer_ops::VisibleView& visible,
        const renderer_ops::VisibleView& near, bool warm, std::vector<const SpriteAnim*>& drawn)
{
    for (const object::Base* object : list) {
        const auto* instance = static_cast<const SpriteInstance*>(object->m_sprite);
        if (!object->m_visible || !HasCurrentAnimation(instance)) continue;
        const RectQuery query = QueryOf(view, object);
        if (!InWindow(near, query)) {
            if (warm) ForEachObjectAnim(object, instance, [](const SpriteAnim* anim) { PrefetchSpriteAnim(anim, PrefetchPriority::Warm); });
        } else if (InWindow(visible, query)) {
            ForEachObjectAnim(object, instance, [&](const SpriteAnim* anim) { drawn.push_back(anim); });
        } else {
            ForEachObjectAnim(object, instance, [](const SpriteAnim* anim) { PrefetchSpriteAnim(anim, PrefetchPriority::Near); });
        }
    }
}

} // namespace

void MapView::PrefetchSprites(const object::Manager& objects)
{
    if (!SpritePrefetchEnabled()) return;
    OBL_PROFILE_SCOPE("objects.prefetch");
    NextSpriteDrawPass();
    const renderer_ops::VisibleView visible = ViewOf(*m_renderer);
    TrackCamera(this, visible);
    const renderer_ops::VisibleView near = NearWindow(visible);
    bool warm = false;
    if (g_cameraTrack.warmCountdown > 0)
        --g_cameraTrack.warmCountdown;
    else if (SpritePrefetchNearDone()) {
        warm = true;
        g_cameraTrack.warmCountdown = kWarmInterval;
    }
    std::vector<const SpriteAnim*>& drawn = g_drawnAnims;
    drawn.clear();
    for (const auto* list : {&objects.m_buildings, &objects.m_others, &objects.m_guests})
        PrefetchObjects(this, *list, visible, near, warm, drawn);
    PrefetchVisibleSpriteAnims(drawn);
}

bool MapView::ClipObjectRect(const object::Base* object)
{
    return CullQuery(this, object);
}

void MapView::DrawObjects(object::Base** list, int count, int)
{
    OBL_PROFILE_SCOPE("draw.objects");
    Renderer* renderer = game::GetRenderer();
    renderer->m_trackDirtyRects = 1;
    m_guestObjectsDrawn = 0;
    for (int i = 0; i < count; ++i) {
        object::Base* object = list[i];
        if (!object->m_visible) continue;
        const uint8_t type = static_cast<uint8_t>(object->m_type);
        const bool culls = map_culling::DrawObjectsCulls(type);
        // Buildings and scenery are always drawn and clip themselves: their planes load when they first come into view.
        if (culls) {
            OBL_PROFILE_FINE_SCOPE("objects.cull");
            if (!CullQuery(this, object)) continue;
        }
        if (map_culling::IsGuestType(type)) ++m_guestObjectsDrawn;
        // Moving objects and static ones apart: the first look at an area costs differently in each.
        if (culls) {
            OBL_PROFILE_FINE_SCOPE("objects.draw.moving");
            const SpriteDeferralScope deferral;
            object->Draw();
        } else {
            OBL_PROFILE_FINE_SCOPE("objects.draw.static");
            object->Draw();
        }
    }
    game::GetRenderer()->m_trackDirtyRects = 0;
}

void MapView::RenderVisibleObjects(object::Base** list, int count)
{
    OBL_PROFILE_SCOPE("draw.objects");
    for (int i = 0; i < count; ++i) {
        object::Base* object = list[i];
        if (CullQuery(this, object)) object->DrawOverlay();
    }
}

double MapView::GetVisibleTileRange()
{
    return VisibleTileRange(this);
}

} // namespace obl::ui
