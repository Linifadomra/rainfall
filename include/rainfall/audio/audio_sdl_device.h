#pragma once

#include "dolphin/types.h"

namespace rainfall::audio {

bool sDLDeviceOpen(u32 sampleRate, int channels);
void sDLDeviceClose(void);
bool sDLDeviceIsOpen(void);

bool sDLDevicePush(const s16* interleaved, int numFrames);
int  sDLDeviceGetQueuedFrames(void);

bool sDLDeviceClear(void);
bool sDLDeviceDrain(u32 timeoutMs);

bool sDLDevicePause(void);
bool sDLDeviceResume(void);

bool sDLDeviceSetMuted(bool muted);
bool sDLDeviceGetMuted(void);

} // namespace rainfall::audio

