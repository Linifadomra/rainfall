#include "dolphin/vi/vifuncs.h"
#include "rainfall/vi.h"

#include <atomic>

static u32 g_viRetraceCount = 0;
static VIRetraceCallback g_viPreCallback = NULL;
static VIRetraceCallback g_viPostCallback = NULL;
static std::atomic<bool> g_viBlackPending{false};
static std::atomic<bool> g_viBlackActive{false};

void VIInit() {
    g_viBlackPending.store(false, std::memory_order_release);
    g_viBlackActive.store(false, std::memory_order_release);
}

u32 VIGetNextField(void) {
    return 0;
}

void VIConfigurePan(u16 xOrg, u16 yOrg, u16 width, u16 height) {}

void VIConfigure(const GXRenderModeObj* rm) {}

void VIFlush() {
    g_viBlackActive.store(g_viBlackPending.load(std::memory_order_acquire), std::memory_order_release);
}

static void* g_viNextFrameBuffer = NULL;

void VISetNextFrameBuffer(void* fb) { g_viNextFrameBuffer = fb; }

void* VIGetNextFrameBuffer(void) { return g_viNextFrameBuffer; }

static void* g_viCurrentFrameBuffer = NULL;
void* VIGetCurrentFrameBuffer(void) { return g_viCurrentFrameBuffer; }

void VIWaitForRetrace() {
    g_viRetraceCount++;

    if (g_viPreCallback) {
        g_viPreCallback(g_viRetraceCount);
    }

    g_viCurrentFrameBuffer = g_viNextFrameBuffer;

    if (g_viPostCallback) {
        g_viPostCallback(g_viRetraceCount);
    }
}

u32 VIGetRetraceCount() {
    return g_viRetraceCount;
}

void VISetBlack(BOOL black) {
    g_viBlackPending.store(black != 0, std::memory_order_release);
}

namespace rainfall::vi {

bool isBlack() {
    return g_viBlackActive.load(std::memory_order_acquire);
}

} // namespace rainfall::vi

VIRetraceCallback VISetPreRetraceCallback(VIRetraceCallback callback) {
    VIRetraceCallback old = g_viPreCallback;
    g_viPreCallback = callback;
    return old;
}

VIRetraceCallback VISetPostRetraceCallback(VIRetraceCallback callback) {
    VIRetraceCallback old = g_viPostCallback;
    g_viPostCallback = callback;
    return old;
}

u32 VIGetTvFormat() { return VI_NTSC; }
u32 VIGetDTVStatus() { return 1; }

extern "C" {
BOOL VIEnableDimming(BOOL) { return 0; }
u32 VIGetDimmingCount(void) { return 0; }
BOOL VIResetDimmingCount(void) { return 0; }
void VISetTrapFilter(u32) {}
}
