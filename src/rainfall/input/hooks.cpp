#include <cmath>
#include <cstring>
#include <rainfall/input/hooks.h>

#include "dolphin/pad.h"
#include "rainfall/input/backend/gyro/gyro_aim.h"
#include "rainfall/input/backend/input_backend.h"
#include "rainfall/input/backend/mouse/input_mouse.h"
#include "rainfall/input/local_source.hpp"

#include "dolphin/os/OSTime.h"

extern "C" bool s_turboInput = false;

#if RAINFALL_DEV_MODE
extern "C" {
    bool rfDevOverlayIsVisible(void);
    bool rfDevConsoleIsOpen(void);
}
#endif

const RF_ActionBinding kRfDefaultActionPadTable[] = {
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

static RF_PauseQueryFn    s_pauseQuery    = nullptr;
static RF_AimQueryFn      s_aimQuery      = nullptr;
static RF_ResetCallbackFn s_resetCallback = nullptr;
static bool               s_gyroMirrorGlobal = false;

static float s_gyroMouseSensitivity = 0.1f;

void rfInput_RegisterPauseQuery(RF_PauseQueryFn fn)          { s_pauseQuery       = fn; }
void rfInput_RegisterAimQuery(RF_AimQueryFn fn)              { s_aimQuery         = fn; }
void rfInput_RegisterResetCallback(RF_ResetCallbackFn fn)    { s_resetCallback    = fn; }

void rfInput_RegisterGyroConfig(bool enabled, float maxAngleRad, bool invertX, bool invertY, bool rollMode) {
    GyroAim_SetEnabled(enabled);
    GyroAim_SetMaxAngle(maxAngleRad);
    GyroAim_SetInvert(invertX, invertY);
    GyroAim_SetRollMode(rollMode);
}

void  rfInput_SetGyroMouseSensitivity(float sensitivity) { s_gyroMouseSensitivity = sensitivity; }
float rfInput_GetGyroMouseSensitivity(void)               { return s_gyroMouseSensitivity; }

void rfInputHooks_InitState(RFInputLocalState* state) {
    if (!state) return;
    std::memset(state, 0, sizeof(*state));

    state->deadzoneLeft      = 0.15f;
    state->deadzoneRight     = 0.15f;
    state->mouseSensitivity  = 0.1f;
    state->mouseLocked       = false;
    state->virtualNotches    = false;
    state->gyroMirror        = false;

    state->gamepadDeviceIndex = RF_NO_GAMEPAD_DEVICE;
    state->keyboardEnabled    = true;

    state->actionPadTable      = kRfDefaultActionPadTable;
    state->actionPadTableCount = kRfDefaultActionPadTableCount;

    state->resetComboMask = PAD_BUTTON_START | PAD_BUTTON_X | PAD_BUTTON_B;
    state->resetHoldTime  = 40500000LL / 2;

    state->prevButtons    = 0;
    state->resetHoldStart = 0;
    state->resetFired     = false;
}

void rfInputHooks_ResetState(RFInputLocalState* state) {
    if (!state) return;
    RF_InputBinding* bindings   = state->bindings;
    int              actionCnt = state->actionCount;
    int              gamepadIdx = state->gamepadDeviceIndex;
    bool             kbEnabled  = state->keyboardEnabled;

    rfInputHooks_InitState(state);

    state->bindings           = bindings;
    state->actionCount        = actionCnt;
    state->gamepadDeviceIndex = gamepadIdx;
    state->keyboardEnabled    = kbEnabled;
}

void rfInputHooks_SetBindings(RFInputLocalState* state, RF_InputBinding* bindings, int actionCount) {
    if (!state) return;
    state->bindings    = bindings;
    state->actionCount = actionCount;
}

void rfInputHooks_SetActionPadTable(RFInputLocalState* state, const RF_ActionBinding* table, int count) {
    if (!state) return;
    state->actionPadTable      = table ? table : kRfDefaultActionPadTable;
    state->actionPadTableCount = table ? count : kRfDefaultActionPadTableCount;
}

void rfInputHooks_SetDeadzones(RFInputLocalState* state, float left, float right) {
    if (!state) return;
    state->deadzoneLeft  = left;
    state->deadzoneRight = right;
}

void rfInputHooks_SetMouseSensitivity(RFInputLocalState* state, float sensitivity) {
    if (!state) return;
    state->mouseSensitivity = sensitivity;
}

void rfInputHooks_SetVirtualNotches(RFInputLocalState* state, bool enabled) {
    if (!state) return;
    state->virtualNotches = enabled;
}

void rfInputHooks_SetGyroMirror(RFInputLocalState* state, bool mirror) {
    if (!state) return;
    state->gyroMirror = mirror;
    s_gyroMirrorGlobal = mirror;
}

void rfInputHooks_SetResetCombo(RFInputLocalState* state, u16 padBitMask, OSTime holdTime) {
    if (!state) return;
    state->resetComboMask = padBitMask;
    state->resetHoldTime  = holdTime;
}

void rfInputHooks_SetGamepadDevice(RFInputLocalState* state, int deviceIndex) {
    if (!state) return;
    state->gamepadDeviceIndex = deviceIndex;
}

void rfInputHooks_SetKeyboardEnabled(RFInputLocalState* state, bool enabled) {
    if (!state) return;
    state->keyboardEnabled = enabled;
}

float rfInputHooks_GetMouseSensitivity(const RFInputLocalState* state) {
    return state ? state->mouseSensitivity : 0.0f;
}

void rfInputHooks_LockMouse(RFInputLocalState* state)   { if (state) state->mouseLocked = true; }
void rfInputHooks_UnlockMouse(RFInputLocalState* state) { if (state) state->mouseLocked = false; }
bool rfInputHooks_IsLockMouse(const RFInputLocalState* state) { return state && state->mouseLocked; }

static RFInputLocalState* rfHooks_LocalState(void) {
    rainfall::pad::LocalSource* src = rainfall::pad::GetLocalSource();
    return src ? &src->m_state : nullptr;
}

void rfInput_RegisterBindings(RF_InputBinding* bindings, int actionCount) { rfInputHooks_SetBindings(rfHooks_LocalState(), bindings, actionCount); }
void rfInput_RegisterGamepadDevice(int deviceIndex)                       { rfInputHooks_SetGamepadDevice(rfHooks_LocalState(), deviceIndex); }
void rfInput_RegisterDeadzones(float left, float right)                   { rfInputHooks_SetDeadzones(rfHooks_LocalState(), left, right); }
void rfInput_RegisterMouseSensitivity(float sensitivity)                  { rfInputHooks_SetMouseSensitivity(rfHooks_LocalState(), sensitivity); }
void rfInput_SetVirtualNotches(bool enabled)                              { rfInputHooks_SetVirtualNotches(rfHooks_LocalState(), enabled); }
void rfInput_SetGyroMirror(bool mirror)                                   { rfInputHooks_SetGyroMirror(rfHooks_LocalState(), mirror); }
float rfInput_GetMouseSensitivity(void)                                   { return rfInputHooks_GetMouseSensitivity(rfHooks_LocalState()); }
void rfLockMouse(void)                                                    { rfInputHooks_LockMouse(rfHooks_LocalState()); }
void rfUnlockMouse(void)                                                  { rfInputHooks_UnlockMouse(rfHooks_LocalState()); }
bool rfIsLockMouse(void)                                                  { return rfInputHooks_IsLockMouse(rfHooks_LocalState()); }

static void applyVirtualNotches(float& x, float& y) {
    static const float kNotchHalfWidth = 0.2618f; // 15 degrees in radians
    float mag = sqrtf(x * x + y * y);
    if (mag < 0.05f) return;
    float angle = atan2f(y, x);
    float snapped = roundf(angle / (3.14159265f * 0.25f)) * (3.14159265f * 0.25f);
    if (fabsf(angle - snapped) <= kNotchHalfWidth) {
        x = cosf(snapped) * mag;
        y = sinf(snapped) * mag;
    }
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

static RF_InputBinding getBinding(const RFInputLocalState* state, int action, int slot) {
    if (!state || !state->bindings || action < 0 || action >= state->actionCount) return RF_BindingNone();
    return state->bindings[action * 2 + slot];
}

static float getBindingValue(const RFInputLocalState* state, RF_InputBinding binding) {
    switch (binding.type) {
        case RF_SRC_KEYBOARD:
            if (!state->keyboardEnabled) return 0.0f;
            return rfInputKeyHeld(binding.code) ? 1.0f : 0.0f;

        case RF_SRC_GAMEPAD_BUTTON:
            if (state->gamepadDeviceIndex == RF_NO_GAMEPAD_DEVICE) return 0.0f;
            return rfInputGamepadButtonHeld(state->gamepadDeviceIndex, binding.code) ? 1.0f : 0.0f;

        case RF_SRC_GAMEPAD_AXIS_POS: {
            if (state->gamepadDeviceIndex == RF_NO_GAMEPAD_DEVICE) return 0.0f;
            float v = rfInputGamepadAxisValue(state->gamepadDeviceIndex, binding.code);
            return v > 0.0f ? v : 0.0f;
        }
        case RF_SRC_GAMEPAD_AXIS_NEG: {
            if (state->gamepadDeviceIndex == RF_NO_GAMEPAD_DEVICE) return 0.0f;
            float v = rfInputGamepadAxisValue(state->gamepadDeviceIndex, binding.code);
            return v < 0.0f ? -v : 0.0f;
        }
        default:
            return 0.0f;
    }
}

static float getActionAxis(const RFInputLocalState* state, int action, int slot) {
    return getBindingValue(state, getBinding(state, action, slot));
}

bool rfInputHooks_IsActionHeld(const RFInputLocalState* state, int action) {
    if (!state) return false;
    for (int slot = 0; slot < 2; slot++) {
        RF_InputBinding b = getBinding(state, action, slot);
        if (getBindingValue(state, b) > 0.0f)
            return true;
    }
    return false;
}

bool rfInput_IsActionHeld(int action) {
    if (action < 0 || action >= GC_ACTION_COUNT) return false;
    rainfall::pad::LocalSource* src = rainfall::pad::GetLocalSource();
    if (!src) return false;
    return rfInputHooks_IsActionHeld(&src->m_state, action);
}

static u16 rfHooks_BuildButtons(const RFInputLocalState* state) {
    u16 buttons = 0;
    const RF_ActionBinding* table = state->actionPadTable ? state->actionPadTable : kRfDefaultActionPadTable;
    int count = state->actionPadTable ? state->actionPadTableCount : kRfDefaultActionPadTableCount;

    for (int i = 0; i < count; i++) {
        if (rfInputHooks_IsActionHeld(state, table[i].action))
            buttons |= table[i].padBit;
    }
    return buttons;
}

static void rfHooks_UpdateMainStick(PADStatus* pad, RFInputLocalState* state) {
    float stickX = 0.0f;
    float stickY = 0.0f;

    for (int slot = 0; slot < 2; slot++) {
        stickY += getActionAxis(state, GC_STICK_UP,    slot);
        stickY -= getActionAxis(state, GC_STICK_DOWN,  slot);
        stickX -= getActionAxis(state, GC_STICK_LEFT,  slot);
        stickX += getActionAxis(state, GC_STICK_RIGHT, slot);
    }
    applyDeadzone(stickX, stickY, state->deadzoneLeft);
    if (state->virtualNotches) applyVirtualNotches(stickX, stickY);

    float mag = sqrtf(stickX * stickX + stickY * stickY);
    if (mag > 1.0f) { stickX /= mag; stickY /= mag; mag = 1.0f; }

    if (rfInputHooks_IsActionHeld(state, GC_MOD_SLOW)) {
        stickX *= 0.5f;
        stickY *= 0.5f;
        mag    *= 0.5f;
    }

    s_turboInput = rfInputHooks_IsActionHeld(state, GC_MOD_TURBO);

    pad->stickX = stickX;
    pad->stickY = stickY;
}

static void rfHooks_UpdateCStick(PADStatus* pad, RFInputLocalState* state) {
    float cstickX = 0.0f;
    float cstickY = 0.0f;
    float dz = state->deadzoneRight;
    float clampVal = 1.0f;

    if (rfInputIsWindowFocused() && rfInputUseMouse() && state->mouseLocked) {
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
        if (GyroAim_GetStickOverride(&gx, &gy)) {
            cstickX += state->gyroMirror ? -gx : gx;
            cstickY += gy;
            dz = 0.0f;
            clampVal = 50.0f;
            gyroActive = true;

            float lx = 0.0f, ly = 0.0f;
            for (int slot = 0; slot < 2; slot++) {
                ly += getActionAxis(state, GC_STICK_UP,    slot);
                ly -= getActionAxis(state, GC_STICK_DOWN,  slot);
                lx -= getActionAxis(state, GC_STICK_LEFT,  slot);
                lx += getActionAxis(state, GC_STICK_RIGHT, slot);
            }
            applyDeadzone(lx, ly, state->deadzoneLeft);
            cstickX += lx * 0.3f;
            cstickY += ly * 0.3f;
        }
    }

    if (!gyroActive) {
        for (int slot = 0; slot < 2; slot++) {
            cstickY += getActionAxis(state, GC_CSTICK_UP,    slot);
            cstickY -= getActionAxis(state, GC_CSTICK_DOWN,  slot);
            cstickX -= getActionAxis(state, GC_CSTICK_LEFT,  slot);
            cstickX += getActionAxis(state, GC_CSTICK_RIGHT, slot);
        }
    }
    applyDeadzone(cstickX, cstickY, dz);

    float mag = sqrtf(cstickX * cstickX + cstickY * cstickY);
    if (mag > clampVal) { cstickX /= mag; cstickY /= mag; }

    pad->substickX = cstickX;
    pad->substickY = cstickY;
}

static void rfHooks_SoftReset(RFInputLocalState* state, u16 buttons) {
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

void rfInputHooks_ReadState(PADStatus* pad, RFInputLocalState* state) {
    if (!pad || !state) return;

    mousePollInputs();
    rfInputMouseGyroTick();

    if (rfInputIsMouseModeEnabled() && s_pauseQuery && rfInputIsWindowFocused() && state->mouseLocked)
        rfInputSetRelativeMouseMode(!s_pauseQuery());
    else if (rfInputMouseIsGyroSource() && s_pauseQuery && rfInputIsWindowFocused())
        rfInputSetRelativeMouseMode(!s_pauseQuery());
    else
        rfInputSetRelativeMouseMode(false);

    bool aiming = s_aimQuery ? s_aimQuery() : false;
    if (s_aimQuery) GyroAim_SetAiming(aiming);

    u16 buttons = rfHooks_BuildButtons(state);

    rfHooks_UpdateMainStick(pad, state);
    rfHooks_UpdateCStick(pad, state);
    rfHooks_SoftReset(state, buttons);

    pad->triggerL = (buttons & PAD_TRIGGER_L) ? 255 : 0;
    pad->triggerR = (buttons & PAD_TRIGGER_R) ? 255 : 0;
    pad->button   = buttons;

    state->prevButtons = buttons;
    GyroAim_ConsumeAccumulator();
}

void rfInputHooks_Read(PADStatus* pad) {
    rfInputHooks_ReadState(pad, rfHooks_LocalState());
}
