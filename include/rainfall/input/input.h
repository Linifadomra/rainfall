#pragma once
#ifndef RAINFALL_INPUT_H
#define RAINFALL_INPUT_H

namespace rainfall::input {
enum class SourceType {
    None = 0,
    Keyboard = 1,
    GamepadButton = 2,
    GamepadAxisPos = 3,
    GamepadAxisNeg = 4,
    Gyro = 5,
    Touch = 6,
    WiimoteButton = 7,
    WiimoteIr = 8,
    WiimoteMotion = 9,
    NunchukStick = 10,
    NunchukMotion = 11,
    MouseButton = 12,
};
} // namespace rainfall::input

#define RF_GC_BINDING_SLOTS  2
#define RF_WII_BINDING_SLOTS 4

namespace rainfall::input {
enum class Profile {
    Gamecube = 0,
    Wii = 1,
};
} // namespace rainfall::input

struct RF_InputBinding {
    rainfall::input::SourceType type;
    int code;
};

namespace rainfall::input {
enum class Device {
    KeyboardMouse = 0,
    Gamepad = 1,
    Gyro = 2,
    Touch = 3,
    Wiimote = 4,
};
} // namespace rainfall::input

void RF_FormatBinding(RF_InputBinding b, char* buf, int bufSize);

bool RF_ParseBinding(const char* str, RF_InputBinding* out);

inline RF_InputBinding RF_BindingNone() {
    return { rainfall::input::SourceType::None, 0 };
}

#endif
