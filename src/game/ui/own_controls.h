#pragma once

#include <string>

// Conversion preserves imported dialog scripts byte for byte. OpenBeach inserts its controls after reading the layout
// and supplies their labels from own_texts.h. The Video options gain a pointer speed slider on builds with a thumb stick pointer.
namespace obl::own_controls {

// Whether this host moves the pointer with a stick (set once by the platform's input backend); the speed slider is then added.
void SetPadPointer(bool available);
bool PadPointer();

// The text of a layout file as the dialogs should parse it: `script` with the own controls inserted. Without a Video tab or without a
// stick it is `script` unchanged.
std::string Apply(std::string script);

} // namespace obl::own_controls
