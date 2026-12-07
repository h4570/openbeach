#pragma once

// The kernel joystick numbers of the handheld build's pad, read from pad.ini (docs/build/handheld.md), without SDL calls or game
// state: the RG40XXV's firmware and every other Linux pad number their buttons and axes differently, and the file lets a player
// or a port say how. The SDL builds take their mappings from SDL's gamecontrollerdb.txt instead.

#include "platform/pad_input.h"

#include <array>
#include <string>
#include <string_view>
#include <vector>

namespace obl::platform {

// A button or axis the pad has, or -1 for one it lacks. `buttons`/`axes` index the kernel arrays (32 buttons, 16 axes).
struct PadMapping {
    std::array<int, kPadButtonCount> buttons;
    std::array<int, kPadAxisCount> axes;
    int hatX = 4; // the D-pad as a hat axis, as the RG40XXV reports it
    int hatY = 5;
    PadMapping(); // the handheld defaults when no pad.ini says otherwise
};

// Reads the [Buttons] and [Axes] sections of a pad.ini text into `mapping`: "A=0", "L1=4", "LeftX=0", "HatX=4", "-1" for none.
// Absent entries keep their value; an unknown name is ignored, and a number the kernel arrays cannot hold is skipped and named in
// `problems` (one line per problem). Returns false when the text held no known entry at all.
bool ParsePadMapping(std::string_view text, PadMapping& mapping, std::vector<std::string>& problems);

} // namespace obl::platform
