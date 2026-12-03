#include "unit_test.h"

#include "game/ui/sprite_prefetch_pause.h"
#include "game/ui/sprite_warm_slots.h"

OBL_TEST_CASE("sprite_prefetch.zoom_pause_extends_while_foreground_decodes")
{
    obl::ui::SpritePrefetchPause pause;
    pause.NoteCameraMotion(true);
    OBL_CHECK(pause.AdvanceFrame());
    // Panning the new view must preserve the longer zoom pause.
    pause.NoteCameraMotion(false);
    for (int frame = 0; frame < 28; ++frame) OBL_CHECK(pause.AdvanceFrame());
    // A cold sprite on the last settling frame keeps the pump paused through the next draws.
    pause.NoteForegroundDecode();
    for (int frame = 0; frame < 7; ++frame) OBL_CHECK(pause.AdvanceFrame());
    pause.NoteForegroundDecode();
    for (int frame = 0; frame < 8; ++frame) OBL_CHECK(pause.AdvanceFrame());
    OBL_CHECK(!pause.AdvanceFrame());
}

OBL_TEST_CASE("sprite_prefetch.pan_keeps_its_short_pause")
{
    obl::ui::SpritePrefetchPause pause;
    pause.NoteCameraMotion(false);
    for (int frame = 0; frame < 8; ++frame) {
        pause.NoteForegroundDecode();
        OBL_CHECK(pause.AdvanceFrame());
    }
    pause.NoteForegroundDecode();
    OBL_CHECK(!pause.AdvanceFrame());
}

OBL_TEST_CASE("sprite_prefetch.one_worker_warms_at_a_time")
{
    obl::ui::SpriteWarmSlots slots;
    OBL_CHECK(slots.Free());
    slots.Take();
    OBL_CHECK(!slots.Free());
    slots.Release();
    OBL_CHECK(slots.Free());
}
