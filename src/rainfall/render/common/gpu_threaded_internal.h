#pragma once

#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/backend.h"
#include "rainfall/platform.h"

#include <condition_variable>
#include <mutex>

enum RFGPUThreadedFrameSlotState {
    RF_GPU_FRAME_FREE = 0,
    RF_GPU_FRAME_WRITING,
    RF_GPU_FRAME_QUEUED,
    RF_GPU_FRAME_READING,
};

struct RFGPUThreadedSubmissionState {
    std::mutex frameMutex;
    std::condition_variable frameCv;
    RFGPUThreadedFrameSlotState frameStates[RF_GPU_FRAME_QUEUE_DEPTH];
    u32 frameSubmitQueue[RF_GPU_FRAME_QUEUE_DEPTH];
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

namespace rainfall::renderthread {
void noteFrameSubmitted(void);
void noteFrameDone(void);
} // namespace rainfall::renderthread


namespace rainfall::gpu {
float threadedNsToMs(u64 ns);
void threadedSubmissionStateReset(RFGPUThreadedSubmissionState* state);
u32 threadedAcquireWriteFrameIndexBlocking(RFGPUThreadedSubmissionState* state);
bool threadedTryDequeueFrameIndexLocked(RFGPUThreadedSubmissionState* state, u32* outIndex);
void threadedEnqueueFrameLocked(RFGPUThreadedSubmissionState* state, u32 frameIndex);
void threadedPublishGameThreadStats(RFGPUThreadedSubmissionState* state, u64 nowNs);
void threadedPublishRenderThreadStats(RFGPUThreadedSubmissionState* state, u64 nowNs);
} // namespace rainfall::gpu

