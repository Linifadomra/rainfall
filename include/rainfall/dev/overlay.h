#pragma once

#ifndef RF_DEV_OVERLAY_H
#define RF_DEV_OVERLAY_H

#include "dolphin/types.h"

struct SDL_GPUDevice;
struct SDL_GPUCommandBuffer;
struct SDL_GPUTexture;
struct SDL_Window;
union SDL_Event;

#ifdef __cplusplus
extern "C" {
#endif

#if RAINFALL_DEV_MODE

void rfDevOverlayInit(SDL_GPUDevice* device, SDL_Window* window);
void rfDevOverlayInitGL(SDL_Window* window);
void rfDevOverlayShutdown(void);
void rfDevOverlayProcessEvent(SDL_Event* event);
void rfDevOverlayBeginFrame(void);
void rfDevOverlayBeginFrameGL(void);
void* rfDevOverlayEndFrameUI(void);
void rfDevOverlayRender(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* target, void* drawData);
void rfDevOverlayRenderGL(void* drawData);
void rfDevOverlayFreeDrawData(void* drawData);
bool rfDevOverlayIsVisible(void);
void rfDevOverlaySetVisible(bool visible);
void rfDevOverlaySetFpsCounterVisible(bool visible);
bool rfDevOverlayWantsInput(void);
void rfDevOverlaySetHostCallbacks(void (*overlayFn)(void), void (*frameFn)(void), void (*menuFn)(void));
void rfDevOverlayPushFrameSample(float loopMs);
void rfDevOverlaySetRenderStats(float renderMs, float renderWaitMs, u32 draws, u32 preMerge);

#else

static inline void rfDevOverlayInit(void* d, void* w) { (void)d; (void)w; }
static inline void rfDevOverlayInitGL(void* w) { (void)w; }
static inline void rfDevOverlayShutdown(void) {}
static inline void rfDevOverlayProcessEvent(void* e) { (void)e; }
static inline void rfDevOverlayBeginFrame(void) {}
static inline void rfDevOverlayBeginFrameGL(void) {}
static inline void* rfDevOverlayEndFrameUI(void) { return (void*)0; }
static inline void rfDevOverlayRender(void* c, void* t, void* d) { (void)c; (void)t; (void)d; }
static inline void rfDevOverlayRenderGL(void* d) { (void)d; }
static inline void rfDevOverlayFreeDrawData(void* d) { (void)d; }
static inline bool rfDevOverlayIsVisible(void) { return false; }
static inline void rfDevOverlaySetVisible(bool v) { (void)v; }
static inline void rfDevOverlaySetFpsCounterVisible(bool v) { (void)v; }
static inline bool rfDevOverlayWantsInput(void) { return false; }
static inline void rfDevOverlaySetHostCallbacks(void (*a)(void), void (*b)(void), void (*c)(void)) { (void)a; (void)b; (void)c; }
static inline void rfDevOverlayPushFrameSample(float loopMs) { (void)loopMs; }
static inline void rfDevOverlaySetRenderStats(float renderMs, float renderWaitMs, u32 draws, u32 preMerge) { (void)renderMs; (void)renderWaitMs; (void)draws; (void)preMerge; }

#endif

#ifdef __cplusplus
}
#endif

#endif
