#include "dolphin/vi/vifuncs.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>

static std::atomic<u32> g_viRetraceCount{0};
static std::atomic<VIRetraceCallback> g_viPreCallback{nullptr};
static std::atomic<VIRetraceCallback> g_viPostCallback{nullptr};
static std::atomic<bool> g_viPumpRunning{false};

static std::atomic<void*> g_viNextFrameBuffer{nullptr};
static std::atomic<void*> g_viCurrentFrameBuffer{nullptr};

static std::mutex g_viWaitMutex;
static std::condition_variable g_viWaitCond;

static void viEmitRetrace(u32 count)
{
    g_viCurrentFrameBuffer.store(g_viNextFrameBuffer.load(std::memory_order_acquire),
                                 std::memory_order_release);

    if (VIRetraceCallback pre = g_viPreCallback.load(std::memory_order_acquire)) {
        pre(count);
    }
    if (VIRetraceCallback post = g_viPostCallback.load(std::memory_order_acquire)) {
        post(count);
    }
}

static void viRetracePumpMain()
{
    using clock = std::chrono::steady_clock;
    auto next   = clock::now();

    while (g_viPumpRunning.load(std::memory_order_acquire)) {
        next += std::chrono::nanoseconds(16666667); // ~60 Hz

        const u32 count = g_viRetraceCount.fetch_add(1, std::memory_order_acq_rel) + 1;
        viEmitRetrace(count);

        g_viWaitCond.notify_all();

        std::this_thread::sleep_until(next);
    }
}

void VIInit()
{
    bool expected = false;
    if (!g_viPumpRunning.compare_exchange_strong(expected, true)) {
        return;
    }
    std::thread(viRetracePumpMain).detach();
}

u32 VIGetNextField(void) {
    return 0;
}

void VIConfigurePan(u16 xOrg, u16 yOrg, u16 width, u16 height) {}

void VIConfigure(const GXRenderModeObj* rm) {}

void VIFlush() {}

void VISetNextFrameBuffer(void* fb) { g_viNextFrameBuffer.store(fb, std::memory_order_release); }

void* VIGetNextFrameBuffer(void) { return g_viNextFrameBuffer.load(std::memory_order_acquire); }

void* VIGetCurrentFrameBuffer(void) { return g_viCurrentFrameBuffer.load(std::memory_order_acquire); }

void VIWaitForRetrace() {
    if (!g_viPumpRunning.load(std::memory_order_acquire)) {
        viEmitRetrace(g_viRetraceCount.fetch_add(1, std::memory_order_acq_rel) + 1);
        return;
    }

    const u32 target = g_viRetraceCount.load(std::memory_order_acquire) + 1;
    std::unique_lock<std::mutex> lock(g_viWaitMutex);
    g_viWaitCond.wait(lock, [target] {
        return g_viRetraceCount.load(std::memory_order_acquire) >= target;
    });
}

u32 VIGetRetraceCount() {
    return g_viRetraceCount.load(std::memory_order_acquire);
}

void VISetBlack(BOOL black) {}

VIRetraceCallback VISetPreRetraceCallback(VIRetraceCallback callback) {
    return g_viPreCallback.exchange(callback, std::memory_order_acq_rel);
}

VIRetraceCallback VISetPostRetraceCallback(VIRetraceCallback callback) {
    return g_viPostCallback.exchange(callback, std::memory_order_acq_rel);
}

u32 VIGetTvFormat() { return VI_NTSC; }
u32 VIGetDTVStatus() { return 1; }
