#pragma once

#include "dolphin/types.h"

namespace rainfall::audio {

bool sdlDeviceOpen(u32 sampleRate, int channels);
void sdlDeviceClose();
bool sdlDeviceIsOpen();

bool sdlDevicePush(const s16* interleaved, int numFrames);
int  sdlDeviceGetQueuedFrames();

bool sdlDeviceClear();
bool sdlDeviceDrain(u32 timeoutMs);

bool sdlDevicePause();
bool sdlDeviceResume();

bool sdlDeviceSetMuted(bool muted);
bool sdlDeviceGetMuted();

} // namespace rainfall::audio

