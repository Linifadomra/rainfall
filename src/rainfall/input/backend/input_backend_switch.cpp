#include "rainfall/input/backend/input_backend.h"
#include "rainfall/input/gamepad.h"
#include "rainfall/input/hooks.h"

#include <switch.h>

#include <cmath>
#include <cstdio>
#include <cstring>

namespace rainfall::input {
void noteActiveDevice(Device device);
void noteGamepadConnected(int device, bool connected);
void noteGamepadButton(int device, int button, bool down);
void noteGamepadAxis(int device, int axis, float value);
void noteGamepadBindingButton(int device, int button);
void noteGamepadAxisPoll(int device, int axis, bool positive);
void noteGyro(float x, float y, float z, u64 timestampNs);
void noteAccel(float x, float y, float z);
} // namespace rainfall::input


bool rainfall::input::mouseIsGyroSource() { return false; }
void rainfall::input::mouseGyroTick() {}
void rainfall::input::gamepadRefreshDevices() {}
void rainfall::input::setGyroUseMouse(bool) {}
bool rainfall::input::getPointerOnScreen(float*, float*) { return false; }


namespace rainfall::input {
namespace {

/* SDL-compatible button/axis indices used by pc Switch bindings. */
constexpr int kBtnSouth         = 0;
constexpr int kBtnEast          = 1;
constexpr int kBtnWest          = 2;
constexpr int kBtnNorth         = 3;
constexpr int kBtnBack          = 4;
constexpr int kBtnGuide         = 5;
constexpr int kBtnStart         = 6;
constexpr int kBtnLeftStick     = 7;
constexpr int kBtnRightStick    = 8;
constexpr int kBtnLeftShoulder  = 9;
constexpr int kBtnRightShoulder = 10;
constexpr int kBtnDpadUp        = 11;
constexpr int kBtnDpadDown      = 12;
constexpr int kBtnDpadLeft      = 13;
constexpr int kBtnDpadRight     = 14;
constexpr int kBtnCount         = 15;

constexpr int kSwitchDevice = 0;

constexpr int kAxisLeftX  = 0;
constexpr int kAxisLeftY  = 1;
constexpr int kAxisRightX = 2;
constexpr int kAxisRightY = 3;
constexpr int kAxisLeftT  = 4;
constexpr int kAxisRightT = 5;

struct ButtonMap {
    u64 hidMask;
    int sdlBtn;
};

constexpr ButtonMap kButtonMap[] = {
    { HidNpadButton_B,      kBtnSouth },
    { HidNpadButton_A,      kBtnEast },
    { HidNpadButton_Y,      kBtnWest },
    { HidNpadButton_X,      kBtnNorth },
    { HidNpadButton_Minus,  kBtnBack },
    { HidNpadButton_Plus,   kBtnStart },
    { HidNpadButton_StickL, kBtnLeftStick },
    { HidNpadButton_StickR, kBtnRightStick },
    { HidNpadButton_L,      kBtnLeftShoulder },
    { HidNpadButton_R,      kBtnRightShoulder },
    { HidNpadButton_Up,     kBtnDpadUp },
    { HidNpadButton_Down,   kBtnDpadDown },
    { HidNpadButton_Left,   kBtnDpadLeft },
    { HidNpadButton_Right,  kBtnDpadRight },
};

bool s_padInitialised = false;
PadState s_pad;
HidSixAxisSensorHandle s_sixaxis[4]{};
int s_sixaxisCount = 0;
bool s_connected = false;

bool s_prevButtons[kBtnCount] = {};
float s_prevAxes[6] = {};

HidVibrationDeviceHandle s_vibHandles[2];
int  s_vibHandleCount  = 0;
bool s_vibHandlesValid = false;

void initVibration() {
    s_vibHandlesValid = false;
    s_vibHandleCount = 0;

    HidNpadIdType padId = HidNpadIdType_Handheld;
    HidNpadStyleTag padStyle = HidNpadStyleTag_NpadHandheld;

    u32 styleSet = hidGetNpadStyleSet(HidNpadIdType_No1);
    if (styleSet & HidNpadStyleTag_NpadFullKey) {
        padId = HidNpadIdType_No1;
        padStyle = HidNpadStyleTag_NpadFullKey;
    } else if (styleSet & HidNpadStyleTag_NpadJoyDual) {
        padId = HidNpadIdType_No1;
        padStyle = HidNpadStyleTag_NpadJoyDual;
    }

    Result rc = hidInitializeVibrationDevices(s_vibHandles, 2, padId, padStyle);
    if (R_FAILED(rc))
        return;

    s_vibHandleCount = 2;
    s_vibHandlesValid = true;
}

void initPad() {
    if (s_padInitialised) return;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&s_pad);
    s_sixaxisCount = 0;
    if (R_SUCCEEDED(hidGetSixAxisSensorHandles(&s_sixaxis[0], 1,
                                               HidNpadIdType_Handheld,
                                               HidNpadStyleTag_NpadHandheld))) {
        ++s_sixaxisCount;
    }
    if (R_SUCCEEDED(hidGetSixAxisSensorHandles(&s_sixaxis[1], 2,
                                               HidNpadIdType_No1,
                                               HidNpadStyleTag_NpadJoyDual))) {
        s_sixaxisCount += 2;
    }
    for (int i = 0; i < s_sixaxisCount; ++i) {
        hidStartSixAxisSensor(s_sixaxis[i]);
    }
    initVibration();
    s_padInitialised = true;
}

void pollSixAxis() {
    if (s_sixaxisCount == 0) return;
    HidSixAxisSensorState state{};
    if (hidGetSixAxisSensorStates(s_sixaxis[0], &state, 1) != 1) return;
    rainfall::input::noteGyro(state.angular_velocity.x,
                            state.angular_velocity.y,
                            state.angular_velocity.z,
                            armTicksToNs(state.sampling_number));
    rainfall::input::noteAccel(state.acceleration.x,
                             state.acceleration.y,
                             state.acceleration.z);
}

static float stickToAxis(s32 raw) {
    /* pad stick is roughly -0x7fff..0x7fff */
    float v = static_cast<float>(raw) / 32767.0f;
    if (v > 1.0f) v = 1.0f;
    if (v < -1.0f) v = -1.0f;
    return v;
}

}
} // namespace rainfall::input

void rainfall::input::processEvent(void* event) {
    (void)event;
    if (!s_padInitialised) {
        initPad();
    }

    padUpdate(&s_pad);
    const bool connected = padIsConnected(&s_pad);

    if (!connected) {
        for (int i = 0; i < kBtnCount; ++i) {
            if (s_prevButtons[i]) {
                rainfall::input::noteGamepadButton(kSwitchDevice, i, false);
                s_prevButtons[i] = false;
            }
        }
        for (int a = 0; a < 6; ++a) {
            rainfall::input::noteGamepadAxis(kSwitchDevice, a, 0.0f);
            s_prevAxes[a] = 0.0f;
        }
        if (s_connected) {
            s_connected = false;
            rainfall::input::noteGamepadConnected(kSwitchDevice, false);
        }
        return;
    }

    if (!s_connected) {
        s_connected = true;
        memset(s_prevButtons, 0, sizeof(s_prevButtons));
        memset(s_prevAxes, 0, sizeof(s_prevAxes));
        rainfall::input::noteGamepadConnected(kSwitchDevice, true);
    }

    const u64 down = padGetButtons(&s_pad);

    for (const ButtonMap& m : kButtonMap) {
        const bool isDown = (down & m.hidMask) != 0;
        rainfall::input::noteGamepadButton(kSwitchDevice, m.sdlBtn, isDown);
        if (isDown) {
            rainfall::input::noteActiveDevice(rainfall::input::Device::Gamepad);
            if (!s_prevButtons[m.sdlBtn]) {
                rainfall::input::noteGamepadBindingButton(kSwitchDevice, m.sdlBtn);
            }
        }
        s_prevButtons[m.sdlBtn] = isDown;
    }

    /* ZL / ZR as digital shoulders via triggers when held */
    const bool zl = (down & HidNpadButton_ZL) != 0;
    const bool zr = (down & HidNpadButton_ZR) != 0;

    HidAnalogStickState left = padGetStickPos(&s_pad, 0);
    HidAnalogStickState right = padGetStickPos(&s_pad, 1);

    const float axes[6] = {
        stickToAxis(left.x),
        -stickToAxis(left.y), /* match SDL: +Y down */
        stickToAxis(right.x),
        -stickToAxis(right.y),
        zl ? 1.0f : 0.0f,
        zr ? 1.0f : 0.0f,
    };

    for (int ga = 0; ga < 6; ++ga) {
        const float v = axes[ga];
        if (std::fabs(v) > 1e-3f) {
            rainfall::input::noteActiveDevice(rainfall::input::Device::Gamepad);
        }
        rainfall::input::noteGamepadAxis(kSwitchDevice, ga, v);
        if (std::fabs(v) > 0.6f && std::fabs(s_prevAxes[ga]) <= 0.6f) {
            rainfall::input::noteGamepadAxisPoll(kSwitchDevice, ga, v > 0.0f);
        }
        s_prevAxes[ga] = v;
    }

    pollSixAxis();
}

bool rainfall::input::gamepadIsConnected(int device) {
    if (device != kSwitchDevice) return false;
    return s_connected;
}

int rainfall::input::gamepadTouchSlot() {
    return rainfall::input::kNoGamepadDevice;
}

const char* rainfall::input::gamepadGetName(int device) {
    if (device != kSwitchDevice) return "";
    return "Switch Controller";
}

rainfall::input::GamepadType rainfall::input::gamepadGetType(int device) {
    if (device != kSwitchDevice || !s_connected) return rainfall::input::GamepadType::Unknown;
    return rainfall::input::GamepadType::NintendoSwitchPro;
}

void rainfall::input::gamepadInitAttached() {
    initPad();
}

void rainfall::input::gamepadRumble(int device, u16 lowFreq, u16 highFreq, u32 durationMs) {
    (void)device;
    if (!s_padInitialised || !s_vibHandlesValid || s_vibHandleCount == 0)
        return;

    const float kAmpScale = 0.35f;
    const float lo = ((float)lowFreq  / 65535.0f) * kAmpScale;
    const float hi = ((float)highFreq / 65535.0f) * kAmpScale;

    HidVibrationValue values[2];
    for (int i = 0; i < s_vibHandleCount; ++i) {
        values[i].amp_low   = lo;
        values[i].amp_high  = hi;
        values[i].freq_low  = 160.0f;
        values[i].freq_high = 320.0f;
    }

    hidSendVibrationValues(s_vibHandles, values, s_vibHandleCount);
    (void)durationMs;
}

void rainfall::input::gamepadStopRumble(int device) {
    (void)device;
    if (!s_padInitialised || !s_vibHandlesValid || s_vibHandleCount == 0)
        return;

    HidVibrationValue values[2] = {};
    hidSendVibrationValues(s_vibHandles, values, s_vibHandleCount);
}
