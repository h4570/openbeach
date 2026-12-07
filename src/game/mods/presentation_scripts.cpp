#include "game/mods/presentation_scripts.h"
#include "game/mods/presentation_scripts_internal.h"

#include "core/ascii_case.h"
#include "core/ini_file.h"
#include "core/key_names.h"
#include "core/log.h"
#include "core/os.h"
#include "formats/key_actions.h"
#include "formats/mod_pack.h"
#include "game/game/game_accessors.h"
#include "game/game/command_loop.h"
#include "game/game/game_context.h"
#include "game/game/start_settings.h"
#include "game/mods/game_store.h"
#include "game/mods/mod_settings_file.h"
#include "game/mods/overlay_draw.h"
#include "game/ui/bar_layout.h"
#include "game/ui/gui_manager_types.h"
#include "game/ui/gui_patch_runtime.h"
#include "game/mods/input_routing.h"

#include <algorithm>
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

std::filesystem::path g_settingsFile;
std::map<std::string, std::string> g_testSettings;
std::unique_ptr<ScriptRuntime> g_runtime;
bool g_started = false;
InputEvents g_events;
std::vector<SyntheticInput> g_synthetic;
std::vector<OverlayOp> g_overlay;
std::vector<OverlayOp> g_worldOverlay;
bool g_overlayShown = true;
std::optional<GameSnapshot> g_snapshot;
bool g_snapshotTaken = false;
std::string g_lastPointer;
int g_fingersDown = 0;
std::array<std::string, kAreaCount> g_areaOwners;
std::array<std::string, key_actions::kEngineCount> g_actionOwners;
std::filesystem::path g_keysFile;
std::map<std::string, std::string> g_testKeys;
std::size_t g_keyRunning = 0;
std::map<std::string, std::map<std::string, std::string>> g_guiValues;
std::vector<PendingText> g_pendingText;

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

} // namespace obl::mods::presentation_internal

namespace obl::mods {

using namespace presentation_internal;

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
    SetPadAxisHandler(nullptr);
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

namespace obl::mods::presentation_internal {

void Initialize()
{
    RegisterMusicControl();
}

void Shutdown()
{
    StopPresentationScripts();
    UnregisterMusicControl();
}

} // namespace obl::mods::presentation_internal
