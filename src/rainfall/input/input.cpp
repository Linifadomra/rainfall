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
    rainfall::input::gamepadInitAttached();
    pad::InitLocalSources();

    pad::UpdateGamepadAssignments();
}

void tick() {
#if !PLATFORM_ANDROID
    static float lastX = 0.0f;
    static float lastY = 0.0f;
    static bool  hasLast = false;

    float x, y;
    if (rainfall::input::getPointerOnScreen(&x, &y)) {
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

    GyroAim_SetAiming(rainfall::input::activeProfile() == RF_PROFILE_WII);

    pad::TickAll();
    pad::UpdateGamepadAssignments();
    rainfall_wpad_update();
}

bool isBindingHeld(RF_InputBinding binding) {
    return rainfall::input::isBindingHeld(binding);
}

bool isKeyHeld(int code) {
    return rainfall::input::keyHeld(code);
}

bool isGamepadButtonHeld(int device, int code) {
    return rainfall::input::gamepadButtonHeld(device, code);
}

float gamepadAxisValue(int device, int code) {
    return rainfall::input::gamepadAxisValue(device, code);
}

bool isGamepadConnected(int device) {
    return rainfall::input::isGamepadConnected(device);
}

int gamepadDeviceCount() {
    return rainfall::input::getGamepadDeviceCount();
}

bool isWindowFocused() {
    return rainfall::input::isWindowFocused();
}

void setRelativeMouseMode(bool enabled) {
    rainfall::input::setRelativeMouseMode(enabled);
}

void getMouseDelta(float* dx, float* dy) {
    rainfall::input::getMouseDelta(dx, dy);
}

void getMousePosition(float* x, float* y) {
    rainfall::input::getMousePosition(x, y);
}

bool isMouseButtonDown(int button) {
    return rainfall::input::isMouseButtonDown(button);
}

void setMouseModeEnabled(bool enabled) {
    rainfall::input::setMouseModeEnabled(enabled);
}

bool isMouseModeEnabled() {
    return rainfall::input::isMouseModeEnabled();
}

bool useMouse() {
    return rainfall::input::useMouse();
}

bool useGyro() {
    return rainfall::input::useGyro();
}

void setGyroUseMouse(bool enabled) {
    rainfall::input::setGyroUseMouse(enabled);
}

bool mouseIsGyroSource() {
    return rainfall::input::mouseIsGyroSource();
}

void mouseGyroTick() {
    rainfall::input::mouseGyroTick();
}

void processEvent(void* event) {
    rainfall::input::processEvent(event);
}

void clearData() {
    rainfall::input::clearData();
}

bool pollLastPressedKey(int* outKey) {
    return rainfall::input::pollLastPressedKey(outKey);
}

bool pollLastScancode(int* outScancode) {
    return rainfall::input::pollLastScancode(outScancode);
}

bool pollLastGamepadButton(int* outDevice, int* outButton) {
    return rainfall::input::pollLastGamepadButton(outDevice, outButton);
}

bool pollLastGamepadAxis(int* outDevice, int* outAxis, bool* outPositive) {
    return rainfall::input::pollLastGamepadAxis(outDevice, outAxis, outPositive);
}

bool pollLastGamepadInput(int* outDevice, RF_InputBinding* out) {
    return rainfall::input::pollLastGamepadInput(outDevice, out);
}

} // namespace rainfall::input
