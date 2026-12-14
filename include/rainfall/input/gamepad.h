#pragma once
#ifndef RAINFALL_GAMEPAD_H
#define RAINFALL_GAMEPAD_H

#include "dolphin/types.h"
#include "rainfall/input/backend/input_backend.h" // RF_INPUT_MAX_GAMEPADS

namespace rainfall::input {

bool gamepadIsConnected(int device);
int gamepadTouchSlot();

void gamepadInitAttached();

void gamepadRumble(int device, u16 lowFreq, u16 highFreq, u32 durationMs);
void gamepadStopRumble(int device);

const char* gamepadGetName(int device);

} // namespace rainfall::input

#endif
