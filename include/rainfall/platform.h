#pragma once
#ifndef RAINFALL_PLATFORM_H
#define RAINFALL_PLATFORM_H

#include "dolphin/types.h"

namespace rainfall::platform {

void setDataDir(const char* dir);
const char* getBasePath();
const char* getPrefPath(const char* org, const char* app);
void freePath(const char* path);

u64 getPerformanceCounter();
u64 getPerformanceFrequency();
u64 getTicks();
u64 getTicksNS();
void delayNS(u64 nanoseconds);

} // namespace rainfall::platform

#endif
