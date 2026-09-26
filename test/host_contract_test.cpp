#include "rainfall/render/rf/renderer.h"
#include "rainfall/render/backend.h"
#include "dolphin/gx.h"
#include "rainfall/render/gx_internal/internal.h"

#if RAINFALL_TEST_HOST_PROVIDES_GX
GXPaletteEntry g_palettes[GX_MAX_PALETTES] = {};
void rfSetGPUFrameData(RFGPUFrameData*) {}
#endif

#include <atomic>
#include <cstddef>
#include <cstring>
#include <cstdlib>
#include <cstdio>

static_assert(offsetof(RFRendererConfig, mirrorMode) >
              offsetof(RFRendererConfig, hostWindow));

static bool check(bool condition, const char* message) {
    if (!condition) {
        std::fprintf(stderr, "host contract failure: %s\n", message);
    }
    return condition;
}

static void markRenderThread(void* userData) {
    static_cast<std::atomic<bool>*>(userData)->store(true,
                                                    std::memory_order_release);
}

static bool runRendererCycle(RFBackendChoice backendChoice,
                             bool installRenderThreadCallback) {
    std::atomic<bool> renderThreadMarked{false};
    g_rfRenderState.peekZSparseCount = 1;
    g_rfRenderState.peekZSparsePx[0] = 31;
    g_rfRenderState.peekZSparsePyTop[0] = 47;
    g_rfRenderState.peekZSparseDepth[0] = 0.25f;

    RFRendererConfig config = {};
    config.gameWidth = 64;
    config.gameHeight = 64;
    config.windowWidth = 64;
    config.windowHeight = 64;
    config.windowTitle = "Rainfall host contract";
    config.backendChoice = backendChoice;
    config.mirrorMode = true;
    if (installRenderThreadCallback) {
        config.onRenderThreadStart = markRenderThread;
        config.renderThreadUserData = &renderThreadMarked;
    }

    if (!check(rfRendererInit(&config), "renderer init") ||
        !check(rfRendererIsMirrorModeEnabled(), "initial mirror mode") ||
        !check(g_rfRenderState.peekZSparseCount == 0,
               "depth cache reset on init")) {
        rfRendererShutdown();
        return false;
    }
    if (!check(rfRendererBeginFrame(), "begin frame")) {
        rfRendererShutdown();
        return false;
    }

    RFGPUFrameData* submittedFrame = rfRendererGetFrameData();
    if (!check(submittedFrame != nullptr, "active frame data") ||
        !check(submittedFrame->mirrorMode != 0, "frame mirror snapshot") ||
        !check(rfRendererReadDepth(7, 9, nullptr) == 1.0f,
               "initial depth sample") ||
        !check(submittedFrame->peekZRequestCount == 1,
               "queued depth request")) {
        rfRendererShutdown();
        return false;
    }

    rfRendererSetMirrorMode(false);
    if (!check(rfRendererIsMirrorModeEnabled(),
               "active frame mirror coherence") ||
        !check(submittedFrame->mirrorMode != 0,
               "submitted frame mirror coherence")) {
        rfRendererShutdown();
        return false;
    }
    rfRendererEndFrame();

    rfRendererSetRenderScale(2.0f);

    if (!check(rfRendererBeginFrame(), "next frame") ||
        !check(!rfRendererIsMirrorModeEnabled(), "next frame mirror snapshot") ||
        !check(rfRendererGetFrameData()->mirrorMode == 0,
               "next submitted frame mirror snapshot") ||
        !check(rfRendererReadDepth(11, 13, nullptr) == 1.0f,
               "scaled-frame initial depth sample")) {
        rfRendererShutdown();
        return false;
    }
    rfRendererEndFrame();

    bool depthPublished = false;
    u32 publishedX = 0;
    u32 publishedY = 0;
    float publishedDepth = 1.0f;
    for (u32 i = 0; i < RF_GPU_FRAME_QUEUE_DEPTH * 3; i++) {
        if (!check(rfRendererBeginFrame(), "continuous depth frame")) {
            rfRendererShutdown();
            return false;
        }
        depthPublished = depthPublished ||
                         rfRendererCopyPublishedDepthSamples(
                             1, &publishedX, &publishedY, &publishedDepth) > 0;
        rfRendererReadDepth((u16)(20 + i), (u16)(30 + i), nullptr);
        rfRendererEndFrame();
    }

    if (!check(depthPublished, "continuous depth publication")) {
        rfRendererShutdown();
        return false;
    }

    rfRendererProcessEvents();
    rfRendererShutdown();

    return check(renderThreadMarked.load(std::memory_order_acquire) ==
                     installRenderThreadCallback,
                 installRenderThreadCallback ? "render thread callback"
                                             : "null render thread callback") &&
           check(!rfRendererIsInitialized(), "renderer shutdown") &&
           check(!rfRendererIsMirrorModeEnabled(), "mirror reset on shutdown") &&
           check(g_rfRenderState.peekZSparseCount == 0,
                 "depth cache reset on shutdown");
}

int main(int, char**) {
    if (rfRendererIsMirrorModeEnabled()) {
        return EXIT_FAILURE;
    }

    rfRendererSetMirrorMode(true);
    if (!rfRendererIsMirrorModeEnabled()) {
        return EXIT_FAILURE;
    }
    rfRendererSetMirrorMode(false);

    bool depthHit = true;
    if (rfRendererReadDepth(0, 0, &depthHit) != 1.0f || depthHit) {
        return EXIT_FAILURE;
    }

    RFGPUFrameData frameData = {};
    const s16 sampleX[] = {10};
    const s16 sampleY[] = {20};
    const float sampleDepth[] = {0.5f};
    rfRendererPublishDepthSamples(1, sampleX, sampleY, sampleDepth);
    g_rfRenderState.frameData = &frameData;

    if (rfRendererReadDepth(10, 20, &depthHit) != 0.5f || !depthHit ||
        frameData.peekZRequestCount != 1 ||
        frameData.peekZRequestX[0] != 10 || frameData.peekZRequestY[0] != 20 ||
        !frameData.needsDepthReadback) {
        return EXIT_FAILURE;
    }

#if !RAINFALL_TEST_HOST_PROVIDES_GX
    frameData.peekZRequestCount = 0;
    u32 gxDepth = 0;
    GXPeekZ(10, 20, &gxDepth);
    if (gxDepth != (u32)(0.5f * 16777215.0f) ||
        frameData.peekZRequestCount != 1) {
        return EXIT_FAILURE;
    }
#endif

    const s16 slotX[] = {10, 100};
    const s16 slotY[] = {20, 100};
    const float slotDepth[] = {0.5f, 0.25f};
    rfRendererPublishDepthSamples(2, slotX, slotY, slotDepth);
    frameData.peekZRequestCount = 0;
    if (rfRendererReadDepth(30, 20, &depthHit) != 0.5f || !depthHit ||
        rfRendererReadDepth(100, 110, &depthHit) != 0.25f || !depthHit ||
        rfRendererReadDepth(400, 300, &depthHit) != 1.0f || depthHit ||
        frameData.peekZRequestCount != 3) {
        return EXIT_FAILURE;
    }

    g_rfRenderState.frameData = nullptr;
    rfRendererShutdown();

    const char* runtimeBackend = std::getenv("RAINFALL_HOST_CONTRACT_INIT");
    if (runtimeBackend != nullptr) {
        RFBackendChoice choice = RF_BACKEND_CHOICE_SDL3GPU;
        if (std::strcmp(runtimeBackend, "opengl") == 0) {
            choice = RF_BACKEND_CHOICE_OPENGL;
        }
        return runRendererCycle(choice, true) && runRendererCycle(choice, false)
                   ? EXIT_SUCCESS
                   : EXIT_FAILURE;
    }

    return EXIT_SUCCESS;
}
