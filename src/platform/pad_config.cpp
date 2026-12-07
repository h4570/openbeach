#include "platform/pad_config.h"

#include "core/ini_file.h"

#include <charconv>
#include <optional>
#include <system_error>

namespace obl::platform {

namespace {

constexpr size_t kKernelButtons = 32; // js_event.number of a button
constexpr size_t kKernelAxes = 16; // js_event.number of an axis

std::optional<int> ParseNumber(std::string_view text)
{
    int value = 0;
    const char* begin = text.data();
    const char* end = text.data() + text.size();
    const auto [stop, error] = std::from_chars(begin, end, value);
    if (error != std::errc() || stop != end) return std::nullopt;
    return value;
}

bool ApplyButton(std::string_view name, std::string_view text, PadMapping& mapping, std::vector<std::string>& problems)
{
    const int index = FindPadButton(name);
    if (index < 0) return false;
    const std::optional<int> value = ParseNumber(text);
    if (!value || (*value < -1 || *value >= static_cast<int>(kKernelButtons))) {
        problems.push_back("[Buttons] " + std::string(name) + "=" + std::string(text) + " is not a button number");
        return true;
    }
    mapping.buttons[static_cast<size_t>(index)] = *value;
    return true;
}

bool ApplyAxis(std::string_view name, std::string_view text, PadMapping& mapping, std::vector<std::string>& problems)
{
    const std::optional<int> value = ParseNumber(text);
    if (!value || (*value < -1 || *value >= static_cast<int>(kKernelAxes))) {
        problems.push_back("[Axes] " + std::string(name) + "=" + std::string(text) + " is not an axis number");
        return true;
    }
    if (name == "HatX" || name == "HatY") {
        (name == "HatX" ? mapping.hatX : mapping.hatY) = *value;
        return true;
    }
    const int index = FindPadAxis(name);
    if (index < 0) return false;
    mapping.axes[static_cast<size_t>(index)] = *value;
    return true;
}

} // namespace

PadMapping::PadMapping()
{
    // The RG40XXV's numbers (the firmware's gamecontrollerdb): A 0, B 1, X 3, Y 2, SELECT 6, START 7, L1 4, R1 5, and L2/R2/L3/R3
    // on the buttons the stock firmware gives them. The D-pad is a hat; its buttons stay -1.
    buttons = {0, 1, 3, 2, 7, 6, 4, 8, 10, 5, 9, 11, -1, -1, -1, -1};
    axes = {0, 1, 2, 3, -1, -1};
    hatX = 4;
    hatY = 5;
}

bool ParsePadMapping(std::string_view text, PadMapping& mapping, std::vector<std::string>& problems)
{
    static constexpr std::string_view kButtonNames[] = {
            "A", "B", "X", "Y", "Start", "Back", "L1", "L2", "L3", "R1", "R2", "R3", "Up", "Down", "Left", "Right"};
    static constexpr std::string_view kAxisNames[] = {"LeftX", "LeftY", "RightX", "RightY", "L2", "R2", "HatX", "HatY"};
    // The sections take the pad events' names too ("PadA", "PadLeftX"), so a reader can copy a name from a script event.
    const auto find = [&](std::string_view section, std::string_view name) -> std::optional<std::string> {
        if (std::optional<std::string> value = ini::Find(text, section, name)) return value;
        std::string prefixed = "Pad";
        prefixed += name;
        return ini::Find(text, section, prefixed);
    };
    bool found = false;
    for (std::string_view name : kButtonNames) {
        if (const std::optional<std::string> value = find("Buttons", name)) found = ApplyButton(name, *value, mapping, problems) || found;
    }
    // The shoulder and trigger aliases a gamepad's own labels use ("LB", "RT") name the same buttons.
    for (std::string_view alias : {"LB", "RB", "LT", "RT", "Select"}) {
        if (const std::optional<std::string> value = find("Buttons", alias)) found = ApplyButton(alias, *value, mapping, problems) || found;
    }
    for (std::string_view name : kAxisNames) {
        if (const std::optional<std::string> value = find("Axes", name)) found = ApplyAxis(name, *value, mapping, problems) || found;
    }
    return found;
}

} // namespace obl::platform
