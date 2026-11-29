#pragma once
#ifndef RAINFALL_INPUT_BACKEND_H
#define RAINFALL_INPUT_BACKEND_H

#include <dolphin/types.h>
#include <rainfall/input/input.h>

#define RF_INPUT_KEY_COUNT            512
#define RF_INPUT_MOUSE_BUTTON_COUNT   8
#define RF_INPUT_GAMEPAD_BUTTON_COUNT 32
#define RF_INPUT_GAMEPAD_AXIS_COUNT   16
#define RF_INPUT_MAX_GAMEPADS         4

#define RF_INPUT_KEY_UNKNOWN 0

namespace rainfall {
struct GamepadState {
    bool  buttons[RF_INPUT_GAMEPAD_BUTTON_COUNT];
    float axes[RF_INPUT_GAMEPAD_AXIS_COUNT];
    bool  connected;
};
} // namespace rainfall

namespace rainfall {
struct InputState {
    bool  keys[RF_INPUT_KEY_COUNT];
    bool  mouseButtons[RF_INPUT_MOUSE_BUTTON_COUNT];
    float mouseX, mouseY;
    float mouseDeltaX, mouseDeltaY;
    float scrollY;
    rainfall::GamepadState gamepads[RF_INPUT_MAX_GAMEPADS];
    float gyroX, gyroY, gyroZ;       ///< radians/sec
    float accelX, accelY, accelZ;    ///< m/s^2
};
} // namespace rainfall

namespace rainfall {
struct InputContext {
    RF_InputDevice activeDevice;
};
} // namespace rainfall

namespace rainfall::input {

bool isBindingHeld(RF_InputBinding binding);

bool  keyHeld(int code);
bool  gamepadButtonHeld(int device, int code);
float gamepadAxisValue(int device, int code);
bool  isGamepadConnected(int device);

int getGamepadDeviceCount(void);

bool isWindowFocused(void);
void setRelativeMouseMode(bool enabled);
void getMouseDelta(float* dx, float* dy);
void getMousePosition(float* x, float* y);
bool isMouseButtonDown(int button);
void setMouseModeEnabled(bool enabled);
bool isMouseModeEnabled(void);
bool useMouse(void);
bool useGyro(void);
bool getPointerOnScreen(float* outX, float* outY);
bool getAccelerationG(float* outX, float* outY, float* outZ);

void setGyroUseMouse(bool enabled);
bool mouseIsGyroSource(void);
void mouseGyroTick(void);
void gamepadRefreshDevices(void);

void processEvent(void* event);

void clearData(void);

bool pollLastPressedKey(int* outKey);
bool pollLastScancode(int* outScancode);

bool pollLastGamepadButton(int* outDevice, int* outButton);
bool pollLastGamepadAxis(int* outDevice, int* outAxis, bool* outPositive);
bool pollLastGamepadInput(int* outDevice, RF_InputBinding* out);

} // namespace rainfall::input

extern rainfall::InputState   s_input;
extern rainfall::InputContext s_inputContext;

#endif /* RAINFALL_INPUT_BACKEND_H */
