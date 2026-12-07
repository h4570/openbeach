#pragma once

#include "formats/key_actions.h"
#include "game/ui/input_types.h"
#include "core/char16.h"

#include <cstdint>
#include <string_view>

// The game side of input: the Input object operations (src/game/ui/input_ops.cpp) and the test injection the platform backend
// implements (src/platform/input.cpp). The Win32 window procedure and message pump stay in platform/input.h.
namespace obl::ui {

// The Input object (input_ops.cpp) with the host's backend, or none when headless (input_backend.h).
bool RegisterInput();

// The Input object's operations (input_ops.cpp; the registered entry points forward to them). The button and cursor getters are the
// fields themselves (m_leftButton, m_rightButton, m_x, m_y). Construct and Destruct register and clear g_Input.
ui::Input* InputConstruct(ui::Input& input, int width, int height, int windowed);
void InputDestruct(ui::Input& input);
void InputSetScreenSize(ui::Input& input, int width, int height);
// `instance` and `window` are the opaque module and window handles of the host.
bool InputInit(ui::Input& input, void* instance, void* window);
bool InputUpdate(ui::Input& input);
bool InputUpdateKeyboard(ui::Input& input);
bool InputUpdateMouse(ui::Input& input);
bool InputKeyHeld(const ui::Input& input, int code);
bool InputKeyPressed(const ui::Input& input, int code);
// A named action (formats/key_actions.h): any key bound to it is held, or was pressed in this update. Nothing while a mod has taken the
// action over.
inline bool ActionHeld(const ui::Input& input, key_actions::Engine action)
{
    for (uint8_t key : key_actions::Keys(action))
        if (InputKeyHeld(input, key)) return true;
    return false;
}
inline bool ActionPressed(const ui::Input& input, key_actions::Engine action)
{
    for (uint8_t key : key_actions::Keys(action))
        if (InputKeyPressed(input, key)) return true;
    return false;
}
void InputSetRelativeMode(ui::Input& input, int enable);
void InputShowSystemCursor();
void InputHideSystemCursor();
void InputSetCursorShape(ui::Input& input, int shape);
// Button-state clear, cursor-shape restore and the system cursor switch (zero also hides the system cursor at once).
void InputClearButtonState(ui::Input& input);
void InputRestoreCursorShape(ui::Input& input);
void InputSetSystemCursorEnabled(ui::Input& input, uint8_t enabled);

// Requested SDL relative-mode state of the camera drag. Hidden runs record it without calling SDL,
// so tests can check entry, exit and the cursor's return to the grab point (client coordinates).
struct SdlRelativeDragState {
    bool requested = false;
    unsigned enables = 0, disables = 0, returns = 0;
    int returnX = -300, returnY = -300;
};
} // namespace obl::ui

namespace obl::platform {

void SetTextInputActive(bool active);

ui::SdlRelativeDragState GetSdlRelativeDragState();

// Test injection shares the SDL relative-motion queue path; it never moves the physical cursor.
void InjectRelativeMotion(int dx, int dy);

// Queues a button event for the fallback mouse (test automation; hidden mode always uses it).
void InjectMouseButton(int button, bool down);

// Makes the game see the cursor at (x, y) in game coordinates (test automation, windowed mode).
void SetSyntheticCursor(int x, int y);

// Uses the same client-to-game transform as the physical cursor, without moving the user's mouse.
void SetSyntheticClientCursor(int x, int y);
// Restores the selected real position source after a synthetic cursor fixture.
void ClearSyntheticCursor();

// A finger event at (x, y) in game coordinates (test automation): `phase` 0 down, 1 move, 2 up, 3 cancel (mods::TouchPhase). It
// takes the path of the browser's and Android's fingers, the mods' scripts and then the touch gestures, on every host.
void InjectFinger(int64_t finger, int phase, int x, int y);

// The game directory whose gamecontrollerdb.txt and pad.ini the input backend reads; call it before RegisterInput.
void ConfigureInputDevices(const Text16& gameDirectory);

// A pad button or axis as the pad events name it ("PadA", "PadLeftX"), injected for a test without a physical device. False
// for a name no button or axis has (or a trigger value outside 0..1, a stick outside -1..1).
bool InjectPadButton(std::string_view name, bool down);
bool InjectPadAxis(std::string_view name, double value);

// Whether [Display] ConfineMouse holds the pointer now, leaving out the hidden run (which never takes the mouse).
bool MouseConfineWanted();

} // namespace obl::platform
