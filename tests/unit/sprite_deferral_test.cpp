#include "unit_test.h"

#include "game/ui/sprite_deferral.h"

using obl::ui::SpriteDeferral;
using std::chrono::milliseconds;

OBL_TEST_CASE("sprite_prefetch.a_draw_waits_for_a_sheet_up_to_the_bound")
{
    SpriteDeferral waits;
    const SpriteDeferral::TimePoint start{};
    OBL_CHECK(waits.Wait(1, start));
    OBL_CHECK(waits.Wait(1, start + SpriteDeferral::kBound - milliseconds(1)));
    // Another animation has a bound of its own.
    OBL_CHECK(waits.Wait(2, start + SpriteDeferral::kBound));
    // Past the bound the draw decodes inline, and asking again does not restart the wait.
    OBL_CHECK(!waits.Wait(1, start + SpriteDeferral::kBound));
    OBL_CHECK(!waits.Wait(1, start + SpriteDeferral::kBound + milliseconds(10)));
}

OBL_TEST_CASE("sprite_prefetch.a_loaded_or_abandoned_wait_starts_afresh")
{
    SpriteDeferral waits;
    const SpriteDeferral::TimePoint start{};
    OBL_CHECK(waits.Wait(1, start));
    waits.Done(1);
    const auto later = start + milliseconds(1000);
    OBL_CHECK(waits.Wait(1, later));
    OBL_CHECK(waits.Wait(1, later + SpriteDeferral::kForget + milliseconds(1)));
}

OBL_TEST_CASE("sprite_prefetch.urgent_pump_budget_follows_the_frame")
{
    using obl::ui::SpriteUrgentBudget;
    using std::chrono::microseconds;
    OBL_CHECK(SpriteUrgentBudget(microseconds(1000)) == microseconds(8000));
    OBL_CHECK(SpriteUrgentBudget(microseconds(24000)) == microseconds(4000));
    OBL_CHECK(SpriteUrgentBudget(microseconds(90000)) == microseconds(2000));
}
