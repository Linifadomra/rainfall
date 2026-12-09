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

namespace rainfall::input {
inline constexpr int kGcBindingSlots = 2;
inline constexpr int kWiiBindingSlots = 4;
} // namespace rainfall::input

namespace rainfall::input {
enum class Profile {
    Gamecube = 0,
    Wii = 1,
};
} // namespace rainfall::input

namespace rainfall::input {
struct Binding {
    SourceType type;
    int code;
};
} // namespace rainfall::input

namespace rainfall::input {
enum class Device {
    KeyboardMouse = 0,
    Gamepad = 1,
    Gyro = 2,
    Touch = 3,
    Wiimote = 4,
};
} // namespace rainfall::input

namespace rainfall::input {
void formatBinding(Binding b, char* buf, int bufSize);

bool parseBinding(const char* str, Binding* out);

inline Binding bindingNone() {
    return { SourceType::None, 0 };
}
} // namespace rainfall::input

#endif
