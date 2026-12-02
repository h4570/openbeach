#include "game/ui/bar_layout.h"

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
