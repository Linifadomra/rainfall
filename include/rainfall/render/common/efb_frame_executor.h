#pragma once

#include "rainfall/render/common/efb_frame_split.h"
#include "rainfall/render/gpu/gpu.h"

namespace rainfall::efb {

enum class CopyOutcome {
    Handled,
    Skipped,
    Abort,
};

template <class SegmentFn, class CopyFn, class AfterCopyFn, class TailFn>
bool runSplitPasses(const gpu::FrameData* frame, SegmentFn&& segment, CopyFn&& copy,
                    AfterCopyFn&& afterCopy, TailFn&& tail) {
    u32 cmdStart = 0;
    u32 efbIdx = 0;
    bool firstPass = true;
    const gpu::EFBCopyCmd* pendingClear = nullptr;

    while (cmdStart < frame->commandCount || efbIdx < frame->efbCopyCount) {
        u32 curEfb = kSplitNone;
        const u32 cmdEnd = splitFindNext(frame->efbCopies, frame->efbCopyCount,
                                         frame->commandCount, cmdStart, efbIdx, &curEfb);

        if (cmdStart < cmdEnd || firstPass || pendingClear) {
            segment(cmdStart, cmdEnd, firstPass, pendingClear);
            firstPass = false;
            pendingClear = nullptr;
        }

        if (curEfb == kSplitNone) {
            cmdStart = cmdEnd;
            break;
        }

        const gpu::EFBCopyCmd& cmd = frame->efbCopies[curEfb];
        const CopyOutcome outcome = copy(cmd);
        if (outcome == CopyOutcome::Abort) return false;

        efbIdx = curEfb + 1;
        cmdStart = cmdEnd;
        if (outcome == CopyOutcome::Handled) {
            if (cmd.clear) pendingClear = &cmd;
            if (!afterCopy()) return false;
        }
    }

    if (cmdStart < frame->commandCount) {
        tail(cmdStart, pendingClear);
    }
    return true;
}

} // namespace rainfall::efb
