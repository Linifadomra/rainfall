#pragma once

#ifndef RF_DEV_CPU_TRACKER_H
#define RF_DEV_CPU_TRACKER_H

#include "dolphin/types.h"

namespace rainfall {
struct CpuAllocSiteEntry {
    const char* file;
    int         line;
    size_t      count;
    size_t      bytes;
};
} // namespace rainfall

#if RAINFALL_DEV_MODE

namespace rainfall::dev {

void cpuTrackerRecord(void* ptr, size_t bytes, const char* file, int line);
void cpuTrackerRemove(void* ptr);

size_t cpuTrackerGetLiveCount(void);
size_t cpuTrackerGetLiveBytes(void);
size_t cpuTrackerCollectBySite(rainfall::CpuAllocSiteEntry* out, size_t maxEntries);

#define RF_CPU_TRACK(ptr, bytes) cpuTrackerRecord((void*)(ptr), (size_t)(bytes), __FILE__, __LINE__)
#define RF_CPU_UNTRACK(ptr)      cpuTrackerRemove((void*)(ptr))

} // namespace rainfall::dev

#else

namespace rainfall::dev {

static inline void cpuTrackerRecord(void* ptr, size_t bytes, const char* file, int line) {
    (void)ptr; (void)bytes; (void)file; (void)line;
}
static inline void cpuTrackerRemove(void* ptr) {
    (void)ptr;
}

#define RF_CPU_TRACK(ptr, bytes) ((void)0)
#define RF_CPU_UNTRACK(ptr)      ((void)0)

} // namespace rainfall::dev

#endif

#endif
