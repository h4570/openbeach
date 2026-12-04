#pragma once

#include "game/ui/gui_variable.h"

namespace obl::ui {
struct GuiVariable;
} // namespace obl::ui

namespace obl::gui {

// The text a Variable control draws, through the same table, provider and mod bindings as GuiVariable::DrawOverlay.
bool EvaluateVariableText(const ui::GuiVariable& variable, gui_variable::Output& out);

} // namespace obl::gui
