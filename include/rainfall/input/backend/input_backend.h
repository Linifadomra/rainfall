#pragma once
#ifndef RAINFALL_INPUT_BACKEND_H
#define RAINFALL_INPUT_BACKEND_H

#include <dolphin/types.h>
#include <rainfall/input/input.h>

namespace rainfall::input {
inline constexpr int kKeyCount = 512;
inline constexpr int kMouseButtonCount = 8;
inline constexpr int kGamepadButtonCount = 32;
inline constexpr int kGamepadAxisCount = 16;
inline constexpr int kMaxGamepads = 4;
} // namespace rainfall::input

namespace rainfall::input {
inline constexpr int kKeyUnknown = 0;
} // namespace rainfall::input

namespace rainfall {
struct GamepadState {
    bool  buttons[input::kGamepadButtonCount];
    float axes[input::kGamepadAxisCount];
    bool  connected;
};
} // namespace rainfall

namespace rainfall {
struct InputState {
    bool  keys[input::kKeyCount];
    bool  mouseButtons[input::kMouseButtonCount];
    float mouseX, mouseY;
    float mouseDeltaX, mouseDeltaY;
    float scrollY;
    rainfall::GamepadState gamepads[input::kMaxGamepads];
    float gyroX, gyroY, gyroZ;       ///< radians/sec
    float accelX, accelY, accelZ;    ///< m/s^2
};
} // namespace rainfall

namespace rainfall {
struct InputContext {
    input::Device activeDevice;
};
} // namespace rainfall

namespace rainfall::input {

bool isBindingHeld(Binding binding);

bool  keyHeld(int code);
bool  gamepadButtonHeld(int device, int code);
float gamepadAxisValue(int device, int code);
bool  isGamepadConnected(int device);

int getGamepadDeviceCount();

bool isWindowFocused();
void setRelativeMouseMode(bool enabled);
void getMouseDelta(float* dx, float* dy);
void getMousePosition(float* x, float* y);
bool isMouseButtonDown(int button);
void setMouseModeEnabled(bool enabled);
bool isMouseModeEnabled();
bool useMouse();
bool useGyro();
bool getPointerOnScreen(float* outX, float* outY);
bool getAccelerationG(float* outX, float* outY, float* outZ);

void setGyroUseMouse(bool enabled);
bool mouseIsGyroSource();
void mouseGyroTick();
void gamepadRefreshDevices();

void processEvent(void* event);

void clearData();

bool pollLastPressedKey(int* outKey);
bool pollLastScancode(int* outScancode);

bool pollLastGamepadButton(int* outDevice, int* outButton);
bool pollLastGamepadAxis(int* outDevice, int* outAxis, bool* outPositive);
bool pollLastGamepadInput(int* outDevice, Binding* out);

} // namespace rainfall::input

extern rainfall::InputState   s_input;
extern rainfall::InputContext s_inputContext;

#endif /* RAINFALL_INPUT_BACKEND_H */
