#pragma once

#include <cstdlib>
#include "rainfall/dev/cpu_tracker.h"

#if RAINFALL_DEV_MODE

static inline void* rfTrackedMalloc(size_t size, const char* file, int line) {
    void* p = malloc(size);
    if (p) rainfall::dev::cpuTrackerRecord(p, size, file, line);
    return p;
}

static inline void* rfTrackedCalloc(size_t n, size_t size, const char* file, int line) {
    void* p = calloc(n, size);
    if (p) rainfall::dev::cpuTrackerRecord(p, n * size, file, line);
    return p;
}

static inline void* rfTrackedRealloc(void* ptr, size_t size, const char* file, int line) {
    if (ptr) rainfall::dev::cpuTrackerRemove(ptr);
    void* p = realloc(ptr, size);
    if (p) rainfall::dev::cpuTrackerRecord(p, size, file, line);
    return p;
}

static inline void rfTrackedFree(void* ptr) {
    if (ptr) rainfall::dev::cpuTrackerRemove(ptr);
    free(ptr);
}

#define malloc(size)        rfTrackedMalloc((size), __FILE__, __LINE__)
#define calloc(n, size)     rfTrackedCalloc((n), (size), __FILE__, __LINE__)
#define realloc(ptr, size)  rfTrackedRealloc((ptr), (size), __FILE__, __LINE__)
#define free(ptr)           rfTrackedFree((ptr))

#endif
