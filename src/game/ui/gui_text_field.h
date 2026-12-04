#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

// `TextField(rect, key, font, color)` of a mod's GUI patch: the editable view of the presentation value
// `GuiValue:<mod>.<name>` (gui-patches.md, "Text field"). Presentation only: the text lives in the presentation value store,
// never in a save, a world hash or a replay.
namespace obl::gui::text_field {

// UTF-8 bytes one field may hold while the player edits it. A longer value a script set is still shown; typing stops at the
// bound, and the script reads the same UTF-8 text through obl.gui.value.
inline constexpr size_t kMaxTextBytes = 128;

// Splits `GuiValue:<mod>.<name>` into its parts; false for another prefix or a malformed key.
bool ParseBinding(std::string_view key, std::string_view& mod, std::string_view& name);

// Keys a focused field handles besides the characters SDL's text input delivers.
enum class Key {
    Backspace,
    Delete,
    Left,
    Right,
    Home,
    End,
    Enter,
    Escape,
};

// A test command's key name ("Backspace", "Return", "Escape", "Left", ...), case-insensitive.
bool ParseKeyName(std::string_view name, Key& key);

// Text (UTF-8) and keys for the focused field, from SDL's text input and key events or a test command. A field takes them in
// its next update.
void PushText(std::string_view utf8);
void PushKey(Key key);
// Whether a field has the keyboard now: SDL text input is started while one has it.
bool IsEditing();
// Drops the focus without an event (a click elsewhere or a hidden dialog).
void Blur();

} // namespace obl::gui::text_field

namespace obl::ui {
struct GuiTextField;
} // namespace obl::ui

namespace obl::gui {
// The script parser calls this directly (like GuiVariableConstruct).
ui::GuiTextField* GuiTextFieldConstruct(ui::GuiTextField* field, int x0, int y0, int x1, int y1, const char* key, int font, uint32_t color);
} // namespace obl::gui
