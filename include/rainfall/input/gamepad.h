#pragma once
#ifndef RAINFALL_GAMEPAD_H
#define RAINFALL_GAMEPAD_H

#include "dolphin/types.h"
#include "rainfall/input/backend/input_backend.h" // RF_INPUT_MAX_GAMEPADS

#ifdef __cplusplus
extern "C" {
#endif

bool rfGamepadIsConnected(int device);

void rfGamepadInitAttached(void);

void rfGamepadRumble(int device, u16 lowFreq, u16 highFreq, u32 durationMs);
void rfGamepadStopRumble(int device);

const char* rfGamepadGetName(int device);

#ifdef __cplusplus
}
#endif

#endif
