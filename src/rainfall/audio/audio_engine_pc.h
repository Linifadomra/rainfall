#pragma once

#include "dolphin/types.h"
#include "dolphin/ai.h"

namespace rainfall::audioengine {
bool init();
void reset();
bool isInitialized();
bool isRunning();

void startDMA();
void stopDMA();
bool dmaEnabled();

void setDMATarget(uintptr_t startAddr, u32 length);
uintptr_t getDMAStartAddr();
u32 getDMALength();

AIDCallback setDMACallback(AIDCallback callback);

void setSampleRate(u32 rate);
u32 getSampleRate();
} // namespace rainfall::audioengine

