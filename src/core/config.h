#pragma once

#include "core/char16.h"
#include <string>

namespace obl::config {

inline constexpr int kMatchDisplayFps = -1;
inline constexpr int kDesktopDefaultMaxFps = 60;

// The browser build has no launcher to change [Display] MaxFps, and its main loop already runs on the animation frame at the
// display's rate, so it follows the refresh rate instead of holding the desktop's 60.
#ifdef __EMSCRIPTEN__
inline constexpr bool kBrowserBuild = true;
#else
inline constexpr bool kBrowserBuild = false;
#endif

// The cap a build uses when openbeach.ini has no [Display] MaxFps. A parameter rather than the constant alone, so a test on
// either host checks both sides of the choice.
constexpr int DefaultMaxFps(bool browserBuild)
{
    return browserBuild ? kMatchDisplayFps : kDesktopDefaultMaxFps;
}

inline constexpr int kDefaultMaxFps = DefaultMaxFps(kBrowserBuild);

struct Settings {
    bool windowed = true; // [Display] Windowed
    bool confineMouse = true; // [Display] ConfineMouse
    bool playIntroMovie = true; // [Intro] PlayMovie
    int maxFps = kDefaultMaxFps; // [Display] MaxFps (0 = unlimited, -1 = match display)
    bool vsync = false; // [Display] VSync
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
