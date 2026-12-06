#pragma once

#include <cstdlib>
#include "rainfall/dev/cpu_tracker.h"

#if RAINFALL_DEV_MODE

namespace rainfall::tracked {
static inline void* mallocAt(size_t size, const char* file, int line) {
    void* p = ::malloc(size);
    if (p) rainfall::dev::cpuTrackerRecord(p, size, file, line);
    return p;
}

static inline void* callocAt(size_t n, size_t size, const char* file, int line) {
    void* p = ::calloc(n, size);
    if (p) rainfall::dev::cpuTrackerRecord(p, n * size, file, line);
    return p;
}

static inline void* reallocAt(void* ptr, size_t size, const char* file, int line) {
    if (ptr) rainfall::dev::cpuTrackerRemove(ptr);
    void* p = ::realloc(ptr, size);
    if (p) rainfall::dev::cpuTrackerRecord(p, size, file, line);
    return p;
}

static inline void freeTracked(void* ptr) {
    if (ptr) rainfall::dev::cpuTrackerRemove(ptr);
    ::free(ptr);
}
} // namespace rainfall::tracked

#define malloc(size)        rainfall::tracked::mallocAt((size), __FILE__, __LINE__)
#define calloc(n, size)     rainfall::tracked::callocAt((n), (size), __FILE__, __LINE__)
#define realloc(ptr, size)  rainfall::tracked::reallocAt((ptr), (size), __FILE__, __LINE__)
#define free(ptr)           rainfall::tracked::freeTracked((ptr))

#endif
