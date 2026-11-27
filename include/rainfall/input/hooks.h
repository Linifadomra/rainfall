#pragma once
#ifndef RAINFALL_INPUT_HOOKS_H
#define RAINFALL_INPUT_HOOKS_H

#include "dolphin/os/OSTime.h"
#include "dolphin/pad.h"
#include <rainfall/input/action.h>
#include <rainfall/input/input.h>

#ifdef __cplusplus
extern "C" {
#endif

enum GCAction {
    GC_A            = 0,
    GC_B            = 1,
    GC_X            = 2,
    GC_Y            = 3,
    GC_L            = 4,
    GC_R            = 5,
    GC_Z            = 6,
    GC_START        = 7,
    GC_DPAD_UP      = 8,
    GC_DPAD_DOWN    = 9,
    GC_DPAD_LEFT    = 10,
    GC_DPAD_RIGHT   = 11,
    GC_STICK_UP     = 12,
    GC_STICK_DOWN   = 13,
    GC_STICK_LEFT   = 14,
    GC_STICK_RIGHT  = 15,
    GC_CSTICK_UP    = 16,
    GC_CSTICK_DOWN  = 17,
    GC_CSTICK_LEFT  = 18,
    GC_CSTICK_RIGHT = 19,
    GC_MOD_SLOW     = 20,
    GC_MOD_TURBO    = 21,
    GC_SYS_REWIND   = 22,
    GC_ACTION_COUNT = 23
};

typedef struct RF_ActionBinding {
    int action;
    u16 padBit;
} RF_ActionBinding;

#define RF_NO_GAMEPAD_DEVICE (-1)

typedef struct RFInputLocalState {
    RF_InputBinding* bindings;
    int              actionCount;
    int              slotCount;

    const RF_ActionBinding* actionPadTable;
    int                      actionPadTableCount;

    float deadzoneLeft;
    float deadzoneRight;
    float mouseSensitivity;
    float mouseRemainderX;
    float mouseRemainderY;

    bool mouseLocked;
    bool virtualNotches;
    float virtualNotchIntensity = 1.0f;
    bool gyroMirror;
    bool invertStickX;
    bool invertStickY;
    bool invertCStickX;
    bool invertCStickY;

    int  gamepadDeviceIndex; /* RF_NO_GAMEPAD_DEVICE to ignore gamepad bindings */
    bool keyboardEnabled;

    u16    resetComboMask;
    OSTime resetHoldTime;

    u16    prevButtons;
    OSTime resetHoldStart;
    bool   resetFired;
} RFInputLocalState;

void rfInputHooks_InitState(RFInputLocalState* state);

void rfInputHooks_ResetState(RFInputLocalState* state);

void rfInputHooks_SetBindingSlots(RFInputLocalState* state, int slotCount);
RF_Profile rfInput_ActiveProfile(void);
void rfInputHooks_SetBindings(RFInputLocalState* state, RF_InputBinding* bindings, int actionCount);
void rfInputHooks_SetActionPadTable(RFInputLocalState* state, const RF_ActionBinding* table, int count);
void rfInputHooks_SetDeadzones(RFInputLocalState* state, float left, float right);
void rfInputHooks_SetMouseSensitivity(RFInputLocalState* state, float sensitivity);
void rfInputHooks_SetVirtualNotches(RFInputLocalState* state, bool enabled);
void rfInputHooks_SetVirtualNotchIntensity(RFInputLocalState* state, float intensity);
void rfInputHooks_SetGyroMirror(RFInputLocalState* state, bool mirror);
void rfInputHooks_SetMainStickInvert(RFInputLocalState* state, bool invertX, bool invertY);
void rfInputHooks_SetCStickInvert(RFInputLocalState* state, bool invertX, bool invertY);
void rfInputHooks_SetResetCombo(RFInputLocalState* state, u16 padBitMask, OSTime holdTime);

void rfInputHooks_SetGamepadDevice(RFInputLocalState* state, int deviceIndex);
void rfInputHooks_SetKeyboardEnabled(RFInputLocalState* state, bool enabled);

float rfInputHooks_GetMouseSensitivity(const RFInputLocalState* state);

bool rfInputHooks_IsActionHeld(const RFInputLocalState* state, int action);
bool rfInput_IsActionHeld(int action);

typedef bool (*RF_PauseQueryFn)(void);
typedef bool (*RF_AimQueryFn)(void);
typedef void (*RF_ResetCallbackFn)(void);

void rfInput_RegisterPauseQuery(RF_PauseQueryFn fn);
void rfInput_RegisterAimQuery(RF_AimQueryFn fn);
void rfInput_RegisterResetCallback(RF_ResetCallbackFn fn);
void rfInput_RegisterGyroConfig(bool enabled, float maxAngleRad, bool invertX, bool invertY, bool rollMode);

typedef struct RFInputSnapshot {
    u16   buttons;
    float stickX;
    float stickY;
    float substickX;
    float substickY;
    u8    triggerL;
    u8    triggerR;
    bool  turbo;
} RFInputSnapshot;

void rfInputHooks_GetSnapshot(RFInputSnapshot* out);

void rfInputHooks_ReadState(PADStatus* pad, RFInputLocalState* state);
void rfInputHooks_LockMouse(RFInputLocalState* state);
void rfInputHooks_UnlockMouse(RFInputLocalState* state);
bool rfInputHooks_IsLockMouse(const RFInputLocalState* state);

void  rfInput_RegisterBindings(RF_InputBinding* bindings, int actionCount);
void  rfInput_RegisterDeadzones(float left, float right);
void  rfInput_RegisterMouseSensitivity(float sensitivity);
void  rfInput_SetVirtualNotches(bool enabled);
void  rfInput_SetGyroMirror(bool mirror);
float rfInput_GetMouseSensitivity(void);
void  rfInputHooks_Read(PADStatus* pad);
void  rfLockMouse(void);
void  rfUnlockMouse(void);
bool  rfIsLockMouse(void);

void  rfInput_SetGyroMouseSensitivity(float sensitivity);
float rfInput_GetGyroMouseSensitivity(void);

extern const RF_ActionBinding kRfDefaultActionPadTable[];
extern const int              kRfDefaultActionPadTableCount;
extern const RF_ActionBinding kRfWiiActionPadTable[];
extern const int              kRfWiiActionPadTableCount;

#ifdef __cplusplus
}
#endif

#endif
