#pragma once

#include "game/ui/gui_patch.h"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace obl::gui_patch::detail {

// The parser and the API surface inventory read these names: a new operation or control type is listed here.
inline constexpr std::string_view kAddDialog = "add_dialog";
inline constexpr std::string_view kAddSlot = "add_slot";
inline constexpr std::string_view kAddControl = "add_control";
inline constexpr std::string_view kHideControl = "hide_control";
inline constexpr std::string_view kMoveControl = "move_control";
inline constexpr std::string_view kSetAnchor = "set_anchor";
inline constexpr std::string_view kPatchOperations[] = {kAddDialog, kAddSlot, kAddControl, kHideControl, kMoveControl, kSetAnchor};

inline constexpr std::string_view kListBox = "ListBox";
inline constexpr std::string_view kRadioGroup = "RadioGroup";
inline constexpr std::string_view kTabWindow = "TabWindow";
inline constexpr std::string_view kTable = "Table";
inline constexpr std::string_view kTickerText = "TickerText";
// The first kOneRectControlCount types are leaves with one rectangle.
inline constexpr size_t kOneRectControlCount = 19;
inline constexpr std::string_view kPatchControlTypes[] = {"Button", "CheckBox", "Slider", "ComboBox", "Text", "Variable", "VariableImage",
        "TextField", "Image", "Icon", "TGA", "Bar", "ImageList", "NumberAdjust", "RadioButton", "OwnButton", "ModsPanel",
        "ExtraScenariosPanel", "WorldOptionsPanel", kListBox, kRadioGroup, kTabWindow, kTable, kTickerText, "TAB*", "COL*"};
static_assert(kPatchControlTypes[kOneRectControlCount] == kListBox);

inline bool IsBlank(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

inline bool IsIdentChar(char c)
{
    const unsigned char u = static_cast<unsigned char>(c);
    return (u >= 'a' && u <= 'z') || (u >= 'A' && u <= 'Z') || (u >= '0' && u <= '9') || c == '_' || c == '-' || c == '.' || c == '$';
}

struct BoundsSpec {
    std::string flags; // optional prefix flags from base .gui (T, L, R, B, S, C, Y)
    Rect rect;
    bool overridden = false; // true when move_control, slot, or set_anchor replaced the coords
};

struct SlotDef {
    std::string name;
    Rect bounds;
    SlotDirection direction = SlotDirection::Column;
    int32_t spacing = 0;
    std::vector<size_t> controlIndices; // indices into Container::children
};

struct ControlNode {
    std::string kind; // "Button", "Text", "TGA", "RadioGroup", "TabWindow", "Table", "DefineUse", ...
    std::string explicitId; // from `id=...` or patch `"id"`
    std::string id; // final ID (explicit or derived)
    bool hasRect = false;
    BoundsSpec bounds;
    bool hasSecondRect = false;
    BoundsSpec secondBounds; // ListBox inner rect or Table scroll rect
    std::vector<std::string> tailArgs; // remaining arguments after bounds
    std::string rawText; // for passthrough constructs (DefineUse, etc.)
    std::string childHeaderName; // for `<TABName(...)>` or `<COLn(...)>`
    bool isAngle = false; // `<TAB...>` or `<COL...>`
    bool hasBraceBlock = false;
    std::vector<ControlNode> children; // for RadioGroup, TabWindow, <TAB>, Table
    Anchor anchor = Anchor::None;
    bool hidden = false;
    std::string slotName; // if placed into a slot
    bool fromMod = false; // added by a patch; only such controls get the patch-only drawing rules
};

struct ContainerNode {
    enum class Kind { Dialog, MainItem, MainItem640, Define };
    Kind kind = Kind::Dialog;
    std::string name; // dialog name, "MainItem", "MainItem640", or Define name
    std::string explicitId;
    BoundsSpec bounds; // Dialog only
    std::string background; // Dialog only
    int32_t positionKey = 0; // Dialog only
    int32_t draggable = 0; // Dialog only
    Anchor anchor = Anchor::None;
    std::vector<SlotDef> slots;
    std::vector<ControlNode> children;
};

struct TopLevelItem {
    enum class Kind { Font, TickerText, Container };
    Kind kind = Kind::Font;
    std::string rawText; // Font or TickerText
    size_t containerIndex = 0; // index into Document::containers
};

struct Document {
    std::vector<TopLevelItem> order;
    std::vector<ContainerNode> containers;
    std::unordered_set<std::string> ambiguousIds;
    bool hasStartDebug = false;
};

using ControlIds = std::unordered_map<std::string, bool>; // ID to whether it was explicitly assigned.

// gui_patch_parse.cpp
bool ParseDocument(std::string_view text, Document& doc, std::string& error);
bool ParseControlText(std::string_view text, ControlNode& out, std::string& error, std::vector<SlotDef>* slots = nullptr);
bool ParseDialogText(std::string_view text, ContainerNode& out, std::string& error);

// gui_patch_validate.cpp
bool AssignIdsRecursive(const std::string& scope, std::vector<ControlNode>& nodes, ControlIds& seen, std::vector<std::string>& outIds,
        std::string& error, std::unordered_set<std::string>* ambiguousIds = nullptr);
bool AssignDocumentIds(Document& doc, ControlIds& seen, std::vector<std::string>& outIds, std::string& error,
        std::unordered_set<std::string>* ambiguousIds = nullptr);
bool ValidateControlBindingsRecursive(const ControlNode& ctrl, std::span<const std::string> activeMods, std::string& error);

// gui_patch_apply.cpp
bool ApplySinglePatch(
        const PatchSource& patch, Document& doc, ControlIds& seen, std::span<const std::string> activeMods, std::string& error);

// gui_patch_layout.cpp
void ResolveSlotsAndAnchors(Document& doc, int32_t screenWidth, int32_t screenHeight, int32_t barWidth);
void EmitDocument(const Document& doc, ApplyResult& out);
void CollectBindings(const Document& doc, std::vector<ControlBinding>& bindings, bool inspectionOnly = false);

} // namespace obl::gui_patch::detail
