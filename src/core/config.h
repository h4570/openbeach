#pragma once

#include "core/char16.h"
#include <string>

namespace obl::config {

struct Settings {
    bool windowed = true; // [Display] Windowed
    bool confineMouse = true; // [Display] ConfineMouse
    bool playIntroMovie = true; // [Intro] PlayMovie
    int maxFps = 60; // [Display] MaxFps (0 = unlimited)
    double scale = 1.0; // [Display] Scale (1..4, window size only)
    std::string mods; // [Mods] Active: comma separated mod ids in load order (docs/modding/reference/mods.md); OBL_MODS replaces it
    bool modDev = false; // [Mods] Dev: reload edited mods in a windowed game
    bool profile = false; // [Debug] Profile
    int profileHitchMs = 0;
    int profileSummarySec = 10;
    int profileTraceFrames = 0;
    // OBL_HEADLESS (launcher --headless <replay|script>): no window, renderer output, audio or input devices
    // (docs/architecture/headless/index.md). Not an ini key. With OBL_SCRIPT as well the headless loop runs that test script
    // (headlessScript) instead of a replay.
    bool headless = false;
    bool headlessScript = false;
    Text16 headlessReplay;
};

// Loads openbeach.ini from the game directory; writes a default file if it does not exist.
void Load(const Text16& gameDirectory, bool createDefaults = true);

const Settings& Get();

// Alt+Enter: switches between the window and fullscreen and stores the choice in openbeach.ini for the next start.
void SetWindowed(bool windowed);

} // namespace obl::config
