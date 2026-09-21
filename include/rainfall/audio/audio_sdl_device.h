#pragma once

#include "dolphin/types.h"

#ifdef __cplusplus
extern "C" {
#endif

bool rfAudioSDLDeviceOpen(u32 sampleRate, int channels);
void rfAudioSDLDeviceClose(void);
bool rfAudioSDLDeviceIsOpen(void);

bool rfAudioSDLDevicePush(const s16* interleaved, int numFrames);
int  rfAudioSDLDeviceGetQueuedFrames(void);

bool rfAudioSDLDeviceClear(void);
bool rfAudioSDLDeviceDrain(u32 timeoutMs);

bool rfAudioSDLDevicePause(void);
bool rfAudioSDLDeviceResume(void);

bool rfAudioSDLDeviceSetMuted(bool muted);
bool rfAudioSDLDeviceGetMuted(void);

#ifdef __cplusplus
}
#endif
