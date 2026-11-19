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

    RFWindow* hostWindow;

    bool mirrorMode;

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

void rfRendererSetMirrorMode(bool enabled);

bool rfRendererIsMirrorModeEnabled(void);

void rfRendererSetBloomBlur(bool enabled);

bool rfRendererIsBloomBlurEnabled(void);

// TODO, add to documentation
void rfRendererSetPixelFormatEmulation(bool enabled);

bool rfRendererIsPixelFormatEmulationEnabled(void);

float rfRendererReadDepth(u16 x, u16 y, bool* hit);

void* rfRendererGetDevice(void);
void* rfRendererGetCommandBuffer(void);
void* rfRendererGetOffscreenColor(void);
void* rfRendererGetDepthTexture(void);
void* rfRendererGetVertexBuffer(void);
int   rfRendererGetDepthFormat(void);
int   rfRendererGetColorFormat(void);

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

int rfRendererReversedDepthActive(void);

void rfRendererSetWindowMode(int mode);
int rfRendererGetWindowMode(void);

#ifdef __cplusplus
}

RFWindow& rfRendererGetWindow(void);
#endif

#endif
