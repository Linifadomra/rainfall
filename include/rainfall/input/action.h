#pragma once
#ifndef RAINFALL_INPUT_ACTION_H
#define RAINFALL_INPUT_ACTION_H

#include <rainfall/input/input.h>

#ifdef __cplusplus
extern "C" {
#endif

enum WiiAction {
    WII_A = 0,
    WII_B,
    WII_ONE,
    WII_TWO,
    WII_C,
    WII_Z,
    WII_PLUS,
    WII_MINUS,
    WII_DPAD_UP,
    WII_DPAD_DOWN,
    WII_DPAD_LEFT,
    WII_DPAD_RIGHT,
    WII_STICK_UP,
    WII_STICK_DOWN,
    WII_STICK_LEFT,
    WII_STICK_RIGHT,
    WII_POINTER_UP,
    WII_POINTER_DOWN,
    WII_POINTER_LEFT,
    WII_POINTER_RIGHT,
    WII_POINTER_CENTER,
    WII_SHAKE,
    WII_MOD_SLOW,
    WII_MOD_TURBO,
    WII_SYS_REWIND,
    WII_ACTION_COUNT
};

int         RF_ProfileActionCount(rainfall::input::Profile profile);
int         RF_ProfileBindingSlots(rainfall::input::Profile profile);
const char* RF_ActionName(rainfall::input::Profile profile, int action);
const char* RF_ActionKey(rainfall::input::Profile profile, int action);

#ifdef __cplusplus
}
#endif

#endif
