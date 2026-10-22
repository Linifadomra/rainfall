#ifndef RAINFALL_HEAP_DIAG_H
#define RAINFALL_HEAP_DIAG_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void rfDLCacheClear(void);
void rfDLCacheInvalidateRange(const void* start, const void* end);
void rfDLCacheNoteCpuWrite(const void* addr, uint32_t nBytes);
void rfDLCacheNoteVtxStateChanged(void);

size_t rfTextureCacheSize(void);
void rfTextureCacheInvalidate(const void* imagePtr);
void rfTextureCacheInvalidateRange(uintptr_t start, uintptr_t end);

unsigned int rfRenderThreadFramesDone(void);
unsigned int rfRenderThreadFramesSubmitted(void);
void rfRenderThreadWaitIdle(void);

#ifdef __cplusplus
}
#endif

#endif
