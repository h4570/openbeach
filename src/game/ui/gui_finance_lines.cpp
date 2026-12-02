#include "game/ui/gui_containers_types.h"

#include "core/ascii_case.h"
#include "game/game/game_accessors.h"
#include "game/game/host_text.h"
#include "game/ui/gui_canvas_live.h"
#include "game/ui/gui_containers.h"
#include "game/ui/text_renderer.h"
#include "game/ui/text_table.h"
#include "game/world/world_script_effects.h"
#include "game/world/world_script_host.h"
#include "game/world/world_state.h"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <map>
#include <string>

namespace obl::ui {
namespace {

constexpr int kMaxRows = 2;
constexpr int kPagerWidth = 56;

struct FinancePage {
    const GuiVariable* amount = nullptr;
    const GuiText* label = nullptr;
    std::map<std::string, int64_t> lines;
    int rows = 0;

    int Height() const { return amount->m_y1 - amount->m_y0; }
    int PageCount() const { return (static_cast<int>(lines.size()) + rows - 1) / rows; }
    int PagerLeft() const { return amount->m_x0 - kPagerWidth; }
};

FinancePage GetFinancePage(const GuiDialog& dialog)
{
    FinancePage page;
    if (!dialog.m_name || !ascii::EqualsNoCase(dialog.m_name, "MoneyPanel")) return page;
    const auto* world = game::GetWorld();
    if (!world || !world->m_worldScriptHost || !world->m_worldScriptHost->ModWorldScriptCount()) return page;

    const GuiTabData* tab = nullptr;
    gui_containers::ForEachChild(dialog.m_children, [&](const GuiWidget& widget) {
        if (widget.m_type == static_cast<int>(GuiType::TabWindow) && !widget.m_modHidden)
            tab = static_cast<const GuiTabData*>(static_cast<const GuiTabWindowData&>(widget).m_current);
    });
    if (!tab || !tab->m_visible) return page;

    std::string prefix;
    gui_containers::ForEachChild(tab->m_children, [&](const GuiWidget& widget) {
        if (widget.m_type != static_cast<int>(GuiType::Variable) || widget.m_modHidden) return;
        const auto& amount = static_cast<const GuiVariable&>(widget);
        if (ascii::EqualsNoCase(amount.m_key, "WORLD_INCOME_AVG_$"))
            prefix = world_script_effects::kFinanceIncomePrefix;
        else if (ascii::EqualsNoCase(amount.m_key, "WORLD_COST_AVG_$"))
            prefix = world_script_effects::kFinanceCostPrefix;
        else
            return;
        page.amount = &amount;
    });
    if (!page.amount || page.Height() <= 0) return page;

    // Continue the active tab's own columns below its last row, inside the panel.
    gui_containers::ForEachChild(tab->m_children, [&](const GuiWidget& widget) {
        if (widget.m_type == static_cast<int>(GuiType::Text) && !widget.m_modHidden && widget.m_y0 == page.amount->m_y0 &&
                widget.m_x1 <= page.amount->m_x0)
            page.label = static_cast<const GuiText*>(&widget);
    });
    page.rows = std::min(kMaxRows, (dialog.m_y1 - page.amount->m_y1) / page.Height());
    if (!page.label || page.rows <= 0) return page;

    const auto& host = *world->m_worldScriptHost;
    for (size_t i = 0; i < host.ModWorldScriptCount(); ++i) {
        const auto& vars = host.ModWorldScriptAt(i).namedVars;
        const auto day = vars.find(world_script_effects::kFinanceDayVar);
        if (day == vars.end() || day->second != world->m_gameDay) continue;
        for (auto line = vars.lower_bound(prefix); line != vars.end() && line->first.starts_with(prefix); ++line) {
            std::string key = line->first.substr(prefix.size());
            for (char& ch : key) ch = ascii::Lower(ch);
            page.lines[key] += line->second;
        }
    }
    return page;
}

// The alignment the tab's own label column uses (bit 0 centre, bit 1 left, bit 2 right), so mod lines line up with it.
int LabelAlign(const GuiText& label)
{
    if (label.m_alignFlags & 1) return 1;
    if (label.m_alignFlags & 4) return 2;
    return 0;
}

void DrawCell(TextRenderer* renderer, uint32_t color, int x, int y, int width, int height, const Char16* text, int align = 0)
{
    font_text::SetAlign(renderer, align);
    font_text::SetOutlined(renderer, 0);
    font_text::SetColor(renderer, color);
    font_text::SetRect(renderer, x, y, width, height);
    font_text::DrawLine(renderer, 0, 0, text);
}

} // namespace

void GuiDialog::DrawFinanceLines()
{
    const FinancePage page = GetFinancePage(*this);
    if (page.lines.empty()) return;

    auto* labelRenderer = gui::TextRendererSlot(page.label->m_font);
    auto* amountRenderer = gui::TextRendererSlot(page.amount->m_font);
    if (!labelRenderer || !amountRenderer) return;
    const TextRenderer previousLabel = *labelRenderer;
    const TextRenderer previousAmount = *amountRenderer;
    m_financePage = std::min(m_financePage, page.PageCount() - 1);
    const int labelX = page.label->m_x0;
    const int labelAlign = LabelAlign(*page.label);
    const int height = page.Height();
    const int top = page.amount->m_y1;
    const bool paged = page.PageCount() > 1;
    auto line = std::next(page.lines.begin(), m_financePage * page.rows);
    for (int row = 0; row < page.rows && line != page.lines.end(); ++row, ++line) {
        const auto& [key, cents] = *line;
        const int y = top + row * height;
        const int labelRight = paged && row == 0 ? std::min(page.label->m_x1, page.PagerLeft() - 4) : page.label->m_x1;
        const int labelWidth = labelRight - labelX;
        const Char16* label = text_table::Lookup(key.c_str());
        Text16 fitted(label);
        if (fitted.empty()) fitted.assign(key.begin(), key.end());
        fitted.resize(fitted.size() + 4, u'\0');
        font_text::TruncateWithEllipsis(labelRenderer, fitted.data(), labelWidth);
        DrawCell(labelRenderer, page.label->m_color, labelX, y, labelWidth, height, fitted.c_str(), labelAlign);

        Char16 money[32];
        host_text::Print(money, cents % 100 ? u"$%.2f" : u"$%.0f", static_cast<double>(cents) / 100.0);
        DrawCell(amountRenderer, page.amount->m_color, page.amount->m_x0, y, page.amount->m_x1 - page.amount->m_x0, height, money);
    }
    if (paged) {
        Char16 pager[32];
        host_text::Print(pager, u"%d/%d >", m_financePage + 1, page.PageCount());
        DrawCell(amountRenderer, page.amount->m_color, page.PagerLeft(), top, kPagerWidth - 8, height, pager, 1);
    }
    *labelRenderer = previousLabel;
    *amountRenderer = previousAmount;
}

bool GuiDialog::TurnFinancePage(int x, int y)
{
    const FinancePage page = GetFinancePage(*this);
    if (page.lines.empty() || page.PageCount() < 2) return false;
    if (x < page.PagerLeft() || x >= page.amount->m_x0 || y < page.amount->m_y1 || y >= page.amount->m_y1 + page.Height()) return false;
    m_financePage = (m_financePage + 1) % page.PageCount();
    return true;
}

} // namespace obl::ui
