#pragma once

#ifndef RAINFALL_RF_RENDERER_H
#define RAINFALL_RF_RENDERER_H

#include "dolphin/types.h"
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/backend.h"
#include "rainfall/window.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RF_WINDOW_MODE_WINDOWED   0
#define RF_WINDOW_MODE_BORDERLESS 1
#define RF_WINDOW_MODE_FULLSCREEN 2

typedef struct RFRendererConfig {
    int gameWidth;
    int gameHeight;
    int windowWidth;
    int windowHeight;
    float renderScale;
    int windowMode;
    const char* windowTitle;
    const char* gpuDriver;
    const char* shaderCacheDir;

    RFBackendChoice backendChoice;

    void (*getClearColor)(float* r, float* g, float* b, float* a);
    void (*onEvent)(void* event);

    void (*onDepthEFBCopy)(void* cmdBuf, void* depthTex, void* destTex,
                           u16 srcX, u16 srcY, u16 srcW, u16 srcH);

    void (*onSwapchainOverlay)(void* cmdBuf, void* swapchainTex, void* sceneTex,
                               int swapchainW, int swapchainH);

    void (*onGLPresentOverlay)(int fbWidth, int fbHeight);

    void (*onDeko3dPresentOverlay)(void* colorTargetView, int fbWidth, int fbHeight);

    /* Optional host-owned window. When set, Rainfall does not create, destroy,
     * or poll the window. The host must keep it alive until renderer shutdown. */
    RFWindow* hostWindow;

    bool mirrorMode;

    /* Optional notification after Rainfall's GPU thread starts. Hosts that
     * track thread-local allocator or profiler state may register it here.
     * renderThreadUserData must remain valid until rfRendererShutdown returns. */
    void (*onRenderThreadStart)(void* userData);
    void* renderThreadUserData;
} RFRendererConfig;

bool rfRendererInit(const RFRendererConfig* config);
void rfRendererShutdown(void);
bool rfRendererBeginFrame(void);
void rfRendererEndFrame(void);
bool rfRendererProcessEvents(void);
bool rfRendererSetVSync(bool enabled);
bool rfRendererSetRenderScale(float scale);

/* Thread-safe. Sets the desired mirror mode for the next recording frame begun
 * after this call. The current and submitted frames keep their coherent GX
 * recording and backend-presentation snapshots. */
void rfRendererSetMirrorMode(bool enabled);

/* Returns the current recording frame's snapshot, or the desired mode when no
 * frame is being recorded. */
bool rfRendererIsMirrorModeEnabled(void);

/* Returns the nearest completed sparse depth sample within five logical EFB
 * pixels, or 1.0f when none is cached, and queues this top-left-origin 640x480
 * EFB coordinate in the current recording frame. At most RF_GPU_PEEKZ_MAX
 * requests are queued per frame; a result becomes available after a later
 * rendered frame. A backend may coalesce newer frame requests while one
 * asynchronous readback is still in flight, so callers should query each
 * coordinate again on subsequent frames. Call only between
 * rfRendererBeginFrame and rfRendererEndFrame. */
float rfRendererReadDepth(u16 x, u16 y);

void* rfRendererGetDevice(void);
void* rfRendererGetCommandBuffer(void);
void* rfRendererGetOffscreenColor(void);
void* rfRendererGetDepthTexture(void);
void* rfRendererGetVertexBuffer(void);
int   rfRendererGetDepthFormat(void);
int   rfRendererGetColorFormat(void);

typedef void (*RFScreenshotCallback)(const unsigned char* rgba, int width, int height, void* user);
bool rfRendererRequestScreenshot(RFScreenshotCallback callback, void* user);

int rfRendererGetRenderWidth(void);
int rfRendererGetRenderHeight(void);
int rfRendererGetWindowWidth(void);
int rfRendererGetWindowHeight(void);
int rfRendererGetGameWidth(void);
int rfRendererGetGameHeight(void);
void rfRendererGetViewport(int* x, int* y, int* w, int* h);
bool rfRendererIsInitialized(void);
const char* rfRendererGetBackend(void);

bool rfRendererDepthIsSampleable(void);
bool rfRendererHasStencil(void);

float* rfRendererGetCPUDepthBuffer(void);
u32 rfRendererGetDepthBufferWidth(void);
u32 rfRendererGetDepthBufferHeight(void);

RFGPUFrameData* rfRendererGetFrameData(void);

void rfRendererGetStats(u32* drawCount, u32* preMergeCount, u32* vertexBytes);
void rfRendererGetDebugStats(float* renderFrameMs, float* gameThreadWaitMs,
                             u32* gameThreadWaitCount, float* renderThreadWaitMs);

void rfRendererSetGameAspectRatio(float aspect);

void rfRendererSetClipDepthRemapEnabled(int enabled);
int rfRendererClipDepthRemapEnabled(void);

void rfRendererSetWindowMode(int mode);
int rfRendererGetWindowMode(void);

#ifdef __cplusplus
}

RFWindow& rfRendererGetWindow(void);
#endif

#endif
