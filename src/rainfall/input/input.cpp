#include "rainfall/input/input.hpp"
#include "rainfall/input/backend/gyro/gyro_aim.h"
#include "rainfall/input/backend/input_backend.h"
#include "rainfall/input/hooks.h"
#include "rainfall/input/gamepad.h"
#include "rainfall/input/local_source.hpp"
#include "rainfall/input/wpad/backend.hpp"
#include "rainfall/input/wpad/wpad.h"

namespace rainfall::input {

void init() {
    rfGamepadInitAttached();
    pad::InitLocalSources();

    pad::UpdateGamepadAssignments();
}

void tick() {
#if !PLATFORM_ANDROID
    static float lastX = 0.0f;
    static float lastY = 0.0f;
    static bool  hasLast = false;

    float x, y;
    if (rfInputGetWiiPointer(&x, &y)) {
        wpad::setHostPointer(0, x, y);
        hasLast = false;
    } else if (rfInputGetPointerOnScreen(&x, &y)) {
        if (!hasLast || x != lastX || y != lastY) {
            wpad::setHostPointer(0, x, y);
        }
        lastX   = x;
        lastY   = y;
        hasLast = true;
    } else {
        hasLast = false;
    }
#endif

    GyroAim_SetAiming(rfInput_ActiveProfile() == RF_PROFILE_WII);

    pad::TickAll();
    pad::UpdateGamepadAssignments();
    rainfall_wpad_update();
}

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
