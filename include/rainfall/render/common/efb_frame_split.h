#pragma once

#include "rainfall/render/gpu/gpu.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RF_EFB_SPLIT_NONE 0xFFFFFFFFu

static inline u32 rfEfbSplitFindNext(const RFGPUEFBCopyCmd* copies, u32 copyCount,
                                     u32 commandCount, u32 cmdStart, u32 efbIdx,
                                     u32* outCurEfb) {
    u32 cmdEnd = commandCount;
    u32 curEfb = RF_EFB_SPLIT_NONE;
    if (copies) {
        for (u32 e = efbIdx; e < copyCount; e++) {
            u32 efbAt = copies[e].afterCommandIndex;
            if (efbAt > commandCount)
                efbAt = commandCount;
            if (efbAt < cmdStart)
                continue;
            if (efbAt < cmdEnd || (curEfb == RF_EFB_SPLIT_NONE && efbAt == cmdEnd)) {
                cmdEnd = efbAt;
                curEfb = e;
            }
        }
    }
    if (outCurEfb)
        *outCurEfb = curEfb;
    return cmdEnd;
}

#ifdef __cplusplus
}
#endif
