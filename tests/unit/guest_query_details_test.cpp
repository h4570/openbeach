#include "game/objects/guest_query_details.h"
#include "unit_test.h"

#include <array>
#include <string>

OBL_TEST_CASE("guest_query_details.name_is_utf8")
{
    OBL_CHECK_EQ(obl::guest_query_details::Name(u"Milo Tide", false), std::string("Milo Tide"));
    OBL_CHECK_EQ(obl::guest_query_details::Name(nullptr, false), std::string());
}

// 0xF1 is the Windows-1250 byte of n with acute and the Windows-1252 byte of n with tilde; the engine keeps the byte as one unit.
OBL_TEST_CASE("guest_query_details.name_uses_the_language_code_page")
{
    const char16_t name[] = {u'K', u'a', u'm', u'i', 0x00f1, u's', u'k', u'i', 0};
    OBL_CHECK_EQ(obl::guest_query_details::Name(name, true), std::string("Kami\xc5\x84ski"));
    OBL_CHECK_EQ(obl::guest_query_details::Name(name, false), std::string("Kami\xc3\xb1ski"));
}

OBL_TEST_CASE("guest_query_details.thoughts_keep_the_key_and_shown_text")
{
    const std::array<obl::text::Entry, 2> entries = {
            {{"GUEST_THOUGHT_RED_KITE", u"A blue kite crosses the shore."}, {"GUEST_THOUGHT_WARM_SUN", u"The afternoon sun feels warm."}}};
    obl::text::Table table;
    table.entries.assign(entries.begin(), entries.end());
    const std::array<int32_t, 4> ids = {1, -1, 0, 3};

    const auto thoughts = obl::guest_query_details::Thoughts(ids, &table, false);
    OBL_CHECK_EQ(thoughts.size(), 2u);
    OBL_CHECK_EQ(thoughts[0].key, std::string("GUEST_THOUGHT_WARM_SUN"));
    OBL_CHECK_EQ(thoughts[0].text, std::string("The afternoon sun feels warm."));
    OBL_CHECK_EQ(thoughts[1].key, std::string("GUEST_THOUGHT_RED_KITE"));
    OBL_CHECK_EQ(thoughts[1].text, std::string("A blue kite crosses the shore."));
    OBL_CHECK(obl::guest_query_details::Thoughts(ids, nullptr, false).empty());
}

// Four Polish letters in Windows-1250 bytes; Windows-1252 cannot show them, so the Polish page is the one that carries them.
OBL_TEST_CASE("guest_query_details.thought_text_uses_the_language_code_page")
{
    const char16_t text[] = {u'Z', u'a', 0x00bf, 0x00f3, 0x00b3, 0x00e6, 0};
    const std::array<obl::text::Entry, 1> entries = {{{"GUEST_THOUGHT_POLISH", text}}};
    obl::text::Table table;
    table.entries.assign(entries.begin(), entries.end());
    const std::array<int32_t, 1> ids = {0};

    const auto thoughts = obl::guest_query_details::Thoughts(ids, &table, true);
    OBL_CHECK_EQ(thoughts.size(), 1u);
    OBL_CHECK_EQ(thoughts[0].text, std::string("Za\xc5\xbc\xc3\xb3\xc5\x82\xc4\x87"));
}
