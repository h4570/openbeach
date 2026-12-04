#pragma once

#include "formats/mod_pack.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace obl::ui {
struct Input;
}

// The game's side of the presentation scripts (script_runtime.h): the running mods' scripts get every frame and the player's input,
// their commands go into the game loop's queue like the GUI's, and their overlay is drawn over the finished frame. Nothing here runs
// inside the simulation's tick.
namespace obl::mods {

// Called right after the input update, before the commands and the state's update read the input (docs/architecture/input.md). The
// first call starts the scripts of the active mods (mod_pack::Active(), so after the start-up check); then the input of this update
// goes to on_input as events, a consumed event is taken back out of `input`, and the inputs scripts made up go in. `input` may be
// null.
void PresentationInput(ui::Input* input);

// Called at the end of every game update, after the state's update: the scripts' frame.
void PresentationFrame(float dt);

// Draws the part of the scripts' overlay that asked for the world layer (obl.overlay.layer): after the world, under the GUI and the
// cursor.
void DrawPresentationWorldOverlay();
// Draws the scripts' overlay onto the frame, after the GUI and before the present.
void DrawPresentationOverlay();
// Whether the overlay is drawn. On by default; test runs switch it off (golden images must not depend on mods) unless the test
// asks for it (`mod-overlay on`).
void SetOverlayShown(bool shown);

// Reads the player's `[Keys]` of openbeach.ini and the active mods' actions and bindings into the table the game's hotkeys read
// (formats/key_actions.h), once at start-up after the mods are checked; conflicts and unusable bindings go to the log. Scripted test runs
// ignore the file. Without it (or without the call) the engine's default keys apply.
void ConfigureKeyBindings(const std::filesystem::path& iniFile);
// Test support (`bind-key`): the player's binding for an action as if it stood in the ini; empty text goes back to the default.
void SetTestKeyBinding(const std::string& action, const std::string& keys);
void ClearTestKeyBindings();
// Builds the key table again from the mods and the player's lines, as a restart does (the `reload-keys` test command).
void ReloadKeyBindings();

// Empties the per-game store (obl.game_store) when a new game starts; a save load replaces it instead.
void ClearGameStore();

// on_stop and the stores: at the end of the game.
void StopPresentationScripts();
// Stops the scripts; the next PresentationFrame starts those of mod_pack::Active() again (the mods screen changed the list).
void RestartPresentationScripts();

// The value of a setting of an active mod as its scripts read it: a value the mods screen set, else openbeach.ini, else the default.
std::string ModSettingValue(const mod_pack::ActiveMod& mod, const settings_schema::Field& field);

// The value a presentation script of `mod` set with obl.gui.set_value, UTF-8; nullopt when it has not set one.
std::optional<std::string> PresentationValue(const std::string& mod, const std::string& name);
// Sets or clears (nullopt) that value. A TextField shows and edits it; obl.gui.value reads it. Presentation only.
void SetPresentationValue(const std::string& mod, const std::string& name, std::optional<std::string> value);
// A confirmed TextField of `mod`: the owning script's on_input gets a text event in the next input pass.
void QueueTextConfirmed(const std::string& mod, const std::string& name, const std::string& text);

// Sets a setting a running or active mod declares (docs/modding/reference/mods.md#settings): `value` must be a value of the field.
// It is written to openbeach.ini under [Mod.<mod>] (not in scripted test runs, which leave the player's file alone) and the scripts get
// on_setting. False with `error` for an unknown mod or setting or a value the setting does not take. This is what the mods screen calls.
bool SetModSetting(const std::string& mod, const std::string& id, const std::string& value, std::string& error);

// The ids of the mods whose scripts are running, and why others were switched off (one message each).
std::vector<std::string> RunningPresentationMods();
std::vector<std::string> PresentationFailures();

} // namespace obl::mods
