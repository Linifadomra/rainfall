#include "dolphin/vi/vifuncs.h"

static u32 g_viRetraceCount = 0;
static VIRetraceCallback g_viPreCallback = NULL;
static VIRetraceCallback g_viPostCallback = NULL;

void VIInit() {}

u32 VIGetNextField(void) {
    return 0;
}

void VIConfigurePan(u16 xOrg, u16 yOrg, u16 width, u16 height) {}

void VIConfigure(const GXRenderModeObj* rm) {}

void VIFlush() {}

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

void VISetBlack(BOOL black) {}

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
