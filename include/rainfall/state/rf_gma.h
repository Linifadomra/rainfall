#ifndef RAINFALL_STATE_RF_GMA_H
#define RAINFALL_STATE_RF_GMA_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

extern uintptr_t rfGmaBeginAddr;
extern uintptr_t rfGmaEndAddr;

int rfGmaInit(size_t reserveBytes, void* preferredBase);
void rfGmaShutdown(void);
int rfGmaIsEnabled(void);
void rfGmaLock(void);
void rfGmaUnlock(void);

void* rfGmaAlloc(size_t size, size_t align);
void* rfGmaAllocZ(size_t size, size_t align);
void* rfGmaRealloc(void* ptr, size_t size);
void rfGmaFree(void* ptr);
size_t rfGmaBlockSize(const void* ptr);

void rfGmaStateRegion(void** base, size_t* size);
void* rfGmaBase(void);
size_t rfGmaReserveSize(void);
size_t rfGmaUsedBytes(void);
size_t rfGmaPeakBytes(void);
size_t rfGmaLiveBlocks(void);
size_t rfGmaHighWaterOffset(void);

int rfGmaBlockLooksValid(const void* ptr);
int rfGmaValidate(void);
int rfGmaSelfTest(void);

static inline int rfGmaContains(const void* p) {
    uintptr_t a = (uintptr_t)p;
    return a >= rfGmaBeginAddr && a < rfGmaEndAddr;
}

#ifdef __cplusplus
}
#endif

#endif
