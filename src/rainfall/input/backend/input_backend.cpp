#include "rainfall/input/backend/gyro/gyro_aim.h"
#include <chrono>
#include "rainfall/window.h"
#include "rainfall/render/rf/renderer.h"
#include "rainfall/input/backend/input_backend.h"
#include "rainfall/input/backend/mouse/input_mouse.h"

rainfall::InputState   s_input;
rainfall::InputContext s_inputContext = { rainfall::input::Device::KeyboardMouse };

namespace rainfall::input {
namespace {

int             lastPressedKey         = rainfall::input::kKeyUnknown;
bool            lastPressedKeyFresh    = false;
int             lastScancodePoll       = 0;
bool            lastScancodeFresh      = false;

int             lastGamepadInputDevice = -1;
rainfall::input::Binding lastGamepadInput       = rainfall::input::bindingNone();
bool            lastGamepadInputFresh  = false;
int             lastGpDevicePoll       = -1;
int             lastGpButtonPoll       = -1;
bool            lastGpButtonFresh      = false;
int             lastGpAxisPoll         = -1;
bool            lastGpAxisPosPoll      = false;
bool            lastGpAxisFresh        = false;

bool mouseModeEnabled = false;

void setActiveDevice(rainfall::input::Device device) {
    if (device == rainfall::input::Device::KeyboardMouse && !mouseModeEnabled)
        return;
    s_inputContext.activeDevice = device;
}

}
} // namespace rainfall::input
 // namespace

void rainfall::input::setMouseModeEnabled(bool enabled) {
    mouseModeEnabled = enabled;
    if (!enabled) {
        rainfall::input::setRelativeMouseMode(false);
    }
}

bool rainfall::input::isMouseModeEnabled() {
    return mouseModeEnabled;
}

bool rainfall::input::useMouse() {
    return mouseModeEnabled && s_inputContext.activeDevice == rainfall::input::Device::KeyboardMouse;
}

bool rainfall::input::useGyro() {
    float x, y;
    return rainfall::gyroAim::getStickOverride(&x, &y);
}

void rainfall::input::setRelativeMouseMode(bool enabled) {
    static bool s_currentRelativeMode = false;
    if (enabled == s_currentRelativeMode) {
        return;
    }

    rainfall::Window& window = rainfall::renderer::getWindow();
    if (window && window.setRelativeMouseMode(enabled)) {
        s_currentRelativeMode = enabled;
    }
}

bool rainfall::input::isWindowFocused() {
    rainfall::Window& window = rainfall::renderer::getWindow();
    return window && window.hasInputFocus();
}

bool rainfall::input::keyHeld(int code) {
    if (code < 0 || code >= rainfall::input::kKeyCount) return false;
    return s_input.keys[code];
}

bool rainfall::input::gamepadButtonHeld(int device, int code) {
    if (device < 0 || device >= rainfall::input::kMaxGamepads) return false;
    if (code < 0 || code >= rainfall::input::kGamepadButtonCount) return false;
    return s_input.gamepads[device].connected && s_input.gamepads[device].buttons[code];
}

float rainfall::input::gamepadAxisValue(int device, int code) {
    if (device < 0 || device >= rainfall::input::kMaxGamepads) return 0.0f;
    if (code < 0 || code >= rainfall::input::kGamepadAxisCount) return 0.0f;
    if (!s_input.gamepads[device].connected) return 0.0f;
    return s_input.gamepads[device].axes[code];
}

bool rainfall::input::isGamepadConnected(int device) {
    if (device < 0 || device >= rainfall::input::kMaxGamepads) return false;
    return s_input.gamepads[device].connected;
}

int rainfall::input::getGamepadDeviceCount() {
    return rainfall::input::kMaxGamepads;
}

bool rainfall::input::isBindingHeld(rainfall::input::Binding binding) {
    switch (binding.type) {
        case rainfall::input::SourceType::None:
            return false;
        case rainfall::input::SourceType::Keyboard:
            return rainfall::input::keyHeld(binding.code);
        case rainfall::input::SourceType::GamepadButton:
            for (int d = 0; d < rainfall::input::kMaxGamepads; d++)
                if (rainfall::input::gamepadButtonHeld(d, binding.code)) return true;
            return false;
        case rainfall::input::SourceType::GamepadAxisPos:
            for (int d = 0; d < rainfall::input::kMaxGamepads; d++)
                if (rainfall::input::gamepadAxisValue(d, binding.code) > 0.5f) return true;
            return false;
        case rainfall::input::SourceType::GamepadAxisNeg:
            for (int d = 0; d < rainfall::input::kMaxGamepads; d++)
                if (rainfall::input::gamepadAxisValue(d, binding.code) < -0.5f) return true;
            return false;
        case rainfall::input::SourceType::Gyro: {
            float x, y;
            if (rainfall::gyroAim::getStickOverride(&x, &y))
                return (x * x + y * y) > 0.25f;
            return false;
        }
        default:
            return false;
    }
}

void rainfall::input::clearData() {
    mouseUpdateStates();
    s_input.gyroX = 0.0f;
    s_input.gyroY = 0.0f;
    s_input.gyroZ = 0.0f;
    lastPressedKey        = rainfall::input::kKeyUnknown;
    lastGamepadInputFresh = false;
    lastPressedKeyFresh   = false;
    lastScancodeFresh     = false;
    lastGpButtonFresh     = false;
    lastGpAxisFresh       = false;
}

bool rainfall::input::pollLastPressedKey(int* out) {
    if (!lastPressedKeyFresh)
        return false;
    *out = lastPressedKey;
    lastPressedKeyFresh = false;
    return true;
}

bool rainfall::input::pollLastScancode(int* outScancode) {
    if (!lastScancodeFresh)
        return false;
    *outScancode = lastScancodePoll;
    lastScancodeFresh = false;
    return true;
}

bool rainfall::input::pollLastGamepadButton(int* outDevice, int* outButton) {
    if (!lastGpButtonFresh)
        return false;
    *outDevice = lastGpDevicePoll;
    *outButton = lastGpButtonPoll;
    lastGpButtonFresh = false;
    return true;
}

bool rainfall::input::pollLastGamepadAxis(int* outDevice, int* outAxis, bool* outPositive) {
    if (!lastGpAxisFresh)
        return false;
    *outDevice = lastGpDevicePoll;
    *outAxis   = lastGpAxisPoll;
    if (outPositive) *outPositive = lastGpAxisPosPoll;
    lastGpAxisFresh = false;
    return true;
}

bool rainfall::input::pollLastGamepadInput(int* outDevice, rainfall::input::Binding* out) {
    if (!lastGamepadInputFresh)
        return false;
    *outDevice = lastGamepadInputDevice;
    *out       = lastGamepadInput;
    lastGamepadInputFresh = false;
    return true;
}

namespace rainfall::input {
/* Called from input_backend_sdl.cpp */

void noteActiveDevice(Device device) {
    setActiveDevice(device);
}

void noteKeyDown(int scancode) {
    if (scancode < 0 || scancode >= kKeyCount) return;
    s_input.keys[scancode] = true;
    lastPressedKey         = scancode;
    lastPressedKeyFresh    = true;
    lastScancodePoll       = scancode;
    lastScancodeFresh      = true;
}

void noteKeyUp(int scancode) {
    if (scancode < 0 || scancode >= kKeyCount) return;
    s_input.keys[scancode] = false;
    if (lastPressedKey == scancode)
        lastPressedKeyFresh = false;
}

void noteGamepadConnected(int device, bool connected) {
    if (device < 0 || device >= kMaxGamepads) return;
    s_input.gamepads[device].connected = connected;
    if (!connected) {
        s_input.gamepads[device] = GamepadState{};
    }
}

void noteGamepadButton(int device, int button, bool down) {
    if (device < 0 || device >= kMaxGamepads) return;
    if (button < 0 || button >= kGamepadButtonCount) return;
    s_input.gamepads[device].buttons[button] = down;
}

void noteGamepadAxis(int device, int axis, float value) {
    if (device < 0 || device >= kMaxGamepads) return;
    if (axis < 0 || axis >= kGamepadAxisCount) return;
    s_input.gamepads[device].axes[axis] = value;

    if (value > 0.5f) {
        lastGamepadInputDevice = device;
        lastGamepadInput       = { SourceType::GamepadAxisPos, axis };
        lastGamepadInputFresh  = true;
    } else if (value < -0.5f) {
        lastGamepadInputDevice = device;
        lastGamepadInput       = { SourceType::GamepadAxisNeg, axis };
        lastGamepadInputFresh  = true;
    }
}

void noteGamepadBindingButton(int device, int button) {
    lastGamepadInputDevice = device;
    lastGamepadInput       = { SourceType::GamepadButton, button };
    lastGamepadInputFresh  = true;
    lastGpDevicePoll       = device;
    lastGpButtonPoll       = button;
    lastGpButtonFresh      = true;
}

void noteGamepadAxisPoll(int device, int axis, bool positive) {
    lastGpDevicePoll  = device;
    lastGpAxisPoll    = axis;
    lastGpAxisPosPoll = positive;
    lastGpAxisFresh   = true;
}

void noteGyro(float x, float y, float z, u64 timestampNs) {
    s_input.gyroX = x;
    s_input.gyroY = y;
    s_input.gyroZ = z;
    setActiveDevice(Device::Gyro);

    static u64 s_lastSensorNs = 0;
    float dt = s_lastSensorNs > 0 ? (float)(timestampNs - s_lastSensorNs) * 1e-9f : 1.0f / 60.0f;
    s_lastSensorNs = timestampNs;
    if (rainfall::gyroAim::isRollMode()) {
        rainfall::gyroAim::feedRotationRate(-s_input.gyroZ, -s_input.gyroX, dt,
                                      s_input.accelX, s_input.accelY, s_input.accelZ);
    } else {
        rainfall::gyroAim::feedRotationRate(s_input.gyroY, -s_input.gyroX, dt,
                                      s_input.accelX, s_input.accelY, s_input.accelZ);
    }
}
} // namespace rainfall::input


namespace rainfall::input {
static std::chrono::steady_clock::time_point s_lastAccelTime;
static bool s_hasAccel = false;
} // namespace rainfall::input


namespace rainfall::input {
void noteAccel(float x, float y, float z) {
    s_input.accelX = x;
    s_input.accelY = y;
    s_input.accelZ = z;
    s_lastAccelTime = std::chrono::steady_clock::now();
    s_hasAccel = true;
}
} // namespace rainfall::input


bool rainfall::input::getAccelerationG(float* outX, float* outY, float* outZ) {
    constexpr float kStandardGravity = 9.80665f;
    constexpr double kStaleSeconds = 0.5;

    if (!rainfall::gyroAim::isEnabled() || !s_hasAccel) {
        return false;
    }

    const double age = std::chrono::duration<double>(std::chrono::steady_clock::now() - s_lastAccelTime).count();
    if (age > kStaleSeconds) {
        return false;
    }

    *outX = s_input.accelX / kStandardGravity;
    *outY = s_input.accelY / kStandardGravity;
    *outZ = s_input.accelZ / kStandardGravity;
    return true;
}
