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

void rfRenderThreadNoteFrameSubmitted(void);
void rfRenderThreadNoteFrameDone(void);

float rfGPUThreadedNsToMs(u64 ns);
void rfGPUThreadedSubmissionStateReset(RFGPUThreadedSubmissionState* state);
u32 rfGPUThreadedAcquireWriteFrameIndexBlocking(RFGPUThreadedSubmissionState* state);
bool rfGPUThreadedTryDequeueFrameIndexLocked(RFGPUThreadedSubmissionState* state, u32* outIndex);
void rfGPUThreadedEnqueueFrameLocked(RFGPUThreadedSubmissionState* state, u32 frameIndex);
void rfGPUThreadedPublishGameThreadStats(RFGPUThreadedSubmissionState* state, u64 nowNs);
void rfGPUThreadedPublishRenderThreadStats(RFGPUThreadedSubmissionState* state, u64 nowNs);
