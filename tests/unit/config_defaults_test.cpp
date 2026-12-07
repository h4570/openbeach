// The frame cap a build uses when openbeach.ini has no [Display] MaxFps (src/core/config.h): the desktop keeps 60, the browser
// build follows the display refresh rate, because there is no launcher there to change it and the animation frame is the clock.

#include "unit_test.h"

#include "core/config.h"

using namespace obl;

OBL_TEST_CASE("config.default_max_fps_follows_the_host")
{
    OBL_CHECK_EQ(config::kMatchDisplayFps, -1);
    OBL_CHECK_EQ(config::kDesktopDefaultMaxFps, 60);
    // Both sides of the choice, so a test on either host covers the browser build too.
    OBL_CHECK_EQ(config::DefaultMaxFps(false), config::kDesktopDefaultMaxFps);
    OBL_CHECK_EQ(config::DefaultMaxFps(true), config::kMatchDisplayFps);
    OBL_CHECK_EQ(config::kDefaultMaxFps, config::DefaultMaxFps(config::kBrowserBuild));
#ifdef __EMSCRIPTEN__
    OBL_CHECK_EQ(config::kDefaultMaxFps, config::kMatchDisplayFps);
#else
    OBL_CHECK_EQ(config::kDefaultMaxFps, 60);
#endif
    // The settings the game reads without a file start at that default.
    OBL_CHECK_EQ(config::Settings{}.maxFps, config::kDefaultMaxFps);
}
