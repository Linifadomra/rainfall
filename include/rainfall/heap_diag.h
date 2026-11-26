#ifndef RAINFALL_HEAP_DIAG_H
#define RAINFALL_HEAP_DIAG_H

#include <stddef.h>
#include <stdint.h>


namespace rainfall::dl {
void cacheClear(void);
void cacheInvalidateRange(const void* start, const void* end);
void cacheNoteCpuWrite(const void* addr, uint32_t nBytes);
} // namespace rainfall::dl


namespace rainfall::texturecache {
size_t size(void);
void invalidate(const void* imagePtr);
void invalidateRange(uintptr_t start, uintptr_t end);
} // namespace rainfall::texturecache


namespace rainfall::renderthread {
unsigned int framesDone(void);
unsigned int framesSubmitted(void);
void waitIdle(void);
} // namespace rainfall::renderthread



#endif
