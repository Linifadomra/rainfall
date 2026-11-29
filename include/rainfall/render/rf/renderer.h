#pragma once

#ifndef RAINFALL_RF_RENDERER_H
#define RAINFALL_RF_RENDERER_H

#include "dolphin/types.h"
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/backend.h"
#include "rainfall/window.h"

#define RF_WINDOW_MODE_WINDOWED   0
#define RF_WINDOW_MODE_BORDERLESS 1
#define RF_WINDOW_MODE_FULLSCREEN 2

namespace rainfall {
struct RendererConfig {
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

    rainfall::Window* hostWindow;

    bool mirrorMode;

    void (*onRenderThreadStart)(void* userData);
    void* renderThreadUserData;
};
} // namespace rainfall

namespace rainfall::renderer {

bool init(const RendererConfig* config);
void shutdown(void);
bool beginFrame(void);
void endFrame(void);
bool processEvents(void);
bool setVSync(bool enabled);
bool setRenderScale(float scale);

void setMirrorMode(bool enabled);

bool isMirrorModeEnabled(void);

void setBloomBlur(bool enabled);

bool isBloomBlurEnabled(void);

void setPixelFormatEmulation(bool enabled);

bool isPixelFormatEmulationEnabled(void);

float readDepth(u16 x, u16 y, bool* hit);

void* getDevice(void);
void* getCommandBuffer(void);
void* getOffscreenColor(void);
void* getDepthTexture(void);
void* getVertexBuffer(void);
int   getDepthFormat(void);
int   getColorFormat(void);

bool requestScreenshot(ScreenshotCallback callback, void* user);

int getRenderWidth(void);
int getRenderHeight(void);
int getWindowWidth(void);
int getWindowHeight(void);
int getGameWidth(void);
int getGameHeight(void);
void getViewport(int* x, int* y, int* w, int* h);
bool isInitialized(void);
const char* getBackend(void);

bool depthIsSampleable(void);
bool hasStencil(void);

float* getCPUDepthBuffer(void);
u32 getDepthBufferWidth(void);
u32 getDepthBufferHeight(void);

gpu::FrameData* getFrameData(void);

void getStats(u32* drawCount, u32* preMergeCount, u32* vertexBytes);
void getDebugStats(float* renderFrameMs, float* gameThreadWaitMs,
                             u32* gameThreadWaitCount, float* renderThreadWaitMs);

void setGameAspectRatio(float aspect);

void setClipDepthRemapEnabled(int enabled);
int clipDepthRemapEnabled(void);

int reversedDepthActive(void);

void setWindowMode(int mode);
int getWindowMode(void);

Window& getWindow(void);

} // namespace rainfall::renderer

#endif
