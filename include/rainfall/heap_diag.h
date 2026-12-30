#ifndef RAINFALL_HEAP_DIAG_H
#define RAINFALL_HEAP_DIAG_H

#include <cstddef>
#include <cstdint>


namespace rainfall::dl {
void cacheClear();
void cacheInvalidateRange(const void* start, const void* end);
void cacheNoteCpuWrite(const void* addr, uint32_t nBytes);
} // namespace rainfall::dl


namespace rainfall::texturecache {
size_t size();
void invalidate(const void* imagePtr);
void invalidateRange(uintptr_t start, uintptr_t end);
void noteCpuWrite(const void* addr, uint32_t size);
} // namespace rainfall::texturecache


namespace rainfall::renderthread {
unsigned int framesDone();
unsigned int framesSubmitted();
bool waitIdle(unsigned int timeoutMs = 500);
} // namespace rainfall::renderthread



#endif
