#include "game/ui/gui_patch_internal.h"

#include "core/ascii_case.h"
#include "core/mod_names.h"
#include "game/ui/gui_variable.h"

#include <algorithm>

namespace obl::gui_patch::detail {
namespace {

bool IsNoneToken(std::string_view token)
{
    return token.empty() || ascii::EqualsNoCase(token, "None");
}

std::string DeriveControlKey(const ControlNode& ctrl)
{
    if (ctrl.kind == "Button") {
        // Button(rect, graphic, text, left, right [, tooltip])
        if (ctrl.tailArgs.size() >= 3 && !IsNoneToken(ctrl.tailArgs[2])) return ctrl.tailArgs[2];
        if (ctrl.tailArgs.size() >= 4 && !IsNoneToken(ctrl.tailArgs[3])) return ctrl.tailArgs[3];
        if (ctrl.tailArgs.size() >= 2 && !IsNoneToken(ctrl.tailArgs[1])) return ctrl.tailArgs[1];
        if (ctrl.tailArgs.size() >= 1 && !IsNoneToken(ctrl.tailArgs[0])) return ctrl.tailArgs[0];
        return "unnamed";
    }
    if (ctrl.kind == "CheckBox") {
        // CheckBox(rect, graphic, variable [, tooltip])
        return ctrl.tailArgs.size() >= 2 ? ctrl.tailArgs[1] : "unnamed";
    }
    if (ctrl.kind == "Slider" || ctrl.kind == "ComboBox" || ctrl.kind == "Text" || ctrl.kind == "Variable" ||
            ctrl.kind == "VariableImage" || ctrl.kind == "TextField" || ctrl.kind == "Image" || ctrl.kind == "TGA" ||
            ctrl.kind == kListBox || ctrl.kind == kRadioGroup || ctrl.kind == kTable) {
        return !ctrl.tailArgs.empty() ? ctrl.tailArgs[0] : "unnamed";
    }
    if (ctrl.kind == "Icon") {
        // Icon(rect, name, frame)
        if (ctrl.tailArgs.size() >= 2) return ctrl.tailArgs[0] + "." + ctrl.tailArgs[1];
        return !ctrl.tailArgs.empty() ? ctrl.tailArgs[0] : "unnamed";
    }
    if (ctrl.kind == "Bar") {
        // Bar(rect, min, max, key, flags)
        return ctrl.tailArgs.size() >= 3 ? ctrl.tailArgs[2] : "unnamed";
    }
    if (ctrl.kind == "ImageList") {
        // ImageList(rect, sx, sy, list, highlight)
        return ctrl.tailArgs.size() >= 3 ? ctrl.tailArgs[2] : "unnamed";
    }
    if (ctrl.kind == "NumberAdjust") {
        // NumberAdjust(rect, mode, font, key, flag [, tooltip])
        return ctrl.tailArgs.size() >= 3 ? ctrl.tailArgs[2] : "unnamed";
    }
    if (ctrl.kind == "RadioButton") {
        // RadioButton(rect, graphic, font, value, text [, tooltip])
        return ctrl.tailArgs.size() >= 3 ? ctrl.tailArgs[2] : "unnamed";
    }
    if (ctrl.kind == "OwnButton") {
        // OwnButton(rect, text, dialog): the dialog it opens, else its text
        if (ctrl.tailArgs.size() >= 2 && !IsNoneToken(ctrl.tailArgs[1])) return ctrl.tailArgs[1];
        return !ctrl.tailArgs.empty() ? ctrl.tailArgs[0] : "unnamed";
    }
    if (ctrl.kind == "TAB") return ctrl.childHeaderName;
    if (ctrl.kind == "COL") {
        // <COLn (font, color, name, ...)>
        return ctrl.tailArgs.size() >= 3 ? ctrl.tailArgs[2] : ctrl.childHeaderName;
    }
    if (ctrl.kind == "DefineUse") return ctrl.rawText;
    return ctrl.kind;
}

} // namespace

bool AssignIdsRecursive(const std::string& scope, std::vector<ControlNode>& nodes, ControlIds& seen, std::vector<std::string>& outIds,
        std::string& error, std::unordered_set<std::string>* ambiguousIds)
{
    for (auto& ctrl : nodes) {
        if (ctrl.kind == "DefineUse") continue;
        if (!ctrl.explicitId.empty()) {
            ctrl.id = ctrl.explicitId;
        } else {
            const std::string key = DeriveControlKey(ctrl);
            if (ctrl.kind == "TAB")
                ctrl.id = scope + "." + key;
            else
                ctrl.id = scope + "." + ctrl.kind + "." + key;
        }
        const bool explicitId = !ctrl.explicitId.empty();
        const auto [previous, inserted] = seen.emplace(ctrl.id, explicitId);
        if (!inserted) {
            if (!ambiguousIds || explicitId || previous->second) {
                error = "duplicate control id \"" + ctrl.id + "\"";
                return false;
            }
            ambiguousIds->insert(ctrl.id);
        }
        outIds.push_back(ctrl.id);
        if (!ctrl.children.empty()) {
            if (!AssignIdsRecursive(ctrl.id, ctrl.children, seen, outIds, error, ambiguousIds)) return false;
        }
    }
    return true;
}

bool AssignDocumentIds(Document& doc, ControlIds& seen, std::vector<std::string>& outIds, std::string& error,
        std::unordered_set<std::string>* ambiguousIds)
{
    seen.clear();
    outIds.clear();
    for (auto& c : doc.containers) {
        const std::string scope = (c.kind == ContainerNode::Kind::Define) ? ("Define." + c.name) : c.name;
        if (!AssignIdsRecursive(scope, c.children, seen, outIds, error, ambiguousIds)) return false;
    }
    return true;
}

namespace {

bool ValidateModBindingControl(
        const ControlNode& ctrl, std::span<const std::string> activeMods, bool requirePresentation, std::string& error)
{
    if (requirePresentation) {
        if (ctrl.tailArgs.empty() || !ctrl.tailArgs[0].starts_with(kModValuePrefix)) {
            error = "TextField: expected a ModValue:<mod>.<name> key";
            return false;
        }
    } else if (ctrl.tailArgs.empty() || !gui_variable::HasModBindingPrefix(ctrl.tailArgs[0])) {
        return true;
    }
    const std::string& key = ctrl.tailArgs[0];
    const char* control = requirePresentation ? "TextField" : "Variable";
    gui_variable::ModBinding binding;
    if (!gui_variable::ParseModBinding(key, binding) ||
            (requirePresentation && binding.kind != gui_variable::ModBindingKind::PresentationValue)) {
        error = std::string(control) + " \"" + key + "\": expected " +
                (requirePresentation ? "ModValue:<mod>.<name>" : "<ModVar|ModValue>:<mod>.<name>") +
                " (lowercase mod id, ASCII letters, digits, _ and - in the variable name)";
        return false;
    }
    if (binding.name.size() > mod_names::kMaxGuiValueName) {
        error = std::string(control) + " \"" + key + "\": the variable name is longer than " + std::to_string(mod_names::kMaxGuiValueName) +
                " bytes";
        return false;
    }
    if (key.size() > mod_names::kMaxGuiBindingKey) {
        error = std::string(control) + " \"" + key + "\": the key is longer than " + std::to_string(mod_names::kMaxGuiBindingKey) +
                " bytes";
        return false;
    }
    if (std::none_of(activeMods.begin(), activeMods.end(), [&](const std::string& mod) { return mod == binding.mod; })) {
        error = std::string(control) + " \"" + key + "\": it " + (requirePresentation ? "edits" : "reads") + " mod \"" +
                std::string(binding.mod) + "\", which is not active";
        return false;
    }
    return true;
}

} // namespace

bool ValidateControlBindingsRecursive(const ControlNode& ctrl, std::span<const std::string> activeMods, std::string& error)
{
    if (ctrl.kind == "Button") {
        for (size_t idx : {size_t(2), size_t(3)}) {
            if (idx < ctrl.tailArgs.size() && IsModAction(ctrl.tailArgs[idx])) {
                std::string modId, event;
                if (!ValidateModAction(ctrl.tailArgs[idx], activeMods, modId, event, error)) return false;
            } else if (idx < ctrl.tailArgs.size() && IsModWorldAction(ctrl.tailArgs[idx])) {
                std::string modId, worldAction;
                int32_t value = 0;
                if (!ValidateModWorldAction(ctrl.tailArgs[idx], activeMods, modId, worldAction, value, error)) return false;
            } else if (idx < ctrl.tailArgs.size() && IsHireStaffAction(ctrl.tailArgs[idx])) {
                std::string staffKey;
                if (!ParseHireStaffAction(ctrl.tailArgs[idx], staffKey, error)) return false;
            }
        }
    }
    if (ctrl.kind == "Variable" && !ValidateModBindingControl(ctrl, activeMods, false, error)) return false;
    if (ctrl.kind == "TextField" && !ValidateModBindingControl(ctrl, activeMods, true, error)) return false;
    for (const auto& child : ctrl.children) {
        if (!ValidateControlBindingsRecursive(child, activeMods, error)) return false;
    }
    return true;
}

} // namespace obl::gui_patch::detail
