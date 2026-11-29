#pragma once
#ifndef RAINFALL_INPUT_HOOKS_H
#define RAINFALL_INPUT_HOOKS_H

#include "dolphin/os/OSTime.h"
#include "dolphin/pad.h"
#include <rainfall/input/action.h>
#include <rainfall/input/input.h>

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

namespace rainfall {
struct InputLocalState {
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
};
} // namespace rainfall

namespace rainfall::input {

void hooksInitState(InputLocalState* state);

void hooksResetState(InputLocalState* state);
void hooksSetMainStickInvert(InputLocalState* state, bool invertX, bool invertY);
void hooksSetCStickInvert(InputLocalState* state, bool invertX, bool invertY);

void hooksSetBindingSlots(InputLocalState* state, int slotCount);
RF_Profile activeProfile(void);
void hooksSetBindings(InputLocalState* state, RF_InputBinding* bindings, int actionCount);
void hooksSetActionPadTable(InputLocalState* state, const RF_ActionBinding* table, int count);
void hooksSetDeadzones(InputLocalState* state, float left, float right);
void hooksSetMouseSensitivity(InputLocalState* state, float sensitivity);
void hooksSetVirtualNotches(InputLocalState* state, bool enabled);
void hooksSetVirtualNotchIntensity(InputLocalState* state, float intensity);
void hooksSetGyroMirror(InputLocalState* state, bool mirror);
void hooksSetResetCombo(InputLocalState* state, u16 padBitMask, OSTime holdTime);

void hooksSetGamepadDevice(InputLocalState* state, int deviceIndex);
void hooksSetKeyboardEnabled(InputLocalState* state, bool enabled);

float hooksGetMouseSensitivity(const InputLocalState* state);

bool hooksIsActionHeld(const InputLocalState* state, int action);
bool isActionHeld(int action);

} // namespace rainfall::input

typedef bool (*RF_PauseQueryFn)(void);
typedef bool (*RF_AimQueryFn)(void);
typedef void (*RF_ResetCallbackFn)(void);

namespace rainfall::input {

void registerPauseQuery(RF_PauseQueryFn fn);
void registerAimQuery(RF_AimQueryFn fn);
void registerResetCallback(RF_ResetCallbackFn fn);
void registerGyroConfig(bool enabled, float maxAngleRad, bool invertX, bool invertY, bool rollMode);

} // namespace rainfall::input

namespace rainfall {
struct InputSnapshot {
    u16   buttons;
    float stickX;
    float stickY;
    float substickX;
    float substickY;
    u8    triggerL;
    u8    triggerR;
    bool  turbo;
};
} // namespace rainfall

namespace rainfall::input {

void hooksGetSnapshot(InputSnapshot* out);

void hooksReadState(PADStatus* pad, InputLocalState* state);
void hooksLockMouse(InputLocalState* state);
void hooksUnlockMouse(InputLocalState* state);
bool hooksIsLockMouse(const InputLocalState* state);

void  registerBindings(RF_InputBinding* bindings, int actionCount);
void  registerDeadzones(float left, float right);
void  registerMouseSensitivity(float sensitivity);
void  setVirtualNotches(bool enabled);
void  setGyroMirror(bool mirror);
float getMouseSensitivity(void);
void  hooksRead(PADStatus* pad);
void  lockMouse(void);
void  unlockMouse(void);
bool  isLockMouse(void);

void  setGyroMouseSensitivity(float sensitivity);
float getGyroMouseSensitivity(void);

} // namespace rainfall::input

extern const RF_ActionBinding kRfDefaultActionPadTable[];
extern const int              kRfDefaultActionPadTableCount;
extern const RF_ActionBinding kRfWiiActionPadTable[];
extern const int              kRfWiiActionPadTableCount;

#endif
