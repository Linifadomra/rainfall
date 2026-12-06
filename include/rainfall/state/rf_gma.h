#ifndef RAINFALL_STATE_RF_GMA_H
#define RAINFALL_STATE_RF_GMA_H

#include <cstddef>
#include <cstdint>

extern uintptr_t rfGmaBeginAddr;
extern uintptr_t rfGmaEndAddr;

namespace rainfall::gma {

int init(size_t reserveBytes, void* preferredBase);
void shutdown();
int isEnabled();
void lock();
void unlock();

void* alloc(size_t size, size_t align);
void* allocZ(size_t size, size_t align);
void* resize(void* ptr, size_t size);
void release(void* ptr);
size_t blockSize(const void* ptr);

void stateRegion(void** base, size_t* size);
void* base();
size_t reserveSize();
size_t usedBytes();
size_t peakBytes();
size_t liveBlocks();
size_t highWaterOffset();

int blockLooksValid(const void* ptr);
int validate();
int selfTest();

static inline int contains(const void* p) {
    uintptr_t a = (uintptr_t)p;
    return a >= rfGmaBeginAddr && a < rfGmaEndAddr;
}

} // namespace rainfall::gma

#endif
