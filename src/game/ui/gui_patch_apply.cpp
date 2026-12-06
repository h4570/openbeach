#include "game/ui/gui_patch_internal.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <limits>
#include <optional>

namespace obl::gui_patch::detail {
namespace {

using nlohmann::json;

ControlNode* FindControlByIdRecursive(std::vector<ControlNode>& nodes, std::string_view id)
{
    for (auto& ctrl : nodes) {
        if (ctrl.id == id) return &ctrl;
        if (auto* nested = FindControlByIdRecursive(ctrl.children, id)) return nested;
    }
    return nullptr;
}

ControlNode* FindPatchControl(Document& doc, const std::string& id, const std::string& where, std::string& error)
{
    if (doc.ambiguousIds.contains(id)) {
        error = where + "ambiguous control id \"" + id + "\"";
        return nullptr;
    }
    for (auto& c : doc.containers) {
        if (auto* found = FindControlByIdRecursive(c.children, id)) return found;
    }
    error = where + "unknown control id \"" + id + "\"";
    return nullptr;
}

ContainerNode* FindContainerByName(Document& doc, std::string_view name)
{
    for (auto& c : doc.containers) {
        if (c.kind != ContainerNode::Kind::Define && c.name == name) return &c;
    }
    return nullptr;
}

SlotDef* FindSlot(ContainerNode& c, std::string_view slotName)
{
    for (auto& s : c.slots) {
        if (s.name == slotName) return &s;
    }
    return nullptr;
}

bool ReadInt32(const json& value, int32_t& out)
{
    if (value.is_number_unsigned()) {
        const uint64_t v = value.get<uint64_t>();
        if (v > static_cast<uint64_t>(std::numeric_limits<int32_t>::max())) return false;
        out = static_cast<int32_t>(v);
        return true;
    }
    if (!value.is_number_integer()) return false;
    const int64_t v = value.get<int64_t>();
    if (v < std::numeric_limits<int32_t>::min() || v > std::numeric_limits<int32_t>::max()) return false;
    out = static_cast<int32_t>(v);
    return true;
}

bool ReadIntField(const json& obj, const char* key, int32_t& out)
{
    const auto it = obj.find(key);
    return it != obj.end() && ReadInt32(*it, out);
}

bool ReadBoundsArray(const json& obj, const char* key, Rect& out)
{
    const auto it = obj.find(key);
    if (it == obj.end() || !it->is_array() || it->size() != 4) return false;
    int32_t vals[4] = {};
    for (size_t i = 0; i < 4; ++i)
        if (!ReadInt32((*it)[i], vals[i])) return false;
    out = {vals[0], vals[1], vals[2], vals[3]};
    return true;
}

bool ApplyAddDialog(const json& opObj, const std::string& where, Document& doc, ControlIds& seenIds,
        std::span<const std::string> activeMods, std::string& error)
{
    const auto dialogIt = opObj.find("dialog");
    if (dialogIt == opObj.end() || !dialogIt->is_string()) {
        error = where + "missing \"dialog\" string";
        return false;
    }
    const std::string dialogText = dialogIt->get<std::string>();
    ContainerNode c;
    std::string parseError;
    if (!ParseDialogText(dialogText, c, parseError)) {
        error = where + parseError;
        return false;
    }
    if (FindContainerByName(doc, c.name)) {
        error = where + "dialog \"" + c.name + "\" already exists";
        return false;
    }
    if (const auto anchorIt = opObj.find("anchor"); anchorIt != opObj.end()) {
        if (!anchorIt->is_string() || !ParseAnchor(anchorIt->get<std::string>(), c.anchor)) {
            error = where + "invalid anchor";
            return false;
        }
    }
    std::vector<std::string> newIds;
    std::string idErr;
    if (!AssignIdsRecursive(c.name, c.children, seenIds, newIds, idErr)) {
        error = where + idErr;
        return false;
    }
    for (auto& child : c.children) child.fromMod = true;
    for (const auto& child : c.children) {
        std::string actErr;
        if (!ValidateControlBindingsRecursive(child, activeMods, actErr)) {
            error = where + actErr;
            return false;
        }
    }
    TopLevelItem item;
    item.kind = TopLevelItem::Kind::Container;
    item.containerIndex = doc.containers.size();
    doc.containers.push_back(std::move(c));
    doc.order.push_back(std::move(item));
    return true;
}

bool ApplyAddSlot(const json& opObj, const std::string& where, Document& doc, std::string& error)
{
    const auto dlgIt = opObj.find("dialog");
    const auto slotIt = opObj.find("slot");
    if (dlgIt == opObj.end() || !dlgIt->is_string() || slotIt == opObj.end() || !slotIt->is_string() ||
            slotIt->get<std::string>().empty()) {
        error = where + "missing \"dialog\" or \"slot\" string";
        return false;
    }
    ContainerNode* container = FindContainerByName(doc, dlgIt->get<std::string>());
    if (!container) {
        error = where + "unknown dialog \"" + dlgIt->get<std::string>() + "\"";
        return false;
    }
    const std::string slotName = slotIt->get<std::string>();
    if (FindSlot(*container, slotName)) {
        error = where + "slot \"" + slotName + "\" already exists in \"" + container->name + "\"";
        return false;
    }
    SlotDef slot;
    slot.name = slotName;
    if (!ReadBoundsArray(opObj, "bounds", slot.bounds)) {
        error = where + "missing or invalid \"bounds\" [x0, y0, x1, y1]";
        return false;
    }
    if (const auto dirIt = opObj.find("direction"); dirIt != opObj.end()) {
        if (!dirIt->is_string()) {
            error = where + "\"direction\" must be \"row\" or \"column\"";
            return false;
        }
        const std::string d = dirIt->get<std::string>();
        if (d == "row")
            slot.direction = SlotDirection::Row;
        else if (d == "column")
            slot.direction = SlotDirection::Column;
        else {
            error = where + "unknown direction \"" + d + "\" (expected row or column)";
            return false;
        }
    }
    if (opObj.contains("spacing")) {
        if (!ReadIntField(opObj, "spacing", slot.spacing)) {
            error = where + "\"spacing\" must be an integer";
            return false;
        }
    }
    container->slots.push_back(std::move(slot));
    return true;
}

bool ApplyAddControl(const json& opObj, const std::string& where, Document& doc, ControlIds& seenIds,
        std::span<const std::string> activeMods, std::string& error)
{
    const auto dlgIt = opObj.find("dialog");
    const auto ctrlIt = opObj.find("control");
    if (dlgIt == opObj.end() || !dlgIt->is_string() || ctrlIt == opObj.end() || !ctrlIt->is_string()) {
        error = where + "missing \"dialog\" or \"control\" string";
        return false;
    }
    ContainerNode* container = FindContainerByName(doc, dlgIt->get<std::string>());
    if (!container) {
        error = where + "unknown dialog \"" + dlgIt->get<std::string>() + "\"";
        return false;
    }
    const std::string ctrlText = ctrlIt->get<std::string>();
    ControlNode ctrl;
    std::string parseError;
    if (!ParseControlText(ctrlText, ctrl, parseError, &container->slots)) {
        error = where + parseError;
        return false;
    }
    if (const auto idIt = opObj.find("id"); idIt != opObj.end()) {
        if (!idIt->is_string() || idIt->get<std::string>().empty()) {
            error = where + "\"id\" must be a non-empty string";
            return false;
        }
        const std::string id = idIt->get<std::string>();
        if (!std::all_of(id.begin(), id.end(), IsIdentChar)) {
            error = where + "invalid \"id\" \"" + id + "\"";
            return false;
        }
        ctrl.explicitId = id;
    }
    if (const auto anchorIt = opObj.find("anchor"); anchorIt != opObj.end()) {
        if (!anchorIt->is_string() || !ParseAnchor(anchorIt->get<std::string>(), ctrl.anchor)) {
            error = where + "invalid anchor";
            return false;
        }
    }
    std::string actErr;
    if (!ValidateControlBindingsRecursive(ctrl, activeMods, actErr)) {
        error = where + actErr;
        return false;
    }
    std::vector<ControlNode> single;
    single.push_back(std::move(ctrl));
    std::vector<std::string> newIds;
    std::string idErr;
    if (!AssignIdsRecursive(container->name, single, seenIds, newIds, idErr)) {
        error = where + idErr;
        return false;
    }
    ctrl = std::move(single.front());
    ctrl.fromMod = true;

    const bool hasSlot = opObj.contains("slot");
    const bool hasAt = opObj.contains("at");
    if (hasSlot && hasAt) {
        error = where + "cannot specify both \"slot\" and \"at\"";
        return false;
    }
    if (hasSlot) {
        if (!opObj["slot"].is_string()) {
            error = where + "\"slot\" must be a string";
            return false;
        }
        const std::string slotName = opObj["slot"].get<std::string>();
        SlotDef* slot = FindSlot(*container, slotName);
        if (!slot) {
            error = where + "unknown slot \"" + slotName + "\" in dialog \"" + container->name + "\"";
            return false;
        }
        ctrl.slotName = slotName;
        const size_t newIndex = container->children.size();
        container->children.push_back(std::move(ctrl));
        slot->controlIndices.push_back(newIndex);
    } else {
        bool atBack = false;
        if (hasAt) {
            if (!opObj["at"].is_string()) {
                error = where + "\"at\" must be \"front\" or \"back\"";
                return false;
            }
            const std::string at = opObj["at"].get<std::string>();
            if (at == "back")
                atBack = true;
            else if (at != "front") {
                error = where + "unknown \"at\" value \"" + at + "\" (expected front or back)";
                return false;
            }
        }
        if (atBack) {
            container->children.insert(container->children.begin(), std::move(ctrl));
            // Shift recorded slot indices since we inserted at index 0.
            for (auto& s : container->slots)
                for (size_t& idx : s.controlIndices) ++idx;
        } else {
            container->children.push_back(std::move(ctrl));
        }
    }
    return true;
}

bool ApplyHideControl(const json& opObj, const std::string& where, Document& doc, std::string& error)
{
    const auto idIt = opObj.find("id");
    if (idIt == opObj.end() || !idIt->is_string()) {
        error = where + "missing \"id\" string";
        return false;
    }
    ControlNode* ctrl = FindPatchControl(doc, idIt->get_ref<const std::string&>(), where, error);
    if (!ctrl) return false;
    ctrl->hidden = true;
    return true;
}

bool ApplyMoveControl(const json& opObj, const std::string& where, Document& doc, std::string& error)
{
    const auto idIt = opObj.find("id");
    if (idIt == opObj.end() || !idIt->is_string()) {
        error = where + "missing \"id\" string";
        return false;
    }
    ControlNode* ctrl = FindPatchControl(doc, idIt->get_ref<const std::string&>(), where, error);
    if (!ctrl) return false;
    if (!ctrl->hasRect) {
        error = where + "control \"" + ctrl->id + "\" has no bounds";
        return false;
    }
    Rect newRect = ctrl->bounds.rect;
    if (opObj.contains("bounds")) {
        if (!ReadBoundsArray(opObj, "bounds", newRect)) {
            error = where + "invalid \"bounds\" array";
            return false;
        }
    } else if (opObj.contains("x") || opObj.contains("y")) {
        const int32_t w = newRect.x1 - newRect.x0;
        const int32_t h = newRect.y1 - newRect.y0;
        int32_t x = newRect.x0;
        int32_t y = newRect.y0;
        if (opObj.contains("x") && !ReadIntField(opObj, "x", x)) {
            error = where + "\"x\" must be an integer";
            return false;
        }
        if (opObj.contains("y") && !ReadIntField(opObj, "y", y)) {
            error = where + "\"y\" must be an integer";
            return false;
        }
        newRect = {x, y, x + w, y + h};
    } else if (opObj.contains("dx") || opObj.contains("dy")) {
        int32_t dx = 0;
        int32_t dy = 0;
        if (opObj.contains("dx") && !ReadIntField(opObj, "dx", dx)) {
            error = where + "\"dx\" must be an integer";
            return false;
        }
        if (opObj.contains("dy") && !ReadIntField(opObj, "dy", dy)) {
            error = where + "\"dy\" must be an integer";
            return false;
        }
        newRect = {newRect.x0 + dx, newRect.y0 + dy, newRect.x1 + dx, newRect.y1 + dy};
    } else {
        error = where + "expected \"bounds\", \"x\"/\"y\", or \"dx\"/\"dy\"";
        return false;
    }
    ctrl->bounds.rect = newRect;
    ctrl->bounds.flags.clear();
    ctrl->bounds.overridden = true;
    return true;
}

bool ApplySetAnchor(const json& opObj, const std::string& where, Document& doc, std::string& error)
{
    const auto anchorIt = opObj.find("anchor");
    if (anchorIt == opObj.end() || !anchorIt->is_string()) {
        error = where + "missing \"anchor\" string";
        return false;
    }
    Anchor anchor = Anchor::None;
    if (!ParseAnchor(anchorIt->get<std::string>(), anchor)) {
        error = where + "unknown anchor \"" + anchorIt->get<std::string>() + "\"";
        return false;
    }
    const bool hasDialog = opObj.contains("dialog");
    const bool hasId = opObj.contains("id");
    if (hasDialog == hasId) {
        error = where + "must specify exactly one of \"dialog\" or \"id\"";
        return false;
    }
    if (hasDialog) {
        if (!opObj["dialog"].is_string()) {
            error = where + "\"dialog\" must be a string";
            return false;
        }
        ContainerNode* container = FindContainerByName(doc, opObj["dialog"].get<std::string>());
        if (!container) {
            error = where + "unknown dialog \"" + opObj["dialog"].get<std::string>() + "\"";
            return false;
        }
        container->anchor = anchor;
    } else {
        if (!opObj["id"].is_string()) {
            error = where + "\"id\" must be a string";
            return false;
        }
        ControlNode* ctrl = FindPatchControl(doc, opObj["id"].get_ref<const std::string&>(), where, error);
        if (!ctrl) return false;
        ctrl->anchor = anchor;
    }
    return true;
}

} // namespace

bool ApplySinglePatch(
        const PatchSource& patch, Document& doc, ControlIds& seenIds, std::span<const std::string> activeMods, std::string& error)
{
    const std::string prefix = "mod \"" + patch.modId + "\" (" + patch.file + "): ";
    const json root = json::parse(patch.jsonText, nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        error = prefix + "invalid JSON object";
        return false;
    }
    const auto formatIt = root.find("format");
    if (formatIt == root.end() || !formatIt->is_string() || formatIt->get<std::string>() != kFormat) {
        error = prefix + "unknown format (expected " + kFormat + ")";
        return false;
    }
    const auto versionIt = root.find("version");
    if (versionIt == root.end() || !versionIt->is_number_integer() || versionIt->get<int>() != kVersion) {
        error = prefix + "unsupported version (expected " + std::to_string(kVersion) + ")";
        return false;
    }
    const auto opsIt = root.find("ops");
    if (opsIt == root.end() || !opsIt->is_array()) {
        error = prefix + "\"ops\" is missing or not an array";
        return false;
    }

    for (size_t opIdx = 0; opIdx < opsIt->size(); ++opIdx) {
        const json& opObj = (*opsIt)[opIdx];
        const std::string opPrefix = prefix + "op #" + std::to_string(opIdx);
        if (!opObj.is_object()) {
            error = opPrefix + ": operation is not an object";
            return false;
        }
        const auto opNameIt = opObj.find("op");
        if (opNameIt == opObj.end() || !opNameIt->is_string()) {
            error = opPrefix + ": missing \"op\" string";
            return false;
        }
        const std::string op = opNameIt->get<std::string>();
        const std::string where = opPrefix + " (" + op + "): ";

        if (std::find(std::begin(kPatchOperations), std::end(kPatchOperations), op) == std::end(kPatchOperations)) {
            error = where + "unknown operation \"" + op + "\"";
            return false;
        }

        bool ok = false;
        if (op == kAddDialog) {
            ok = ApplyAddDialog(opObj, where, doc, seenIds, activeMods, error);
        } else if (op == kAddSlot) {
            ok = ApplyAddSlot(opObj, where, doc, error);
        } else if (op == kAddControl) {
            ok = ApplyAddControl(opObj, where, doc, seenIds, activeMods, error);
        } else if (op == kHideControl) {
            ok = ApplyHideControl(opObj, where, doc, error);
        } else if (op == kMoveControl) {
            ok = ApplyMoveControl(opObj, where, doc, error);
        } else if (op == kSetAnchor) {
            ok = ApplySetAnchor(opObj, where, doc, error);
        }
        if (!ok) return false;
    }
    return true;
}

} // namespace obl::gui_patch::detail
