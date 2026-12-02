#include "game/ui/own_layer.h"

namespace obl::own_layer {

namespace {

// The engine relies on the dialog name MainMenu on every pack (game_states_logic.h shows it), so the button goes into it whatever
// else the pack's menu holds. (290, 0)..(530, 38) hangs from the top edge of the 800x600 screen, centred in the open space above
// the button stack (clear of L0's 40px frame border and of the converted menu's logo and right-side artwork); a mod may move it.
// The screen covers the whole 800x600 front end and draws itself, so it needs none of the pack's sprites.
constexpr const char* kMainMenuPatch = R"json({
  "format": "obl.gui_patch",
  "version": 1,
  "ops": [
    { "op": "add_control", "dialog": "MainMenu", "id": "mods_button",
      "control": "OwnButton(290, 0, 530, 38, OBL_MENU_MODS, ModsScreen)" },
    { "op": "add_dialog",
      "dialog": "DialogItem ModsScreen(0, 0, 800, 600, None, 0, 0) { ModsPanel(0, 0, 800, 600) id=mods_panel }" }
  ]
})json";

constexpr const char* kScenarioScreenPatch = R"json({
  "format": "obl.gui_patch",
  "version": 1,
  "ops": [
    { "op": "add_control", "dialog": "ScenarioScreen", "id": "more_scenarios_button",
      "anchor": "center_x",
      "control": "OwnButton(290, 0, 530, 38, OBL_MENU_MORE_SCENARIOS, ExtraScenarios)" },
    { "op": "add_dialog", "anchor": "center",
      "dialog": "DialogItem ExtraScenarios(0, 0, 800, 600, None, 0, 0) { ExtraScenariosPanel(0, 0, 800, 600) id=extra_scenarios_panel }" }
  ]
})json";

constexpr const char* kWorldOptionsPatch = R"json({
  "format": "obl.gui_patch",
  "version": 1,
  "ops": [
    { "op": "add_dialog", "anchor": "center",
      "dialog": "DialogItem WorldOptions(0, 0, 800, 600, None, 0, 0) { WorldOptionsPanel(0, 0, 800, 600) id=world_options_panel }" }
  ]
})json";

} // namespace

std::vector<gui_patch::PatchSource> GuiPatches(std::string_view layout, bool hasExtraScenarios, bool hasWorldOptions)
{
    // The reset menu reads the same file as the main menu (gui/layouts.json), so it gets the same controls.
    if (layout != "main_menu" && layout != "reset_menu") return {};
    std::vector<gui_patch::PatchSource> patches;
    patches.push_back({kLayerName, "OpenBeach main menu layer", kMainMenuPatch});
    if (hasExtraScenarios) patches.push_back({kLayerName, "OpenBeach scenario screen layer", kScenarioScreenPatch});
    if (hasWorldOptions) patches.push_back({kLayerName, "OpenBeach world options layer", kWorldOptionsPatch});
    return patches;
}

} // namespace obl::own_layer
