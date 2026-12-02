// Letterbox geometry shared by the SDL/GDI presenters, the local cursor and mouse mapping.

#include "core/char16.h"
#include "unit_test.h"

#include "game/ui/display_geometry.h"

#include <initializer_list>
#include <vector>

using namespace obl::ui;

OBL_TEST_CASE("geometry.image_rect_exact_scale")
{
    obl::screen::Rect r = ImageRect(800, 600, 1200, 900);
    OBL_CHECK_EQ(r.left, 0);
    OBL_CHECK_EQ(r.top, 0);
    OBL_CHECK_EQ(r.right, 1200);
    OBL_CHECK_EQ(r.bottom, 900);
}

OBL_TEST_CASE("geometry.image_rect_pillarbox_and_letterbox")
{
    obl::screen::Rect wide = ImageRect(800, 600, 1920, 1080); // 1440x1080, bars left and right
    OBL_CHECK_EQ(wide.left, 240);
    OBL_CHECK_EQ(wide.right, 1680);
    OBL_CHECK_EQ(wide.top, 0);
    OBL_CHECK_EQ(wide.bottom, 1080);

    obl::screen::Rect tall = ImageRect(800, 600, 800, 1000); // 800x600, bars top and bottom
    OBL_CHECK_EQ(tall.left, 0);
    OBL_CHECK_EQ(tall.right, 800);
    OBL_CHECK_EQ(tall.top, 200);
    OBL_CHECK_EQ(tall.bottom, 800);
}

OBL_TEST_CASE("geometry.image_rect_degenerate_sizes")
{
    // A minimised window reports a 0x0 client area; the rect must stay non-empty (no division by zero later).
    obl::screen::Rect r = ImageRect(800, 600, 0, 0);
    OBL_CHECK(r.right > r.left);
    OBL_CHECK(r.bottom > r.top);
}

OBL_TEST_CASE("geometry.game_client_roundtrip")
{
    const DisplaySize games[] = {{800, 600}, {1024, 768}, {1280, 1024}};
    const DisplaySize outputs[] = {{800, 600}, {1000, 750}, {1200, 900}, {1920, 1080}, {1000, 1000}, {3840, 2160}};
    for (DisplaySize game : games) {
        for (DisplaySize output : outputs) {
            obl::screen::Rect image = ImageRect(game.cx, game.cy, output.cx, output.cy);
            if (image.right - image.left < game.cx) continue; // shrinking cannot round-trip every pixel
            for (int x = 0; x < game.cx; ++x) {
                DisplayPoint client = MapGameToClient({x, 0}, game, image);
                DisplayPoint back = MapClientToGame(client, game, image);
                if (back.x != x) {
                    OBL_CHECK_EQ(back.x, x);
                    return;
                }
            }
            for (int y = 0; y < game.cy; ++y) {
                DisplayPoint back = MapClientToGame(MapGameToClient({0, y}, game, image), game, image);
                if (back.y != y) {
                    OBL_CHECK_EQ(back.y, y);
                    return;
                }
            }
        }
    }
}

OBL_TEST_CASE("geometry.client_outside_image_stays_outside")
{
    // Clicks on the bars must not land on an edge control of the game.
    DisplaySize game{800, 600};
    obl::screen::Rect image = ImageRect(800, 600, 1920, 1080);
    OBL_CHECK(MapClientToGame({image.left - 1, 500}, game, image).x < 0);
    OBL_CHECK(MapClientToGame({image.right, 500}, game, image).x >= game.cx);
    OBL_CHECK_EQ(MapClientToGame({image.left, 0}, game, image).x, 0);
    OBL_CHECK_EQ(MapClientToGame({image.right - 1, 1079}, game, image).x, 799);
    OBL_CHECK_EQ(MapClientToGame({image.right - 1, 1079}, game, image).y, 599);
}

OBL_TEST_CASE("geometry.client_screen_edge_reaches_game_edge")
{
    // An 800x600 game on a 1920x1080 monitor: the pointer stops on the monitor's outermost columns, in the bars, where the
    // map would never scroll. Those columns move onto the game's edge pixels; one column further in stays a bar.
    DisplaySize game{800, 600}, client{1920, 1080};
    obl::screen::Rect wide = ImageRect(800, 600, 1920, 1080);
    DisplayPoint left = MapClientToGame(SnapClientEdgeToImage({0, 540}, client, wide), game, wide);
    OBL_CHECK_EQ(left.x, 0);
    OBL_CHECK_EQ(left.y, 300);
    OBL_CHECK_EQ(MapClientToGame(SnapClientEdgeToImage({1919, 540}, client, wide), game, wide).x, 799);
    OBL_CHECK(MapClientToGame(SnapClientEdgeToImage({1, 540}, client, wide), game, wide).x < 0);
    OBL_CHECK(MapClientToGame(SnapClientEdgeToImage({1918, 540}, client, wide), game, wide).x >= game.cx);

    // Bars above and below (a 16:9 game on a 16:10 monitor) move the outermost rows the same way.
    DisplaySize wideGame{1600, 900}, tallClient{2560, 1600};
    obl::screen::Rect tall = ImageRect(1600, 900, 2560, 1600);
    OBL_CHECK_EQ(MapClientToGame(SnapClientEdgeToImage({1280, 0}, tallClient, tall), wideGame, tall).y, 0);
    OBL_CHECK_EQ(MapClientToGame(SnapClientEdgeToImage({1280, 1599}, tallClient, tall), wideGame, tall).y, 899);
    OBL_CHECK(MapClientToGame(SnapClientEdgeToImage({1280, 1}, tallClient, tall), wideGame, tall).y < 0);

    // Without bars nothing moves, and a pointer outside the window (the -300 sentinel) stays outside.
    obl::screen::Rect full = ImageRect(800, 600, 800, 600);
    OBL_CHECK_EQ(SnapClientEdgeToImage({0, 0}, game, full).x, 0);
    OBL_CHECK_EQ(SnapClientEdgeToImage({799, 599}, game, full).y, 599);
    OBL_CHECK_EQ(SnapClientEdgeToImage({-300, -300}, client, wide).x, -300);
}

OBL_TEST_CASE("geometry.client_to_game_integer_scales")
{
    // At 1x and 2x every client pixel maps to the game pixel that contains it.
    DisplaySize game{800, 600};
    obl::screen::Rect one = ImageRect(800, 600, 800, 600);
    obl::screen::Rect two = ImageRect(800, 600, 1600, 1200);
    for (int c = 0; c < 1600; ++c) {
        if (c < 800 && MapClientToGame({c, 0}, game, one).x != c) {
            OBL_CHECK_EQ(MapClientToGame({c, 0}, game, one).x, c);
            return;
        }
        if (MapClientToGame({c, 0}, game, two).x != c / 2) {
            OBL_CHECK_EQ(MapClientToGame({c, 0}, game, two).x, c / 2);
            return;
        }
    }
}

OBL_TEST_CASE("geometry.parse_scale")
{
    double scale = 0;
    OBL_CHECK(ParseScale(u"1", &scale) && scale == 1.0);
    OBL_CHECK(ParseScale(u"1.5", &scale) && scale == 1.5);
    OBL_CHECK(ParseScale(u"4", &scale) && scale == 4.0);
    scale = 2.0;
    // Out of range, trailing text, empty and non-finite values are rejected and leave the output alone.
    for (const obl::Char16* bad : {u"0.99", u"4.01", u"-2", u"", u"2x", u"1.5 ", u"abc", u"nan", u"inf"})
        OBL_CHECK(!ParseScale(bad, &scale));
    OBL_CHECK_EQ(scale, 2.0);
}

OBL_TEST_CASE("geometry.scaled_client_size")
{
    DisplaySize s = ScaledClientSize(800, 600, 1.5, 1920, 1080);
    OBL_CHECK_EQ(s.cx, 1200);
    OBL_CHECK_EQ(s.cy, 900);
    OBL_CHECK(!CoversMonitor(s, 1920, 1080));
    s = ScaledClientSize(1024, 768, 1.25, 1920, 1080); // 1280x960, rounded
    OBL_CHECK_EQ(s.cx, 1280);
    OBL_CHECK_EQ(s.cy, 960);
    s = ScaledClientSize(1022, 767, 1.5, 1920, 1080); // 1533x1150.5 -> clamped height, rounded width
    OBL_CHECK_EQ(s.cx, 1533);
    OBL_CHECK_EQ(s.cy, 1080);
    OBL_CHECK(!CoversMonitor(s, 1920, 1080)); // one dimension alone stays a framed window
    s = ScaledClientSize(1600, 900, 2.0, 1920, 1080);
    OBL_CHECK_EQ(s.cx, 1920);
    OBL_CHECK_EQ(s.cy, 1080);
    OBL_CHECK(CoversMonitor(s, 1920, 1080));
    OBL_CHECK(CoversMonitor(ScaledClientSize(1920, 1080, 1.0, 1920, 1080), 1920, 1080)); // native = borderless
}

OBL_TEST_CASE("geometry.sharp_multiple_integer_scales_draw_directly")
{
    OBL_CHECK_EQ(SharpMultiple(800, 600, ImageRect(800, 600, 800, 600)), 1);
    OBL_CHECK_EQ(SharpMultiple(800, 600, ImageRect(800, 600, 1600, 1200)), 1);
    OBL_CHECK_EQ(SharpMultiple(800, 600, ImageRect(800, 600, 2400, 1800)), 1);
    OBL_CHECK_EQ(SharpMultiple(800, 600, ImageRect(800, 600, 2000, 1200)), 1); // pillarboxed 2x
    OBL_CHECK_EQ(SharpMultiple(800, 600, ImageRect(800, 600, 640, 480)), 1); // smaller than the buffer
}

OBL_TEST_CASE("geometry.sharp_multiple_fractional_scales_use_the_next_whole_multiple")
{
    OBL_CHECK_EQ(SharpMultiple(800, 600, ImageRect(800, 600, 1200, 900)), 2); // 1.5x
    OBL_CHECK_EQ(SharpMultiple(800, 600, ImageRect(800, 600, 1000, 750)), 2); // 1.25x
    OBL_CHECK_EQ(SharpMultiple(800, 600, ImageRect(800, 600, 2000, 1500)), 3); // 2.5x
    OBL_CHECK_EQ(SharpMultiple(800, 600, ImageRect(800, 600, 1920, 1080)), 2); // letterboxed 1.8x
    OBL_CHECK_EQ(SharpMultiple(800, 600, ImageRect(800, 600, 8200, 6150)), 8); // capped
}

// The windowed resolution list is compared by width and height, in its order.
static void CheckResolutionList(DisplaySize monitor, ResolutionScheme scheme, std::initializer_list<DisplaySize> want)
{
    std::vector<DisplaySize> got = ResolutionListSizes(monitor, scheme);
    OBL_CHECK_EQ(got.size(), want.size());
    if (got.size() != want.size()) return;
    size_t i = 0;
    for (DisplaySize w : want) {
        OBL_CHECK_EQ(got[i].cx, w.cx);
        OBL_CHECK_EQ(got[i].cy, w.cy);
        ++i;
    }
}

OBL_TEST_CASE("geometry.resolution_list_desktop_1080p")
{
    // The desktop list is unchanged: the fixed 4:3 and 16:9 sizes that fit, then the monitor's own size in place of 1080 high.
    CheckResolutionList({1920, 1080}, ResolutionScheme::Desktop,
            {{640, 480}, {800, 600}, {1024, 768}, {1280, 720}, {1280, 960}, {1600, 900}, {1920, 1080}});
}

OBL_TEST_CASE("geometry.resolution_list_desktop_ignores_aspect")
{
    // The Desktop scheme never adds the phone heights, whatever the monitor's shape.
    CheckResolutionList({2400, 1080}, ResolutionScheme::Desktop,
            {{640, 480}, {800, 600}, {1024, 768}, {1280, 720}, {1280, 960}, {1600, 900}, {2400, 1080}});
}

OBL_TEST_CASE("geometry.resolution_list_phone_20_9")
{
    // 2400x1080 is 20:9: 360, 480 and 768 high at that ratio (480 and 768 replace the 4:3 sizes of their height); 600 keeps 800x600.
    CheckResolutionList({2400, 1080}, ResolutionScheme::DisplayAspect,
            {{800, 360}, {800, 600}, {1066, 480}, {1280, 720}, {1280, 960}, {1600, 900}, {1706, 768}, {2400, 1080}});
}

OBL_TEST_CASE("geometry.resolution_list_phone_21_9")
{
    CheckResolutionList({2520, 1080}, ResolutionScheme::DisplayAspect,
            {{800, 600}, {840, 360}, {1120, 480}, {1280, 720}, {1280, 960}, {1600, 900}, {1792, 768}, {2520, 1080}});
}

OBL_TEST_CASE("geometry.resolution_list_phone_invariants")
{
    // Every phone list: nothing larger than the screen, even widths, one size per height, 800x600 kept as the first-start default,
    // and the screen's own size last. The 1080p and 21:9 cases cover a 16:9 and a wider screen.
    const DisplaySize screens[] = {{2400, 1080}, {2520, 1080}, {1920, 1080}, {2340, 1080}, {1280, 800}};
    for (DisplaySize screen : screens) {
        std::vector<DisplaySize> list = ResolutionListSizes(screen, ResolutionScheme::DisplayAspect);
        bool has800x600 = false;
        for (size_t i = 0; i < list.size(); ++i) {
            OBL_CHECK(list[i].cx <= screen.cx && list[i].cy <= screen.cy);
            OBL_CHECK(list[i].cx % 2 == 0);
            has800x600 = has800x600 || (list[i].cx == 800 && list[i].cy == 600);
            for (size_t j = i + 1; j < list.size(); ++j) OBL_CHECK(list[i].cy != list[j].cy);
        }
        OBL_CHECK(has800x600 || screen.cy < 600);
        OBL_CHECK_EQ(list.back().cx, screen.cx);
        OBL_CHECK_EQ(list.back().cy, screen.cy);
    }
}

OBL_TEST_CASE("geometry.resolution_list_degenerate_monitor")
{
    // A monitor reporting no size yields the native entry only, and the phone scheme adds nothing without a height.
    CheckResolutionList({0, 0}, ResolutionScheme::DisplayAspect, {{0, 0}});
}
