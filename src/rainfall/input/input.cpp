#include "rainfall/input/input.hpp"
#include "rainfall/input/backend/input_backend.h"

namespace rainfall::input {

bool isBindingHeld(RF_InputBinding binding) {
    return rfInputIsBindingHeld(binding);
}

bool isKeyHeld(int code) {
    return rfInputKeyHeld(code);
}

bool isGamepadButtonHeld(int device, int code) {
    return rfInputGamepadButtonHeld(device, code);
}

float gamepadAxisValue(int device, int code) {
    return rfInputGamepadAxisValue(device, code);
}

bool isGamepadConnected(int device) {
    return rfInputIsGamepadConnected(device);
}

int gamepadDeviceCount() {
    return rfInputGetGamepadDeviceCount();
}

bool isWindowFocused() {
    return rfInputIsWindowFocused();
}

void setRelativeMouseMode(bool enabled) {
    rfInputSetRelativeMouseMode(enabled);
}

void getMouseDelta(float* dx, float* dy) {
    rfInputGetMouseDelta(dx, dy);
}

void getMousePosition(float* x, float* y) {
    rfInputGetMousePosition(x, y);
}

bool isMouseButtonDown(int button) {
    return rfInputIsMouseButtonDown(button);
}

void setMouseModeEnabled(bool enabled) {
    rfInputSetMouseModeEnabled(enabled);
}

bool isMouseModeEnabled() {
    return rfInputIsMouseModeEnabled();
}

bool useMouse() {
    return rfInputUseMouse();
}

bool useGyro() {
    return rfInputUseGyro();
}

void setGyroUseMouse(bool enabled) {
    rfInput_SetGyroUseMouse(enabled);
}

bool mouseIsGyroSource() {
    return rfInputMouseIsGyroSource();
}

void mouseGyroTick() {
    rfInputMouseGyroTick();
}

void processEvent(void* event) {
    rfInputProcessEvent(event);
}

void clearData() {
    rfInputClearData();
}

bool pollLastPressedKey(int* outKey) {
    return rfInputPollLastPressedKey(outKey);
}

bool pollLastScancode(int* outScancode) {
    return rfInputPollLastScancode(outScancode);
}

bool pollLastGamepadButton(int* outDevice, int* outButton) {
    return rfInputPollLastGamepadButton(outDevice, outButton);
}

bool pollLastGamepadAxis(int* outDevice, int* outAxis, bool* outPositive) {
    return rfInputPollLastGamepadAxis(outDevice, outAxis, outPositive);
}

bool pollLastGamepadInput(int* outDevice, RF_InputBinding* out) {
    return rfInputPollLastGamepadInput(outDevice, out);
}

} // namespace rainfall::input
