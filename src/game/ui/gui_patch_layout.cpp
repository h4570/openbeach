#include "game/ui/gui_patch_internal.h"

#include <algorithm>
#include <sstream>

namespace obl::gui_patch::detail {
namespace {} // namespace

void ResolveSlotsAndAnchors(Document& doc, int32_t screenWidth, int32_t screenHeight, int32_t barWidth)
{
    for (auto& c : doc.containers) {
        if (c.kind == ContainerNode::Kind::Define) continue;

        // 1. Lay out slots in load order.
        for (const auto& slot : c.slots) {
            int32_t cursorX = slot.bounds.x0;
            int32_t cursorY = slot.bounds.y0;
            const int32_t slotW = slot.bounds.x1 - slot.bounds.x0;
            const int32_t slotH = slot.bounds.y1 - slot.bounds.y0;
            for (size_t idx : slot.controlIndices) {
                ControlNode& ctrl = c.children[idx];
                if (!ctrl.hasRect || ctrl.hidden) continue;
                int32_t w = ctrl.bounds.rect.x1 - ctrl.bounds.rect.x0;
                int32_t h = ctrl.bounds.rect.y1 - ctrl.bounds.rect.y0;
                if (w <= 0) w = slotW;
                if (h <= 0) h = slotH;
                ctrl.bounds.rect = {cursorX, cursorY, cursorX + w, cursorY + h};
                ctrl.bounds.flags.clear();
                ctrl.bounds.overridden = true;
                if (slot.direction == SlotDirection::Column)
                    cursorY += h + slot.spacing;
                else
                    cursorX += w + slot.spacing;
            }
        }

        // 2. Resolve container anchor against screen.
        int32_t refW = kReferenceWidth;
        int32_t refH = kReferenceHeight;
        int32_t targetW = screenWidth;
        int32_t targetH = screenHeight;
        if (c.kind == ContainerNode::Kind::MainItem || c.kind == ContainerNode::Kind::MainItem640) {
            if (barWidth > 0) targetW = std::min(barWidth, screenWidth);
        } else if (c.kind == ContainerNode::Kind::Dialog) {
            const int32_t baseW = c.bounds.rect.x1 - c.bounds.rect.x0;
            const int32_t baseH = c.bounds.rect.y1 - c.bounds.rect.y0;
            if (c.anchor != Anchor::None) {
                c.bounds.rect = ApplyAnchor(c.bounds.rect, c.anchor, kReferenceWidth, kReferenceHeight, screenWidth, screenHeight);
                c.bounds.flags.clear();
                c.bounds.overridden = true;
            }
            refW = baseW > 0 ? baseW : kReferenceWidth;
            refH = baseH > 0 ? baseH : kReferenceHeight;
            targetW = c.bounds.rect.x1 - c.bounds.rect.x0;
            targetH = c.bounds.rect.y1 - c.bounds.rect.y0;
        }

        // 3. Resolve child anchors against container bounds.
        for (auto& ctrl : c.children) {
            if (!ctrl.hasRect || ctrl.anchor == Anchor::None) continue;
            ctrl.bounds.rect = ApplyAnchor(ctrl.bounds.rect, ctrl.anchor, refW, refH, targetW, targetH);
            ctrl.bounds.flags.clear();
            ctrl.bounds.overridden = true;
        }
    }
}

namespace {

void EmitBounds(std::ostringstream& out, const BoundsSpec& b)
{
    if (!b.overridden && !b.flags.empty()) out << b.flags;
    out << b.rect.x0 << ", " << b.rect.y0 << ", " << b.rect.x1 << ", " << b.rect.y1;
}

void EmitControl(std::ostringstream& out, const ControlNode& ctrl, int indent)
{
    if (ctrl.hidden) return;
    for (int i = 0; i < indent; ++i) out << '\t';
    if (ctrl.kind == "DefineUse") {
        // The runtime reads bare names up to a carriage return.
        out << ctrl.rawText << "\r\n";
        return;
    }
    if (ctrl.isAngle) {
        out << '<' << ctrl.childHeaderName << '(';
        if (ctrl.hasRect) {
            EmitBounds(out, ctrl.bounds);
            for (const auto& arg : ctrl.tailArgs) out << ", " << arg;
        } else {
            for (size_t i = 0; i < ctrl.tailArgs.size(); ++i) {
                if (i != 0) out << ", ";
                out << ctrl.tailArgs[i];
            }
        }
        out << ")>";
        if (ctrl.hasBraceBlock) {
            out << '\n';
            for (int i = 0; i < indent; ++i) out << '\t';
            out << "{\n";
            for (const auto& child : ctrl.children) EmitControl(out, child, indent + 1);
            for (int i = 0; i < indent; ++i) out << '\t';
            out << "}\n";
        } else {
            out << '\n';
        }
        return;
    }

    out << ctrl.kind << '(';
    if (ctrl.hasRect) {
        EmitBounds(out, ctrl.bounds);
        if (ctrl.hasSecondRect) {
            out << ", ";
            EmitBounds(out, ctrl.secondBounds);
        }
        for (const auto& arg : ctrl.tailArgs) out << ", " << arg;
    }
    out << ')';
    if (ctrl.hasBraceBlock) {
        out << '\n';
        for (int i = 0; i < indent; ++i) out << '\t';
        out << "{\n";
        for (const auto& child : ctrl.children) EmitControl(out, child, indent + 1);
        for (int i = 0; i < indent; ++i) out << '\t';
        out << "}\n";
    } else {
        out << '\n';
    }
}

// The nodes of a container block that the script parser adds no child for: TickerText only sets the manager's balloon strip.
bool CreatesNoWidget(const ControlNode& ctrl)
{
    return ctrl.kind == kTickerText;
}

void CollectBindings(const std::vector<ControlNode>& controls, const ContainerNode& container, const Document& doc,
        std::vector<size_t>& path, std::vector<ControlBinding>& bindings, bool inspectionOnly)
{
    size_t index = 0;
    for (const auto& ctrl : controls) {
        // Bindings address widgets by child index, so only nodes with a widget may count.
        if (ctrl.hidden || CreatesNoWidget(ctrl)) continue;
        path.push_back(index++);
        if (!ctrl.id.empty() && !doc.ambiguousIds.contains(ctrl.id))
            bindings.push_back({ctrl.id, container.name, path.front(), ctrl.fromMod, inspectionOnly, {path.begin() + 1, path.end()}});
        if (ctrl.kind == kTabWindow || ctrl.kind == "TAB" || ctrl.kind == kRadioGroup)
            CollectBindings(ctrl.children, container, doc, path, bindings, true);
        path.pop_back();
    }
}

} // namespace

void CollectBindings(const Document& doc, std::vector<ControlBinding>& bindings, bool inspectionOnly)
{
    bindings.clear();
    std::vector<size_t> path;
    for (const auto& container : doc.containers) {
        if (container.kind != ContainerNode::Kind::Define)
            CollectBindings(container.children, container, doc, path, bindings, inspectionOnly);
    }
}

void EmitDocument(const Document& doc, ApplyResult& out)
{
    std::ostringstream ss;
    CollectBindings(doc, out.bindings, false);
    for (const auto& item : doc.order) {
        if (item.kind == TopLevelItem::Kind::Font || item.kind == TopLevelItem::Kind::TickerText) {
            ss << item.rawText << '\n';
            continue;
        }
        const ContainerNode& c = doc.containers[item.containerIndex];
        if (c.kind == ContainerNode::Kind::Dialog) {
            ss << "DialogItem " << c.name << '(';
            EmitBounds(ss, c.bounds);
            ss << ", " << c.background << ", " << c.positionKey << ", " << c.draggable << ")\n{\n";
        } else if (c.kind == ContainerNode::Kind::MainItem) {
            ss << "MainItem {\n";
        } else if (c.kind == ContainerNode::Kind::MainItem640) {
            ss << "MainItem640 {\n";
        } else {
            ss << "Define " << c.name << "\r\n{\n";
        }
        for (const auto& ctrl : c.children) {
            if (ctrl.hidden) continue;
            EmitControl(ss, ctrl, 1);
        }
        ss << "}\n";
    }
    if (doc.hasStartDebug) ss << "StartDebug\r\n";
    out.scriptText = ss.str();
}

} // namespace obl::gui_patch::detail
