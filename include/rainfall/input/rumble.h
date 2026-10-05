#pragma once
#ifndef RAINFALL_INPUT_RUMBLE_H
#define RAINFALL_INPUT_RUMBLE_H

#include "dolphin/types.h"

struct RFRumbleState {
    uint64_t startTime   = 0;
    bool     on          = false;
    bool     stopPending = false;
};

void pcRumbleSetStrength(float strength);
float pcRumbleGetStrength(void);
void pcRumblePreview(float strength);
void pcRumbleStart(RFRumbleState& state, int device);
void pcRumbleStopSoft(RFRumbleState& state, int device);
void pcRumbleStopHard(RFRumbleState& state, int device);
void pcRumbleTick(RFRumbleState& state, int device);

#endif /* RAINFALL_INPUT_RUMBLE_H */
