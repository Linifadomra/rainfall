#include "rainfall/input/backend/gyro/gyro_aim.h"
#include <chrono>
#include "rainfall/window.h"
#include "rainfall/render/rf/renderer.h"
#include "rainfall/input/backend/input_backend.h"
#include "rainfall/input/backend/mouse/input_mouse.h"

RFInputState   s_input;
RFInputContext s_inputContext = { RF_INPUT_DEVICE_KEYBOARD_MOUSE };

namespace {

int             lastPressedKey         = RF_INPUT_KEY_UNKNOWN;
bool            lastPressedKeyFresh    = false;
int             lastScancodePoll       = 0;
bool            lastScancodeFresh      = false;

int             lastGamepadInputDevice = -1;
RF_InputBinding lastGamepadInput       = RF_BindingNone();
bool            lastGamepadInputFresh  = false;
int             lastGpDevicePoll       = -1;
int             lastGpButtonPoll       = -1;
bool            lastGpButtonFresh      = false;
int             lastGpAxisPoll         = -1;
bool            lastGpAxisPosPoll      = false;
bool            lastGpAxisFresh        = false;

bool mouseModeEnabled = false;

void setActiveDevice(RF_InputDevice device) {
    if (device == RF_INPUT_DEVICE_KEYBOARD_MOUSE && !mouseModeEnabled)
        return;
    s_inputContext.activeDevice = device;
}

} // namespace

void rfInputSetMouseModeEnabled(bool enabled) {
    mouseModeEnabled = enabled;
    if (!enabled) {
        rfInputSetRelativeMouseMode(false);
    }
}

bool rfInputIsMouseModeEnabled(void) {
    return mouseModeEnabled;
}

bool rfInputUseMouse(void) {
    return mouseModeEnabled && s_inputContext.activeDevice == RF_INPUT_DEVICE_KEYBOARD_MOUSE;
}

bool rfInputUseGyro(void) {
    float x, y;
    return GyroAim_GetStickOverride(&x, &y);
}

void rfInputSetRelativeMouseMode(bool enabled) {
    static bool s_currentRelativeMode = false;
    if (enabled == s_currentRelativeMode) {
        return;
    }

    RFWindow& window = rfRendererGetWindow();
    if (window && window.setRelativeMouseMode(enabled)) {
        s_currentRelativeMode = enabled;
    }
}

bool rfInputIsWindowFocused(void) {
    RFWindow& window = rfRendererGetWindow();
    return window && window.hasInputFocus();
}

bool rfInputKeyHeld(int code) {
    if (code < 0 || code >= RF_INPUT_KEY_COUNT) return false;
    return s_input.keys[code];
}

bool rfInputGamepadButtonHeld(int device, int code) {
    if (device < 0 || device >= RF_INPUT_MAX_GAMEPADS) return false;
    if (code < 0 || code >= RF_INPUT_GAMEPAD_BUTTON_COUNT) return false;
    return s_input.gamepads[device].connected && s_input.gamepads[device].buttons[code];
}

float rfInputGamepadAxisValue(int device, int code) {
    if (device < 0 || device >= RF_INPUT_MAX_GAMEPADS) return 0.0f;
    if (code < 0 || code >= RF_INPUT_GAMEPAD_AXIS_COUNT) return 0.0f;
    if (!s_input.gamepads[device].connected) return 0.0f;
    return s_input.gamepads[device].axes[code];
}

bool rfInputIsGamepadConnected(int device) {
    if (device < 0 || device >= RF_INPUT_MAX_GAMEPADS) return false;
    return s_input.gamepads[device].connected;
}

int rfInputGetGamepadDeviceCount(void) {
    return RF_INPUT_MAX_GAMEPADS;
}

bool rfInputIsBindingHeld(RF_InputBinding binding) {
    switch (binding.type) {
        case RF_SRC_NONE:
            return false;
        case RF_SRC_KEYBOARD:
            return rfInputKeyHeld(binding.code);
        case RF_SRC_GAMEPAD_BUTTON:
            for (int d = 0; d < RF_INPUT_MAX_GAMEPADS; d++)
                if (rfInputGamepadButtonHeld(d, binding.code)) return true;
            return false;
        case RF_SRC_GAMEPAD_AXIS_POS:
            for (int d = 0; d < RF_INPUT_MAX_GAMEPADS; d++)
                if (rfInputGamepadAxisValue(d, binding.code) > 0.5f) return true;
            return false;
        case RF_SRC_GAMEPAD_AXIS_NEG:
            for (int d = 0; d < RF_INPUT_MAX_GAMEPADS; d++)
                if (rfInputGamepadAxisValue(d, binding.code) < -0.5f) return true;
            return false;
        case RF_SRC_GYRO: {
            float x, y;
            if (GyroAim_GetStickOverride(&x, &y))
                return (x * x + y * y) > 0.25f;
            return false;
        }
        default:
            return false;
    }
}

void rfInputClearData(void) {
    mouseUpdateStates();
    s_input.gyroX = 0.0f;
    s_input.gyroY = 0.0f;
    s_input.gyroZ = 0.0f;
    lastPressedKey        = RF_INPUT_KEY_UNKNOWN;
    lastGamepadInputFresh = false;
    lastPressedKeyFresh   = false;
    lastScancodeFresh     = false;
    lastGpButtonFresh     = false;
    lastGpAxisFresh       = false;
}

bool rfInputPollLastPressedKey(int* out) {
    if (!lastPressedKeyFresh)
        return false;
    *out = lastPressedKey;
    lastPressedKeyFresh = false;
    return true;
}

bool rfInputPollLastScancode(int* outScancode) {
    if (!lastScancodeFresh)
        return false;
    *outScancode = lastScancodePoll;
    lastScancodeFresh = false;
    return true;
}

bool rfInputPollLastGamepadButton(int* outDevice, int* outButton) {
    if (!lastGpButtonFresh)
        return false;
    *outDevice = lastGpDevicePoll;
    *outButton = lastGpButtonPoll;
    lastGpButtonFresh = false;
    return true;
}

bool rfInputPollLastGamepadAxis(int* outDevice, int* outAxis, bool* outPositive) {
    if (!lastGpAxisFresh)
        return false;
    *outDevice = lastGpDevicePoll;
    *outAxis   = lastGpAxisPoll;
    if (outPositive) *outPositive = lastGpAxisPosPoll;
    lastGpAxisFresh = false;
    return true;
}

bool rfInputPollLastGamepadInput(int* outDevice, RF_InputBinding* out) {
    if (!lastGamepadInputFresh)
        return false;
    *outDevice = lastGamepadInputDevice;
    *out       = lastGamepadInput;
    lastGamepadInputFresh = false;
    return true;
}

/* Called from input_backend_sdl.cpp */

extern "C" void rfInputBackend_NoteActiveDevice(RF_InputDevice device) {
    setActiveDevice(device);
}

extern "C" void rfInputBackend_NoteKeyDown(int scancode) {
    if (scancode < 0 || scancode >= RF_INPUT_KEY_COUNT) return;
    s_input.keys[scancode] = true;
    lastPressedKey         = scancode;
    lastPressedKeyFresh    = true;
    lastScancodePoll       = scancode;
    lastScancodeFresh      = true;
}

extern "C" void rfInputBackend_NoteKeyUp(int scancode) {
    if (scancode < 0 || scancode >= RF_INPUT_KEY_COUNT) return;
    s_input.keys[scancode] = false;
    if (lastPressedKey == scancode)
        lastPressedKeyFresh = false;
}

extern "C" void rfInputBackend_NoteGamepadConnected(int device, bool connected) {
    if (device < 0 || device >= RF_INPUT_MAX_GAMEPADS) return;
    s_input.gamepads[device].connected = connected;
    if (!connected) {
        s_input.gamepads[device] = RFGamepadState{};
    }
}

extern "C" void rfInputBackend_NoteGamepadButton(int device, int button, bool down) {
    if (device < 0 || device >= RF_INPUT_MAX_GAMEPADS) return;
    if (button < 0 || button >= RF_INPUT_GAMEPAD_BUTTON_COUNT) return;
    s_input.gamepads[device].buttons[button] = down;
}

extern "C" void rfInputBackend_NoteGamepadAxis(int device, int axis, float value) {
    if (device < 0 || device >= RF_INPUT_MAX_GAMEPADS) return;
    if (axis < 0 || axis >= RF_INPUT_GAMEPAD_AXIS_COUNT) return;
    s_input.gamepads[device].axes[axis] = value;

    if (value > 0.5f) {
        lastGamepadInputDevice = device;
        lastGamepadInput       = { RF_SRC_GAMEPAD_AXIS_POS, axis };
        lastGamepadInputFresh  = true;
    } else if (value < -0.5f) {
        lastGamepadInputDevice = device;
        lastGamepadInput       = { RF_SRC_GAMEPAD_AXIS_NEG, axis };
        lastGamepadInputFresh  = true;
    }
}

extern "C" void rfInputBackend_NoteGamepadBindingButton(int device, int button) {
    lastGamepadInputDevice = device;
    lastGamepadInput       = { RF_SRC_GAMEPAD_BUTTON, button };
    lastGamepadInputFresh  = true;
    lastGpDevicePoll       = device;
    lastGpButtonPoll       = button;
    lastGpButtonFresh      = true;
}

extern "C" void rfInputBackend_NoteGamepadAxisPoll(int device, int axis, bool positive) {
    lastGpDevicePoll  = device;
    lastGpAxisPoll    = axis;
    lastGpAxisPosPoll = positive;
    lastGpAxisFresh   = true;
}

extern "C" void rfInputBackend_NoteGyro(float x, float y, float z, u64 timestampNs) {
    s_input.gyroX = x;
    s_input.gyroY = y;
    s_input.gyroZ = z;
    setActiveDevice(RF_INPUT_DEVICE_GYRO);

    static u64 s_lastSensorNs = 0;
    float dt = s_lastSensorNs > 0 ? (float)(timestampNs - s_lastSensorNs) * 1e-9f : 1.0f / 60.0f;
    s_lastSensorNs = timestampNs;
    if (GyroAim_IsRollMode()) {
        GyroAim_FeedRotationRate(-s_input.gyroZ, -s_input.gyroX, dt,
                                      s_input.rightAccelX, s_input.rightAccelY, s_input.rightAccelZ);
    } else {
        GyroAim_FeedRotationRate(s_input.gyroY, -s_input.gyroX, dt,
                                      s_input.rightAccelX, s_input.rightAccelY, s_input.rightAccelZ);
    }
}

static std::chrono::steady_clock::time_point s_lastAccelTime;
static bool s_hasAccel = false;
static bool s_accelFromWiiRemote = false;

extern "C" void rfInputBackend_NoteAccelFromWiiRemote(bool fromWiiRemote) {
    s_accelFromWiiRemote = fromWiiRemote;
}

extern "C" void rfInputBackend_NoteLeftAccel(float x, float y, float z) {
    s_input.leftAccelX = x;
    s_input.leftAccelY = y;
    s_input.leftAccelZ = z;
    s_lastAccelTime = std::chrono::steady_clock::now();
    s_hasAccel = true;
}

extern "C" void rfInputBackend_NoteRightAccel(float x, float y, float z) {
    s_input.rightAccelX = x;
    s_input.rightAccelY = y;
    s_input.rightAccelZ = z;
    s_lastAccelTime = std::chrono::steady_clock::now();
    s_hasAccel = true;
}

bool rfInputGetLeftAccelerationG(float* outX, float* outY, float* outZ) {
    constexpr float kStandardGravity = 9.80665f;
    constexpr double kStaleSeconds = 0.5;

    if (!s_hasAccel) {
        return false;
    }

    const double age = std::chrono::duration<double>(std::chrono::steady_clock::now() - s_lastAccelTime).count();
    if (age > kStaleSeconds) {
        return false;
    }

    *outX = s_input.leftAccelX / kStandardGravity;
    *outY = s_input.leftAccelY / kStandardGravity;
    *outZ = s_input.leftAccelZ / kStandardGravity;
    return true;
}

bool rfInputGetRightAccelerationG(float* outX, float* outY, float* outZ) {
    constexpr float kStandardGravity = 9.80665f;
    constexpr double kStaleSeconds = 0.5;

    if (!(GyroAim_IsEnabled() || s_accelFromWiiRemote) || !s_hasAccel) {
        return false;
    }

    const double age = std::chrono::duration<double>(std::chrono::steady_clock::now() - s_lastAccelTime).count();
    if (age > kStaleSeconds) {
        return false;
    }

    *outX = s_input.rightAccelX / kStandardGravity;
    *outY = s_input.rightAccelY / kStandardGravity;
    *outZ = s_input.rightAccelZ / kStandardGravity;
    return true;
}