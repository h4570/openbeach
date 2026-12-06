#include "game/ui/gui_patch.h"
#include "game/ui/gui_patch_internal.h"

#include "core/ascii_case.h"
#include "core/mod_names.h"
#include "core/pack_path.h"
#include "formats/data_patch.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <limits>
#include <unordered_set>

namespace obl::gui_patch {

using namespace detail;

namespace {

bool IsFile(const std::filesystem::path& path)
{
    std::error_code ec;
    return std::filesystem::is_regular_file(path, ec);
}

std::string ModNameFromPatchPath(const std::filesystem::path& file)
{
    return file.parent_path().parent_path().filename().string();
}

} // namespace

std::span<const std::string_view> PatchOperations()
{
    return detail::kPatchOperations;
}

std::span<const std::string_view> PatchControlTypes()
{
    return detail::kPatchControlTypes;
}

std::span<const std::string_view> ModReferencePrefixes()
{
    return kModReferencePrefixNames;
}

bool ParseAnchor(std::string_view name, Anchor& out)
{
    if (name == "left") {
        out = Anchor::Left;
        return true;
    }
    if (name == "right") {
        out = Anchor::Right;
        return true;
    }
    if (name == "top") {
        out = Anchor::Top;
        return true;
    }
    if (name == "bottom") {
        out = Anchor::Bottom;
        return true;
    }
    if (name == "center" || name == "centre") {
        out = Anchor::Center;
        return true;
    }
    if (name == "center_x" || name == "centre_x") {
        out = Anchor::CenterX;
        return true;
    }
    if (name == "center_y" || name == "centre_y") {
        out = Anchor::CenterY;
        return true;
    }
    if (name == "top_left") {
        out = Anchor::TopLeft;
        return true;
    }
    if (name == "top_right") {
        out = Anchor::TopRight;
        return true;
    }
    if (name == "bottom_left") {
        out = Anchor::BottomLeft;
        return true;
    }
    if (name == "bottom_right") {
        out = Anchor::BottomRight;
        return true;
    }
    if (name == "stretch") {
        out = Anchor::Stretch;
        return true;
    }
    if (name == "stretch_x") {
        out = Anchor::StretchX;
        return true;
    }
    if (name == "stretch_y") {
        out = Anchor::StretchY;
        return true;
    }
    return false;
}

Rect ApplyAnchor(Rect rect, Anchor anchor, int32_t refW, int32_t refH, int32_t targetW, int32_t targetH)
{
    const int32_t w = rect.x1 - rect.x0;
    const int32_t h = rect.y1 - rect.y0;
    Rect r = rect;

    switch (anchor) {
    case Anchor::Right:
    case Anchor::TopRight:
    case Anchor::BottomRight: {
        const int32_t rightMargin = refW - rect.x1;
        r.x1 = targetW - rightMargin;
        r.x0 = r.x1 - w;
        break;
    }
    case Anchor::Center:
    case Anchor::CenterX:
        r.x0 = (targetW - w) / 2;
        r.x1 = r.x0 + w;
        break;
    case Anchor::Stretch:
    case Anchor::StretchX:
        if (rect.x0 == 0 && rect.x1 >= refW) {
            r.x0 = 0;
            r.x1 = targetW;
        } else {
            const int32_t rightMargin = std::max<int32_t>(0, refW - rect.x1);
            r.x0 = rect.x0;
            r.x1 = std::max<int32_t>(r.x0, targetW - rightMargin);
        }
        break;
    default: break;
    }

    switch (anchor) {
    case Anchor::Bottom:
    case Anchor::BottomLeft:
    case Anchor::BottomRight: {
        const int32_t bottomMargin = refH - rect.y1;
        r.y1 = targetH - bottomMargin;
        r.y0 = r.y1 - h;
        break;
    }
    case Anchor::Center:
    case Anchor::CenterY:
        r.y0 = (targetH - h) / 2;
        r.y1 = r.y0 + h;
        break;
    case Anchor::Stretch:
    case Anchor::StretchY:
        if (rect.y0 == 0 && rect.y1 >= refH) {
            r.y0 = 0;
            r.y1 = targetH;
        } else {
            const int32_t bottomMargin = std::max<int32_t>(0, refH - rect.y1);
            r.y0 = rect.y0;
            r.y1 = std::max<int32_t>(r.y0, targetH - bottomMargin);
        }
        break;
    default: break;
    }

    return r;
}

bool IsModAction(std::string_view action)
{
    return action.starts_with(kModActionPrefix);
}

bool ValidateModAction(
        std::string_view action, std::span<const std::string> activeMods, std::string& modId, std::string& event, std::string& error)
{
    if (!IsModAction(action)) {
        error = "action \"" + std::string(action) + "\" is not a Mod:<id>.<event> action";
        return false;
    }
    const std::string_view rest = action.substr(kModActionPrefix.size());
    const size_t dot = rest.find('.');
    if (dot == std::string_view::npos || dot == 0 || dot + 1 >= rest.size()) {
        error = "invalid mod action \"" + std::string(action) + "\" (expected Mod:<id>.<event>)";
        return false;
    }
    const std::string_view id = rest.substr(0, dot);
    const std::string_view ev = rest.substr(dot + 1);
    if (!mod_names::IsId(id)) {
        error = "mod action \"" + std::string(action) + "\": \"" + std::string(id) + "\" is not a valid mod id";
        return false;
    }
    for (char c : ev) {
        if (!IsIdentChar(c)) {
            error = "mod action \"" + std::string(action) + "\": invalid event name \"" + std::string(ev) + "\"";
            return false;
        }
    }
    const bool active = std::any_of(activeMods.begin(), activeMods.end(), [&](const std::string& m) { return m == id; });
    if (!active) {
        error = "action \"" + std::string(action) + "\" references mod \"" + std::string(id) + "\", which is not active";
        return false;
    }
    modId.assign(id);
    event.assign(ev);
    return true;
}

bool IsModWorldAction(std::string_view action)
{
    return action.starts_with(kModWorldActionPrefix);
}

bool ParseModWorldAction(std::string_view action, std::string& modId, std::string& worldAction, int32_t& value, std::string& error)
{
    const std::string text(action);
    if (!IsModWorldAction(action)) {
        error = "action \"" + text + "\" is not a ModWorld:<id>.<action>=<value> action";
        return false;
    }
    const std::string_view rest = action.substr(kModWorldActionPrefix.size());
    const size_t dot = rest.find('.');
    const size_t equals = rest.find('=');
    if (dot == std::string_view::npos || equals == std::string_view::npos || dot == 0 || dot + 1 >= equals || equals + 1 >= rest.size()) {
        error = "invalid mod world action \"" + text + "\" (expected ModWorld:<id>.<action>=<value>)";
        return false;
    }
    const std::string_view id = rest.substr(0, dot);
    const std::string_view name = rest.substr(dot + 1, equals - dot - 1);
    const std::string number(rest.substr(equals + 1));
    if (!mod_names::IsId(id)) {
        error = "mod world action \"" + text + "\": \"" + std::string(id) + "\" is not a valid mod id";
        return false;
    }
    if (!mod_names::IsId(name)) {
        error = "mod world action \"" + text + "\": invalid action id \"" + std::string(name) + "\"";
        return false;
    }
    char* end = nullptr;
    errno = 0;
    const long long parsed = std::strtoll(number.c_str(), &end, 10);
    if (end == number.c_str() || *end != '\0' || errno == ERANGE || parsed < INT32_MIN || parsed > INT32_MAX) {
        error = "mod world action \"" + text + "\": \"" + number + "\" is not a 32-bit integer";
        return false;
    }
    modId.assign(id);
    worldAction.assign(name);
    value = static_cast<int32_t>(parsed);
    return true;
}

bool ValidateModWorldAction(std::string_view action, std::span<const std::string> activeMods, std::string& modId, std::string& worldAction,
        int32_t& value, std::string& error)
{
    if (!ParseModWorldAction(action, modId, worldAction, value, error)) return false;
    if (std::none_of(activeMods.begin(), activeMods.end(), [&](const std::string& m) { return m == modId; })) {
        error = "action \"" + std::string(action) + "\" references mod \"" + modId + "\", which is not active";
        return false;
    }
    return true;
}

bool IsHireStaffAction(std::string_view action)
{
    return action.starts_with("HireStaff:");
}

bool ParseHireStaffAction(std::string_view action, std::string& staffKey, std::string& error)
{
    const std::string text(action);
    if (!IsHireStaffAction(action)) {
        error = "action \"" + text + "\" is not a HireStaff:<staff_key> action";
        return false;
    }
    const std::string_view key = action.substr(10);
    if (key.empty() ||
            key.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789_-") != std::string_view::npos) {
        error = "invalid hire staff action \"" + text + "\" (expected HireStaff:<staff_key>)";
        return false;
    }
    staffKey.assign(key);
    return true;
}

bool DeriveControlIds(std::string_view scriptText, std::vector<std::string>& ids, std::string& error)
{
    error.clear();
    ids.clear();
    Document doc;
    if (!ParseDocument(scriptText, doc, error)) return false;
    ControlIds seen;
    return AssignDocumentIds(doc, seen, ids, error);
}

void ReadControlNames(std::string_view scriptText, std::vector<ControlBinding>& bindings)
{
    bindings.clear();
    Document doc;
    ControlIds seenIds;
    std::vector<std::string> derived;
    std::string error;
    if (ParseDocument(scriptText, doc, error) && AssignDocumentIds(doc, seenIds, derived, error, &doc.ambiguousIds))
        CollectBindings(doc, bindings, true);
}

bool ApplyPatches(std::string_view baseScriptText, std::span<const PatchSource> patches, std::span<const std::string> activeMods,
        int32_t screenWidth, int32_t screenHeight, ApplyResult& out, std::string& error, std::vector<std::string>* errors, int32_t barWidth)
{
    error.clear();
    out = {};
    Document doc;
    if (!ParseDocument(baseScriptText, doc, error)) {
        error = "base GUI layout: " + error;
        return false;
    }
    ControlIds seenIds;
    std::vector<std::string> derived;
    if (!AssignDocumentIds(doc, seenIds, derived, error, &doc.ambiguousIds)) {
        error = "base GUI layout: " + error;
        return false;
    }
    for (const auto& patch : patches) {
        if (!errors) {
            if (!ApplySinglePatch(patch, doc, seenIds, activeMods, error)) return false;
            continue;
        }
        auto candidate = doc;
        auto candidateIds = seenIds;
        if (ApplySinglePatch(patch, candidate, candidateIds, activeMods, error)) {
            doc = std::move(candidate);
            seenIds = std::move(candidateIds);
        } else {
            errors->push_back(error);
        }
    }
    ResolveSlotsAndAnchors(doc, screenWidth, screenHeight, barWidth);
    EmitDocument(doc, out);
    return true;
}

std::vector<std::filesystem::path> FindPatchFiles(const std::filesystem::path& pack, std::string_view layout)
{
    std::vector<std::filesystem::path> files;
    const std::filesystem::path relative = std::filesystem::path("gui") / (std::string(layout) + ".patch.json");
    const auto layers = pack_path::Layers(pack);
    for (auto layer = layers.rbegin(); layer != layers.rend(); ++layer) {
        const auto candidate = *layer / relative;
        // gui/object_browser.patch.json and the like are JSON data patches (formats/data_patch.h), not layout patches.
        if (IsFile(candidate) && data_patch::PatchFormat(candidate) == data_patch::kGuiPatchFormat) files.push_back(candidate);
    }
    return files;
}

bool ApplyPackPatches(const std::filesystem::path& pack, std::string_view layout, std::string_view baseScriptText,
        std::span<const std::string> activeMods, int32_t screenWidth, int32_t screenHeight, ApplyResult& out, std::string& error,
        std::span<const PatchSource> leading, std::vector<std::string>* errors, int32_t barWidth)
{
    error.clear();
    out = {};
    const auto files = FindPatchFiles(pack, layout);
    if (files.empty() && leading.empty()) {
        out.scriptText.assign(baseScriptText);
        return true;
    }
    std::vector<PatchSource> sources(leading.begin(), leading.end());
    sources.reserve(leading.size() + files.size());
    for (const auto& file : files) {
        std::ifstream in(file, std::ios::binary);
        if (!in) {
            error = "mod \"" + ModNameFromPatchPath(file) + "\" (" + file.string() + "): cannot open";
            return false;
        }
        PatchSource src;
        src.modId = ModNameFromPatchPath(file);
        src.file = file.string();
        src.jsonText.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        sources.push_back(std::move(src));
    }
    return ApplyPatches(baseScriptText, sources, activeMods, screenWidth, screenHeight, out, error, errors, barWidth);
}

} // namespace obl::gui_patch
