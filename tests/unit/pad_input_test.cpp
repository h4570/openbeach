// A pad's buttons and axes as the engine names them (platform/pad_input.h): the Pad* keys of core/key_code.h and the axis names
// scripts see.

#include "unit_test.h"

#include "core/key_names.h"
#include "platform/pad_input.h"

#include <string>
#include <string_view>

using namespace obl;
using namespace obl::platform;

OBL_TEST_CASE("pad_input.every_button_is_a_named_key")
{
    OBL_CHECK(std::string(PadButtonName(PadButton::A)) == "PadA");
    OBL_CHECK(std::string(PadButtonName(PadButton::Right)) == "PadRight");
    for (size_t i = 0; i < kPadButtonCount; ++i) {
        const auto button = static_cast<PadButton>(i);
        const uint8_t code = PadKeyCode(button);
        OBL_CHECK(code != input::KeyCode::None);
        OBL_CHECK(input::IsPadKey(code));
        OBL_CHECK_EQ(std::string(input::KeyName(code)), std::string(PadButtonName(button)));
        OBL_CHECK_EQ(input::FindKey(PadButtonName(button)), code);
    }
    // Keyboard keys are not pad keys, and a trigger is a key like the others.
    OBL_CHECK(!input::IsPadKey(input::KeyCode::F5));
    OBL_CHECK_EQ(input::FindKey("PadLT"), static_cast<uint8_t>(input::KeyCode::PadL2));
}

OBL_TEST_CASE("pad_input.buttons_answer_to_the_labels_players_use")
{
    OBL_CHECK_EQ(FindPadButton("PadA"), static_cast<int>(PadButton::A));
    OBL_CHECK_EQ(FindPadButton("a"), static_cast<int>(PadButton::A));
    OBL_CHECK_EQ(FindPadButton("Select"), static_cast<int>(PadButton::Back));
    OBL_CHECK_EQ(FindPadButton("PadLB"), static_cast<int>(PadButton::L1));
    OBL_CHECK_EQ(FindPadButton("RB"), static_cast<int>(PadButton::R1));
    OBL_CHECK_EQ(FindPadButton("PadRT"), static_cast<int>(PadButton::R2));
    OBL_CHECK_EQ(FindPadButton("NoSuchButton"), -1);
    OBL_CHECK_EQ(input::FindKey("NoSuchPadKey"), 0);
}

OBL_TEST_CASE("pad_input.axes_have_the_names_script_events_use")
{
    OBL_CHECK(std::string(PadAxisName(PadAxis::LeftX)) == "PadLeftX");
    OBL_CHECK(std::string(PadAxisName(PadAxis::L2)) == "PadL2");
    for (size_t i = 0; i < kPadAxisCount; ++i) {
        const std::string_view name = PadAxisName(static_cast<PadAxis>(i));
        OBL_CHECK(!name.empty());
        OBL_CHECK_EQ(FindPadAxis(name), static_cast<int>(i));
    }
    OBL_CHECK_EQ(FindPadAxis("a leftx"), -1);
    OBL_CHECK_EQ(FindPadAxis("LeftX"), static_cast<int>(PadAxis::LeftX));
    OBL_CHECK_EQ(FindPadAxis("PadR2"), static_cast<int>(PadAxis::R2));
}
