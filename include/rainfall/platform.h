#pragma once
#ifndef RAINFALL_PLATFORM_H
#define RAINFALL_PLATFORM_H

#include "dolphin/types.h"

#ifdef __cplusplus
extern "C" {
#endif

const char* rfPlatformGetBasePath(void);
const char* rfPlatformGetPrefPath(const char* org, const char* app);
void rfPlatformFree(const char* path);

u64 rfPlatformGetPerformanceCounter(void);
u64 rfPlatformGetPerformanceFrequency(void);
u64 rfPlatformGetTicks(void);
u64 rfPlatformGetTicksNS(void);
void rfPlatformDelayNS(u64 nanoseconds);

#ifdef __cplusplus
}
#endif

#endif
