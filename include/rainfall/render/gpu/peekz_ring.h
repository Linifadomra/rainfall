#pragma once

#ifndef RAINFALL_GPU_PEEKZ_RING_H
#define RAINFALL_GPU_PEEKZ_RING_H

#include "rainfall/render/gpu/gpu.h"

#include "dolphin/types.h"

namespace rainfall::gpu {
inline constexpr int kPeekzDlSlots = 4;
} // namespace rainfall::gpu

namespace rainfall::gpu {
struct PeekzRing {
    u32 count[kPeekzDlSlots];
    s16 px[kPeekzDlSlots][kPeekzMax];
    s16 py[kPeekzDlSlots][kPeekzMax];
    int write;
    int read;
    int inFlight;
};
} // namespace rainfall::gpu

namespace rainfall::gpu {

static inline void peekzRingReset(rainfall::gpu::PeekzRing& ring) {
    ring = rainfall::gpu::PeekzRing{};
}

static inline int peekzRingAcquire(const rainfall::gpu::PeekzRing& ring) {
    return ring.inFlight >= kPeekzDlSlots ? -1 : ring.write;
}

static inline void peekzRingStore(rainfall::gpu::PeekzRing& ring, int slot,
                                  const rainfall::gpu::FrameData* frameData, u32 count) {
    ring.count[slot] = count;
    for (u32 i = 0; i < count; i++) {
        ring.px[slot][i] = frameData->peekZRequestX[i];
        ring.py[slot][i] = frameData->peekZRequestY[i];
    }
}

static inline void peekzRingCommit(rainfall::gpu::PeekzRing& ring) {
    ring.write = (ring.write + 1) % kPeekzDlSlots;
    ring.inFlight++;
}

static inline void peekzRingPop(rainfall::gpu::PeekzRing& ring) {
    ring.count[ring.read] = 0;
    ring.read = (ring.read + 1) % kPeekzDlSlots;
    ring.inFlight--;
}

} // namespace rainfall::gpu

#endif
