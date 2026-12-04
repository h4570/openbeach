#include "unit_test.h"
#include "game/objects/guest_leave_reason.h"

#include <array>
#include <string_view>

OBL_TEST_CASE("guest_leave_reason.classifies_recent_thoughts")
{
    using obl::guest_leave_reason::ForThoughts;
    using obl::guest_leave_reason::Reason;

    OBL_CHECK(ForThoughts(true, false, {"GUEST_THOUGHT_NO_SPACE", {}, {}}) == Reason::NoBed);
    OBL_CHECK(ForThoughts(true, false, {"GUEST_THOUGHT_THIS_IS_CRAP", "GUEST_THOUGHT_UNSAFE_TEST", {}}) == Reason::Safety);
    OBL_CHECK(ForThoughts(true, false, {"GUEST_THOUGHT_THIS_IS_CRAP", {}, {}}) == Reason::Unhappy);
    OBL_CHECK(ForThoughts(false, false, {"GUEST_THOUGHT_GO_HOME", {}, {}}) == Reason::HolidayOver);
    OBL_CHECK(ForThoughts(false, true, {}) == Reason::HolidayOver);
    OBL_CHECK(ForThoughts(true, false, {}) == Reason::Other);
    OBL_CHECK(ForThoughts(false, false, {}) == Reason::Other);

    OBL_CHECK(ForThoughts(true, false, {"GUEST_THOUGHT_THIS_IS_CRAP2", {}, {}}) == Reason::Unhappy);
    OBL_CHECK(ForThoughts(true, false, {"GUEST_THOUGHT_NO_SPACE1", {}, {}}) == Reason::NoBed);
    OBL_CHECK(ForThoughts(false, false, {"GUEST_THOUGHT_GO_HOME3", {}, {}}) == Reason::HolidayOver);
    OBL_CHECK(ForThoughts(true, false, {"GUEST_THOUGHT_NO_SPACE10", {}, {}}) == Reason::Other);
    OBL_CHECK(ForThoughts(true, false, {"GUEST_THOUGHT_THIS_IS_CRAPPY", {}, {}}) == Reason::Other);
    OBL_CHECK(ForThoughts(false, false, {"GUEST_THOUGHT_GO_HOME0", {}, {}}) == Reason::Other);
}
