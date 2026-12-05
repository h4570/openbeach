#include "game/mods/presentation_scripts.h"

#include "core/ascii_case.h"
#include "core/ini_file.h"
#include "formats/key_actions.h"
#include "core/key_names.h"
#include "core/log.h"
#include "core/os.h"
#include "formats/mod_pack.h"
#include "game/game/command_loop.h"
#include "game/game/game_accessors.h"
#include "game/game/game_context.h"
#include "game/game/game_host.h"
#include "game/game/start_settings.h"
#include "game/map/grid_state.h"
#include "game/mods/game_queries.h"
#include "game/mods/game_snapshot.h"
#include "game/mods/dev_mode.h"
#include "game/mods/input_events.h"
#include "game/mods/input_routing.h"
#include "game/mods/mod_settings_file.h"
#include "game/mods/overlay_draw.h"
#include "game/mods/script_runtime.h"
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
#include "game/ui/input_types.h"
#include "game/ui/map_view.h"
#include "game/ui/map_view_access.h"
#include "game/ui/mods_screen.h"
#include "game/ui/music_player.h"
#include "game/ui/own_widgets.h"
#include "game/ui/renderer_types.h"
#include "game/ui/sound_api.h"
#include "game/ui/sound_types.h"
#include "game/ui/sprite.h"
#include "game/world/world_script_effects.h"
#include "game/world/world_params.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <memory>
#include <utility>
#include <vector>

namespace obl::mods {

namespace {

// GuiManager::m_mode of the place tools (gui_modes_place.cpp) and SetContext's slots for the picked building and scenery.
constexpr int kModePlaceScenery = 1, kModePlaceBuilding = 5, kModePlacePavement = 7, kModePlaceGrass = 8;
constexpr int kContextBuilding = 0, kContextScenery = 5;

// The settings the player's openbeach.ini holds for mods are `[Mod.<id>] <key>`. A scripted test run leaves the player's file alone,
// so what SetModSetting sets there stays in memory and is read first.
std::filesystem::path g_settingsFile;
std::map<std::string, std::string> g_testSettings; // "<mod>.<id>" -> value

std::unique_ptr<ScriptRuntime> g_runtime;
bool g_started = false;
InputEvents g_events;
std::vector<SyntheticInput> g_synthetic; // applied after the next input update, when the game reads them
std::vector<OverlayOp> g_overlay; // the drawing of the last frame, over everything
std::vector<OverlayOp> g_worldOverlay; // the same, for the layer between the world and the GUI
bool g_overlayShown = true;
std::optional<GameSnapshot> g_snapshot;
bool g_snapshotTaken = false;
std::string g_lastPointer;
int g_fingersDown = 0;
std::array<std::string, kAreaCount> g_areaOwners;
std::array<std::string, key_actions::kEngineCount> g_actionOwners;
std::filesystem::path g_keysFile; // openbeach.ini, for `[Keys]`
std::map<std::string, std::string> g_testKeys; // `bind-key`: action -> keys
size_t g_keyRunning = 0; // how many mods ran when the installed table was built
// obl.gui.set_value: mod id -> value name -> UTF-8 text. Presentation data only; no save, hash or replay reads it.
std::map<std::string, std::map<std::string, std::string>> g_guiValues;
// TextField confirmations of the last frame: the owner's on_input gets them in the next input pass.
struct PendingText {
    std::string mod;
    std::string name;
    std::string text;
};
std::vector<PendingText> g_pendingText;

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

bool PlaceTool(const GuiRequest& request)
{
    ui::GuiManager* gui = game::GetGuiManager();
    tables::WorldParams* params = game::GetWorldParams();
    if (!gui || !game::GetWorld() || !params) return false;
    if (request.kind == "building") {
        for (int i = 0; i < params->m_numBuildings; ++i)
            // Catalog keys are compared as the game's own lookups compare them, ignoring case.
            if (ascii::EqualsNoCase(world::world_params::GetBuildingDef(params, i)->m_key, request.name)) {
                gui->SetContext(kContextBuilding, i);
                gui->SetMode(kModePlaceBuilding);
                return true;
            }
        return false;
    }
    for (int i = 0; i < params->m_numScenery; ++i) {
        const tables::SceneryDef* def = world::world_params::GetSceneryDef(params, i);
        if (!ascii::EqualsNoCase(def->m_key, request.name)) continue;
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

class GameMusicControl final : public MusicControl {
public:
    std::optional<MusicState> Current() const override
    {
        audio::MusicPlayer* player = audio::GetMusicPlayer();
        audio::Playlist* playlist = player ? player->playlist : nullptr;
        if (!playlist || !playlist->sound || !playlist->sound->enabled || playlist->tracks.empty() || playlist->current < 0 ||
                static_cast<size_t>(playlist->current) >= playlist->tracks.size())
            return std::nullopt;
        const audio::PlaylistTrack* track = playlist->tracks[static_cast<size_t>(playlist->current)];
        if (!track || !track->file) return std::nullopt;
        MusicMode mode = MusicMode::Auto;
        if (player->manual != 0) {
            if (playlist->modeFilter == 0)
                mode = MusicMode::Day;
            else if (playlist->modeFilter == 1)
                mode = MusicMode::Night;
            else
                mode = player->night == 0 ? MusicMode::Day : MusicMode::Night;
        }
        return MusicState{track->file, playlist->playing != 0 && playlist->sound->IsStreamActive() != 0, mode};
    }

    std::vector<MusicTrack> Tracks() const override
    {
        audio::MusicPlayer* player = audio::GetMusicPlayer();
        audio::Playlist* playlist = player ? player->playlist : nullptr;
        if (!playlist) return {};
        std::vector<MusicTrack> tracks;
        tracks.reserve(playlist->tracks.size());
        for (const audio::PlaylistTrack* track : playlist->tracks) {
            if (!track || !track->file) continue;
            tracks.push_back({track->file, track->night == 0 ? MusicMode::Day : MusicMode::Night});
        }
        return tracks;
    }

    void Next() override { Step(1); }
    void Previous() override { Step(-1); }

    void Play(std::string_view name) override
    {
        audio::MusicPlayer* player = audio::GetMusicPlayer();
        audio::Playlist* playlist = player ? player->playlist : nullptr;
        if (!Current() || !playlist) return;
        for (size_t i = 0; i < playlist->tracks.size(); ++i) {
            const audio::PlaylistTrack* track = playlist->tracks[i];
            if (track && track->file && name == track->file) {
                playlist->SetCurrentIndex(static_cast<int>(i));
                playlist->PlayCurrent(0);
                return;
            }
        }
    }

    void SetMode(MusicMode mode) override
    {
        audio::MusicPlayer* player = audio::GetMusicPlayer();
        audio::Playlist* playlist = player ? player->playlist : nullptr;
        if (!Current() || !playlist) return;

        int filter = 2;
        if (mode == MusicMode::Auto) {
            player->manual = 0;
            filter = player->night == 0 ? 0 : 1;
        } else {
            player->manual = 1;
            player->night = mode == MusicMode::Night ? 1 : 0;
            filter = mode == MusicMode::Night ? 1 : 0;
        }
        playlist->modeFilter = filter;
        if (filter == 2 || playlist->tracks[static_cast<size_t>(playlist->current)]->night == filter) return;

        int target = -1;
        for (size_t i = 0; i < playlist->tracks.size(); ++i) {
            if (playlist->tracks[i] && playlist->tracks[i]->night == filter) {
                target = static_cast<int>(i);
                break;
            }
        }
        if (target < 0) {
            if (playlist->playing != 0) playlist->StopStream();
            return;
        }
        const bool wasPlaying = playlist->playing != 0;
        playlist->SetCurrentIndex(target);
        if (wasPlaying) playlist->PlayCurrent(0);
    }

private:
    void Step(int direction)
    {
        audio::MusicPlayer* player = audio::GetMusicPlayer();
        audio::Playlist* playlist = player ? player->playlist : nullptr;
        if (!Current() || !playlist) return;
        const bool wasPlaying = playlist->playing != 0;
        if (direction > 0)
            playlist->AdvanceTrack();
        else
            playlist->PreviousTrack();
        if (!wasPlaying) playlist->PlayCurrent(0);
    }
};

// The pack's sample bank layers the active mods' sounds/ over the pack's (sample_mixer.cpp), so a name resolves the same files the
// rest of the game plays. Without an audio device PlaySample is a no-op, but the bank still answers Has and validation holds.
class GameSoundControl final : public SoundControl {
public:
    bool Has(std::string_view name) const override
    {
        audio::Sound* sound = audio::CurrentSound();
        return sound && sound->HasSample(std::string(name).c_str()) != 0;
    }

    void Play(std::string_view name) override
    {
        if (audio::Sound* sound = audio::CurrentSound(); sound) sound->Play(std::string(name).c_str(), 1, 0.0f);
    }
};

class GameScriptHost : public ScriptHost {
public:
    GameScriptHost() { world_script_effects::SetMusicControl(&m_music); }
    ~GameScriptHost() override { world_script_effects::SetMusicControl(nullptr); }

    void Log(const std::string& line) override { OBL_LOG("%s", line.c_str()); }
    void SubmitCommand(command::Command command) override { game::SubmitCommand(std::move(command)); }
    bool InWorld() const override { return game::GetCommandLoopStats().inWorld; }
    std::optional<std::string> ReadSetting(const std::string& mod, const std::string& key) const override
    {
        if (const auto it = g_testSettings.find(mod + "." + key); it != g_testSettings.end()) return it->second;
        if (g_settingsFile.empty()) return std::nullopt;
        return ReadModSettingFile(g_settingsFile, mod, key);
    }
    std::optional<std::string> GuiValue(const std::string& mod, const std::string& name) override { return PresentationValue(mod, name); }
    MusicControl* Music() override { return &m_music; }
    SoundControl* Sound() override { return &m_sound; }
    GameStore* GameStoreValues() override { return &CurrentGameStore(); }

    void SynthesizeInput(const SyntheticInput& input) override { g_synthetic.push_back(input); }

    void ReleaseSyntheticKeys(const std::string& mod) override
    {
        g_events.ReleaseKeys(mod);
        std::erase_if(g_synthetic, [&](const SyntheticInput& input) { return input.key && input.mod == mod; });
    }

    std::optional<CameraView> Camera() const override
    {
        const ui::MapView* view = game::GetWorld() ? ui::GetMapView() : nullptr;
        const ui::Renderer* renderer = game::GetRenderer();
        if (!view || !renderer) return std::nullopt;
        // The position a move sets at once (clamped); m_cameraX/Y, what drawing uses, follow it in the world's next update.
        return CameraView{static_cast<int>(view->m_cameraPositionX), static_cast<int>(view->m_cameraPositionY), renderer->m_zoomLevel};
    }

    bool SetCameraPosition(int x, int y) override
    {
        ui::MapView* view = game::GetWorld() ? ui::GetMapView() : nullptr;
        if (!view) return false;
        view->SetCameraPos(x, y); // clamped to the map like every camera move
        return true;
    }

    // The request the zoom buttons post; the world's next update applies it and keeps the view's centre.
    bool SetZoomLevel(int level) override
    {
        if (!game::GetWorld()) return false;
        game::GetContext().view.m_zoomRequest = level;
        return true;
    }

    std::optional<PlacementView> Placement() const override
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

    std::optional<GuiControlView> NearestControl(int x, int y, double radius) const override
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

    std::optional<GuiBoundsView> FrontDialog() const override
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

    std::optional<GuiBarView> BarBounds() const override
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

    bool Gui(const GuiRequest& request) override
    {
        namespace gui = gui_patch_runtime;
        using Op = GuiRequest::Op;
        if (request.op == Op::SetValue) {
            SetPresentationValue(request.mod, request.name, request.value);
            return true;
        }
        ui::GuiManager* manager = game::GetGuiManager();
        if (!manager) return false;
        switch (request.op) {
        case Op::SetBarOffset:
        case Op::SetBarVisible:
        case Op::SetBarWidth: {
            bar_layout::State& bar = bar_layout::Current();
            const int screenW = manager->m_renderer ? manager->m_renderer->m_width : 0;
            const int before = screenW > 0 ? bar_layout::LayoutWidth(screenW) : bar.width;
            if (request.op == Op::SetBarOffset) {
                bar.dx = request.x;
                bar.dy = request.y;
            } else if (request.op == Op::SetBarVisible)
                bar.hidden = !request.x;
            else
                bar.width = request.x;
            bar.owner = request.mod;
            const int after = screenW > 0 ? bar_layout::LayoutWidth(screenW) : bar.width;
            if (request.op == Op::SetBarWidth && before != after) manager->ReloadBar();
            return true;
        }
        case Op::SetValue: return true; // handled above, before the manager lookup
        case Op::ShowControl: return gui::SetControlVisible(manager, request.name, true);
        case Op::HideControl: return gui::SetControlVisible(manager, request.name, false);
        case Op::MoveControl: return gui::MoveControl(manager, request.name, request.x, request.y);
        case Op::OpenDialog: return gui::ShowDialog(manager, request.name);
        case Op::CloseDialog: return gui::HideDialog(manager, request.name);
        case Op::MoveDialog: return gui::MoveDialog(manager, request.name, request.x, request.y);
        case Op::Select: return SelectObject(request.id);
        case Op::Place: return PlaceTool(request);
        case Op::CancelTool:
            if (!game::GetWorld()) return false;
            manager->SetMode(gui_actions::kModeDefault);
            return true;
        }
        return false;
    }

    void Draw(const OverlayOp& op) override
    {
        OverlayOp placed = op;
        if (op.kind == OverlayOp::Kind::Tile && !PlaceTile(placed)) return;
        (op.world ? g_worldOverlay : g_overlay).push_back(placed);
    }

    std::optional<ScreenPoint> TileToScreen(int x, int y) const override
    {
        const auto p = CurrentProjection();
        int mapX, mapY;
        if (!p || !TileTop(*p, x, y, mapX, mapY)) return std::nullopt;
        // The diamond is a tile wide and half a tile high: its centre is a quarter tile below the top corner.
        return MapToScreenPoint(*p, mapX, mapY + game::GetGrid()->m_tileSize / 4);
    }

    std::optional<ScreenPoint> ScreenToTile(int x, int y) const override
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

    std::optional<WorldPointView> TileToWorld(int x, int y) const override
    {
        const map::Grid* grid = game::GetGrid();
        if (!grid || x < 0 || y < 0 || x >= grid->m_width || y >= grid->m_height) return std::nullopt;
        const grid_math::WorldPoint point = grid->TileToWorldPoint(static_cast<uint32_t>(x), static_cast<uint32_t>(y), 1);
        return WorldPointView{point.x, point.y, point.z};
    }

    std::optional<ScreenPoint> ObjectToScreen(uint32_t id) const override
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

    // Turns a Tile op's tile into the diamond's top corner and size on screen.
    static bool PlaceTile(OverlayOp& op)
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

    std::optional<std::pair<int, int>> MeasureText(const std::string& text, const std::string& font) override
    {
        return MeasureOverlayText(text, font);
    }

    ScreenInfo Screen() const override { return CurrentScreen(); }
    std::string LastPointer() const override { return g_lastPointer; }

    std::vector<ActionInfo> Actions() override;
    std::string BindAction(const std::string& name, const std::string& keys) override;

    const GameSnapshot* Snapshot() override
    {
        if (!g_snapshotTaken) {
            g_snapshot = TakeGameSnapshot();
            g_snapshotTaken = true;
        }
        return g_snapshot ? &*g_snapshot : nullptr;
    }

    ScriptData QueryFinances() override { return mods::QueryFinances(); }
    ScriptData QueryResort() override { return mods::QueryResort(); }
    ScriptData QueryBuilding(uint32_t id) override { return mods::QueryBuilding(id); }
    ScriptData QueryGuests(const GuestQuery& query) override { return mods::QueryGuests(query); }
    ScriptData QueryGuest(uint32_t id) override { return mods::QueryGuest(id); }
    ScriptData QueryStaff() override { return mods::QueryStaff(); }
    bool HasCustomStaff(std::string_view key) const override
    {
        const tables::WorldParams* params = game::GetWorldParams();
        if (!params) return false;
        const int id = world_params_queries::FindStaffId(*params, std::string(key).c_str());
        return id != world_params_queries::kNotFound && ascii::EqualsNoCase(params->m_staff[id].m_ObjectType, "CUSTOM");
    }
    ScriptData QuerySharks() override { return mods::QuerySharks(); }
    ScriptData QueryLitter(const QueryPage& page) override { return mods::QueryLitter(page); }
    ScriptData QueryScenery(const QueryPage& page) override { return mods::QueryScenery(page); }
    ScriptData QueryModVar(const std::string& mod, const std::string& name) override { return mods::QueryModVar(mod, name); }
    ScriptData QueryObjectParam(uint32_t object, const std::string& mod, const std::string& key) override
    {
        object::Manager* manager = game::GetObjectManager();
        if (!manager) return {};
        const object::Base* found = object::object_manager::ObjectById(manager, object);
        if (!found) return {};
        const auto value = object_params::Get(*found, mod, key);
        return value ? ScriptData::Number(*value) : ScriptData{};
    }

private:
    GameMusicControl m_music;
    GameSoundControl m_sound;
};

GameScriptHost g_host;

// The table of key bindings from the mods that run (all active ones before the scripts start) and the player's file. `log` reports the
// conflicts, which is wanted once at start-up and not on every change of the running mods.
std::vector<mod_pack::ActiveMod> KeyMods()
{
    std::vector<mod_pack::ActiveMod> mods;
    const std::vector<std::string> running = g_runtime ? g_runtime->RunningMods() : std::vector<std::string>{};
    for (const mod_pack::ActiveMod& mod : mod_pack::Active())
        // A mod without scripts (api 0) only moves keys and cannot stop; one with scripts counts while it runs.
        if (!g_runtime || mod.manifest.api == 0 || std::find(running.begin(), running.end(), mod.manifest.id) != running.end())
            mods.push_back(mod);
    return mods;
}

void RebuildKeys(bool log)
{
    const std::vector<mod_pack::ActiveMod> mods = KeyMods();
    const std::vector<std::string> running = g_runtime ? g_runtime->RunningMods() : std::vector<std::string>{};
    const bool scripted = os::HasEnv("OBL_SCRIPT");
    const auto player = [&](std::string_view name) -> std::optional<std::string> {
        if (const auto it = g_testKeys.find(std::string(name)); it != g_testKeys.end()) return it->second;
        if (scripted || g_keysFile.empty()) return std::nullopt;
        const std::string value = ini::ReadString(g_keysFile, "Keys", name, "", 256);
        if (value == "") return std::nullopt;
        return value;
    };
    const key_actions::Table table = key_actions::Resolve(mod_pack::ActionLayers(mods), player);
    if (log) {
        for (const auto& line : table.conflicts) OBL_LOG("key bindings: %s", line.c_str());
        for (const auto& line : table.problems) OBL_LOG("key bindings: %s", line.c_str());
    }
    key_actions::Install(table);
    g_keyRunning = running.size();
}

// The taken-over defaults follow the running mods: a mod that is switched off gives its areas back at once.
void SyncAreas()
{
    for (int i = 0; i < kAreaCount; ++i) {
        const std::string owner = g_runtime ? g_runtime->AreaOwner(mod_pack::kTakeOverAreas[i]) : std::string();
        if (owner == g_areaOwners[i]) continue;
        if (!g_areaOwners[i].empty() && owner.empty())
            OBL_LOG("presentation scripts: \"%s\" is the engine's again (mod \"%s\" stopped)",
                    std::string(mod_pack::kTakeOverAreas[i]).c_str(), g_areaOwners[i].c_str());
        else if (!owner.empty())
            OBL_LOG("presentation scripts: mod \"%s\" takes over \"%s\"", owner.c_str(), std::string(mod_pack::kTakeOverAreas[i]).c_str());
        g_areaOwners[i] = owner;
        SetTakenOver(static_cast<Area>(i), !owner.empty());
    }
    for (size_t i = 0; i < key_actions::kEngineCount; ++i) {
        const std::string name = std::string(mod_pack::kTakeOverActionPrefix) + std::string(key_actions::EngineActions()[i].name);
        const std::string owner = g_runtime ? g_runtime->AreaOwner(name) : std::string();
        if (owner == g_actionOwners[i]) continue;
        if (!owner.empty())
            OBL_LOG("presentation scripts: mod \"%s\" takes over \"%s\"", owner.c_str(), name.c_str());
        else
            OBL_LOG("presentation scripts: \"%s\" is the engine's again (mod \"%s\" stopped)", name.c_str(), g_actionOwners[i].c_str());
        g_actionOwners[i] = owner;
        key_actions::SetTakenOver(static_cast<key_actions::Engine>(i), !owner.empty());
    }
    // A mod that stopped gives the bottom bar back.
    if (const std::string& owner = bar_layout::Current().owner; !owner.empty()) {
        const auto running = g_runtime ? g_runtime->RunningMods() : std::vector<std::string>{};
        if (std::find(running.begin(), running.end(), owner) == running.end()) {
            const bool hadWidth = bar_layout::Current().width != 0;
            bar_layout::Reset();
            if (hadWidth)
                if (auto* manager = game::GetGuiManager()) manager->ReloadBar();
        }
    }
    // A mod that stopped takes its presentation values with it.
    if (!g_guiValues.empty()) {
        const auto running = g_runtime ? g_runtime->RunningMods() : std::vector<std::string>{};
        for (auto it = g_guiValues.begin(); it != g_guiValues.end();) {
            if (std::find(running.begin(), running.end(), it->first) == running.end())
                it = g_guiValues.erase(it);
            else
                ++it;
        }
    }
    // A mod that stopped frees its keys.
    if (g_runtime && g_runtime->RunningMods().size() != g_keyRunning) RebuildKeys(false);
}

std::vector<std::string> KeyNames(const key_actions::KeyList& keys)
{
    std::vector<std::string> names;
    for (const uint8_t key : keys) names.emplace_back(input::KeyName(key));
    return names;
}

std::vector<ActionInfo> GameScriptHost::Actions()
{
    // What each action's keys would be with no `[Keys]` line, and the mods' labels.
    const std::vector<key_actions::ModKeys> layers = mod_pack::ActionLayers(KeyMods());
    const key_actions::Table defaults = key_actions::Resolve(layers, nullptr);
    std::map<std::string, std::string> labels;
    for (const key_actions::EngineAction& engine : key_actions::EngineActions())
        labels[std::string(engine.name)] = std::string(engine.summary);
    for (const key_actions::ModKeys& mod : layers)
        for (const key_actions::ModAction& action : mod.actions) labels[mod.mod + "." + action.id] = action.label;
    std::vector<ActionInfo> list;
    for (const key_actions::Entry& entry : key_actions::Current().entries) {
        ActionInfo info;
        info.name = entry.name;
        info.label = labels[entry.name];
        info.mod = entry.mod;
        info.held = entry.held;
        info.keys = KeyNames(entry.keys);
        for (const key_actions::Entry& other : defaults.entries)
            if (other.name == entry.name) info.defaults = KeyNames(other.keys);
        list.push_back(std::move(info));
    }
    return list;
}

std::string GameScriptHost::BindAction(const std::string& name, const std::string& keys)
{
    // The rules live in key_actions::CheckBind: they refuse a key another action holds, which a hand edit of [Keys] would take from it.
    const key_actions::Table defaults = key_actions::Resolve(mod_pack::ActionLayers(KeyMods()), nullptr);
    std::string error;
    if (!key_actions::CheckBind(key_actions::Current(), defaults, name, keys, error)) return error;
    const std::string text = ascii::EqualsNoCase(keys, "default") ? std::string() : keys;
    if (os::HasEnv("OBL_SCRIPT")) {
        // A scripted run leaves the player's file alone; `bind-key` keeps its lines in memory the same way.
        if (text.empty())
            g_testKeys.erase(name);
        else
            g_testKeys[name] = text;
    } else {
        if (g_keysFile.empty()) return "there is no openbeach.ini to keep the binding in";
        game::start_settings::CreateDefaultFile(g_keysFile);
        if (!WriteKeyBindingFile(g_keysFile, name, text)) return "cannot write " + g_keysFile.generic_string();
    }
    RebuildKeys(false);
    SyncAreas();
    return {};
}

// The platform's finger events, before its own touch recognizer (input_routing.h).
bool RouteTouchToScripts(const TouchEvent& touch)
{
    if (!g_runtime) return false;
    if (touch.phase == TouchPhase::Down) ++g_fingersDown;
    if (touch.phase == TouchPhase::Up && g_fingersDown > 0) --g_fingersDown;
    if (touch.phase == TouchPhase::Cancel) g_fingersDown = 0;
    g_lastPointer = "touch";
    const InputEvent event = ToInputEvent(touch);
    const std::string consumer = g_runtime->Input(event);
    if (dev::Enabled() && !consumer.empty())
        OBL_LOG("mod dev: %s consumed %s %s", consumer.c_str(), event.kind.c_str(), event.phase.c_str());
    SyncAreas();
    return !consumer.empty();
}

void Start()
{
    g_started = true;
    std::vector<ScriptMod> mods;
    for (const mod_pack::ActiveMod& mod : mod_pack::Active()) {
        // The store sits beside mods/, outside saves and outside the mod's directory, so updating the mod keeps it.
        const std::filesystem::path gameDirectory = g_keysFile.parent_path();
        g_settingsFile = gameDirectory / game::start_settings::kFileName;
        mods.push_back({mod.manifest.id, mod.directory, gameDirectory / "mod-data" / (mod.manifest.id + ".json"), mod.manifest.settings,
                mod.manifest.takesOver});
    }
    for (const mod_pack::ActiveMod& mod : mod_pack::Active())
        for (const ApiSurfaceUse& use : FindApiSurfaceUses(mod.directory)) {
            const std::string kind = use.deprecated ? "deprecated alias" : use.stability + " API";
            OBL_LOG("mod API: mod \"%s\" uses %s %s %s%s", mod.manifest.id.c_str(), kind.c_str(), use.group.c_str(), use.name.c_str(),
                    use.deprecated ? ("; use " + use.replacement).c_str() : "");
        }
    if (mods.empty()) return;
    g_runtime = std::make_unique<ScriptRuntime>(g_host);
    g_runtime->Start(mods);
    RebuildKeys(false); // a mod that failed to load gives its keys back
    SetTouchHandler(&RouteTouchToScripts);
    gui_patch_runtime::SetModActionHandler([](std::string_view modId, std::string_view event) {
        if (!g_runtime) return;
        g_runtime->Action(modId, event);
        SyncAreas();
    });
    SyncAreas();
}

} // namespace

void PresentationInput(ui::Input* input)
{
    if (!g_started) Start();
    if (!g_runtime) return;
    g_snapshotTaken = false;
    for (const PendingText& pending : std::exchange(g_pendingText, {})) g_runtime->TextConfirmed(pending.mod, pending.name, pending.text);
    if (input) {
        for (const InputEvent& event : g_events.Take(*input)) {
            // Named actions sit in front of the raw event: a mod's action fires on its key, and the key still reaches on_input.
            if (event.kind == "key" && event.phase == "down")
                for (const key_actions::Entry* action : key_actions::ModActionsFor(input::FindKey(event.key)))
                    g_runtime->Action(action->mod, action->id);
            if ((event.kind == "mouse" || event.kind == "pointer") && g_fingersDown == 0) g_lastPointer = "mouse";
            if (const std::string consumer = g_runtime->Input(event); !consumer.empty()) {
                if (dev::Enabled()) OBL_LOG("mod dev: %s consumed %s %s", consumer.c_str(), event.kind.c_str(), event.phase.c_str());
                g_events.Consume(*input, event);
            }
        }
        for (const SyntheticInput& synthetic : std::exchange(g_synthetic, {})) g_events.Apply(*input, synthetic);
        g_events.MergeKeys(*input);
        g_events.HoldPointer(*input);
    }
    SyncAreas();
}

void PresentationFrame(float dt)
{
    if (!g_started) Start();
    if (!g_runtime) return;
    g_snapshotTaken = false; // the tick ran since the input
    g_overlay.clear();
    g_worldOverlay.clear();
    g_runtime->Frame(dt);
    SyncAreas();
}

void DrawPresentationWorldOverlay()
{
    ui::Renderer* renderer = game::GetRenderer();
    if (renderer && g_overlayShown && !g_worldOverlay.empty()) DrawOverlayOps(*renderer, g_worldOverlay);
}

void DrawPresentationOverlay()
{
    ui::Renderer* renderer = game::GetRenderer();
    if (!renderer) return;
    if (g_overlayShown && !g_overlay.empty()) DrawOverlayOps(*renderer, g_overlay);
    if (!dev::Enabled()) return;
    const auto failures = PresentationFailures();
    const std::string_view error = dev::Error().empty() && !failures.empty() ? std::string_view(failures.back()) : dev::Error();
    if (error.empty()) return;
    const auto screen = CurrentScreen();
    const int x = screen.safeLeft + 8;
    const int y = screen.height - screen.safeBottom - 30;
    const int width = screen.width - x - screen.safeRight - 8;
    if (width <= 0) return;
    std::string message = "Mod error: " + std::string(error);
    message.resize(std::min(message.size(), static_cast<size_t>(width / 7)));
    message = message.substr(0, message.find_first_of("\r\n"));
    constexpr const char* kFont = "guifont8b";
    const std::array<OverlayOp, 2> diagnostic{{
            {.kind = OverlayOp::Kind::Rect, .x = x, .y = y, .w = width, .h = 20, .color = 0xff632020},
            {.kind = OverlayOp::Kind::Text, .x = x + 4, .y = y + 4, .color = 0xffffffff, .text = message, .font = kFont},
    }};
    DrawOverlayOps(*renderer, diagnostic);
}

void SetOverlayShown(bool shown)
{
    g_overlayShown = shown;
}

bool SetModSetting(const std::string& mod, const std::string& id, const std::string& value, std::string& error)
{
    const auto& active = mod_pack::Active();
    const auto found = std::find_if(active.begin(), active.end(), [&](const auto& m) { return m.manifest.id == mod; });
    if (found == active.end()) {
        error = "mod \"" + mod + "\" is not active";
        return false;
    }
    const auto& fields = found->manifest.settings;
    const auto field = std::find_if(fields.begin(), fields.end(), [&](const auto& f) { return f.id == id; });
    if (field == fields.end()) {
        error = "mod \"" + mod + "\" declares no setting \"" + id + "\"";
        return false;
    }
    const auto canonical = settings_schema::Canonical(*field, value);
    if (!canonical) {
        error = "\"" + value + "\" is not a value of the setting \"" + id + "\" of mod \"" + mod + "\"";
        return false;
    }
    if (os::HasEnv("OBL_SCRIPT")) {
        g_testSettings[mod + "." + id] = *canonical;
    } else {
        const std::filesystem::path& file = g_keysFile;
        g_settingsFile = file;
        game::start_settings::CreateDefaultFile(file);
        if (!WriteModSettingFile(file, mod, id, *canonical)) {
            error = "cannot write " + file.generic_string();
            return false;
        }
    }
    if (g_runtime) g_runtime->SettingsChanged();
    return true;
}

void ConfigureKeyBindings(const std::filesystem::path& iniFile)
{
    g_keysFile = iniFile;
    RebuildKeys(true);
}

void SetTestKeyBinding(const std::string& action, const std::string& keys)
{
    if (keys.empty())
        g_testKeys.erase(action);
    else
        g_testKeys[action] = keys;
    RebuildKeys(true);
    SyncAreas();
}

void ReloadKeyBindings()
{
    // What a restart does with the player's lines: the table is built again from them.
    RebuildKeys(false);
    SyncAreas();
}

void ClearTestKeyBindings()
{
    if (g_testKeys.empty()) return;
    g_testKeys.clear();
    RebuildKeys(false);
    SyncAreas();
}

void ClearGameStore()
{
    CurrentGameStore().Clear();
}

void StopPresentationScripts()
{
    if (g_runtime) g_runtime->Stop();
    SetTouchHandler(nullptr);
    gui_patch_runtime::SetModActionHandler(nullptr);
    const bool hadWidth = bar_layout::Current().width != 0;
    bar_layout::Reset();
    if (hadWidth)
        if (auto* manager = game::GetGuiManager()) manager->ReloadBar();
    // Sync before resetting g_runtime so RebuildKeys sees zero running scripted mods and uninstalls their bindings.
    SyncAreas();
    g_runtime.reset();
    g_events.Reset();
    g_synthetic.clear();
    g_overlay.clear();
    g_worldOverlay.clear();
    g_overlayShown = true;
    g_lastPointer.clear();
    g_snapshot.reset();
    g_snapshotTaken = false;
    g_guiValues.clear();
    g_pendingText.clear();
    ReleaseOverlayResources();
}

void RestartPresentationScripts()
{
    StopPresentationScripts();
    g_started = false;
    g_fingersDown = 0;
}

std::optional<std::string> PresentationValue(const std::string& mod, const std::string& name)
{
    const auto modIt = g_guiValues.find(mod);
    if (modIt == g_guiValues.end()) return std::nullopt;
    const auto valueIt = modIt->second.find(name);
    if (valueIt == modIt->second.end()) return std::nullopt;
    return valueIt->second;
}

void SetPresentationValue(const std::string& mod, const std::string& name, std::optional<std::string> value)
{
    auto& values = g_guiValues[mod];
    if (value)
        values[name] = *value;
    else
        values.erase(name);
    if (values.empty()) g_guiValues.erase(mod);
}

void QueueTextConfirmed(const std::string& mod, const std::string& name, const std::string& text)
{
    g_pendingText.push_back(PendingText{mod, name, text});
}

std::string ModSettingValue(const mod_pack::ActiveMod& mod, const settings_schema::Field& field)
{
    const std::string& id = mod.manifest.id;
    std::optional<std::string> text;
    if (const auto it = g_testSettings.find(id + "." + field.id); it != g_testSettings.end())
        text = it->second;
    else
        text = ReadModSettingFile(g_keysFile, id, field.id);
    return settings_schema::ValueOrDefault(field, text);
}

std::vector<std::string> RunningPresentationMods()
{
    return g_runtime ? g_runtime->RunningMods() : std::vector<std::string>{};
}

std::vector<std::string> PresentationFailures()
{
    return g_runtime ? g_runtime->Failures() : std::vector<std::string>{};
}

} // namespace obl::mods
