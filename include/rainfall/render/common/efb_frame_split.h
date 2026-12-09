#pragma once

#include "rainfall/render/gpu/gpu.h"


namespace rainfall::efb {
inline constexpr u32 kSplitNone = 0xFFFFFFFFu;
} // namespace rainfall::efb

namespace rainfall::efb {
static inline u32 splitFindNext(const gpu::EFBCopyCmd* copies, u32 copyCount,
                                     u32 commandCount, u32 cmdStart, u32 efbIdx,
                                     u32* outCurEfb) {
    u32 cmdEnd = commandCount;
    u32 curEfb = kSplitNone;
    if (copies) {
        for (u32 e = efbIdx; e < copyCount; e++) {
            u32 efbAt = copies[e].afterCommandIndex;
            if (efbAt > commandCount)
                efbAt = commandCount;
            if (efbAt < cmdStart)
                continue;
            if (efbAt < cmdEnd || (curEfb == kSplitNone && efbAt == cmdEnd)) {
                cmdEnd = efbAt;
                curEfb = e;
            }
        }
    }
    if (outCurEfb)
        *outCurEfb = curEfb;
    return cmdEnd;
}
} // namespace rainfall::efb


