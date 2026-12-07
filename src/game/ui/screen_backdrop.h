#pragma once

#include "game/ui/screen_backdrop_logic.h"

#include <cstdint>
#include <vector>

// Which front-end screen the frame being drawn shows, and the active mods' wide picture for it (screen_backdrop_logic.h has
// the rules). The presenter draws it behind the 800x600 frame; nothing in the game reads it back.
namespace obl::ui::screen_backdrop {

struct Picture {
    unsigned id = 0; // changes with every decoded picture, so the presenter knows when to upload again
    int width = 0, height = 0;
    std::vector<uint8_t> rgba;
    Frame frame;
};

// Once per rendered game frame, after the GUI's update: outside the world the screen is the topmost open full-screen dialog's
// picture, in the world there is none. While one such dialog replaces another, the last screen stays.
void NoteRenderedFrame(bool inWorld);
// A screen picture drawn straight into the back buffer (a loading screen); it holds until the next rendered game frame.
void NoteFullscreenPicture(const char* path);
// The backdrop of the noted screen; null without one.
const Picture* Current();

} // namespace obl::ui::screen_backdrop
