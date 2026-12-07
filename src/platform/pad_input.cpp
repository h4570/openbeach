#include "platform/pad_input.h"

#include "core/ascii_case.h"

namespace obl::platform {

namespace {

constexpr std::string_view kButtonNames[kPadButtonCount] = {"PadA", "PadB", "PadX", "PadY", "PadStart", "PadBack", "PadL1", "PadL2",
        "PadL3", "PadR1", "PadR2", "PadR3", "PadUp", "PadDown", "PadLeft", "PadRight"};
constexpr std::string_view kAxisNames[kPadAxisCount] = {"PadLeftX", "PadLeftY", "PadRightX", "PadRightY", "PadL2", "PadR2"};

} // namespace

std::string_view PadButtonName(PadButton button)
{
    const auto index = static_cast<size_t>(button);
    return index < kPadButtonCount ? kButtonNames[index] : std::string_view();
}

std::string_view PadAxisName(PadAxis axis)
{
    const auto index = static_cast<size_t>(axis);
    return index < kPadAxisCount ? kAxisNames[index] : std::string_view();
}

input::KeyCode PadKeyCode(PadButton button)
{
    switch (button) {
    case PadButton::A: return input::KeyCode::PadA;
    case PadButton::B: return input::KeyCode::PadB;
    case PadButton::X: return input::KeyCode::PadX;
    case PadButton::Y: return input::KeyCode::PadY;
    case PadButton::Start: return input::KeyCode::PadStart;
    case PadButton::Back: return input::KeyCode::PadBack;
    case PadButton::L1: return input::KeyCode::PadL1;
    case PadButton::L2: return input::KeyCode::PadL2;
    case PadButton::L3: return input::KeyCode::PadL3;
    case PadButton::R1: return input::KeyCode::PadR1;
    case PadButton::R2: return input::KeyCode::PadR2;
    case PadButton::R3: return input::KeyCode::PadR3;
    case PadButton::Up: return input::KeyCode::PadUp;
    case PadButton::Down: return input::KeyCode::PadDown;
    case PadButton::Left: return input::KeyCode::PadLeft;
    case PadButton::Right: return input::KeyCode::PadRight;
    case PadButton::Count: break;
    }
    return input::KeyCode::None;
}

int FindPadButton(std::string_view name)
{
    // A name without "Pad" is the gamepad's own label ("A", "L1") and is taken as such; "LB"/"LT"/"RB"/"RT" are the aliases
    // core/key_names.cpp gives the same buttons, with or without the "Pad" prefix.
    std::string_view bare = name;
    if (bare.size() > 3 && ascii::EqualsNoCase(bare.substr(0, 3), "Pad")) bare = bare.substr(3);
    static constexpr std::string_view kAliases[][2] = {{"LB", "L1"}, {"RB", "R1"}, {"LT", "L2"}, {"RT", "R2"}, {"Select", "Back"}};
    for (const auto& [alias, shortName] : kAliases) {
        if (!ascii::EqualsNoCase(bare, alias)) continue;
        bare = shortName;
        break;
    }
    for (size_t i = 0; i < kPadButtonCount; ++i) {
        if (ascii::EqualsNoCase(bare, kButtonNames[i])) return static_cast<int>(i);
        const std::string_view shortButton = kButtonNames[i].substr(3); // without "Pad"
        if (ascii::EqualsNoCase(bare, shortButton)) return static_cast<int>(i);
    }
    return -1;
}

int FindPadAxis(std::string_view name)
{
    std::string_view bare = name;
    if (bare.size() > 3 && ascii::EqualsNoCase(bare.substr(0, 3), "Pad")) bare = bare.substr(3);
    for (size_t i = 0; i < kPadAxisCount; ++i) {
        if (ascii::EqualsNoCase(bare, kAxisNames[i])) return static_cast<int>(i);
        const std::string_view shortName = kAxisNames[i].substr(3);
        if (ascii::EqualsNoCase(bare, shortName)) return static_cast<int>(i);
    }
    return -1;
}

} // namespace obl::platform
