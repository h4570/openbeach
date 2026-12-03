// Wide front-end backdrops: placement math, screen keys, the descriptor, and which frames and mods may show one.

#include "unit_test.h"

#include "game/ui/screen_backdrop_logic.h"

#include <filesystem>
#include <fstream>
#include <limits>
#include <string>
#include <vector>

using namespace obl::ui::screen_backdrop;

OBL_TEST_CASE("screen_backdrop.default_frame_is_centred_at_full_height")
{
    const Frame wide = DefaultFrame(1068, 600);
    OBL_CHECK_EQ(wide.x, 134.0);
    OBL_CHECK_EQ(wide.y, 0.0);
    OBL_CHECK_EQ(wide.width, 800.0);
    OBL_CHECK_EQ(wide.height, 600.0);
    const Frame tall = DefaultFrame(400, 400); // narrower than 4:3: the whole width
    OBL_CHECK_EQ(tall.x, 0.0);
    OBL_CHECK_EQ(tall.y, 50.0);
    OBL_CHECK_EQ(tall.width, 400.0);
    OBL_CHECK_EQ(tall.height, 300.0);
}

OBL_TEST_CASE("screen_backdrop.placement_lays_the_frame_on_the_presented_screen")
{
    // 800x600 in a 1280x720 window is presented at 160,0 960x720: a factor of 1.2 over the frame's pixels.
    const Placement at = Place(DefaultFrame(1100, 600), 1100, 600, 160, 0, 960, 720);
    OBL_CHECK_EQ(at.x, -20.0f);
    OBL_CHECK_EQ(at.y, 0.0f);
    OBL_CHECK_EQ(at.width, 1320.0f);
    OBL_CHECK_EQ(at.height, 720.0f);
    const Placement offset = Place({100, 50, 400, 300}, 1000, 400, 240, 0, 1440, 1080);
    OBL_CHECK_EQ(offset.x, -120.0f);
    OBL_CHECK_EQ(offset.y, -180.0f);
    OBL_CHECK_EQ(offset.width, 3600.0f);
    OBL_CHECK_EQ(offset.height, 1440.0f);
}

OBL_TEST_CASE("screen_backdrop.browser_canvas_extends_one_axis")
{
    const auto wide = BrowserCanvasSize(16.0 / 9);
    OBL_CHECK_EQ(wide.cx, 1066);
    OBL_CHECK_EQ(wide.cy, 600);
    const auto tall = BrowserCanvasSize(1);
    OBL_CHECK_EQ(tall.cx, 800);
    OBL_CHECK_EQ(tall.cy, 800);
    for (double aspect : {4.0 / 3, 0.0, std::numeric_limits<double>::quiet_NaN()}) {
        const auto frame = BrowserCanvasSize(aspect);
        OBL_CHECK_EQ(frame.cx, 800);
        OBL_CHECK_EQ(frame.cy, 600);
    }
    OBL_CHECK_EQ(BrowserCanvasSize(100).cx, 4096);
    OBL_CHECK_EQ(BrowserCanvasSize(0.01).cy, 4096);
}

OBL_TEST_CASE("screen_backdrop.descriptor")
{
    Frame frame;
    std::string error;
    OBL_CHECK(
            ParseFrame(R"({"format":"obl.screen_backdrop","version":1,"frame":{"x":10,"y":-2.5,"width":800,"height":600}})", frame, error));
    OBL_CHECK_EQ(frame.x, 10.0);
    OBL_CHECK_EQ(frame.y, -2.5);
    for (const char* bad : {"", "[]", R"({"format":"obl.screen_backdrop","version":2,"frame":{"x":0,"y":0,"width":8,"height":6}})",
                 R"({"format":"obl.screen_backdrop","version":1})", R"({"format":"obl.screen_backdrop","version":1,"frame":{"x":0,"y":0}})",
                 R"({"format":"obl.screen_backdrop","version":1,"frame":{"x":0,"y":0,"width":0,"height":6}})"})
        OBL_CHECK(!ParseFrame(bad, frame, error));
    OBL_CHECK_EQ(frame.x, 10.0); // a refused document leaves the frame alone
}

OBL_TEST_CASE("screen_backdrop.keys_and_the_front_end_size")
{
    OBL_CHECK_EQ(ScreenKey("L0Welcome.TGA"), std::string("l0welcome"));
    OBL_CHECK_EQ(ScreenKey("data/screens/loading_1.tga"), std::string("loading_1"));
    OBL_CHECK_EQ(ScreenKey("data\\screens\\title.tga"), std::string("title"));
    OBL_CHECK_EQ(ScreenKey("title.png"), std::string());
    OBL_CHECK_EQ(ScreenKey("a.b.tga"), std::string());
    OBL_CHECK(AllowedOnBuffer(800, 600));
    OBL_CHECK(!AllowedOnBuffer(1280, 720));
    OBL_CHECK(!AllowedOnBuffer(800, 480));
}

OBL_TEST_CASE("screen_backdrop.only_an_active_mod_provides_one")
{
    namespace fs = std::filesystem;
    const fs::path game = fs::temp_directory_path() / "obl_screen_backdrop_test";
    fs::remove_all(game);
    const auto touch = [&](const char* relative) {
        fs::create_directories((game / relative).parent_path());
        std::ofstream(game / relative) << "x";
    };
    touch("packs/l0/images/screens/title_wide.png");
    touch("mod/images/screens/title_wide.png");
    touch("mod-cache/first/images/screens/title_wide.png");
    touch("mods/first/images/screens/title_wide.json");
    touch("mods/second/images/screens/other_wide.png");

    OBL_CHECK(!FindModFiles(game, std::vector<std::string>{}, "title"));
    OBL_CHECK(!FindModFiles(game, std::vector<std::string>{"second"}, "title"));
    const auto first = FindModFiles(game, std::vector<std::string>{"first", "second"}, "title");
    OBL_CHECK(first.has_value());
    OBL_CHECK(first->picture == game / "mod-cache" / "first" / "images/screens/title_wide.png");
    OBL_CHECK(first->descriptor == game / "mods" / "first" / "images/screens/title_wide.json");
    touch("mods/second/images/screens/title_wide.png");
    const auto later = FindModFiles(game, std::vector<std::string>{"first", "second"}, "title");
    OBL_CHECK(later.has_value());
    OBL_CHECK(later->picture == game / "mods" / "second" / "images/screens/title_wide.png");
    OBL_CHECK(later->descriptor.empty());
    fs::remove_all(game);
}
