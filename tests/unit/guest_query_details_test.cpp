#include "core/code_page.h"
#include "game/objects/guest_query_details.h"
#include "unit_test.h"

#include <array>

OBL_TEST_CASE("guest_query_details.name_is_utf8")
{
    OBL_CHECK_EQ(obl::guest_query_details::Name(u"Milo Tide"), std::string("Milo Tide"));
    OBL_CHECK_EQ(obl::guest_query_details::Name(nullptr), std::string());
}

OBL_TEST_CASE("guest_query_details.thoughts_keep_the_key_and_shown_text")
{
    const std::array<obl::text::Entry, 2> entries = {
            {{"GUEST_THOUGHT_RED_KITE", u"A blue kite crosses the shore."}, {"GUEST_THOUGHT_WARM_SUN", u"The afternoon sun feels warm."}}};
    obl::text::Table table;
    table.entries.assign(entries.begin(), entries.end());
    const std::array<int32_t, 4> ids = {1, -1, 0, 3};

    const auto thoughts = obl::guest_query_details::Thoughts(ids, &table);
    OBL_CHECK_EQ(thoughts.size(), 2u);
    OBL_CHECK_EQ(thoughts[0].key, std::string("GUEST_THOUGHT_WARM_SUN"));
    OBL_CHECK_EQ(thoughts[0].text, std::string("The afternoon sun feels warm."));
    OBL_CHECK_EQ(thoughts[1].key, std::string("GUEST_THOUGHT_RED_KITE"));
    OBL_CHECK_EQ(thoughts[1].text, std::string("A blue kite crosses the shore."));
    OBL_CHECK(obl::guest_query_details::Thoughts(ids, nullptr).empty());
}
