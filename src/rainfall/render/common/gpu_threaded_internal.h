#pragma once

#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/backend.h"
#include "rainfall/platform.h"

#include <condition_variable>
#include <mutex>

namespace rainfall::gpu {
enum class ThreadedFrameSlotState {
    Free = 0,
    Writing,
    Queued,
    Reading,
};
} // namespace rainfall::gpu

namespace rainfall::gpu {
struct ThreadedSubmissionState {
    std::mutex frameMutex;
    std::condition_variable frameCv;
    ThreadedFrameSlotState frameStates[kFrameQueueDepth];
    u32 frameSubmitQueue[kFrameQueueDepth];
    u32 frameSubmitQueueHead;
    u32 frameSubmitQueueCount;
    u32 currentWriteFrame;
    bool renderThreadRunning;
    bool renderThreadStop;
#if defined(__APPLE__)
    void (*macosWaitPumpEvent)(void* event);
#endif
    alignas(64) u64 gameThreadStatsWindowStartNs;
    u64 renderThreadStatsWindowStartNs;
    double gameThreadWaitAccumMs;
    u32 gameThreadWaitCountAccum;
    double renderThreadWaitAccumMs;
    double renderFrameAccumMs;
    u32 renderFrameAccumCount;
};
} // namespace rainfall::gpu

namespace rainfall::renderthread {
void noteFrameSubmitted();
void noteFrameDone();
void noteRenderThreadActive(bool active);
bool isActive();
} // namespace rainfall::renderthread


namespace rainfall::gpu {
float threadedNsToMs(u64 ns);
void threadedSubmissionStateReset(ThreadedSubmissionState* state);
u32 threadedAcquireWriteFrameIndexBlocking(ThreadedSubmissionState* state);
bool threadedTryDequeueFrameIndexLocked(ThreadedSubmissionState* state, u32* outIndex);
void threadedEnqueueFrameLocked(ThreadedSubmissionState* state, u32 frameIndex);
void threadedPublishGameThreadStats(ThreadedSubmissionState* state, u64 nowNs);
void threadedPublishRenderThreadStats(ThreadedSubmissionState* state, u64 nowNs);
void threadedReleaseFrameSlot(ThreadedSubmissionState* state, u32 frameIndex);
void threadedRecordRenderFrame(ThreadedSubmissionState* state, u64 startNs, u64 endNs);
} // namespace rainfall::gpu

