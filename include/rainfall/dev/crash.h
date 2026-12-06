#pragma once

#ifndef RF_DEV_CRASH_H
#define RF_DEV_CRASH_H

#include "dolphin/types.h"

#if RAINFALL_DEV_MODE

namespace rainfall::dev {

void crashHandlerInstall(const char* dumpPath);
void crashHandlerRemove();
void crashDumpState(const char* reason);

} // namespace rainfall::dev

#else

namespace rainfall::dev {

static inline void crashHandlerInstall(const char* p) { (void)p; }
static inline void crashHandlerRemove() {}
static inline void crashDumpState(const char* r) { (void)r; }

} // namespace rainfall::dev

#endif

#endif
