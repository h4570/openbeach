#pragma once

#include <cstdint>
#include <string_view>

// The names of the physical keys (core/key_code.h) as scripts see them: the enumerator's name, "F5", "LeftShift", "Keypad7".
namespace obl::input {

// The key's name; empty for a code without one.
std::string_view KeyName(uint8_t code);
// The code of the key with that name, ignoring case; 0 (None) when no key has it.
uint8_t FindKey(std::string_view name);
// True for a gamepad button's key (PadA .. PadRight): its events belong first to a mod that took over "input.pad".
bool IsPadKey(uint8_t code);

} // namespace obl::input
