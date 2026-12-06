#include "game/mods/presentation_scripts_internal.h"
#include "game/mods/presentation_scripts.h"

#include "core/ascii_case.h"
#include "core/log.h"
#include "core/os.h"
#include "formats/key_actions.h"
#include "formats/mod_pack.h"
#include "game/game/command_loop.h"
#include "game/game/game_accessors.h"
#include "game/game/game_context.h"
#include "game/map/grid_state.h"
#include "game/mods/game_queries.h"
#include "game/mods/game_snapshot.h"
#include "game/mods/game_store.h"
#include "game/mods/mod_settings_file.h"
#include "game/mods/overlay_draw.h"
#include "game/mods/script_runtime.h"
#include "game/objects/object_base.h"
#include "game/objects/object_registry_api.h"
#include "game/world/object_params.h"
#include "game/world/world_params_queries.h"
#include "game/tables/world_params_leaves.h"
#include "game/tables/world_params_tables.h"
#include "game/ui/map_view.h"
#include "game/ui/map_view_access.h"
#include "game/ui/music_player.h"
#include "game/ui/sound_api.h"
#include "game/ui/sound_types.h"
#include "game/game/start_settings.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace obl::mods::presentation_internal {
namespace {

class GameScriptHost final : public ScriptHost,
                             public ScriptCommandHost,
                             public ScriptStoreHost,
                             public ScriptAudioHost,
                             public ScriptInputHost,
                             public ScriptCameraHost,
                             public ScriptGuiHost,
                             public ScriptOverlayHost,
                             public ScriptActionHost,
                             public ScriptGameQueryHost {
public:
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
    MusicControl* Music() override { return GameMusicControlInstance(); }
    SoundControl* Sound() override { return GameSoundControlInstance(); }
    GameStore* GameStoreValues() override { return &CurrentGameStore(); }

    void SynthesizeInput(const SyntheticInput& input) override { QueueSyntheticInput(input); }

    void ReleaseSyntheticKeys(const std::string& mod) override { ReleaseSyntheticKeysForMod(mod); }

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

    std::optional<PlacementView> Placement() const override { return QueryPlacement(); }

    std::optional<GuiControlView> NearestControl(int x, int y, double radius) const override { return QueryNearestControl(x, y, radius); }

    std::optional<GuiBoundsView> FrontDialog() const override { return QueryFrontDialog(); }

    std::optional<GuiBarView> BarBounds() const override { return QueryBarBounds(); }

    bool Gui(const GuiRequest& request) override { return ApplyGuiRequest(request); }

    void Draw(const OverlayOp& op) override { QueueOverlay(op); }

    std::optional<ScreenPoint> TileToScreen(int x, int y) const override { return QueryTileToScreen(x, y); }

    std::optional<ScreenPoint> ScreenToTile(int x, int y) const override { return QueryScreenToTile(x, y); }

    std::optional<WorldPointView> TileToWorld(int x, int y) const override { return QueryTileToWorld(x, y); }

    std::optional<ScreenPoint> ObjectToScreen(uint32_t id) const override { return QueryObjectToScreen(id); }

    std::optional<std::pair<int, int>> MeasureText(const std::string& text, const std::string& font) override
    {
        return obl::mods::MeasureOverlayText(text, font);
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
};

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

} // namespace

ScriptHost& GetGameScriptHost()
{
    static GameScriptHost host;
    return host;
}

} // namespace obl::mods::presentation_internal
