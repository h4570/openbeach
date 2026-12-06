#include "game/mods/presentation_scripts.h"
#include "game/mods/presentation_scripts_internal.h"

#include "core/ascii_case.h"
#include "core/os.h"
#include "game/game/game_accessors.h"
#include "game/game/game_context.h"
#include "game/game/game_host.h"
#include "game/map/grid_state.h"
#include "game/objects/object_base.h"
#include "game/objects/object_registry_api.h"
#include "game/world/object_params.h"
#include "game/world/world_params_queries.h"
#include "game/tables/world_params_leaves.h"
#include "game/tables/world_params_tables.h"
#include "game/ui/bar_layout.h"
#include "game/ui/display_geometry.h"
#include "game/ui/gui_actions.h"
#include "game/ui/gui_controls.h"
#include "game/ui/gui_manager_frame.h"
#include "game/ui/gui_manager_types.h"
#include "game/ui/gui_modes_place.h"
#include "game/ui/gui_modes_types.h"
#include "game/ui/gui_patch_runtime.h"
#include "game/ui/gui_tabs.h"
#include "game/ui/map_view.h"
#include "game/ui/map_view_access.h"
#include "game/ui/mods_screen.h"
#include "game/ui/own_widgets.h"
#include "game/ui/renderer_types.h"
#include "game/ui/sprite.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

namespace obl::mods::presentation_internal {

namespace {

constexpr int kModePlaceScenery = 1, kModePlaceBuilding = 5, kModePlacePavement = 7, kModePlaceGrass = 8;
constexpr int kContextBuilding = 0, kContextScenery = 5;

} // namespace

ScreenInfo CurrentScreen()
{
    ScreenInfo screen;
    const ui::Renderer* renderer = game::GetRenderer();
    if (!renderer) return screen;
    screen.width = renderer->m_width;
    screen.height = renderer->m_height;
    // The covered edges of the window, in the game's pixels: the image is letterboxed into the window, so a bar may already keep
    // it clear of a notch.
    int clientWidth = 0, clientHeight = 0, left = 0, top = 0, right = 0, bottom = 0;
    void* window = game::GetGameWindow();
    platform::GameWindowClientSize(window, clientWidth, clientHeight);
    platform::GameWindowSafeArea(window, left, top, right, bottom);
    const screen::Rect image = ui::ImageRect(screen.width, screen.height, clientWidth, clientHeight);
    const int imageWidth = image.right - image.left, imageHeight = image.bottom - image.top;
    if (imageWidth <= 0 || imageHeight <= 0) return screen;
    const auto scale = [](int covered, int total, int pixels) { return covered > 0 ? (covered * pixels + total - 1) / total : 0; };
    screen.safeLeft = scale(left - image.left, imageWidth, screen.width);
    screen.safeTop = scale(top - image.top, imageHeight, screen.height);
    screen.safeRight = scale(right - (clientWidth - image.right), imageWidth, screen.width);
    screen.safeBottom = scale(bottom - (clientHeight - image.bottom), imageHeight, screen.height);
    return screen;
}

namespace {

bool ActiveDialog(const ui::GuiManagerDialogEntry& entry)
{
    return entry.m_state == gui_manager_frame::kActiveDialog && entry.m_dialog->m_visible;
}

class NearestGuiControl {
public:
    NearestGuiControl(int x, int y, double radius, int width, int height)
        : m_x(x), m_y(y), m_distanceSquared(radius * radius), m_width(width), m_height(height)
    {}

    void Visit(const ui::GuiWidget& widget)
    {
        using ui::GuiType;
        const auto type = static_cast<GuiType>(widget.m_type);
        if (widget.m_modHidden) return;
        // These containers forward visibility to their children without storing it themselves.
        if (!widget.m_visible && type != GuiType::MainItem && type != GuiType::Define) return;
        switch (type) {
        case GuiType::Dialog: VisitChildren(static_cast<const ui::GuiDialogData&>(widget).m_children); break;
        case GuiType::MainItem: VisitChildren(static_cast<const ui::GuiMainItemData&>(widget).m_children); break;
        case GuiType::Define: VisitChildren(static_cast<const ui::GuiDefineData&>(widget).m_children); break;
        case GuiType::RadioGroup: VisitChildren(static_cast<const ui::GuiRadioGroupData&>(widget).m_children); break;
        case GuiType::TabWindow: {
            const auto& window = static_cast<const ui::GuiTabWindowData&>(widget);
            if (const auto* tab = static_cast<const ui::GuiTabData*>(window.m_current)) {
                if (!tab->m_modHidden) {
                    if (gui_tabs::PageActive(*tab)) VisitChildren(tab->m_children);
                    Consider(*tab, "tab", gui_widgets::GetBounds(*tab));
                }
            }
            // Inactive tabs still draw their buttons. Their visibility flag describes the page.
            for (const auto* tab = window.m_tabs; tab; tab = tab->m_next) {
                if (tab->m_widget != window.m_current && !tab->m_widget->m_modHidden)
                    Consider(*tab->m_widget, "tab", gui_widgets::GetBounds(*tab->m_widget));
            }
            break;
        }
        case GuiType::Button: {
            const auto& button = static_cast<const ui::GuiButtonData&>(widget);
            if (button.m_state == 3) break;
            if (button.m_graphic)
                ConsiderSprite(button, "button", button.m_instance);
            else
                Consider(button, "button", gui_widgets::GetBounds(button));
            break;
        }
        case GuiType::CheckBox: ConsiderSprite(widget, "checkbox", static_cast<const ui::GuiCheckBoxData&>(widget).m_instance); break;
        case GuiType::RadioButton: {
            const auto& radio = static_cast<const ui::GuiRadioButtonData&>(widget);
            if (!(radio.m_flags & 0x14)) ConsiderSprite(radio, "radio", radio.m_instance);
            break;
        }
        case GuiType::Slider: Consider(widget, "slider", gui_widgets::GetBounds(widget)); break;
        default:
            if (widget.m_type == gui::mods_screen::kOwnButtonType && static_cast<const ui::GuiOwnButton&>(widget).CanInteract())
                Consider(widget, "button", gui_widgets::GetBounds(widget));
            break;
        }
    }

    std::optional<GuiControlView> Result() const
    {
        if (!m_widget) return std::nullopt;
        const auto name = gui_patch_runtime::ControlName(*m_widget);
        return GuiControlView{{name.empty() ? std::to_string(m_widget->m_id) : std::string(name), m_bounds.x0, m_bounds.y0,
                                      m_bounds.x1 - m_bounds.x0 + 1, m_bounds.y1 - m_bounds.y0 + 1},
                m_kind};
    }

    // The controls visited from here on are drawn moved by (dx, dy).
    void Offset(int dx, int dy)
    {
        m_dx = dx;
        m_dy = dy;
    }

    void Cover(const ui::GuiDialogData& dialog)
    {
        m_cover.push_back(dialog.m_sprite ? SpriteBounds(dialog, *dialog.m_sprite) : gui_widgets::GetBounds(dialog));
    }

private:
    void VisitChildren(const ui::GuiContainerChildNode* children)
    {
        if (!children) return;
        for (const auto* child = children->m_next; child != children; child = child->m_next) Visit(*child->m_widget);
    }

    static gui_widgets::Rect SpriteBounds(const ui::GuiWidget& widget, const ui::SpriteInstance& sprite)
    {
        const auto bounds = gui_controls::SpriteHitBounds(sprite);
        return {widget.m_x0 + bounds.x0, widget.m_y0 + bounds.y0, widget.m_x0 + bounds.x1, widget.m_y0 + bounds.y1};
    }

    void ConsiderSprite(const ui::GuiWidget& widget, const char* kind, const ui::SpriteInstance* sprite)
    {
        if (sprite) Consider(widget, kind, SpriteBounds(widget, *sprite));
    }

    void Consider(const ui::GuiWidget& widget, const char* kind, const gui_widgets::Rect& layout)
    {
        const gui_widgets::Rect bounds{layout.x0 + m_dx, layout.y0 + m_dy, layout.x1 + m_dx, layout.y1 + m_dy};
        const gui_widgets::Rect visible{
                std::max(0, bounds.x0), std::max(0, bounds.y0), std::min(m_width - 1, bounds.x1), std::min(m_height - 1, bounds.y1)};
        const double distance = VisibleDistance(visible);
        if (distance > m_distanceSquared || (m_widget && distance == m_distanceSquared)) return;
        m_distanceSquared = distance;
        m_widget = &widget;
        m_kind = kind;
        m_bounds = bounds;
    }

    double VisibleDistance(const gui_widgets::Rect& bounds) const
    {
        constexpr double noHit = std::numeric_limits<double>::infinity();
        if (bounds.x0 > bounds.x1 || bounds.y0 > bounds.y1) return noHit;
        const int x = std::clamp(m_x, bounds.x0, bounds.x1), y = std::clamp(m_y, bounds.y0, bounds.y1);
        const double dx = static_cast<double>(m_x) - x, dy = static_cast<double>(m_y) - y;
        const double distance = dx * dx + dy * dy;
        if (distance > m_distanceSquared) return noHit;
        for (const auto& cover : m_cover) {
            if (x < cover.x0 || x > cover.x1 || y < cover.y0 || y > cover.y1) continue;
            // The nearest point is covered. Check the portions above, below and beside this dialog.
            const int top = std::max(bounds.y0, cover.y0), bottom = std::min(bounds.y1, cover.y1);
            return std::min({VisibleDistance({bounds.x0, bounds.y0, bounds.x1, top - 1}),
                    VisibleDistance({bounds.x0, bottom + 1, bounds.x1, bounds.y1}),
                    VisibleDistance({bounds.x0, top, std::max(bounds.x0, cover.x0) - 1, bottom}),
                    VisibleDistance({std::min(bounds.x1, cover.x1) + 1, top, bounds.x1, bottom})});
        }
        return distance;
    }

    int m_x, m_y;
    double m_distanceSquared;
    int m_width, m_height;
    int m_dx = 0, m_dy = 0;
    const ui::GuiWidget* m_widget = nullptr;
    const char* m_kind = nullptr;
    gui_widgets::Rect m_bounds{};
    std::vector<gui_widgets::Rect> m_cover;
};

bool HasBar(const ui::GuiManager& manager)
{
    return manager.m_mainItem && manager.m_mode != gui_manager_frame::kCameraMode && manager.m_mode != gui_manager_frame::kNoGuiMode;
}

bool PlaceTool(const PlaceToolRequest& request)
{
    ui::GuiManager* gui = game::GetGuiManager();
    tables::WorldParams* params = game::GetWorldParams();
    if (!gui || !game::GetWorld() || !params) return false;
    if (request.kind == PlacementKind::Building) {
        for (int i = 0; i < params->m_numBuildings; ++i)
            // Catalog keys are compared as the game's own lookups compare them, ignoring case.
            if (ascii::EqualsNoCase(world::world_params::GetBuildingDef(params, i)->m_key, request.catalogKey)) {
                gui->SetContext(kContextBuilding, i);
                gui->SetMode(kModePlaceBuilding);
                return true;
            }
        return false;
    }
    for (int i = 0; i < params->m_numScenery; ++i) {
        const tables::SceneryDef* def = world::world_params::GetSceneryDef(params, i);
        if (!ascii::EqualsNoCase(def->m_key, request.catalogKey)) continue;
        gui->SetContext(kContextScenery, i);
        // Paths and grass (category 1) are painted, other scenery is placed, as the scenery panel picks the tool.
        gui->SetMode(def->m_Category != 1 ? kModePlaceScenery : gui::IsGrass(*def) ? kModePlaceGrass : kModePlacePavement);
        return true;
    }
    return false;
}

bool SelectObject(uint32_t id)
{
    object::Manager* manager = game::GetObjectManager();
    if (!manager || !game::GetWorld()) return false;
    object::Base* object = object::object_manager::ObjectById(manager, id);
    if (!object || !object->IsSelectable()) return false;
    // What the player's click does: the object's info dialog opens, with the object as its provider.
    object->OnSelect(1, 0);
    return true;
}

// The map view's projection (obl.camera). The view draws a map pixel p at (p - camera) * zoomScale, with the scale 2, 1 or 0.5 by
// zoom level; the camera it draws with is m_cameraX/Y, which follows a script's move in the next update.
struct Projection {
    const ui::MapView* view = nullptr;
    const ui::Renderer* renderer = nullptr;
    double scale = 1.0;
};

std::optional<Projection> CurrentProjection()
{
    Projection p;
    p.view = game::GetWorld() && game::GetGrid() ? ui::GetMapView() : nullptr;
    p.renderer = game::GetRenderer();
    if (!p.view || !p.renderer) return std::nullopt;
    p.scale = p.renderer->m_zoomScale;
    return p;
}

ScreenPoint MapToScreenPoint(const Projection& p, int mapX, int mapY)
{
    return {static_cast<int>(std::lround((mapX - p.view->m_cameraX) * p.scale)),
            static_cast<int>(std::lround((mapY - p.view->m_cameraY) * p.scale))};
}

// The top corner of the tile's diamond in map pixels, at the terrain height; false off the grid.
bool TileTop(const Projection& p, int x, int y, int& mapX, int& mapY)
{
    const map::Grid* grid = game::GetGrid();
    if (x < 0 || y < 0 || x >= static_cast<int>(grid->m_width) || y >= static_cast<int>(grid->m_height)) return false;
    const uint32_t tile[2]{static_cast<uint32_t>(x), static_cast<uint32_t>(y)};
    int top[2];
    p.view->TileToScreen(top, tile);
    mapX = top[0];
    mapY = top[1];
    return true;
}

} // namespace

std::optional<PlacementView> QueryPlacement()
{
    const ui::GuiManager* manager = game::GetGuiManager();
    if (!game::GetWorld() || !manager || !manager->m_modeObject) return std::nullopt;
    const ui::GuiMode* mode = manager->m_modeObject.get();
    switch (manager->m_mode) {
    case kModePlaceBuilding: {
        const auto& place = static_cast<const ui::GuiModePlaceBuilding&>(*mode);
        return PlacementView{"building", place.m_definition->m_key, place.m_preview->m_direction};
    }
    case kModePlaceScenery: {
        const auto& place = static_cast<const ui::GuiModePlaceScenery&>(*mode);
        return PlacementView{"scenery", place.m_definition->m_key, place.m_preview->m_direction};
    }
    case kModePlacePavement: {
        const auto& place = static_cast<const ui::GuiModePlacePavement&>(*mode);
        return PlacementView{"pavement", place.m_definition->m_key, std::nullopt};
    }
    case kModePlaceGrass: {
        const auto& place = static_cast<const ui::GuiModePlaceGrass&>(*mode);
        return PlacementView{"grass", place.m_definition->m_key, std::nullopt};
    }
    default: return std::nullopt;
    }
}

std::optional<GuiControlView> QueryNearestControl(int x, int y, double radius)
{
    const auto* manager = game::GetGuiManager();
    if (!manager || !manager->m_dialogs || !manager->m_renderer) return std::nullopt;
    NearestGuiControl nearest(x, y, radius, manager->m_renderer->m_width, manager->m_renderer->m_height);
    const auto* head = manager->m_dialogs;
    for (const auto* node = head->m_next; node != head; node = node->m_next) {
        if (!ActiveDialog(*node->m_entry)) continue;
        const auto& dialog = *node->m_entry->m_dialog;
        if (!dialog.m_animating) nearest.Visit(dialog);
        if (dialog.m_modal) return nearest.Result();
        nearest.Cover(dialog);
    }
    const bar_layout::State& bar = bar_layout::Current();
    if (HasBar(*manager) && !bar.hidden) {
        nearest.Offset(bar.dx, bar.dy);
        nearest.Visit(*manager->m_mainItem);
    }
    return nearest.Result();
}

std::optional<GuiBoundsView> QueryFrontDialog()
{
    const auto* manager = game::GetGuiManager();
    if (!manager || !manager->m_dialogs) return std::nullopt;
    const auto* head = manager->m_dialogs;
    for (const auto* node = head->m_next; node != head; node = node->m_next) {
        if (!ActiveDialog(*node->m_entry)) continue;
        const auto& dialog = *node->m_entry->m_dialog;
        return GuiBoundsView{dialog.m_name, dialog.m_x0, dialog.m_y0, dialog.m_x1 - dialog.m_x0, dialog.m_y1 - dialog.m_y0};
    }
    return std::nullopt;
}

std::optional<GuiBarView> QueryBarBounds()
{
    const auto* manager = game::GetGuiManager();
    if (!manager || !manager->m_renderer || !HasBar(*manager)) return std::nullopt;
    const auto& children = static_cast<const ui::GuiMainItemData*>(manager->m_mainItem)->m_children;
    if (!children) return std::nullopt;
    std::optional<gui_widgets::Rect> all;
    for (const auto* child = children->m_next; child != children; child = child->m_next) {
        const ui::GuiWidget& widget = *child->m_widget;
        if (widget.m_modHidden || !widget.m_visible) continue;
        const auto bounds = gui_widgets::GetBounds(widget);
        if (!all) all = bounds;
        all = gui_widgets::Rect{
                std::min(all->x0, bounds.x0), std::min(all->y0, bounds.y0), std::max(all->x1, bounds.x1), std::max(all->y1, bounds.y1)};
    }
    if (!all) return std::nullopt;
    const bar_layout::State& bar = bar_layout::Current();
    const char* name = manager->m_renderer->m_width == 640 ? "MainItem640" : "MainItem";
    return GuiBarView{{name, all->x0 + bar.dx, all->y0 + bar.dy, all->x1 - all->x0, all->y1 - all->y0}, !bar.hidden};
}

bool ApplyGuiRequest(const GuiRequest& request)
{
    namespace gui = gui_patch_runtime;
    if (const auto* value = std::get_if<SetGuiValueRequest>(&request)) {
        SetPresentationValue(value->mod, value->variableName, value->value);
        return true;
    }
    ui::GuiManager* manager = game::GetGuiManager();
    if (!manager) return false;
    return std::visit(
            [manager](const auto& typed) {
                using Request = std::decay_t<decltype(typed)>;
                if constexpr (std::is_same_v<Request, ShowControlRequest>)
                    return gui::SetControlVisible(manager, typed.control, true);
                else if constexpr (std::is_same_v<Request, HideControlRequest>)
                    return gui::SetControlVisible(manager, typed.control, false);
                else if constexpr (std::is_same_v<Request, MoveControlRequest>)
                    return gui::MoveControl(manager, typed.control, typed.x, typed.y);
                else if constexpr (std::is_same_v<Request, OpenDialogRequest>)
                    return gui::ShowDialog(manager, typed.dialog);
                else if constexpr (std::is_same_v<Request, CloseDialogRequest>)
                    return gui::HideDialog(manager, typed.dialog);
                else if constexpr (std::is_same_v<Request, MoveDialogRequest>)
                    return gui::MoveDialog(manager, typed.dialog, typed.x, typed.y);
                else if constexpr (std::is_same_v<Request, SelectObjectRequest>)
                    return SelectObject(typed.objectId);
                else if constexpr (std::is_same_v<Request, PlaceToolRequest>)
                    return PlaceTool(typed);
                else if constexpr (std::is_same_v<Request, CancelToolRequest>) {
                    if (!game::GetWorld()) return false;
                    manager->SetMode(gui_actions::kModeDefault);
                    return true;
                } else if constexpr (std::is_same_v<Request, SetBarOffsetRequest>) {
                    bar_layout::State& bar = bar_layout::Current();
                    bar.dx = typed.offsetX;
                    bar.dy = typed.offsetY;
                    bar.owner = typed.mod;
                    return true;
                } else if constexpr (std::is_same_v<Request, SetBarVisibilityRequest>) {
                    bar_layout::State& bar = bar_layout::Current();
                    bar.hidden = !typed.visible;
                    bar.owner = typed.mod;
                    return true;
                } else if constexpr (std::is_same_v<Request, SetBarWidthRequest>) {
                    bar_layout::State& bar = bar_layout::Current();
                    const int screenW = manager->m_renderer ? manager->m_renderer->m_width : 0;
                    const int before = screenW > 0 ? bar_layout::LayoutWidth(screenW) : bar.width;
                    bar.width = typed.width;
                    bar.owner = typed.mod;
                    const int after = screenW > 0 ? bar_layout::LayoutWidth(screenW) : bar.width;
                    if (before != after) manager->ReloadBar();
                    return true;
                } else {
                    return false;
                }
            },
            request);
}

std::optional<ScreenPoint> QueryTileToScreen(int x, int y)
{
    const auto p = CurrentProjection();
    int mapX, mapY;
    if (!p || !TileTop(*p, x, y, mapX, mapY)) return std::nullopt;
    // The diamond is a tile wide and half a tile high: its centre is a quarter tile below the top corner.
    return MapToScreenPoint(*p, mapX, mapY + game::GetGrid()->m_tileSize / 4);
}

std::optional<ScreenPoint> QueryScreenToTile(int x, int y)
{
    const auto p = CurrentProjection();
    if (!p) return std::nullopt;
    const int map[2]{static_cast<int>(std::floor(x / p->scale)) + p->view->m_cameraX,
            static_cast<int>(std::floor(y / p->scale)) + p->view->m_cameraY};
    if (map[0] < 0 || map[1] < 0 || map[0] >= p->view->m_mapWidth || map[1] >= p->view->m_mapHeight) return std::nullopt;
    float world[3];
    p->view->ScreenToWorldPoint(world, map);
    const grid_math::TileXY tile = game::GetGrid()->WorldPointToTile(world[0], world[1]);
    return ScreenPoint{static_cast<int>(tile.x), static_cast<int>(tile.y)};
}

std::optional<WorldPointView> QueryTileToWorld(int x, int y)
{
    const map::Grid* grid = game::GetGrid();
    if (!grid || x < 0 || y < 0 || x >= grid->m_width || y >= grid->m_height) return std::nullopt;
    const grid_math::WorldPoint point = grid->TileToWorldPoint(static_cast<uint32_t>(x), static_cast<uint32_t>(y), 1);
    return WorldPointView{point.x, point.y, point.z};
}

std::optional<ScreenPoint> QueryObjectToScreen(uint32_t id)
{
    const auto p = CurrentProjection();
    object::Manager* manager = game::GetObjectManager();
    if (!p || !manager) return std::nullopt;
    const object::Base* object = object::object_manager::ObjectById(manager, id);
    if (!object) return std::nullopt;
    int at[2];
    p->view->WorldToScreen(object->m_WorldXYZ.begin(), at);
    // WorldToScreen already subtracts the camera; only the zoom is left.
    const ScreenPoint point{static_cast<int>(std::lround(at[0] * p->scale)), static_cast<int>(std::lround(at[1] * p->scale))};
    if (point.x < 0 || point.y < 0 || point.x >= p->renderer->m_width || point.y >= p->renderer->m_height) return std::nullopt;
    return point;
}

bool PlaceOverlayTile(OverlayOp& op)
{
    const auto p = CurrentProjection();
    int mapX, mapY;
    if (!p || !TileTop(*p, op.x, op.y, mapX, mapY)) return false;
    const int size = game::GetGrid()->m_tileSize;
    const ScreenPoint top = MapToScreenPoint(*p, mapX, mapY);
    const ScreenPoint bottom = MapToScreenPoint(*p, mapX, mapY + size / 2);
    op.x = top.x;
    op.y = top.y;
    op.w = static_cast<int>(std::lround(size * p->scale));
    op.h = bottom.y - top.y;
    return true;
}

} // namespace obl::mods::presentation_internal
