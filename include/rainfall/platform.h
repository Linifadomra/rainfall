#pragma once
#ifndef RAINFALL_PLATFORM_H
#define RAINFALL_PLATFORM_H

#include "dolphin/types.h"

namespace rainfall::platform {

const char* getBasePath(void);
const char* getPrefPath(const char* org, const char* app);
void freePath(const char* path);

u64 getPerformanceCounter(void);
u64 getPerformanceFrequency(void);
u64 getTicks(void);
u64 getTicksNS(void);
void delayNS(u64 nanoseconds);

} // namespace rainfall::platform

#endif
