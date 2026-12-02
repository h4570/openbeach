#pragma once

#include <cstdint>
#include <string_view>

namespace obl::ui {
struct GuiWidget;
}

// The new-game picker of world options (docs/modding/reference/world-options.md#choosing): a screen of the own layer between a
// scenario screen's Play and the start of the world, shown only when an active world mod declares `world_options`. It writes the
// player's choice through mod_pack::ChooseWorldOption; the world takes it when it starts.
namespace obl::gui::world_options_screen {

// Widget type of the WorldOptionsPanel control (GuiWidget::m_type), apart from pack controls and the other own screens.
inline constexpr int32_t kWorldOptionsPanelType = 43;

// The screen whose Play opened the picker: its Back returns there, and its Play starts the world the way that screen does.
enum class Origin { ScenarioScreen, ExtraScenarios };

// True when a new game has options to choose.
bool HasOptions();

// Opens the picker instead of starting; false (nothing happens) when there is nothing to choose.
bool Open(Origin origin);

// The WorldOptionsPanel control of the own layer.
ui::GuiWidget* CreatePanel(int x0, int y0, int x1, int y1);

// Keyboard while the picker is open (Enter plays, Escape goes back).
bool IsOpen();
bool HandleKeyDown(int scancode);

// Test support (`gui-click WorldOptions target <name>`): the centre of a tap target of the open screen, false when it shows none
// of that name. Names: `back`, `play`, `page.prev`, `page.next`, `<mod>.<option>.prev`, `<mod>.<option>.next`.
bool FindTarget(std::string_view name, int& x, int& y);

} // namespace obl::gui::world_options_screen
