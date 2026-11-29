#pragma once
#ifndef RAINFALL_INPUT_RUMBLE_H
#define RAINFALL_INPUT_RUMBLE_H

#include "dolphin/types.h"

namespace rainfall {
struct RumbleState {
    uint64_t startTime   = 0;
    bool     on          = false;
    bool     stopPending = false;
};
} // namespace rainfall

void pcRumbleSetStrength(float strength);
float pcRumbleGetStrength(void);
void pcRumblePreview(float strength);
void pcRumbleStart(rainfall::RumbleState& state, int device);
void pcRumbleStopSoft(rainfall::RumbleState& state, int device);
void pcRumbleStopHard(rainfall::RumbleState& state, int device);
void pcRumbleTick(rainfall::RumbleState& state, int device);

#endif /* RAINFALL_INPUT_RUMBLE_H */
