#pragma once

#include "dolphin/types.h"
#include "dolphin/ai.h"

bool rfAudioEngineInit();
void rfAudioEngineReset();
bool rfAudioEngineIsInitialized();
bool rfAudioEngineIsRunning();

void rfAudioEngineStartDMA();
void rfAudioEngineStopDMA();
bool rfAudioEngineDMAEnabled();

void rfAudioEngineSetDMATarget(uintptr_t startAddr, u32 length);
uintptr_t rfAudioEngineGetDMAStartAddr();
u32 rfAudioEngineGetDMALength();

AIDCallback rfAudioEngineSetDMACallback(AIDCallback callback);

void rfAudioEngineSetSampleRate(u32 rate);
u32 rfAudioEngineGetSampleRate();
