#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <rainfall/input/hooks.h>

#include "dolphin/pad.h"
#include "rainfall/input/backend/gyro/gyro_aim.h"
#include "rainfall/input/backend/input_backend.h"
#include "rainfall/input/backend/mouse/input_mouse.h"
#include "rainfall/input/gamepad.h"
#include "rainfall/input/local_source.hpp"
#include "rainfall/input/wpad/wpad.h"

#include "dolphin/os/OSTime.h"

extern "C" bool s_turboInput = false;

#if RAINFALL_DEV_MODE
#include "rainfall/dev/overlay.h"
#include "rainfall/dev/console.h"
#endif

namespace rainfall::input {
const rainfall::input::ActionBinding kRfDefaultActionPadTable[] = {
    { GC_A,          PAD_BUTTON_A     },
    { GC_B,          PAD_BUTTON_B     },
    { GC_X,          PAD_BUTTON_X     },
    { GC_Y,          PAD_BUTTON_Y     },
    { GC_L,          PAD_TRIGGER_L    },
    { GC_R,          PAD_TRIGGER_R    },
    { GC_Z,          PAD_TRIGGER_Z    },
    { GC_START,      PAD_BUTTON_START },
    { GC_DPAD_UP,    PAD_BUTTON_UP    },
    { GC_DPAD_DOWN,  PAD_BUTTON_DOWN  },
    { GC_DPAD_LEFT,  PAD_BUTTON_LEFT  },
    { GC_DPAD_RIGHT, PAD_BUTTON_RIGHT },
};

const int kRfDefaultActionPadTableCount =
    sizeof(kRfDefaultActionPadTable) / sizeof(kRfDefaultActionPadTable[0]);
} // namespace rainfall::input

namespace rainfall::input {
const rainfall::input::ActionBinding kRfWiiActionPadTable[] = {
    { WII_A,          PAD_BUTTON_A     },
    { WII_B,          PAD_BUTTON_B     },
    { WII_ONE,        PAD_BUTTON_X     },
    { WII_TWO,        PAD_BUTTON_Y     },
    { WII_C,          PAD_TRIGGER_L    },
    { WII_Z,          PAD_TRIGGER_Z    },
    { WII_PLUS,       PAD_BUTTON_START },
    { WII_DPAD_UP,    PAD_BUTTON_UP    },
    { WII_DPAD_DOWN,  PAD_BUTTON_DOWN  },
    { WII_DPAD_LEFT,  PAD_BUTTON_LEFT  },
    { WII_DPAD_RIGHT, PAD_BUTTON_RIGHT },
};

const int kRfWiiActionPadTableCount =
    sizeof(kRfWiiActionPadTable) / sizeof(kRfWiiActionPadTable[0]);
} // namespace rainfall::input

namespace rainfall::input {
namespace {
struct ActionLayout {
    int stickUp, stickDown, stickLeft, stickRight;
    int auxUp, auxDown, auxLeft, auxRight;
    int modSlow, modTurbo;
};

constexpr ActionLayout kGameCubeLayout = {
    GC_STICK_UP, GC_STICK_DOWN, GC_STICK_LEFT, GC_STICK_RIGHT,
    GC_CSTICK_UP, GC_CSTICK_DOWN, GC_CSTICK_LEFT, GC_CSTICK_RIGHT,
    GC_MOD_SLOW, GC_MOD_TURBO,
};

constexpr ActionLayout kWiiLayout = {
    WII_STICK_UP, WII_STICK_DOWN, WII_STICK_LEFT, WII_STICK_RIGHT,
    WII_POINTER_UP, WII_POINTER_DOWN, WII_POINTER_LEFT, WII_POINTER_RIGHT,
    WII_MOD_SLOW, WII_MOD_TURBO,
};

const ActionLayout& activeLayout() {
    return rainfall::input::activeProfile() == rainfall::input::Profile::Wii ? kWiiLayout : kGameCubeLayout;
}
}

static rainfall::input::PauseQueryFn    s_pauseQuery    = nullptr;
static rainfall::input::AimQueryFn      s_aimQuery      = nullptr;
static rainfall::input::ResetCallbackFn s_resetCallback = nullptr;
static bool               s_gyroMirrorGlobal = false;

static float s_gyroMouseSensitivity = 0.1f;
} // namespace rainfall::input


void rainfall::input::registerPauseQuery(rainfall::input::PauseQueryFn fn)          { s_pauseQuery       = fn; }
void rainfall::input::registerAimQuery(rainfall::input::AimQueryFn fn)              { s_aimQuery         = fn; }
void rainfall::input::registerResetCallback(rainfall::input::ResetCallbackFn fn)    { s_resetCallback    = fn; }

void rainfall::input::registerGyroConfig(bool enabled, float maxAngleRad, bool invertX, bool invertY, bool rollMode) {
    rainfall::gyroAim::setEnabled(enabled);
    rainfall::gyroAim::setMaxAngle(maxAngleRad);
    rainfall::gyroAim::setInvert(invertX, invertY);
    rainfall::gyroAim::setRollMode(rollMode);
}

void  rainfall::input::setGyroMouseSensitivity(float sensitivity) { s_gyroMouseSensitivity = sensitivity; }
float rainfall::input::getGyroMouseSensitivity()               { return s_gyroMouseSensitivity; }

void rainfall::input::hooksInitState(rainfall::InputLocalState* state) {
    if (!state) return;
    std::memset(state, 0, sizeof(*state));

    state->deadzoneLeft      = 0.15f;
    state->deadzoneRight     = 0.15f;
    state->mouseSensitivity  = 0.1f;
    state->mouseLocked       = false;
    state->virtualNotches    = false;
    state->gyroMirror        = false;

    state->gamepadDeviceIndex = rainfall::input::kNoGamepadDevice;
    state->keyboardEnabled    = true;

    state->slotCount = rainfall::input::kGcBindingSlots;

    state->actionPadTable      = kRfDefaultActionPadTable;
    state->actionPadTableCount = kRfDefaultActionPadTableCount;

    state->resetComboMask = PAD_BUTTON_START | PAD_BUTTON_X | PAD_BUTTON_B;
    state->resetHoldTime  = 40500000LL / 2;

    state->prevButtons    = 0;
    state->resetHoldStart = 0;
    state->resetFired     = false;
}

void rainfall::input::hooksResetState(rainfall::InputLocalState* state) {
    if (!state) return;
    int              slotCount  = state->slotCount;
    rainfall::input::Binding* bindings   = state->bindings;
    int              actionCnt = state->actionCount;
    int              gamepadIdx = state->gamepadDeviceIndex;
    bool             kbEnabled  = state->keyboardEnabled;

    rainfall::input::hooksInitState(state);

    state->bindings           = bindings;
    state->actionCount        = actionCnt;
    state->slotCount          = slotCount;
    state->gamepadDeviceIndex = gamepadIdx;
    state->keyboardEnabled    = kbEnabled;
}

rainfall::input::Profile rainfall::input::activeProfile() {
    return rainfall::wpad::isInit() ? rainfall::input::Profile::Wii : rainfall::input::Profile::Gamecube;
}

void rainfall::input::hooksSetBindingSlots(rainfall::InputLocalState* state, int slotCount) {
    if (!state || slotCount <= 0) return;
    state->slotCount = slotCount;
}

void rainfall::input::hooksSetBindings(rainfall::InputLocalState* state, rainfall::input::Binding* bindings, int actionCount) {
    if (!state) return;
    state->bindings    = bindings;
    state->actionCount = actionCount;
}

void rainfall::input::hooksSetActionPadTable(rainfall::InputLocalState* state, const rainfall::input::ActionBinding* table, int count) {
    if (!state) return;
    state->actionPadTable      = table ? table : kRfDefaultActionPadTable;
    state->actionPadTableCount = table ? count : kRfDefaultActionPadTableCount;
}

void rainfall::input::hooksSetDeadzones(rainfall::InputLocalState* state, float left, float right) {
    if (!state) return;
    state->deadzoneLeft  = left;
    state->deadzoneRight = right;
}

void rainfall::input::hooksSetMouseSensitivity(rainfall::InputLocalState* state, float sensitivity) {
    if (!state) return;
    state->mouseSensitivity = sensitivity;
}

void rainfall::input::hooksSetVirtualNotches(rainfall::InputLocalState* state, bool enabled) {
    if (!state) return;
    state->virtualNotches = enabled;
}

void rainfall::input::hooksSetVirtualNotchIntensity(rainfall::InputLocalState* state, float intensity) {
    if (!state) return;
    state->virtualNotchIntensity = std::clamp(intensity, 0.0f, 1.0f);
}

void rainfall::input::hooksSetGyroMirror(rainfall::InputLocalState* state, bool mirror) {
    if (!state) return;
    state->gyroMirror = mirror;
    s_gyroMirrorGlobal = mirror;
}

void rainfall::input::hooksSetMainStickInvert(rainfall::InputLocalState* state, bool invertX, bool invertY) {
    if (!state) return;
    state->invertStickX = invertX;
    state->invertStickY = invertY;
}

void rainfall::input::hooksSetCStickInvert(rainfall::InputLocalState* state, bool invertX, bool invertY) {
    if (!state) return;
    state->invertCStickX = invertX;
    state->invertCStickY = invertY;
}

void rainfall::input::hooksSetResetCombo(rainfall::InputLocalState* state, u16 padBitMask, OSTime holdTime) {
    if (!state) return;
    state->resetComboMask = padBitMask;
    state->resetHoldTime  = holdTime;
}

void rainfall::input::hooksSetGamepadDevice(rainfall::InputLocalState* state, int deviceIndex) {
    if (!state) return;
    state->gamepadDeviceIndex = deviceIndex;
}

void rainfall::input::hooksSetKeyboardEnabled(rainfall::InputLocalState* state, bool enabled) {
    if (!state) return;
    state->keyboardEnabled = enabled;
}

float rainfall::input::hooksGetMouseSensitivity(const rainfall::InputLocalState* state) {
    return state ? state->mouseSensitivity : 0.0f;
}

void rainfall::input::hooksLockMouse(rainfall::InputLocalState* state)   { if (state) state->mouseLocked = true; }
void rainfall::input::hooksUnlockMouse(rainfall::InputLocalState* state) { if (state) state->mouseLocked = false; }
bool rainfall::input::hooksIsLockMouse(const rainfall::InputLocalState* state) { return state && state->mouseLocked; }

namespace rainfall::input {
static InputLocalState* localState() {
    rainfall::pad::LocalSource* src = rainfall::pad::getLocalSource();
    return src ? &src->m_state : nullptr;
}
} // namespace rainfall::input


void rainfall::input::registerBindings(rainfall::input::Binding* bindings, int actionCount) { rainfall::input::hooksSetBindings(rainfall::input::localState(), bindings, actionCount); }
void rainfall::input::registerDeadzones(float left, float right)                   { rainfall::input::hooksSetDeadzones(rainfall::input::localState(), left, right); }
void rainfall::input::registerMouseSensitivity(float sensitivity)                  { rainfall::input::hooksSetMouseSensitivity(rainfall::input::localState(), sensitivity); }
void rainfall::input::setVirtualNotches(bool enabled)                              { rainfall::input::hooksSetVirtualNotches(rainfall::input::localState(), enabled); }
void rainfall::input::setGyroMirror(bool mirror)                                   { rainfall::input::hooksSetGyroMirror(rainfall::input::localState(), mirror); }
float rainfall::input::getMouseSensitivity()                                   { return rainfall::input::hooksGetMouseSensitivity(rainfall::input::localState()); }
void rainfall::input::lockMouse()                                                    { rainfall::input::hooksLockMouse(rainfall::input::localState()); }
void rainfall::input::unlockMouse()                                                  { rainfall::input::hooksUnlockMouse(rainfall::input::localState()); }
bool rainfall::input::isLockMouse()                                                  { return rainfall::input::hooksIsLockMouse(rainfall::input::localState()); }

namespace rainfall::input {
static void applyVirtualNotches(float& x, float& y, float intensity) {
    static const float kNotchStep = 3.14159265f * 0.25f; // 45 degrees
    static const float kNotchHalfWidth = 0.2618f;        // 15 degrees in radians
    static const float kNotchInnerWidth = 0.1309f;       // 7.5 degrees
    static const float kInnerMinStrength = 0.85f;

    float mag = sqrtf(x * x + y * y);
    if (mag < 0.05f || intensity <= 0.0f) return;

    float angle = atan2f(y, x);
    float snapped = roundf(angle / kNotchStep) * kNotchStep;

    float delta = snapped - angle;
    float distance = fabsf(delta);

    if (distance > kNotchHalfWidth) return;
    float strength;

    if (distance <= kNotchInnerWidth) {
        //already "in" the notch. much stronger pull. you can give it a lil tug tho
        float proximity =  1.0f - (distance / kNotchInnerWidth);
        float falloff = proximity * proximity * (3.0f - 2.0f * proximity);
        strength = intensity * (kInnerMinStrength + (1.0f - kInnerMinStrength) * falloff);
    }
    else {
        //getting close to the notch, slow mag. a wee tug if you will
        float proximity = 1.0f - ((distance - kNotchInnerWidth) / (kNotchHalfWidth - kNotchInnerWidth));
        float falloff = proximity * proximity * (3.0f - 2.0f * proximity);
        strength = intensity * kInnerMinStrength * falloff;
    }
    float adjustedAngle = angle + delta * strength;

    x = cosf(adjustedAngle) * mag;
    y = sinf(adjustedAngle) * mag;
}

static void applyDeadzone(float& x, float& y, float dz) {
    float mag = sqrtf(x * x + y * y);
    if (mag < dz) {
        x = y = 0.0f;
    } else if (mag > 0.0f) {
        float range = 1.0f - dz;
        float scale = (range > 1e-4f) ? ((mag - dz) / range) : 1.0f;
        x = (x / mag) * scale;
        y = (y / mag) * scale;
    }
}

static rainfall::input::Binding getBinding(const rainfall::InputLocalState* state, int action, int slot) {
    if (!state || !state->bindings || action < 0 || action >= state->actionCount) return rainfall::input::bindingNone();
    return state->bindings[action * state->slotCount + slot];
}

static float getGamepadBindingValue(int device, rainfall::input::Binding binding) {
    if (device == rainfall::input::kNoGamepadDevice) return 0.0f;
    switch (binding.type) {
        case rainfall::input::SourceType::GamepadButton:
            return rainfall::input::gamepadButtonHeld(device, binding.code) ? 1.0f : 0.0f;
        case rainfall::input::SourceType::GamepadAxisPos: {
            float v = rainfall::input::gamepadAxisValue(device, binding.code);
            return v > 0.0f ? v : 0.0f;
        }
        case rainfall::input::SourceType::GamepadAxisNeg: {
            float v = rainfall::input::gamepadAxisValue(device, binding.code);
            return v < 0.0f ? -v : 0.0f;
        }
        default:
            return 0.0f;
    }
}

static float getBindingValue(const rainfall::InputLocalState* state, rainfall::input::Binding binding) {
    switch (binding.type) {
        case rainfall::input::SourceType::Keyboard:
            if (!state->keyboardEnabled) return 0.0f;
            return rainfall::input::keyHeld(binding.code) ? 1.0f : 0.0f;

        case rainfall::input::SourceType::GamepadButton:
        case rainfall::input::SourceType::GamepadAxisPos:
        case rainfall::input::SourceType::GamepadAxisNeg: {
            float value = getGamepadBindingValue(state->gamepadDeviceIndex, binding);
            if (state->keyboardEnabled) {
                const int touchSlot = rainfall::input::gamepadTouchSlot();
                if (touchSlot != state->gamepadDeviceIndex) {
                    float touchValue = getGamepadBindingValue(touchSlot, binding);
                    if (touchValue > value) value = touchValue;
                }
            }
            return value;
        }
        case rainfall::input::SourceType::MouseButton:
            return rainfall::input::isMouseButtonDown(binding.code) ? 1.0f : 0.0f;

        default:
            return 0.0f;
    }
}

static float getActionAxis(const rainfall::InputLocalState* state, int action, int slot) {
    return getBindingValue(state, getBinding(state, action, slot));
}
} // namespace rainfall::input


static constexpr float kHeldThreshold = 0.5f;

bool rainfall::input::hooksIsActionHeld(const rainfall::InputLocalState* state, int action) {
    if (!state) return false;
    for (int slot = 0; slot < state->slotCount; slot++) {
        rainfall::input::Binding b = getBinding(state, action, slot);
        if (getBindingValue(state, b) > kHeldThreshold)
            return true;
    }
    return false;
}

bool rainfall::input::isActionHeld(int action) {
    rainfall::pad::LocalSource* src = rainfall::pad::getLocalSource();
    if (!src) return false;
    if (action < 0 || action >= rainfall::input::profileActionCount(rainfall::input::activeProfile())) return false;
    return rainfall::input::hooksIsActionHeld(&src->m_state, action);
}

namespace rainfall::input {
static u16 buildButtons(const InputLocalState* state) {
    u16 buttons = 0;
    const bool wii = rainfall::input::activeProfile() == Profile::Wii;
    const ActionBinding* table = wii ? kRfWiiActionPadTable
                                        : (state->actionPadTable ? state->actionPadTable : kRfDefaultActionPadTable);
    const int count = wii ? kRfWiiActionPadTableCount
                          : (state->actionPadTable ? state->actionPadTableCount : kRfDefaultActionPadTableCount);

    for (int i = 0; i < count; i++) {
        if (rainfall::input::hooksIsActionHeld(state, table[i].action))
            buttons |= table[i].padBit;
    }
    return buttons;
}

static void updateMainStick(PADStatus* pad, InputLocalState* state) {
    const ActionLayout& layout = activeLayout();
    float stickX = 0.0f;
    float stickY = 0.0f;

    for (int slot = 0; slot < state->slotCount; slot++) {
        stickY += getActionAxis(state, layout.stickUp,    slot);
        stickY -= getActionAxis(state, layout.stickDown,  slot);
        stickX -= getActionAxis(state, layout.stickLeft,  slot);
        stickX += getActionAxis(state, layout.stickRight, slot);
    }
    if (state->invertStickX) stickX = -stickX;
    if (state->invertStickY) stickY = -stickY;
    applyDeadzone(stickX, stickY, state->deadzoneLeft);
    if (state->virtualNotches) applyVirtualNotches(stickX, stickY, state->virtualNotchIntensity);

    float mag = sqrtf(stickX * stickX + stickY * stickY);
    if (mag > 1.0f) { stickX /= mag; stickY /= mag; mag = 1.0f; }

    if (rainfall::input::hooksIsActionHeld(state, layout.modSlow)) {
        stickX *= 0.5f;
        stickY *= 0.5f;
        mag    *= 0.5f;
    }

    s_turboInput = rainfall::input::hooksIsActionHeld(state, layout.modTurbo);

    pad->stickX = stickX;
    pad->stickY = stickY;
}

static void updateCStick(PADStatus* pad, InputLocalState* state) {
    const ActionLayout& layout = activeLayout();
    float cstickX = 0.0f;
    float cstickY = 0.0f;
    float dz = state->deadzoneRight;
    float clampVal = 1.0f;

    if (rainfall::input::isWindowFocused() && rainfall::input::useMouse() && state->mouseLocked) {
        const interface_mouse_state* mouse = mouseGetState();

        float rawX = mouse->dx * state->mouseSensitivity + state->mouseRemainderX;
        float rawY = mouse->dy * state->mouseSensitivity + state->mouseRemainderY;

        cstickX += rawX;
        cstickY += rawY;

        state->mouseRemainderX = rawX - cstickX;
        state->mouseRemainderY = rawY - cstickY;

        dz = 0.0f;
        clampVal = 50.0f;
    }

    bool gyroActive = false;
    {
        float gx = 0.0f, gy = 0.0f;
        if (rainfall::input::activeProfile() != Profile::Wii && rainfall::gyroAim::getStickOverride(&gx, &gy)) {
            cstickX += state->gyroMirror ? -gx : gx;
            cstickY += gy;
            dz = 0.0f;
            clampVal = 50.0f;
            gyroActive = true;

            float lx = 0.0f, ly = 0.0f;
            for (int slot = 0; slot < state->slotCount; slot++) {
                ly += getActionAxis(state, layout.stickUp,    slot);
                ly -= getActionAxis(state, layout.stickDown,  slot);
                lx -= getActionAxis(state, layout.stickLeft,  slot);
                lx += getActionAxis(state, layout.stickRight, slot);
            }
            applyDeadzone(lx, ly, state->deadzoneLeft);
            cstickX += lx * 0.3f;
            cstickY += ly * 0.3f;
        }
    }

    if (!gyroActive) {
        float auxX = 0.0f;
        float auxY = 0.0f;
        for (int slot = 0; slot < state->slotCount; slot++) {
            auxY += getActionAxis(state, layout.auxUp,    slot);
            auxY -= getActionAxis(state, layout.auxDown,  slot);
            auxX -= getActionAxis(state, layout.auxLeft,  slot);
            auxX += getActionAxis(state, layout.auxRight, slot);
        }
        cstickX += state->invertCStickX ? -auxX : auxX;
        cstickY += state->invertCStickY ? -auxY : auxY;
    }
    applyDeadzone(cstickX, cstickY, dz);

    float mag = sqrtf(cstickX * cstickX + cstickY * cstickY);
    if (mag > clampVal) { cstickX /= mag; cstickY /= mag; }

    pad->substickX = cstickX;
    pad->substickY = cstickY;
}
} // namespace rainfall::input


namespace rainfall::input {
static std::mutex s_snapshotMutex;
static rainfall::InputSnapshot s_snapshot = {};
} // namespace rainfall::input


namespace rainfall::input {
static void softReset(InputLocalState* state, u16 buttons) {
    if ((buttons & state->resetComboMask) == state->resetComboMask) {
        if (state->resetHoldStart == 0) state->resetHoldStart = OSGetTime();
        if (!state->resetFired && (OSGetTime() - state->resetHoldStart) >= state->resetHoldTime) {
            state->resetFired = true;
            if (s_resetCallback) s_resetCallback();
        }
    } else {
        state->resetHoldStart = 0;
        state->resetFired     = false;
    }
}
} // namespace rainfall::input


void rainfall::input::hooksReadState(PADStatus* pad, rainfall::InputLocalState* state) {
    if (!pad || !state) return;

    mousePollInputs();
    rainfall::input::mouseGyroTick();
    rainfall::input::gamepadRefreshDevices();

    if (rainfall::input::isMouseModeEnabled() && s_pauseQuery && rainfall::input::isWindowFocused() && state->mouseLocked)
        rainfall::input::setRelativeMouseMode(!s_pauseQuery());
    else if (rainfall::input::mouseIsGyroSource() && s_pauseQuery && rainfall::input::isWindowFocused())
        rainfall::input::setRelativeMouseMode(!s_pauseQuery());
    else
        rainfall::input::setRelativeMouseMode(false);

    bool aiming = s_aimQuery ? s_aimQuery() : false;
    if (s_aimQuery) rainfall::gyroAim::setAiming(aiming);

    u16 buttons = rainfall::input::buildButtons(state);

    rainfall::input::updateMainStick(pad, state);
    rainfall::input::updateCStick(pad, state);
    rainfall::input::softReset(state, buttons);

    pad->triggerL = (buttons & PAD_TRIGGER_L) ? 255 : 0;
    pad->triggerR = (buttons & PAD_TRIGGER_R) ? 255 : 0;
    pad->button   = buttons;

    {
        std::lock_guard<std::mutex> lock(s_snapshotMutex);
        s_snapshot.buttons   = buttons;
        s_snapshot.stickX    = pad->stickX;
        s_snapshot.stickY    = pad->stickY;
        s_snapshot.substickX = pad->substickX;
        s_snapshot.substickY = pad->substickY;
        s_snapshot.triggerL  = pad->triggerL;
        s_snapshot.triggerR  = pad->triggerR;
        s_snapshot.turbo     = s_turboInput;
    }

    state->prevButtons = buttons;
    rainfall::gyroAim::consumeAccumulator();
}

void rainfall::input::hooksGetSnapshot(rainfall::InputSnapshot* out) {
    if (!out) return;
    std::lock_guard<std::mutex> lock(s_snapshotMutex);
    *out = s_snapshot;
}

void rainfall::input::hooksRead(PADStatus* pad) {
    rainfall::input::hooksReadState(pad, rainfall::input::localState());
}
