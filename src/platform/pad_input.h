#pragma once

// The pad's buttons and axes as the engine names them, without SDL calls or game state. A pad's buttons become the Pad* keys of
// core/key_code.h (bindings and scripts see them like any key); its axes are presentation events and the default stick-as-mouse
// motion (docs/architecture/input.md, docs/modding/reference/scripting.md).

#include "core/key_code.h"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace obl::platform {

// The order of the Xbox layout SDL and the controller databases use: A south, B east, X west, Y north.
enum class PadButton : uint8_t { A, B, X, Y, Start, Back, L1, L2, L3, R1, R2, R3, Up, Down, Left, Right, Count };
enum class PadAxis : uint8_t { LeftX, LeftY, RightX, RightY, L2, R2, Count };

inline constexpr size_t kPadButtonCount = static_cast<size_t>(PadButton::Count);
inline constexpr size_t kPadAxisCount = static_cast<size_t>(PadAxis::Count);

// The pad of one update: buttons held, axes normalised. Sticks run -1..1, triggers 0..1 (released to fully pressed).
struct PadState {
    std::array<bool, kPadButtonCount> buttons{};
    std::array<double, kPadAxisCount> axes{};
};

// The button as scripts, [Keys] and mod.json name it ("PadA", "PadLeft").
std::string_view PadButtonName(PadButton button);
// The axis as a script's on_input names it ("PadLeftX", "PadL2").
std::string_view PadAxisName(PadAxis axis);

// The button's key code, so a pad press reaches [Keys], actions and on_input through the key state map.
input::KeyCode PadKeyCode(PadButton button);

// The button or axis with that name, ignoring case and the "Pad" prefix; -1 when there is none. "LB"/"LT"/"RB"/"RT" are the
// shoulder and trigger aliases of key_names.cpp.
int FindPadButton(std::string_view name);
int FindPadAxis(std::string_view name);

} // namespace obl::platform
