#include "rainfall/render/common/gpu_threaded_internal.h"

#include <rainfall/window.h>

#include <cstring>

#include <chrono>

namespace rainfall::gpu {
float threadedNsToMs(u64 ns) {
    return (float)((double)ns / 1000000.0);
}

static bool threadedHasFreeFrameLocked(const ThreadedSubmissionState* state) {
    if (!state) return false;
    for (u32 i = 0; i < kFrameQueueDepth; i++) {
        if (state->frameStates[i] == ThreadedFrameSlotState::Free) return true;
    }
    return false;
}

void threadedSubmissionStateReset(ThreadedSubmissionState* state) {
    if (!state) return;
    for (u32 i = 0; i < kFrameQueueDepth; i++) {
        state->frameStates[i] = ThreadedFrameSlotState::Free;
        state->frameSubmitQueue[i] = 0;
    }
    state->frameSubmitQueueHead = 0;
    state->frameSubmitQueueCount = 0;
    state->currentWriteFrame = 0xFFFFFFFFu;
    state->renderThreadRunning = false;
    state->renderThreadStop = false;
#if defined(__APPLE__)
    state->macosWaitPumpEvent = nullptr;
#endif
    state->gameThreadStatsWindowStartNs = 0;
    state->renderThreadStatsWindowStartNs = 0;
    state->gameThreadWaitAccumMs = 0.0;
    state->gameThreadWaitCountAccum = 0;
    state->renderThreadWaitAccumMs = 0.0;
    state->renderFrameAccumMs = 0.0;
    state->renderFrameAccumCount = 0;
}

void threadedPublishGameThreadStats(ThreadedSubmissionState* state, u64 nowNs) {
    if (!state) return;
    if (state->gameThreadStatsWindowStartNs == 0) {
        state->gameThreadStatsWindowStartNs = nowNs;
    }
    if (nowNs - state->gameThreadStatsWindowStartNs < 1000000000ull) return;
    g_rfRenderState.lastGameThreadWaitMs = (float)state->gameThreadWaitAccumMs;
    g_rfRenderState.lastGameThreadWaitCount = state->gameThreadWaitCountAccum;
    state->gameThreadWaitAccumMs = 0.0;
    state->gameThreadWaitCountAccum = 0;
    state->gameThreadStatsWindowStartNs = nowNs;
}

void threadedPublishRenderThreadStats(ThreadedSubmissionState* state, u64 nowNs) {
    if (!state) return;
    if (state->renderThreadStatsWindowStartNs == 0) {
        state->renderThreadStatsWindowStartNs = nowNs;
    }
    if (nowNs - state->renderThreadStatsWindowStartNs < 1000000000ull) return;
    g_rfRenderState.lastRenderFrameMs =
        (state->renderFrameAccumCount > 0)
            ? (float)(state->renderFrameAccumMs / (double)state->renderFrameAccumCount)
            : 0.0f;
    g_rfRenderState.lastRenderThreadWaitMs =
        (state->renderFrameAccumCount > 0)
            ? (float)(state->renderThreadWaitAccumMs / (double)state->renderFrameAccumCount)
            : 0.0f;
    state->renderFrameAccumMs = 0.0;
    state->renderFrameAccumCount = 0;
    state->renderThreadWaitAccumMs = 0.0;
    state->renderThreadStatsWindowStartNs = nowNs;
}

u32 threadedAcquireWriteFrameIndexBlocking(ThreadedSubmissionState* state) {
    if (!state) return 0xFFFFFFFFu;

    std::unique_lock<std::mutex> lock(state->frameMutex);
    u64 waitStartNs = 0;
    if (!state->renderThreadStop && !rainfall::gpu::threadedHasFreeFrameLocked(state)) {
        waitStartNs = rainfall::platform::getTicksNS();
    }

#if defined(__APPLE__)
    if (state->macosWaitPumpEvent) {
        while (!state->renderThreadStop && !rainfall::gpu::threadedHasFreeFrameLocked(state)) {
            lock.unlock();
            rainfall::window::pollEvent(
                [](void* event, void* userdata) {
                    auto* st = static_cast<ThreadedSubmissionState*>(userdata);
                    if (st && st->macosWaitPumpEvent) {
                        st->macosWaitPumpEvent(event);
                    }
                },
                state);
            lock.lock();
            if (state->renderThreadStop || rainfall::gpu::threadedHasFreeFrameLocked(state)) {
                break;
            }
            state->frameCv.wait_for(lock, std::chrono::milliseconds(1), [state]() {
                return state->renderThreadStop || rainfall::gpu::threadedHasFreeFrameLocked(state);
            });
        }
    } else {
        state->frameCv.wait(lock, [state]() {
            return state->renderThreadStop || rainfall::gpu::threadedHasFreeFrameLocked(state);
        });
    }
#elif defined(_WIN32)
    while (!state->renderThreadStop && !rainfall::gpu::threadedHasFreeFrameLocked(state)) {
        lock.unlock();
        rainfall::window::pumpOSMessages();
        lock.lock();
        if (state->renderThreadStop || rainfall::gpu::threadedHasFreeFrameLocked(state)) break;
        state->frameCv.wait_for(lock, std::chrono::milliseconds(2), [state]() {
            return state->renderThreadStop || rainfall::gpu::threadedHasFreeFrameLocked(state);
        });
    }
#else
    state->frameCv.wait(lock, [state]() {
        return state->renderThreadStop || rainfall::gpu::threadedHasFreeFrameLocked(state);
    });
#endif

    u64 nowNs = rainfall::platform::getTicksNS();
    if (waitStartNs != 0) {
        state->gameThreadWaitAccumMs += rainfall::gpu::threadedNsToMs(nowNs - waitStartNs);
        state->gameThreadWaitCountAccum++;
    }
    rainfall::gpu::threadedPublishGameThreadStats(state, nowNs);

    for (u32 i = 0; i < kFrameQueueDepth; i++) {
        if (state->frameStates[i] == ThreadedFrameSlotState::Free) {
            state->frameStates[i] = ThreadedFrameSlotState::Writing;
            return i;
        }
    }
    return 0xFFFFFFFFu;
}

bool threadedTryDequeueFrameIndexLocked(ThreadedSubmissionState* state, u32* outIndex) {
    if (!state || !outIndex) return false;
    while (state->frameSubmitQueueCount > 0) {
        const u32 frameIndex = state->frameSubmitQueue[state->frameSubmitQueueHead];
        state->frameSubmitQueueHead =
            (state->frameSubmitQueueHead + 1) % kFrameQueueDepth;
        state->frameSubmitQueueCount--;
        if (state->frameStates[frameIndex] != ThreadedFrameSlotState::Queued) continue;
        state->frameStates[frameIndex] = ThreadedFrameSlotState::Reading;
        *outIndex = frameIndex;
        return true;
    }
    return false;
}

void threadedEnqueueFrameLocked(ThreadedSubmissionState* state, u32 frameIndex) {
    if (!state || frameIndex >= kFrameQueueDepth) return;
    if (state->frameSubmitQueueCount >= kFrameQueueDepth) {
        state->frameStates[frameIndex] = ThreadedFrameSlotState::Free;
        return;
    }
    state->frameStates[frameIndex] = ThreadedFrameSlotState::Queued;
    const u32 queueIndex =
        (state->frameSubmitQueueHead + state->frameSubmitQueueCount) % kFrameQueueDepth;
    state->frameSubmitQueue[queueIndex] = frameIndex;
    state->frameSubmitQueueCount++;
    rainfall::renderthread::noteFrameSubmitted();
}

void threadedReleaseFrameSlot(ThreadedSubmissionState* state, u32 frameIndex) {
    {
        std::lock_guard<std::mutex> lock(state->frameMutex);
        state->frameStates[frameIndex] = ThreadedFrameSlotState::Free;
    }
    state->frameCv.notify_all();
}

void threadedRecordRenderFrame(ThreadedSubmissionState* state, u64 startNs, u64 endNs) {
    state->renderFrameAccumMs += threadedNsToMs(endNs - startNs);
    state->renderFrameAccumCount++;
    threadedPublishRenderThreadStats(state, endNs);
}

} // namespace rainfall::gpu
