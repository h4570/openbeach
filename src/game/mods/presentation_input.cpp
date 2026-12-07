#include "game/mods/presentation_scripts.h"
#include "game/mods/presentation_scripts_internal.h"

#include "core/log.h"
#include "core/key_names.h"
#include "formats/mod_pack.h"
#include "game/game/start_settings.h"
#include "game/mods/dev_mode.h"
#include "game/mods/input_events.h"
#include "game/mods/input_routing.h"
#include "game/mods/script_runtime.h"
#include "game/ui/gui_patch_runtime.h"
#include "game/ui/input_types.h"

#include <filesystem>
#include <algorithm>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace obl::mods::presentation_internal {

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

bool RoutePadAxisToScripts(const PadAxisEvent& pad)
{
    if (!g_runtime) return false;
    // An axis has no pointer to take back, so consuming it only tells the other mods: false here, like a touch's move.
    InputEvent event;
    event.kind = "pad";
    event.phase = "move";
    event.axis = std::string(pad.axis);
    event.value = pad.value;
    const std::string consumer = g_runtime->Input(event);
    if (dev::Enabled() && !consumer.empty())
        OBL_LOG("mod dev: %s consumed %s %s", consumer.c_str(), event.kind.c_str(), event.axis.c_str());
    SyncAreas();
    return !consumer.empty();
}

void Start()
{
    g_started = true;
    const std::filesystem::path gameDirectory = g_keysFile.parent_path();
    g_settingsFile = gameDirectory / game::start_settings::kFileName;
    std::vector<ScriptMod> mods;
    for (const mod_pack::ActiveMod& mod : mod_pack::Active()) {
        // The store sits beside mods/, outside saves and outside the mod's directory, so updating the mod keeps it.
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
    g_runtime = std::make_unique<ScriptRuntime>(GetGameScriptHost());
    g_runtime->Start(mods);
    RebuildKeys(false); // a mod that failed to load gives its keys back
    SetTouchHandler(&RouteTouchToScripts);
    SetPadAxisHandler(&RoutePadAxisToScripts);
    gui_patch_runtime::SetModActionHandler([](std::string_view modId, std::string_view event) {
        if (!g_runtime) return;
        g_runtime->Action(modId, event);
        SyncAreas();
    });
    SyncAreas();
}

void QueueSyntheticInput(const SyntheticInput& input)
{
    g_synthetic.push_back(input);
}

void ReleaseSyntheticKeysForMod(const std::string& mod)
{
    g_events.ReleaseKeys(mod);
    std::erase_if(g_synthetic, [&](const SyntheticInput& input) { return input.key && input.mod == mod; });
}

} // namespace obl::mods::presentation_internal

namespace obl::mods {

using namespace presentation_internal;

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

} // namespace obl::mods
