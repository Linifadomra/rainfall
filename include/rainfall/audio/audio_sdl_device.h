#pragma once

#include "dolphin/types.h"

namespace rainfall::audio {

bool sDLDeviceOpen(u32 sampleRate, int channels);
void sDLDeviceClose();
bool sDLDeviceIsOpen();

bool sDLDevicePush(const s16* interleaved, int numFrames);
int  sDLDeviceGetQueuedFrames();

bool sDLDeviceClear();
bool sDLDeviceDrain(u32 timeoutMs);

bool sDLDevicePause();
bool sDLDeviceResume();

bool sDLDeviceSetMuted(bool muted);
bool sDLDeviceGetMuted();

} // namespace rainfall::audio

