#include "game/ui/bar_layout.h"
#include "game/ui/gui_script.h"

#include "unit_test.h"

namespace {

namespace bar = obl::bar_layout;

struct Restore {
    ~Restore() { bar::Reset(); }
};

} // namespace

OBL_TEST_CASE("bar_layout.nothing_set_changes_nothing")
{
    const Restore restore;
    int x = 50, y = 60;
    bar::ToBar(x, y);
    OBL_CHECK(!bar::Overridden() && x == 50 && y == 60 && bar::MapTrim(88) == 88);
}

OBL_TEST_CASE("bar_layout.an_offset_moves_the_pointer_back_and_gives_the_map_the_whole_screen")
{
    const Restore restore;
    bar::Current().dx = 240;
    bar::Current().dy = -10;
    int x = 298, y = 679;
    bar::ToBar(x, y);
    OBL_CHECK(bar::Overridden() && x == 58 && y == 689 && bar::MapTrim(88) == 0);
}

OBL_TEST_CASE("bar_layout.a_hidden_bar_is_nowhere_under_the_pointer")
{
    const Restore restore;
    bar::Current().hidden = true;
    int x = 298, y = 689;
    bar::ToBar(x, y);
    OBL_CHECK(bar::Overridden() && x == bar::kNowhere && y == bar::kNowhere && bar::MapTrim(88) == 0);
}

OBL_TEST_CASE("bar_layout.the_moved_picture_is_clipped_to_the_screen")
{
    const auto right = bar::Clip(1280, 720, 240, 44);
    OBL_REQUIRE(right.has_value());
    OBL_CHECK(right->dst[0] == 240 && right->dst[1] == 44);
    OBL_CHECK(right->src[0] == 0 && right->src[1] == 0 && right->src[2] == 1040 && right->src[3] == 676);
    const auto left = bar::Clip(1280, 720, -100, -20);
    OBL_REQUIRE(left.has_value());
    OBL_CHECK(left->dst[0] == 0 && left->dst[1] == 0);
    OBL_CHECK(left->src[0] == 100 && left->src[1] == 20 && left->src[2] == 1280 && left->src[3] == 720);
    OBL_CHECK(!bar::Clip(1280, 720, 1280, 0) && !bar::Clip(1280, 720, -1280, 0));
    OBL_CHECK(!bar::Clip(1280, 720, 0, 720) && !bar::Clip(1280, 720, 0, -720));
}

OBL_TEST_CASE("bar_layout.width_overrides_layout_width_and_map_trim")
{
    const Restore restore;
    OBL_CHECK(bar::LayoutWidth(1280) == 1280 && !bar::Overridden() && bar::MapTrim(88) == 88);
    bar::Current().width = 800;
    OBL_CHECK(bar::LayoutWidth(1280) == 800 && bar::Overridden() && bar::MapTrim(88) == 0);
    // Clamped to the screen width on narrower displays.
    OBL_CHECK(bar::LayoutWidth(640) == 640);
    bar::Reset();
    OBL_CHECK(bar::LayoutWidth(1280) == 1280 && !bar::Overridden() && bar::MapTrim(88) == 88);
}

OBL_TEST_CASE("bar_layout.a_balloon_follows_the_ticker_strip")
{
    // Scrolling: the right edge moved from 900 to 420; resting: the left edge moved from 300 to 200.
    OBL_CHECK(bar::BalloonShift(300, 900, 200, 420, true) == -480);
    OBL_CHECK(bar::BalloonShift(300, 900, 200, 420, false) == -100);
    OBL_CHECK(bar::BalloonShift(300, 900, 300, 900, true) == 0);
}

OBL_TEST_CASE("bar_layout.gui_script_anchors_follow_bar_width")
{
    const Restore restore;
    const auto resolve = [](const char* spec, int screenW, int screenH) {
        obl::gui_script::Cursor cursor{spec, 0};
        obl::gui_script::Bounds out{};
        OBL_REQUIRE(obl::gui_script::ReadBounds(cursor, out, bar::LayoutWidth(screenW), screenH) == obl::gui_script::BoundsResult::Ok);
        return out;
    };
    // At 1280x720 without override, BR anchors to 1280 and BS stretches across the gap.
    const auto wideRight = resolve("BR108, 32, 8, 8)", 1280, 720);
    OBL_CHECK(wideRight.x0 == 1172 && wideRight.x1 == 1272 && wideRight.y0 == 688 && wideRight.y1 == 712);
    const auto wideFiller = resolve("BS568, 94, 232, 0)", 1280, 720);
    OBL_CHECK(wideFiller.x0 == 568 && wideFiller.x1 == 1048 && wideFiller.y0 == 626 && wideFiller.y1 == 720);

    // At 800 wide, BR pulls in to 800 and BS collapses to zero width.
    bar::Current().width = 800;
    const auto naturalRight = resolve("BR108, 32, 8, 8)", 1280, 720);
    OBL_CHECK(naturalRight.x0 == 692 && naturalRight.x1 == 792 && naturalRight.y0 == 688 && naturalRight.y1 == 712);
    const auto naturalFiller = resolve("BS568, 94, 232, 0)", 1280, 720);
    OBL_CHECK(naturalFiller.x0 == 568 && naturalFiller.x1 == 568 && naturalFiller.y0 == 626 && naturalFiller.y1 == 720);
}
