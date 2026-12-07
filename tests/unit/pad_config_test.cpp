// pad.ini, the handheld build's kernel joystick numbers (platform/pad_config.h): the RG40XXV defaults stay when the file says
// nothing, and a line changes one number.

#include "unit_test.h"

#include "platform/pad_config.h"

#include <string>
#include <vector>

using namespace obl::platform;

namespace {

int Button(const PadMapping& mapping, PadButton button)
{
    return mapping.buttons[static_cast<size_t>(button)];
}

int Axis(const PadMapping& mapping, PadAxis axis)
{
    return mapping.axes[static_cast<size_t>(axis)];
}

} // namespace

OBL_TEST_CASE("pad_config.the_handheld_defaults_are_the_rg40xxv_numbers")
{
    const PadMapping mapping;
    OBL_CHECK_EQ(Button(mapping, PadButton::A), 0);
    OBL_CHECK_EQ(Button(mapping, PadButton::B), 1);
    OBL_CHECK_EQ(Button(mapping, PadButton::X), 3);
    OBL_CHECK_EQ(Button(mapping, PadButton::Y), 2);
    OBL_CHECK_EQ(Button(mapping, PadButton::L1), 4);
    OBL_CHECK_EQ(Button(mapping, PadButton::R1), 5);
    OBL_CHECK_EQ(Button(mapping, PadButton::Back), 6);
    OBL_CHECK_EQ(Button(mapping, PadButton::Start), 7);
    OBL_CHECK_EQ(Axis(mapping, PadAxis::LeftX), 0);
    OBL_CHECK_EQ(Axis(mapping, PadAxis::LeftY), 1);
    OBL_CHECK_EQ(mapping.hatX, 4);
    OBL_CHECK_EQ(mapping.hatY, 5);
    // Every pad has the D-pad; buttons for it are what the file adds when a pad reports them.
    OBL_CHECK_EQ(Button(mapping, PadButton::Up), -1);
}

OBL_TEST_CASE("pad_config.a_file_changes_only_what_it_names")
{
    PadMapping mapping;
    std::vector<std::string> problems;
    OBL_CHECK(ParsePadMapping("[Buttons]\nA=9\nL1=10\n[Axes]\nLeftX=7\nHatY=6\n", mapping, problems));
    OBL_CHECK(problems.empty());
    OBL_CHECK_EQ(Button(mapping, PadButton::A), 9);
    OBL_CHECK_EQ(Button(mapping, PadButton::L1), 10);
    OBL_CHECK_EQ(Button(mapping, PadButton::B), 1); // untouched
    OBL_CHECK_EQ(Axis(mapping, PadAxis::LeftX), 7);
    OBL_CHECK_EQ(Axis(mapping, PadAxis::LeftY), 1); // untouched
    OBL_CHECK_EQ(mapping.hatY, 6);
    OBL_CHECK_EQ(mapping.hatX, 4);

    // -1 says the pad has none of it.
    OBL_CHECK(ParsePadMapping("[Buttons]\nB=-1\n", mapping, problems));
    OBL_CHECK_EQ(Button(mapping, PadButton::B), -1);
    // The names are those of the pad events and a pad's own labels, ignoring case.
    OBL_CHECK(ParsePadMapping("[Buttons]\npadRT=12\n[Axes]\nPadRightY=8\n", mapping, problems));
    OBL_CHECK_EQ(Button(mapping, PadButton::R2), 12);
    OBL_CHECK_EQ(Axis(mapping, PadAxis::RightY), 8);
}

OBL_TEST_CASE("pad_config.bad_lines_are_reported_and_skipped")
{
    PadMapping mapping;
    std::vector<std::string> problems;
    OBL_CHECK(ParsePadMapping("[Buttons]\nA=99\nNotAButton=3\n[Axes]\nLeftX=no\n", mapping, problems));
    OBL_CHECK_EQ(problems.size(), 2); // 99 and "no"; the unknown button name is ignored
    OBL_CHECK(problems[0].find("A=99") != std::string::npos);
    OBL_CHECK(problems[1].find("LeftX=no") != std::string::npos);
    OBL_CHECK_EQ(Button(mapping, PadButton::A), 0); // the default stays
    OBL_CHECK_EQ(Axis(mapping, PadAxis::LeftX), 0);

    // A file of unknown names only changed nothing.
    OBL_CHECK(!ParsePadMapping("[Buttons]\nNoSuch=1\n", mapping, problems));
}
