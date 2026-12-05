#include "game/ui/gui_patch_runtime.h"

#include "core/log.h"
#include "game/ui/gui_containers_types.h"
#include "game/ui/gui_controls_types.h"
#include "game/ui/gui_manager_types.h"
#include "game/ui/gui_types.h"
#include "game/ui/renderer_types.h"

#include <cstring>
#include <optional>
#include <unordered_map>
#include <utility>

namespace obl::gui_patch_runtime {
namespace {

ModActionHandler g_modActionHandler;
std::string g_lastModAction;
uint32_t g_modActionCount = 0;

struct BoundControl {
    ui::GuiWidget* widget = nullptr;
    std::string containerName;
};

std::unordered_map<std::string, BoundControl> g_controlsById;
std::unordered_map<const ui::GuiWidget*, std::string> g_controlNames;

// What scripts did to MainItem's controls since the last full load: ReloadBar builds those widgets anew.
struct BarControlState {
    std::optional<bool> visible;
    std::optional<std::pair<int, int>> position;
};

std::unordered_map<std::string, BarControlState> g_barStates;

bool OnBar(const BoundControl& control)
{
    return control.containerName == "MainItem" || control.containerName == "MainItem640";
}

ui::GuiWidget* ChildAt(ui::GuiContainerChildNode* sentinel, size_t index)
{
    if (!sentinel) return nullptr;
    size_t i = 0;
    for (auto* node = sentinel->m_next; node != sentinel; node = node->m_next, ++i) {
        if (i == index) return node->m_widget;
    }
    return nullptr;
}

ui::GuiWidget* ChildAt(ui::GuiWidget& widget, size_t index)
{
    using ui::GuiType;
    switch (static_cast<GuiType>(widget.m_type)) {
    case GuiType::TabWindow: {
        auto* node = static_cast<ui::GuiTabWindowData&>(widget).m_tabs;
        for (size_t i = 0; node && i < index; ++i) node = node->m_next;
        return node ? node->m_widget : nullptr;
    }
    case GuiType::Tab: return ChildAt(static_cast<ui::GuiTabData&>(widget).m_children, index);
    case GuiType::RadioGroup: return ChildAt(static_cast<ui::GuiRadioGroupData&>(widget).m_children, index);
    default: return nullptr;
    }
}

ui::GuiDialogData* FindDialogDef(ui::GuiManager* manager, std::string_view name)
{
    if (!manager) return nullptr;
    for (auto* def = manager->m_definitions; def; def = def->m_next) {
        if (def->m_dialog && def->m_dialog->m_name && name == def->m_dialog->m_name) return def->m_dialog;
    }
    return nullptr;
}

} // namespace

void SetModActionHandler(ModActionHandler handler)
{
    g_modActionHandler = std::move(handler);
}

void DispatchModAction(std::string_view action)
{
    g_lastModAction.assign(action);
    ++g_modActionCount;
    OBL_LOG("gui mod action: %s", g_lastModAction.c_str());
    if (!g_modActionHandler || !gui_patch::IsModAction(action)) return;
    const std::string_view rest = action.substr(4);
    const size_t dot = rest.find('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 1 >= rest.size()) return;
    g_modActionHandler(rest.substr(0, dot), rest.substr(dot + 1));
}

const std::string& LastModAction()
{
    return g_lastModAction;
}

uint32_t ModActionCount()
{
    return g_modActionCount;
}

void ResetModActionStats()
{
    g_lastModAction.clear();
    g_modActionCount = 0;
}

void ClearBindings()
{
    g_controlsById.clear();
    g_controlNames.clear();
    g_barStates.clear();
}

void EraseWidgetNames(ui::GuiWidget& widget)
{
    g_controlNames.erase(&widget);
    using ui::GuiType;
    switch (static_cast<GuiType>(widget.m_type)) {
    case GuiType::MainItem:
        if (auto* head = static_cast<ui::GuiMainItemData&>(widget).m_children)
            for (auto* node = head->m_next; node != head; node = node->m_next)
                if (node->m_widget) EraseWidgetNames(*node->m_widget);
        break;
    case GuiType::TabWindow:
        for (auto* node = static_cast<ui::GuiTabWindowData&>(widget).m_tabs; node; node = node->m_next)
            if (node->m_widget) EraseWidgetNames(*node->m_widget);
        break;
    case GuiType::Tab:
        if (auto* head = static_cast<ui::GuiTabData&>(widget).m_children)
            for (auto* node = head->m_next; node != head; node = node->m_next)
                if (node->m_widget) EraseWidgetNames(*node->m_widget);
        break;
    case GuiType::RadioGroup:
        if (auto* head = static_cast<ui::GuiRadioGroupData&>(widget).m_children)
            for (auto* node = head->m_next; node != head; node = node->m_next)
                if (node->m_widget) EraseWidgetNames(*node->m_widget);
        break;
    default: break;
    }
}

void BindEntries(ui::GuiManager* manager, std::span<const gui_patch::ControlBinding> bindings, bool mainItemOnly)
{
    if (!manager || bindings.empty()) return;
    for (const auto& b : bindings) {
        ui::GuiWidget* widget = nullptr;
        const bool hud = b.containerName == "MainItem" || b.containerName == "MainItem640";
        if (mainItemOnly && !hud) continue;
        if (hud) {
            if (manager->m_mainItem) {
                auto* mainItem = static_cast<ui::GuiMainItemData*>(manager->m_mainItem);
                widget = ChildAt(mainItem->m_children, b.childIndex);
            }
        } else if (auto* dialog = FindDialogDef(manager, b.containerName)) {
            widget = ChildAt(dialog->m_children, b.childIndex);
        }
        for (const size_t index : b.descendants) {
            if (!widget) break;
            widget = ChildAt(*widget, index);
        }
        if (!widget) continue;
        // Only one HUD layout was instantiated by the parser.
        if (!hud || (manager->m_renderer && (manager->m_renderer->m_width == 640) == (b.containerName == "MainItem640")))
            g_controlNames.try_emplace(widget, b.id);
        if (b.inspectionOnly) continue;
        widget->m_modAdded = b.fromMod ? 1 : 0;
        g_controlsById.emplace(b.id, BoundControl{widget, b.containerName});
    }
}

void ClearMainItemBindings(ui::GuiManager* manager)
{
    for (auto it = g_controlsById.begin(); it != g_controlsById.end();) {
        if (OnBar(it->second))
            it = g_controlsById.erase(it);
        else
            ++it;
    }
    if (manager && manager->m_mainItem) EraseWidgetNames(*manager->m_mainItem);
}

void BindMainItem(ui::GuiManager* manager, std::span<const gui_patch::ControlBinding> bindings)
{
    BindEntries(manager, bindings, true);
    for (const auto& [id, state] : g_barStates) {
        if (state.position) MoveControl(manager, id, state.position->first, state.position->second);
        if (state.visible) SetControlVisible(manager, id, *state.visible);
    }
}

void BindLayout(ui::GuiManager* manager, std::span<const gui_patch::ControlBinding> bindings)
{
    ClearBindings();
    BindEntries(manager, bindings, false);
}

std::string_view ControlName(const ui::GuiWidget& widget)
{
    const auto it = g_controlNames.find(&widget);
    return it == g_controlNames.end() ? std::string_view{} : std::string_view(it->second);
}

ui::GuiWidget* FindControl(std::string_view id)
{
    const auto it = g_controlsById.find(std::string(id));
    return it == g_controlsById.end() ? nullptr : it->second.widget;
}

bool SetControlVisible(ui::GuiManager* manager, std::string_view id, bool visible)
{
    const auto it = g_controlsById.find(std::string(id));
    if (it == g_controlsById.end() || !it->second.widget) return false;
    ui::GuiWidget* widget = it->second.widget;
    widget->m_modHidden = visible ? 0 : 1;
    widget->SetVisible(visible ? 1 : 0);
    if (OnBar(it->second)) g_barStates[it->first].visible = visible;
    if (manager) {
        if (OnBar(it->second)) {
            if (manager->m_mainItem) manager->m_mainItem->Invalidate();
        } else {
            manager->InvalidateDialog(it->second.containerName.c_str(), 1);
        }
    }
    return true;
}

bool MoveControl(ui::GuiManager* manager, std::string_view id, int x, int y)
{
    const auto it = g_controlsById.find(std::string(id));
    if (it == g_controlsById.end() || !it->second.widget) return false;
    ui::GuiWidget* widget = it->second.widget;
    const int dx = x - widget->m_x0;
    const int dy = y - widget->m_y0;
    widget->Translate(dx, dy);
    widget->m_baseX0 += dx;
    widget->m_baseX1 += dx;
    widget->m_baseY0 += dy;
    widget->m_baseY1 += dy;
    widget->Invalidate();
    if (OnBar(it->second)) g_barStates[it->first].position = std::pair{x, y};
    if (manager) {
        if (OnBar(it->second)) {
            if (manager->m_mainItem) manager->m_mainItem->Invalidate();
        } else {
            manager->InvalidateDialog(it->second.containerName.c_str(), 1);
        }
    }
    return true;
}

bool ShowDialog(ui::GuiManager* manager, std::string_view name, bool modal)
{
    if (!manager) return false;
    const std::string s(name);
    return manager->ShowDialog(s.c_str(), nullptr, modal);
}

bool HideDialog(ui::GuiManager* manager, std::string_view name)
{
    if (!manager) return false;
    const std::string s(name);
    return manager->CloseDialog(s.c_str());
}

bool MoveDialog(ui::GuiManager* manager, std::string_view name, int x, int y)
{
    if (!manager) return false;
    auto* dialog = FindDialogDef(manager, name);
    if (!dialog) return false;
    const int dx = x - dialog->m_x0;
    const int dy = y - dialog->m_y0;
    dialog->Translate(dx, dy);
    dialog->m_baseX0 += dx;
    dialog->m_baseX1 += dx;
    dialog->m_baseY0 += dy;
    dialog->m_baseY1 += dy;
    const std::string s(name);
    manager->InvalidateDialog(s.c_str(), 1);
    return true;
}

} // namespace obl::gui_patch_runtime
