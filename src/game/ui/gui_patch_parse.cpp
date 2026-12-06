#include "game/ui/gui_patch_internal.h"

#include "core/ascii_case.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <iterator>
#include <limits>
#include <optional>

namespace obl::gui_patch::detail {
namespace {

struct Parser {
    std::string_view text;
    size_t pos = 0;
    std::string error;
    bool allowSpaceAfterLastCoordinate = false;

    bool Done() const { return pos >= text.size(); }
    char Peek() const { return Done() ? '\0' : text[pos]; }

    void SkipTrivia()
    {
        while (!Done()) {
            if (IsBlank(Peek())) {
                ++pos;
            } else if (Peek() == '/' && pos + 1 < text.size() && text[pos + 1] == '/') {
                pos += 2;
                while (!Done() && Peek() != '\n') ++pos;
            } else {
                break;
            }
        }
    }

    void SkipStatementTrivia()
    {
        SkipTrivia();
        while (Peek() == '/') {
            // Like the runtime reader, treat slash-prefixed lines between commands as comments.
            while (!Done() && Peek() != '\n') ++pos;
            SkipTrivia();
        }
    }

    bool Consume(char expected)
    {
        SkipTrivia();
        if (Done() || Peek() != expected) return false;
        ++pos;
        return true;
    }

    std::string ReadWord()
    {
        SkipTrivia();
        const size_t start = pos;
        while (!Done()) {
            const char c = Peek();
            if (IsBlank(c) || c == '(' || c == ')' || c == '{' || c == '}' || c == ',' || c == '<' || c == '>' || c == '=') break;
            ++pos;
        }
        return std::string(text.substr(start, pos - start));
    }

    bool ReadArgToken(std::string& out, bool& endedByComma)
    {
        SkipTrivia();
        out.clear();
        endedByComma = false;
        if (Done()) return false;
        const size_t start = pos;
        while (!Done()) {
            const char c = Peek();
            if (c == ',' || c == ')' || c == '\r' || c == '{') break;
            ++pos;
        }
        size_t end = pos;
        while (end > start && IsBlank(text[end - 1])) --end;
        out.assign(text.substr(start, end - start));
        SkipTrivia();
        if (!Done() && Peek() == ',') {
            endedByComma = true;
            ++pos;
            return true;
        }
        if (!Done() && Peek() == ')') {
            ++pos;
            return true;
        }
        return !out.empty();
    }

    bool ReadIntArg(int32_t& out, bool& endedByComma, bool allowSpaceSeparator = false)
    {
        SkipTrivia();
        const size_t start = pos;
        std::string tok;
        if (!ReadArgToken(tok, endedByComma)) return false;
        if (tok.empty()) return false;
        char* endPtr = nullptr;
        errno = 0;
        const long long v = std::strtoll(tok.c_str(), &endPtr, 10);
        if (endPtr == tok.c_str() || errno == ERANGE || v < std::numeric_limits<int32_t>::min() || v > std::numeric_limits<int32_t>::max())
            return false;
        if (*endPtr != '\0') {
            if (!allowSpaceSeparator || *endPtr != ' ') return false;
            const char* next = endPtr;
            while (*next == ' ' || *next == '\t') ++next;
            if (!IsIdentChar(*next) || (*next >= '0' && *next <= '9')) return false;
            // The runtime reader accepts a space after the last coordinate before a named argument.
            pos = start + static_cast<size_t>(next - tok.c_str());
            endedByComma = true;
        }
        out = static_cast<int32_t>(v);
        return true;
    }

    bool ReadBoundsSpec(BoundsSpec& out, bool& endedByComma)
    {
        SkipTrivia();
        out.flags.clear();
        while (!Done() && std::string_view("TBLRSCY").find(Peek()) != std::string_view::npos) {
            out.flags.push_back(Peek());
            ++pos;
        }
        int32_t vals[4] = {};
        for (int i = 0; i < 4; ++i) {
            bool comma = false;
            if (!ReadIntArg(vals[i], comma, allowSpaceAfterLastCoordinate && i == 3)) {
                error = "invalid bounds coordinate";
                return false;
            }
            if (i < 3 && !comma) {
                error = "expected ',' in bounds";
                return false;
            }
            if (i == 3) endedByComma = comma;
        }
        out.rect = {vals[0], vals[1], vals[2], vals[3]};
        out.overridden = false;
        return true;
    }

    // Reads remaining comma-separated arguments inside `(...)` up to and including `)`.
    bool ReadRemainingArgs(std::vector<std::string>& args, bool hadComma)
    {
        args.clear();
        if (!hadComma) return true;
        for (;;) {
            SkipTrivia();
            if (!Done() && Peek() == ')') {
                // A trailing comma can mark an omitted optional field for the runtime reader.
                args.emplace_back();
                ++pos;
                return true;
            }
            std::string tok;
            bool comma = false;
            if (!ReadArgToken(tok, comma)) {
                error = "unterminated argument list";
                return false;
            }
            args.push_back(std::move(tok));
            if (!comma) return true;
        }
    }

    // Optional `id=<identifier>` immediately following a command's `)`.
    bool ReadOptionalId(std::string& explicitId)
    {
        SkipTrivia();
        if (pos + 3 <= text.size() && text.substr(pos, 3) == "id=") {
            pos += 3;
            const size_t start = pos;
            while (!Done() && IsIdentChar(Peek())) ++pos;
            if (pos == start) {
                error = "empty id= attribute";
                return false;
            }
            explicitId.assign(text.substr(start, pos - start));
        }
        return true;
    }

    bool ParseSlot(SlotDef& slot)
    {
        if (!Consume('(')) {
            error = "Slot: expected '('";
            return false;
        }
        bool comma = false;
        if (!ReadArgToken(slot.name, comma) || !comma || slot.name.empty()) {
            error = "Slot: expected slot name";
            return false;
        }
        BoundsSpec b;
        if (!ReadBoundsSpec(b, comma)) return false;
        slot.bounds = b.rect;
        slot.direction = SlotDirection::Column;
        slot.spacing = 0;
        std::vector<std::string> rest;
        if (!ReadRemainingArgs(rest, comma)) return false;
        if (!rest.empty()) {
            if (ascii::EqualsNoCase(rest[0], "row"))
                slot.direction = SlotDirection::Row;
            else if (ascii::EqualsNoCase(rest[0], "column"))
                slot.direction = SlotDirection::Column;
            else {
                error = "Slot \"" + slot.name + "\": unknown direction \"" + rest[0] + "\" (expected row or column)";
                return false;
            }
        }
        if (rest.size() >= 2) {
            char* endPtr = nullptr;
            errno = 0;
            const long long v = std::strtoll(rest[1].c_str(), &endPtr, 10);
            if (!endPtr || endPtr == rest[1].c_str() || *endPtr != '\0' || errno == ERANGE || v < std::numeric_limits<int32_t>::min() ||
                    v > std::numeric_limits<int32_t>::max()) {
                error = "Slot \"" + slot.name + "\": invalid spacing";
                return false;
            }
            slot.spacing = static_cast<int32_t>(v);
        }
        return true;
    }

    bool ParseSingleControl(ControlNode& ctrl, std::vector<SlotDef>* ownerSlots = nullptr)
    {
        SkipTrivia();
        if (Done()) {
            error = "unexpected end of input";
            return false;
        }
        if (Peek() == '<') {
            ++pos;
            SkipTrivia();
            const std::string tag = ReadWord();
            ctrl.isAngle = true;
            ctrl.childHeaderName = tag;
            if (tag.rfind("TAB", 0) == 0) {
                ctrl.kind = "TAB";
                if (!Consume('(')) {
                    error = "<TAB>: expected '('";
                    return false;
                }
                bool comma = false;
                ctrl.hasRect = true;
                if (!ReadBoundsSpec(ctrl.bounds, comma)) return false;
                if (!ReadRemainingArgs(ctrl.tailArgs, comma)) return false;
                if (!Consume('>')) {
                    error = "<TAB>: expected '>'";
                    return false;
                }
                if (!ReadOptionalId(ctrl.explicitId)) return false;
                if (!Consume('{')) {
                    error = "<TAB>: expected '{'";
                    return false;
                }
                ctrl.hasBraceBlock = true;
                return ParseBlockChildren(ctrl.children, ownerSlots);
            }
            if (tag.rfind("COL", 0) == 0) {
                ctrl.kind = "COL";
                if (!Consume('(')) {
                    error = "<COL>: expected '('";
                    return false;
                }
                if (!ReadRemainingArgs(ctrl.tailArgs, true)) return false;
                if (!Consume('>')) {
                    error = "<COL>: expected '>'";
                    return false;
                }
                return ReadOptionalId(ctrl.explicitId);
            }
            error = "unknown angle command <" + tag + ">";
            return false;
        }

        const std::string word = ReadWord();
        if (word.empty()) {
            error = "expected control command";
            return false;
        }
        ctrl.kind = word;

        const bool isOneRectLeaf = std::find(std::begin(kPatchControlTypes), std::begin(kPatchControlTypes) + kOneRectControlCount, word) !=
                std::begin(kPatchControlTypes) + kOneRectControlCount;

        if (isOneRectLeaf) {
            if (!Consume('(')) {
                error = word + ": expected '('";
                return false;
            }
            bool comma = false;
            ctrl.hasRect = true;
            if (!ReadBoundsSpec(ctrl.bounds, comma)) return false;
            if (!ReadRemainingArgs(ctrl.tailArgs, comma)) return false;
            return ReadOptionalId(ctrl.explicitId);
        }

        if (word == kListBox) {
            if (!Consume('(')) {
                error = "ListBox: expected '('";
                return false;
            }
            bool comma = false;
            ctrl.hasRect = true;
            if (!ReadBoundsSpec(ctrl.bounds, comma) || !comma) {
                error = "ListBox: expected inner bounds";
                return false;
            }
            ctrl.hasSecondRect = true;
            if (!ReadBoundsSpec(ctrl.secondBounds, comma)) return false;
            if (!ReadRemainingArgs(ctrl.tailArgs, comma)) return false;
            return ReadOptionalId(ctrl.explicitId);
        }

        if (word == kRadioGroup || word == kTabWindow) {
            if (!Consume('(')) {
                error = word + ": expected '('";
                return false;
            }
            bool comma = false;
            ctrl.hasRect = true;
            if (!ReadBoundsSpec(ctrl.bounds, comma)) return false;
            if (!ReadRemainingArgs(ctrl.tailArgs, comma)) return false;
            if (!ReadOptionalId(ctrl.explicitId)) return false;
            SkipTrivia();
            if (!Done() && Peek() == '{') {
                ++pos;
                ctrl.hasBraceBlock = true;
                return ParseBlockChildren(ctrl.children, ownerSlots);
            }
            return true;
        }

        if (word == kTable) {
            if (!Consume('(')) {
                error = "Table: expected '('";
                return false;
            }
            bool comma = false;
            ctrl.hasRect = true;
            if (!ReadBoundsSpec(ctrl.bounds, comma) || !comma) {
                error = "Table: expected scroll bounds";
                return false;
            }
            ctrl.hasSecondRect = true;
            if (!ReadBoundsSpec(ctrl.secondBounds, comma)) return false;
            if (!ReadRemainingArgs(ctrl.tailArgs, comma)) return false;
            if (!ReadOptionalId(ctrl.explicitId)) return false;
            SkipTrivia();
            if (!Done() && Peek() == '{') {
                ++pos;
                ctrl.hasBraceBlock = true;
                return ParseBlockChildren(ctrl.children, ownerSlots);
            }
            return true;
        }

        if (word == kTickerText) {
            if (!Consume('(')) {
                error = "TickerText: expected '('";
                return false;
            }
            bool comma = false;
            ctrl.hasRect = true;
            if (!ReadBoundsSpec(ctrl.bounds, comma)) return false;
            if (!ReadRemainingArgs(ctrl.tailArgs, comma)) return false;
            return ReadOptionalId(ctrl.explicitId);
        }

        // Define template reference inside a container.
        ctrl.kind = "DefineUse";
        ctrl.rawText = word;
        return true;
    }

    bool ParseBlockChildren(std::vector<ControlNode>& children, std::vector<SlotDef>* ownerSlots)
    {
        for (;;) {
            SkipStatementTrivia();
            if (Done()) {
                error = "unterminated '{' block";
                return false;
            }
            if (Peek() == '}') {
                ++pos;
                return true;
            }
            // Peek ahead for Slot(...)
            const size_t saved = pos;
            const std::string tagWord = ReadWord();
            if (tagWord == "Slot") {
                if (!ownerSlots) {
                    error = "Slot is only allowed inside a DialogItem or MainItem";
                    return false;
                }
                SlotDef slot;
                if (!ParseSlot(slot)) return false;
                for (const auto& existing : *ownerSlots) {
                    if (existing.name == slot.name) {
                        error = "duplicate slot \"" + slot.name + "\"";
                        return false;
                    }
                }
                ownerSlots->push_back(std::move(slot));
                continue;
            }
            pos = saved;
            ControlNode ctrl;
            if (!ParseSingleControl(ctrl, ownerSlots)) return false;
            children.push_back(std::move(ctrl));
        }
    }

    bool ParseDialogItem(ContainerNode& container)
    {
        container.kind = ContainerNode::Kind::Dialog;
        container.name = ReadWord();
        if (container.name.empty()) {
            error = "DialogItem: missing name";
            return false;
        }
        if (!Consume('(')) {
            error = "DialogItem \"" + container.name + "\": expected '('";
            return false;
        }
        bool comma = false;
        if (!ReadBoundsSpec(container.bounds, comma) || !comma) {
            error = "DialogItem \"" + container.name + "\": expected background";
            return false;
        }
        if (!ReadArgToken(container.background, comma) || !comma) {
            error = "DialogItem \"" + container.name + "\": expected position key";
            return false;
        }
        if (!ReadIntArg(container.positionKey, comma) || !comma) {
            error = "DialogItem \"" + container.name + "\": expected draggable flag";
            return false;
        }
        if (!ReadIntArg(container.draggable, comma)) {
            error = "DialogItem \"" + container.name + "\": invalid draggable flag";
            return false;
        }
        if (!ReadOptionalId(container.explicitId)) return false;
        if (!Consume('{')) {
            error = "DialogItem \"" + container.name + "\": expected '{'";
            return false;
        }
        return ParseBlockChildren(container.children, &container.slots);
    }

    bool ParseDocument(Document& doc)
    {
        for (;;) {
            SkipStatementTrivia();
            if (Done()) return true;
            const size_t stmtStart = pos;
            const std::string word = ReadWord();
            if (word.empty()) {
                error = "unexpected character in GUI layout";
                return false;
            }
            if (word == "StartDebug") {
                doc.hasStartDebug = true;
                return true;
            }
            if (word == "Font") {
                if (!Consume('(')) {
                    error = "Font: expected '('";
                    return false;
                }
                std::string name;
                bool comma = false;
                if (!ReadArgToken(name, comma)) {
                    error = "Font: expected font name";
                    return false;
                }
                TopLevelItem item;
                item.kind = TopLevelItem::Kind::Font;
                item.rawText = "Font(" + name + ")";
                doc.order.push_back(std::move(item));
                continue;
            }
            if (word == kTickerText) {
                if (!Consume('(')) {
                    error = "TickerText: expected '('";
                    return false;
                }
                while (!Done() && Peek() != ')') ++pos;
                if (Done()) {
                    error = "TickerText: expected ')'";
                    return false;
                }
                ++pos;
                TopLevelItem item;
                item.kind = TopLevelItem::Kind::TickerText;
                item.rawText = std::string(text.substr(stmtStart, pos - stmtStart));
                doc.order.push_back(std::move(item));
                continue;
            }
            if (word == "DialogItem") {
                ContainerNode c;
                if (!ParseDialogItem(c)) return false;
                TopLevelItem item;
                item.kind = TopLevelItem::Kind::Container;
                item.containerIndex = doc.containers.size();
                doc.containers.push_back(std::move(c));
                doc.order.push_back(std::move(item));
                continue;
            }
            if (word == "MainItem" || word == "MainItem640") {
                ContainerNode c;
                c.kind = (word == "MainItem") ? ContainerNode::Kind::MainItem : ContainerNode::Kind::MainItem640;
                c.name = word;
                if (!Consume('{')) {
                    error = word + ": expected '{'";
                    return false;
                }
                if (!ParseBlockChildren(c.children, &c.slots)) return false;
                TopLevelItem item;
                item.kind = TopLevelItem::Kind::Container;
                item.containerIndex = doc.containers.size();
                doc.containers.push_back(std::move(c));
                doc.order.push_back(std::move(item));
                continue;
            }
            if (word == "Define") {
                ContainerNode c;
                c.kind = ContainerNode::Kind::Define;
                c.name = ReadWord();
                if (c.name.empty() || !Consume('{')) {
                    error = "Define: expected name and '{'";
                    return false;
                }
                if (!ParseBlockChildren(c.children, nullptr)) return false;
                TopLevelItem item;
                item.kind = TopLevelItem::Kind::Container;
                item.containerIndex = doc.containers.size();
                doc.containers.push_back(std::move(c));
                doc.order.push_back(std::move(item));
                continue;
            }
            error = "unexpected top-level command \"" + word + "\"";
            return false;
        }
    }
};

} // namespace

bool ParseDocument(std::string_view text, Document& doc, std::string& error)
{
    Parser parser{text, 0, {}, true};
    if (!parser.ParseDocument(doc)) {
        error = parser.error;
        return false;
    }
    return true;
}

bool ParseControlText(std::string_view text, ControlNode& out, std::string& error, std::vector<SlotDef>* slots)
{
    Parser parser{text};
    if (!parser.ParseSingleControl(out, slots)) {
        error = parser.error;
        return false;
    }
    return true;
}

bool ParseDialogText(std::string_view text, ContainerNode& out, std::string& error)
{
    Parser parser{text};
    parser.SkipTrivia();
    if (parser.ReadWord() != "DialogItem" || !parser.ParseDialogItem(out)) {
        error = parser.error.empty() ? "expected DialogItem" : parser.error;
        return false;
    }
    parser.SkipTrivia();
    if (parser.pos < parser.text.size()) {
        error = "unexpected trailing text in dialog";
        return false;
    }
    return true;
}

} // namespace obl::gui_patch::detail
