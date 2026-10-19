#pragma once
#ifndef RAINFALL_INPUT_BACKEND_H
#define RAINFALL_INPUT_BACKEND_H

#include <dolphin/types.h>
#include <rainfall/input/input.h>

#ifdef __cplusplus
extern "C" {
#endif

#define RF_INPUT_KEY_COUNT            512
#define RF_INPUT_MOUSE_BUTTON_COUNT   8
#define RF_INPUT_GAMEPAD_BUTTON_COUNT 32
#define RF_INPUT_GAMEPAD_AXIS_COUNT   16
#define RF_INPUT_MAX_GAMEPADS         4

#define RF_INPUT_KEY_UNKNOWN 0

struct RFGamepadState {
    bool  buttons[RF_INPUT_GAMEPAD_BUTTON_COUNT];
    float axes[RF_INPUT_GAMEPAD_AXIS_COUNT];
    bool  connected;
};

struct RFInputState {
    bool  keys[RF_INPUT_KEY_COUNT];
    bool  mouseButtons[RF_INPUT_MOUSE_BUTTON_COUNT];
    float mouseX, mouseY;
    float mouseDeltaX, mouseDeltaY;
    float scrollY;
    RFGamepadState gamepads[RF_INPUT_MAX_GAMEPADS];
    float gyroX, gyroY, gyroZ;       ///< radians/sec
    float leftAccelX, leftAccelY, leftAccelZ;    ///< m/s^2
    float rightAccelX, rightAccelY, rightAccelZ;    ///< m/s^2
};

struct RFInputContext {
    RF_InputDevice activeDevice;
};

bool rfInputIsBindingHeld(RF_InputBinding binding);

bool  rfInputKeyHeld(int code);
bool  rfInputGamepadButtonHeld(int device, int code);
float rfInputGamepadAxisValue(int device, int code);
bool  rfInputIsGamepadConnected(int device);

int rfInputGetGamepadDeviceCount(void);

bool rfInputIsWindowFocused(void);
void rfInputSetRelativeMouseMode(bool enabled);
void rfInputGetMouseDelta(float* dx, float* dy);
void rfInputGetMousePosition(float* x, float* y);
bool rfInputIsMouseButtonDown(int button);
void rfInputSetMouseModeEnabled(bool enabled);
bool rfInputIsMouseModeEnabled(void);
bool rfInputUseMouse(void);
bool rfInputUseGyro(void);
bool rfInputGetPointerOnScreen(float* outX, float* outY);
bool rfInputGetWiiPointer(float* outX, float* outY);
bool rfInputGetLeftAccelerationG(float* outX, float* outY, float* outZ);
bool rfInputGetRightAccelerationG(float* outX, float* outY, float* outZ);

void rfInput_SetGyroUseMouse(bool enabled);
bool rfInputMouseIsGyroSource(void);
void rfInputMouseGyroTick(void);

void rfInputProcessEvent(void* event);

void rfInputClearData(void);

bool rfInputPollLastPressedKey(int* outKey);
bool rfInputPollLastScancode(int* outScancode);

bool rfInputPollLastGamepadButton(int* outDevice, int* outButton);
bool rfInputPollLastGamepadAxis(int* outDevice, int* outAxis, bool* outPositive);
bool rfInputPollLastGamepadInput(int* outDevice, RF_InputBinding* out);

extern RFInputState   s_input;
extern RFInputContext s_inputContext;

#ifdef __cplusplus
}
#endif

#endif /* RAINFALL_INPUT_BACKEND_H */
