#include "game/ui/gui_text_field.h"

#include "core/ascii_case.h"
#include "core/call_counter.h"
#include "core/code_page.h"
#include "core/mod_names.h"
#include "game/game/game_accessors.h"
#include "game/mods/presentation_scripts.h"
#include "game/ui/gui_manager_types.h"
#include "game/ui/gui_types.h"
#include "game/ui/gui_variable.h"
#include "game/ui/own_widgets.h"

#include <SDL3/SDL_keyboard.h>

#include <algorithm>
#include <cstring>
#include <optional>
#include <utility>
#include <vector>

namespace obl::gui::text_field {
namespace {
// The window with the keyboard focus gets SDL's text input while a field is edited; a headless run has none.
void SetTextInputActive(bool active)
{
    SDL_Window* window = SDL_GetKeyboardFocus();
    if (!window) return;
    if (active)
        SDL_StartTextInput(window);
    else
        SDL_StopTextInput(window);
}
} // namespace
namespace {

namespace own = own_widgets;
constexpr uint32_t kSunkenLine = 0xc6d6ff;
using Field = ui::GuiTextField;

test::CallCounter g_counter("ui.gui-text-field");

Field* g_focused = nullptr;

struct PendingEvent {
    bool text = true;
    std::u16string units;
    Key key = Key::Backspace;
};

std::vector<PendingEvent> g_pending;

bool BindingOf(const Field& field, std::string_view& mod, std::string_view& name)
{
    return ParseBinding(field.m_key, mod, name);
}

std::u16string StoredText(const Field& field)
{
    std::string_view mod, name;
    if (!BindingOf(field, mod, name)) return {};
    const std::optional<std::string> text = mods::PresentationValue(std::string(mod), std::string(name));
    return text ? code_page::Utf8ToUtf16(*text) : std::u16string();
}

void StoreText(const Field& field)
{
    std::string_view mod, name;
    if (!BindingOf(field, mod, name)) return;
    mods::SetPresentationValue(std::string(mod), std::string(name), code_page::Utf16ToUtf8(field.m_text));
}

bool IsHighSurrogate(char16_t unit)
{
    return unit >= 0xd800 && unit < 0xdc00;
}
bool IsLowSurrogate(char16_t unit)
{
    return unit >= 0xdc00 && unit < 0xe000;
}

size_t PreviousUnit(const std::u16string& text, size_t caret)
{
    if (caret == 0) return 0;
    size_t before = caret - 1;
    if (before > 0 && IsLowSurrogate(text[before]) && IsHighSurrogate(text[before - 1])) --before;
    return before;
}

size_t NextUnit(const std::u16string& text, size_t caret)
{
    if (caret >= text.size()) return text.size();
    size_t after = caret + 1;
    if (after < text.size() && IsHighSurrogate(text[caret]) && IsLowSurrogate(text[after])) ++after;
    return after;
}

void ForgetFocus()
{
    if (g_focused) g_focused->m_focused = 0;
    g_focused = nullptr;
    g_pending.clear();
    SetTextInputActive(false);
}

void Focus(Field& field, size_t caret)
{
    if (g_focused != &field) {
        ForgetFocus();
        g_focused = &field;
        field.m_focused = 1;
        field.m_beforeEdit = field.m_text;
        SetTextInputActive(true);
    }
    field.m_caret = std::min(caret, field.m_text.size());
    field.m_caretTimer = 0.0f;
    field.m_dirty = 1;
}

// The first code unit the field shows: the caret and a little of the text before it must fit the visible width.
size_t VisibleStart(const Field& field, int width)
{
    if (width <= 0) return field.m_caret;
    const auto fits = [&](size_t start) {
        const std::u16string shown = field.m_text.substr(start);
        return own::TextWidth(field.m_font, shown.c_str()) <= width;
    };
    size_t start = 0;
    while (start < field.m_caret && !fits(start)) start = NextUnit(field.m_text, start);
    return start;
}

void Invalidate(Field& field)
{
    field.m_dirty = 1;
    field.m_caretTimer = 0.0f;
}

void Insert(Field& field, const std::u16string& units)
{
    size_t offset = 0;
    while (offset < units.size()) {
        const size_t next = NextUnit(units, offset);
        std::u16string candidate = field.m_text;
        candidate.insert(field.m_caret, units, offset, next - offset);
        // The bound is the UTF-8 size the script reads, not the UTF-16 unit count.
        if (code_page::Utf16ToUtf8(candidate).size() > kMaxTextBytes) break;
        field.m_text.swap(candidate);
        field.m_caret += next - offset;
        offset = next;
    }
    StoreText(field);
    Invalidate(field);
}

void Backspace(Field& field)
{
    if (field.m_caret == 0) return;
    const size_t before = PreviousUnit(field.m_text, field.m_caret);
    field.m_text.erase(before, field.m_caret - before);
    field.m_caret = before;
    StoreText(field);
    Invalidate(field);
}

void Delete(Field& field)
{
    if (field.m_caret >= field.m_text.size()) return;
    const size_t after = NextUnit(field.m_text, field.m_caret);
    field.m_text.erase(field.m_caret, after - field.m_caret);
    StoreText(field);
    Invalidate(field);
}

void Confirm(Field& field)
{
    std::string_view mod, name;
    if (!BindingOf(field, mod, name)) return;
    const std::string text = code_page::Utf16ToUtf8(field.m_text);
    const std::string modId(mod), valueName(name);
    ForgetFocus();
    mods::QueueTextConfirmed(modId, valueName, text);
}

void HandleKey(Field& field, Key key)
{
    switch (key) {
    case Key::Backspace: Backspace(field); break;
    case Key::Delete: Delete(field); break;
    case Key::Left:
        field.m_caret = PreviousUnit(field.m_text, field.m_caret);
        Invalidate(field);
        break;
    case Key::Right:
        field.m_caret = NextUnit(field.m_text, field.m_caret);
        Invalidate(field);
        break;
    case Key::Home:
        field.m_caret = 0;
        Invalidate(field);
        break;
    case Key::End:
        field.m_caret = field.m_text.size();
        Invalidate(field);
        break;
    case Key::Enter: Confirm(field); break;
    case Key::Escape:
        field.m_text = field.m_beforeEdit;
        StoreText(field);
        ForgetFocus();
        Invalidate(field);
        break;
    }
}

void TakePending(Field& field)
{
    // A key that blurs the field ends this update's editing; the rest stays for the next focused field.
    for (size_t i = 0; i < g_pending.size();) {
        if (g_focused != &field) break;
        PendingEvent event = std::move(g_pending[i]);
        g_pending.erase(g_pending.begin() + static_cast<std::ptrdiff_t>(i));
        if (event.text)
            Insert(field, event.units);
        else
            HandleKey(field, event.key);
    }
}

void Sync(Field& field)
{
    const std::u16string stored = StoredText(field);
    if (stored == field.m_text) return;
    field.m_text = stored;
    field.m_caret = std::min(field.m_caret, field.m_text.size());
    if (!field.m_focused) field.m_caret = field.m_text.size();
}

void Draw(Field& field)
{
    if (!field.m_visible) {
        if (g_focused == &field) ForgetFocus();
        return;
    }
    Sync(field);
    const own::Palette& palette = own::GetPackLook().palette;
    const int x0 = field.m_x0, y0 = field.m_y0, x1 = field.m_x1, y1 = field.m_y1;
    if (x1 - x0 < 4 || y1 - y0 < 4) return;
    const uint32_t border = field.m_focused ? palette.sea : palette.seaDark;
    // White reads as an input box on the blue dialog panels, where the cream of the own screens stood out as a foreign style.
    own::Fill(x0, y0, x1, y1, palette.white);
    own::Frame(x0, y0, x1, y1, border);
    // A second, light blue line under the frame gives the box its sunken look.
    own::Fill(x0 + 1, y1 - 2, x1 - 1, y1 - 1, kSunkenLine);

    const int width = x1 - x0 - 8;
    const size_t start = VisibleStart(field, width);
    const int textX = x0 + 4;
    const int textY = (y0 + y1) / 2 - own::InkCentre(field.m_font);
    if (start < field.m_text.size()) {
        const std::u16string shown = field.m_text.substr(start);
        own::Text(field.m_font, textX, textY, width, shown.c_str(), field.m_color);
    }
    if (field.m_focused && field.m_caretTimer < 0.5f) {
        const std::u16string before = field.m_text.substr(start, field.m_caret - start);
        const int caretX = textX + own::TextWidth(field.m_font, before.c_str());
        own::Fill(caretX, y0 + 4, caretX + 1, y1 - 4, palette.ink);
    }
}

} // namespace

bool ParseBinding(std::string_view key, std::string_view& mod, std::string_view& name)
{
    gui_variable::ModBinding binding;
    if (key.size() > mod_names::kMaxGuiBindingKey || !gui_variable::ParseModBinding(key, binding) ||
            binding.kind != gui_variable::ModBindingKind::PresentationValue || binding.name.size() > mod_names::kMaxGuiValueName)
        return false;
    mod = binding.mod;
    name = binding.name;
    return true;
}

bool ParseKeyName(std::string_view name, Key& key)
{
    if (ascii::EqualsNoCase(name, "Backspace"))
        key = Key::Backspace;
    else if (ascii::EqualsNoCase(name, "Delete"))
        key = Key::Delete;
    else if (ascii::EqualsNoCase(name, "Left"))
        key = Key::Left;
    else if (ascii::EqualsNoCase(name, "Right"))
        key = Key::Right;
    else if (ascii::EqualsNoCase(name, "Home"))
        key = Key::Home;
    else if (ascii::EqualsNoCase(name, "End"))
        key = Key::End;
    else if (ascii::EqualsNoCase(name, "Return") || ascii::EqualsNoCase(name, "Enter"))
        key = Key::Enter;
    else if (ascii::EqualsNoCase(name, "Escape") || ascii::EqualsNoCase(name, "Esc"))
        key = Key::Escape;
    else
        return false;
    return true;
}

void PushText(std::string_view utf8)
{
    if (!g_focused) return;
    std::u16string units = code_page::Utf8ToUtf16(utf8);
    units.erase(std::remove_if(units.begin(), units.end(), [](char16_t unit) { return unit < 0x20 || unit == 0x7f; }), units.end());
    if (units.empty()) return;
    g_pending.push_back(PendingEvent{true, std::move(units), Key::Backspace});
}

void PushKey(Key key)
{
    if (!g_focused) return;
    g_pending.push_back(PendingEvent{false, {}, key});
}

bool IsEditing()
{
    return g_focused != nullptr;
}

void Blur()
{
    if (g_focused)
        ForgetFocus();
    else
        g_pending.clear();
}

} // namespace obl::gui::text_field

namespace obl::ui {

GuiTextField::GuiTextField(int x0, int y0, int x1, int y1, const char* key, int font, uint32_t color) : GuiLeaf(x0, y0, x1, y1)
{
    m_font = font;
    m_color = color;
    if (key) {
        const size_t length = std::min(std::strlen(key), sizeof(m_key) - 1);
        std::memcpy(m_key, key, length);
        m_key[length] = '\0';
    }
    m_type = static_cast<int32_t>(GuiType::TextField);
}

GuiTextField::~GuiTextField()
{
    if (this == gui::text_field::g_focused) gui::text_field::ForgetFocus();
}

void GuiTextField::Update(float dt)
{
    if (this == gui::text_field::g_focused) {
        m_caretTimer += dt;
        if (m_caretTimer >= 1.0f) m_caretTimer = 0.0f;
    }
    gui::text_field::Sync(*this);
    gui::text_field::TakePending(*this);
}

void GuiTextField::DrawOverlay()
{
    gui::text_field::Draw(*this);
}

void GuiTextField::SetVisible(uint32_t visible)
{
    if (!visible && this == gui::text_field::g_focused) gui::text_field::ForgetFocus();
    VisibleInvalidate(visible);
}

bool GuiTextField::HitTest(int x, int y)
{
    return HitTestBase(x, y);
}

bool GuiTextField::MouseLeft(int x, int y, int state)
{
    if (state == 3 || !m_visible || !HitTestBase(x, y)) return false;
    if (state == 1) {
        gui::text_field::Sync(*this);
        const int textX = m_x0 + 4;
        const int width = m_x1 - m_x0 - 8;
        const size_t start = gui::text_field::VisibleStart(*this, width);
        size_t caret = m_text.size();
        std::u16string prefix;
        for (size_t i = start; i < m_text.size();) {
            prefix.assign(m_text, start, i - start);
            if (x < textX + gui::own_widgets::TextWidth(m_font, prefix.c_str())) {
                caret = i;
                break;
            }
            i = gui::text_field::NextUnit(m_text, i);
        }
        gui::text_field::Focus(*this, caret);
    }
    return true;
}

} // namespace obl::ui

namespace obl::gui {

ui::GuiTextField* GuiTextFieldConstruct(ui::GuiTextField* field, int x0, int y0, int x1, int y1, const char* key, int font, uint32_t color)
{
    text_field::g_counter.Count();
    return new (static_cast<void*>(field)) ui::GuiTextField(x0, y0, x1, y1, key, font, color);
}

} // namespace obl::gui
