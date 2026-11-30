#include "core/frame_profiler.h"

#include "game/ui/map_view.h"
#include "game/objects/object_base.h"
#include "game/objects/object_building.h"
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
#include <cstdint>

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

// Whether `object` lies within half a view of the view: scrolling may bring it in next (sprite prefetch, sprite_anim.h).
bool IsNearView(MapView* view, const object::Base* object)
{
    renderer_ops::VisibleView around = ViewOf(*view->m_renderer);
    const int marginX = around.width / 2, marginY = around.height / 2;
    around.x -= marginX;
    around.y -= marginY;
    around.width += 2 * marginX;
    around.height += 2 * marginY;
    const RectQuery query = QueryOf(view, object);
    int stray = query.x;
    return renderer_ops::IsRectVisible(around, query.x, query.y, query.srcX, query.srcY, query.width, query.height,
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

void PrefetchNearView(MapView* view, const object::Base* object)
{
    const auto* instance = static_cast<const SpriteInstance*>(object->m_sprite);
    if (!SpritePrefetchEnabled() || !HasCurrentAnimation(instance) || !IsNearView(view, object)) return;
    const auto* sprite = instance->m_sprite;
    // A small sprite may draw several planes together. Actors with large banks only need the animation they are playing.
    if (sprite->m_animCount <= 8)
        for (int i = 0; i < sprite->m_animCount; ++i) PrefetchSpriteAnim(sprite->m_anims[i]);
    else
        PrefetchSpriteAnim(sprite->m_anims[instance->m_animIndex]);

    if (object->m_type == object::ObjectType::Building) {
        // Moving and zooming can reveal these parts even when the main building sprite is already loaded.
        const auto& building = *static_cast<const object::Building*>(object);
        for (const auto* part : building.m_animSprites)
            if (HasCurrentAnimation(part)) PrefetchSpriteAnim(part->m_sprite->m_anims[part->m_animIndex]);
    }
}

} // namespace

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
        if (culls) {
            OBL_PROFILE_FINE_SCOPE("objects.cull");
            if (!CullQuery(this, object)) {
                PrefetchNearView(this, object);
                continue;
            }
        } else {
            // Buildings and scenery are always drawn and clip themselves: their planes load when they first come into view.
            OBL_PROFILE_FINE_SCOPE("objects.cull");
            PrefetchNearView(this, object);
        }
        if (map_culling::IsGuestType(type)) ++m_guestObjectsDrawn;
        // Moving objects and static ones apart: the first look at an area costs differently in each.
        if (culls) {
            OBL_PROFILE_FINE_SCOPE("objects.draw.moving");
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
