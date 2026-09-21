#pragma once

#ifndef RF_DEV_CRASH_H
#define RF_DEV_CRASH_H

#include "dolphin/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#if RAINFALL_DEV_MODE

void rfDevCrashHandlerInstall(const char* dumpPath);
void rfDevCrashHandlerRemove(void);
void rfDevCrashDumpState(const char* reason);

#else

static inline void rfDevCrashHandlerInstall(const char* p) { (void)p; }
static inline void rfDevCrashHandlerRemove(void) {}
static inline void rfDevCrashDumpState(const char* r) { (void)r; }

#endif

#ifdef __cplusplus
}
#endif

#endif
