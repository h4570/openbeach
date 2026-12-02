#include "game/ui/world_options_screen.h"

#include "core/log.h"
#include "core/settings_schema.h"
#include "formats/mod_pack.h"
#include "game/game/game.h"
#include "game/game/game_accessors.h"
#include "game/game/game_api.h"
#include "game/game/rng.h"
#include "game/ui/gui_actions.h"
#include "game/ui/gui_manager_types.h"
#include "game/ui/gui_types.h"
#include "game/ui/own_layer.h"
#include "game/ui/own_widgets.h"
#include "game/ui/text_table.h"

#include <SDL3/SDL_scancode.h>

#include <algorithm>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace obl::gui::world_options_screen {

namespace {

namespace own = own_widgets;

constexpr int kHeaderH = 48, kFooterH = 52, kTopY = 56, kContentBottom = 540;
constexpr int kListX0 = 120, kListX1 = 680, kRowH = 40, kRowPitch = 44, kValueW = 220, kArrowW = 32;
constexpr size_t kPageRows = 10;

Origin g_origin = Origin::ScenarioScreen;

// One line of the list: a mod's title above its options, or one option.
struct Row {
    const mod_pack::ActiveMod* mod = nullptr;
    const settings_schema::Field* option = nullptr; // null on a title line
};

std::vector<Row> Rows(const mod_pack::OptionValues& values)
{
    std::vector<Row> rows;
    for (const mod_pack::ActiveMod& mod : mod_pack::Active()) {
        if (!values.contains(mod.manifest.id)) continue;
        rows.push_back({&mod, nullptr});
        for (const settings_schema::Field& option : mod.manifest.worldOptions) rows.push_back({&mod, &option});
    }
    return rows;
}

// The spelling settings_schema uses for a script value.
std::string ValueText(const settings_schema::Field& option, int32_t value)
{
    if (option.kind == settings_schema::Kind::Choice) return option.options.at(static_cast<size_t>(value)).value;
    return std::to_string(value);
}

void Step(const std::string& mod, const settings_schema::Field& option, int delta)
{
    const int32_t value = mod_pack::StartWorldOptions().at(mod).at(option.id);
    const std::string next = settings_schema::Step(option, ValueText(option, value), delta);
    std::string error;
    if (!mod_pack::ChooseWorldOption(mod, option.id, next, error)) OBL_LOG("world options: %s", error.c_str());
}

void Show(const char* dialog)
{
    if (ui::GuiManager* gui = game::GetGuiManager()) {
        gui->CloseAllDialogs();
        gui->ShowDialog(dialog, nullptr, false);
    }
}

const char* OriginDialog()
{
    return g_origin == Origin::ExtraScenarios ? own_layer::kExtraScenariosDialog : "ScenarioScreen";
}

// What the origin's Play does without the picker (gui_actions.h StartNewGame, extra_scenarios_screen.cpp).
void Start()
{
    game::Game* g = game::GetGame();
    if (!g) return;
    if (g_origin == Origin::ExtraScenarios) {
        Show("LoadingScreen1");
        g->m_nextState = g->m_states[static_cast<size_t>(game::GameStateId::WorldTest)].get();
    } else {
        Show(game::Rand() % 2 == 0 ? "LoadingScreen2" : "LoadingScreen1");
        game::game_api::SetNextState(gui_actions::StateStartGame);
    }
}

struct Target {
    std::string name;
    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    std::function<void()> onClick;
};

struct GuiWorldOptionsPanel;
GuiWorldOptionsPanel* g_openPanel = nullptr;

struct GuiWorldOptionsPanel final : ui::GuiLeaf<ui::GuiWidget> {
    GuiWorldOptionsPanel(int x0, int y0, int x1, int y1) : GuiLeaf(x0, y0, x1, y1) { m_type = kWorldOptionsPanelType; }

    ~GuiWorldOptionsPanel() override
    {
        if (g_openPanel == this) g_openPanel = nullptr;
    }

    const char* ClassName() const override { return "GuiWorldOptionsPanel"; }

    void SetVisible(uint32_t visible) override
    {
        VisibleInvalidate(visible);
        if (visible) {
            g_openPanel = this;
            m_page = 0;
            MarkDirty();
        } else if (g_openPanel == this) {
            g_openPanel = nullptr;
        }
    }

    // Leaving the screen waits for Update, outside the dialog's walk over its children.
    void Update(float) override
    {
        if (m_pendingBack) {
            m_pendingBack = false;
            Show(OriginDialog());
        } else if (m_pendingPlay) {
            m_pendingPlay = false;
            Start();
        }
    }

    bool MouseLeft(int x, int y, int state) override
    {
        if (!m_visible || state != 1 || !HitTestBase(x, y)) return false;
        for (const Target& target : m_targets) {
            if (x >= target.x0 && x < target.x1 && y >= target.y0 && y < target.y1) {
                const auto action = target.onClick; // a copy: the action may lay the screen out again
                if (action) action();
                break;
            }
        }
        return true;
    }

    void Draw() override
    {
        if (!m_visible || !m_dirty) return;
        m_drawing = true;
        Layout();
        m_drawing = false;
        m_dirty = 0;
    }

    void MarkDirty()
    {
        m_dirty = 1;
        if (ui::GuiManager* gui = game::GetGuiManager()) gui->InvalidateDialog(own_layer::kWorldOptionsDialog, 0);
    }

    // A button without an action is drawn greyed out.
    void Button(std::string name, int x0, int y0, int x1, int y1, const Char16* label, bool primary, std::function<void()> onClick)
    {
        const bool enabled = static_cast<bool>(onClick);
        if (m_drawing) {
            const uint32_t fill = !enabled ? m_pal.sand : (primary ? m_pal.sea : m_pal.foam);
            const uint32_t border = !enabled ? m_pal.border : (primary ? m_pal.seaDark : m_pal.border);
            const uint32_t text = !enabled ? m_pal.grey : (primary ? m_pal.white : m_pal.ink);
            own::Box(x0, y0, x1, y1, m_round, fill, border);
            own::Text(2, x0 + 4, y0 + (y1 - y0) / 2 - own::InkCentre(2), x1 - x0 - 8, label, text, 2);
        }
        m_targets.push_back({std::move(name), x0, y0, x1, y1, std::move(onClick)});
    }

    void OptionRow(const Row& row, int32_t value, int x0, int x1, int y)
    {
        const settings_schema::Field& option = *row.option;
        const int valueX0 = x1 - kValueW;
        if (m_drawing) {
            const int textY = y + kRowH / 2 - own::InkCentre(1);
            const std::u16string label = own::Utf8ToEngine(option.label);
            const int labelW = valueX0 - x0 - 8;
            if (option.hint.empty()) {
                own::Text(1, x0, textY, labelW, label.c_str(), m_pal.ink, 0);
            } else {
                const std::u16string hint = own::Utf8ToEngine(option.hint);
                own::Text(1, x0, y + 3, labelW, label.c_str(), m_pal.ink, 0);
                own::Text(0, x0, y + 5 + own::LineHeight(1), labelW, hint.c_str(), m_pal.grey, 0);
            }
            const std::u16string shown = option.kind == settings_schema::Kind::Toggle
                    ? std::u16string(ui::text_table::Lookup(value ? "OBL_MODS_ON" : "OBL_MODS_OFF"))
                    : own::Utf8ToEngine(settings_schema::Display(option, ValueText(option, value)));
            own::Text(1, valueX0 + kArrowW, textY, kValueW - 2 * kArrowW, shown.c_str(), m_pal.ink, 2);
        }
        const std::string mod = row.mod->manifest.id;
        const auto step = [this, mod, field = row.option](int delta) {
            Step(mod, *field, delta);
            MarkDirty();
        };
        const std::string name = mod + "." + option.id;
        Button(name + ".prev", valueX0, y + 6, valueX0 + kArrowW, y + kRowH - 6, u"<", false, [step] { step(-1); });
        Button(name + ".next", x1 - kArrowW, y + 6, x1, y + kRowH - 6, u">", false, [step] { step(1); });
    }

    void Layout()
    {
        m_targets.clear();
        const own::PackLook& look = own::GetPackLook();
        m_pal = look.palette;
        m_round = look.available ? 8 : 0;
        const int ox = m_x0, oy = m_y0, w = m_x1 - m_x0, h = m_y1 - m_y0;

        if (m_drawing) {
            own::Fill(ox, oy, ox + w, oy + h, m_pal.sand);
            own::Fill(ox, oy, ox + w, oy + kHeaderH, m_pal.sea);
            own::Fill(ox, oy + kHeaderH, ox + w, oy + kHeaderH + 1, m_pal.seaDark);
            own::Text(2, ox + 16, oy + kHeaderH / 2 - own::InkCentre(2), w - 32, ui::text_table::Lookup("OBL_WORLD_OPTIONS_TITLE"),
                    m_pal.white, 0);
            own::Box(ox + kListX0, oy + kTopY, ox + kListX1, oy + kContentBottom, m_round, m_pal.foam, m_pal.border);
        }

        const mod_pack::OptionValues values = mod_pack::StartWorldOptions();
        const std::vector<Row> rows = Rows(values);
        const size_t pages = std::max<size_t>(1, (rows.size() + kPageRows - 1) / kPageRows);
        m_page = std::min(m_page, pages - 1);
        const int x0 = ox + kListX0 + 12, x1 = ox + kListX1 - 12;
        int y = oy + kTopY + 8;
        for (size_t i = m_page * kPageRows; i < std::min(rows.size(), (m_page + 1) * kPageRows); ++i, y += kRowPitch) {
            const Row& row = rows[i];
            if (row.option) {
                OptionRow(row, values.at(row.mod->manifest.id).at(row.option->id), x0, x1, y);
            } else if (m_drawing) {
                const std::u16string title = own::Utf8ToEngine(row.mod->manifest.title);
                own::Text(2, x0, y + kRowH / 2 - own::InkCentre(2), x1 - x0, title.c_str(), m_pal.seaDark, 0);
                own::Fill(x0, y + kRowH - 2, x1, y + kRowH - 1, m_pal.border);
            }
        }

        const int footY0 = oy + h - kFooterH + 6, footY1 = oy + h - 8;
        if (pages > 1) {
            std::function<void()> prev, next;
            if (m_page > 0)
                prev = [this] {
                    --m_page;
                    MarkDirty();
                };
            if (m_page + 1 < pages)
                next = [this] {
                    ++m_page;
                    MarkDirty();
                };
            Button("page.prev", ox + w / 2 - 88, footY0, ox + w / 2 - 8, footY1, u"<<", false, std::move(prev));
            Button("page.next", ox + w / 2 + 8, footY0, ox + w / 2 + 88, footY1, u">>", false, std::move(next));
        }
        Button("back", ox + 12, footY0, ox + 172, footY1, ui::text_table::Lookup("OBL_MODS_BACK"), false, [this] { m_pendingBack = true; });
        Button("play", ox + w - 172, footY0, ox + w - 12, footY1, ui::text_table::Lookup("OBL_EXTRA_PLAY"), true,
                [this] { m_pendingPlay = true; });
    }

    own::Palette m_pal;
    int m_round = 0;
    bool m_drawing = false;
    bool m_pendingBack = false;
    bool m_pendingPlay = false;
    size_t m_page = 0;
    std::vector<Target> m_targets;
};

} // namespace

bool HasOptions()
{
    return !mod_pack::StartWorldOptions().empty();
}

bool Open(Origin origin)
{
    if (!HasOptions()) return false;
    g_origin = origin;
    OBL_LOG("world options: picker opened from %s", OriginDialog());
    Show(own_layer::kWorldOptionsDialog);
    return true;
}

ui::GuiWidget* CreatePanel(int x0, int y0, int x1, int y1)
{
    // NOLINTNEXTLINE(cppcoreguidelines-owning-memory): the dialog's widget tree owns its children (gui_widget_virtual.h)
    return new GuiWorldOptionsPanel(x0, y0, x1, y1);
}

bool IsOpen()
{
    return g_openPanel != nullptr;
}

bool HandleKeyDown(int scancode)
{
    if (!g_openPanel) return false;
    if (scancode == SDL_SCANCODE_ESCAPE)
        g_openPanel->m_pendingBack = true;
    else if (scancode == SDL_SCANCODE_RETURN || scancode == SDL_SCANCODE_KP_ENTER)
        g_openPanel->m_pendingPlay = true;
    else
        return false;
    return true;
}

bool FindTarget(std::string_view name, int& x, int& y)
{
    if (!g_openPanel) return false;
    if (g_openPanel->m_targets.empty()) g_openPanel->Layout();
    for (const Target& target : g_openPanel->m_targets) {
        if (target.name == name) {
            x = (target.x0 + target.x1) / 2;
            y = (target.y0 + target.y1) / 2;
            return true;
        }
    }
    return false;
}

} // namespace obl::gui::world_options_screen
