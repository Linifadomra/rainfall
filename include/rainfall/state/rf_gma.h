#ifndef RAINFALL_STATE_RF_GMA_H
#define RAINFALL_STATE_RF_GMA_H

#include <stddef.h>
#include <stdint.h>

extern uintptr_t rfGmaBeginAddr;
extern uintptr_t rfGmaEndAddr;

namespace rainfall::gma {

int init(size_t reserveBytes, void* preferredBase);
void shutdown(void);
int isEnabled(void);
void lock(void);
void unlock(void);

void* alloc(size_t size, size_t align);
void* allocZ(size_t size, size_t align);
void* resize(void* ptr, size_t size);
void release(void* ptr);
size_t blockSize(const void* ptr);

void stateRegion(void** base, size_t* size);
void* base(void);
size_t reserveSize(void);
size_t usedBytes(void);
size_t peakBytes(void);
size_t liveBlocks(void);
size_t highWaterOffset(void);

int blockLooksValid(const void* ptr);
int validate(void);
int selfTest(void);

static inline int contains(const void* p) {
    uintptr_t a = (uintptr_t)p;
    return a >= rfGmaBeginAddr && a < rfGmaEndAddr;
}

} // namespace rainfall::gma

#endif
