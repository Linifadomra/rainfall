#pragma once

#ifndef RF_DEV_CPU_TRACKER_H
#define RF_DEV_CPU_TRACKER_H

#include "dolphin/types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct RFCpuAllocSiteEntry {
    const char* file;
    int         line;
    size_t      count;
    size_t      bytes;
} RFCpuAllocSiteEntry;

#if RAINFALL_DEV_MODE

void rfCpuTrackerRecord(void* ptr, size_t bytes, const char* file, int line);
void rfCpuTrackerRemove(void* ptr);

size_t rfCpuTrackerGetLiveCount(void);
size_t rfCpuTrackerGetLiveBytes(void);
size_t rfCpuTrackerCollectBySite(RFCpuAllocSiteEntry* out, size_t maxEntries);

#define RF_CPU_TRACK(ptr, bytes) rfCpuTrackerRecord((void*)(ptr), (size_t)(bytes), __FILE__, __LINE__)
#define RF_CPU_UNTRACK(ptr)      rfCpuTrackerRemove((void*)(ptr))

#else

static inline void rfCpuTrackerRecord(void* ptr, size_t bytes, const char* file, int line) {
    (void)ptr; (void)bytes; (void)file; (void)line;
}
static inline void rfCpuTrackerRemove(void* ptr) {
    (void)ptr;
}

#define RF_CPU_TRACK(ptr, bytes) ((void)0)
#define RF_CPU_UNTRACK(ptr)      ((void)0)

#endif

#ifdef __cplusplus
}
#endif

#endif
