#pragma once

#include "formats/key_actions.h"
#include "formats/mod_pack.h"
#include "game/mods/game_snapshot.h"
#include "game/mods/input_events.h"
#include "game/mods/input_routing.h"
#include "game/mods/script_runtime.h"

#include <array>
#include <cstddef>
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

struct PendingText {
    std::string mod;
    std::string name;
    std::string text;
};

extern std::filesystem::path g_settingsFile;
extern std::map<std::string, std::string> g_testSettings;
extern std::unique_ptr<ScriptRuntime> g_runtime;
extern bool g_started;
extern InputEvents g_events;
extern std::vector<SyntheticInput> g_synthetic;
extern std::vector<OverlayOp> g_overlay;
extern std::vector<OverlayOp> g_worldOverlay;
extern bool g_overlayShown;
extern std::optional<GameSnapshot> g_snapshot;
extern bool g_snapshotTaken;
extern std::string g_lastPointer;
extern int g_fingersDown;
extern std::array<std::string, kAreaCount> g_areaOwners;
extern std::array<std::string, key_actions::kEngineCount> g_actionOwners;
extern std::filesystem::path g_keysFile;
extern std::map<std::string, std::string> g_testKeys;
extern std::size_t g_keyRunning;
extern std::map<std::string, std::map<std::string, std::string>> g_guiValues;
extern std::vector<PendingText> g_pendingText;

ScriptHost& GetGameScriptHost();
std::vector<mod_pack::ActiveMod> KeyMods();
std::vector<std::string> KeyNames(const key_actions::KeyList& keys);
void RebuildKeys(bool log);
void SyncAreas();
void Initialize();
void Shutdown();

ScreenInfo CurrentScreen();
std::optional<PlacementView> QueryPlacement();
std::optional<GuiControlView> QueryNearestControl(int x, int y, double radius);
std::optional<GuiBoundsView> QueryFrontDialog();
std::optional<GuiBarView> QueryBarBounds();
bool ApplyGuiRequest(const GuiRequest& request);
std::optional<ScreenPoint> QueryTileToScreen(int x, int y);
std::optional<ScreenPoint> QueryScreenToTile(int x, int y);
std::optional<WorldPointView> QueryTileToWorld(int x, int y);
std::optional<ScreenPoint> QueryObjectToScreen(uint32_t id);
bool PlaceOverlayTile(OverlayOp& op);

MusicControl* GameMusicControlInstance();
SoundControl* GameSoundControlInstance();
void RegisterMusicControl();
void UnregisterMusicControl();

void QueueOverlay(const OverlayOp& op);
void QueueSyntheticInput(const SyntheticInput& input);
void ReleaseSyntheticKeysForMod(const std::string& mod);

} // namespace obl::mods::presentation_internal
