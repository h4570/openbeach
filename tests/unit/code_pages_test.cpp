// The Polish and Western code pages as engine text and UTF-8 (src/core/code_pages.h).

#include "unit_test.h"

#include "core/code_pages.h"

#include <string>

namespace {

// Engine units are the code page's bytes; non-ASCII units are spelled as numbers.
constexpr char16_t kNSlash = 0x00f1; // Windows-1250 n with acute, Windows-1252 n with tilde
constexpr char16_t kZDot = 0x00bf; // Windows-1250 z with dot above
constexpr char16_t kOAcute = 0x00f3; // Windows-1250 o with acute
constexpr char16_t kLStroke = 0x00b3; // Windows-1250 l with stroke
constexpr char16_t kCAcute = 0x00e6; // Windows-1250 c with acute
constexpr char16_t kCjk = 0x4e2d; // the page has no byte for this unit, so a table can keep it as Unicode

} // namespace

OBL_TEST_CASE("code pages: engine text decodes through the language page")
{
    const std::u16string name = std::u16string(u"Kami") + kNSlash + u"ski";
    OBL_CHECK_EQ(obl::code_pages::DecodeToUtf8(true, name), std::string("Kami\xc5\x84ski"));
    OBL_CHECK_EQ(obl::code_pages::DecodeToUtf8(false, name), std::string("Kami\xc3\xb1ski"));

    const std::u16string thought = std::u16string(u"Za") + kZDot + kOAcute + kLStroke + kCAcute;
    OBL_CHECK_EQ(obl::code_pages::DecodeToUtf8(true, thought), std::string("Za\xc5\xbc\xc3\xb3\xc5\x82\xc4\x87"));
}

OBL_TEST_CASE("code pages: a unit above the page passes through")
{
    const std::u16string text = std::u16string(u"Pla") + kCjk + u"a";
    OBL_CHECK_EQ(obl::code_pages::DecodeToUtf8(true, text), std::string("Pla\xe4\xb8\xad") + "a");
}
