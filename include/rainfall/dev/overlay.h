#pragma once

#ifndef RF_DEV_OVERLAY_H
#define RF_DEV_OVERLAY_H

#include "dolphin/types.h"

struct SDL_GPUDevice;
struct SDL_GPUCommandBuffer;
struct SDL_GPUTexture;
struct SDL_Window;
union SDL_Event;

#if RAINFALL_DEV_MODE

namespace rainfall::dev {

void overlayInit(SDL_GPUDevice* device, SDL_Window* window);
void overlayInitGL(SDL_Window* window);
void overlayShutdown(void);
void overlayProcessEvent(SDL_Event* event);
void overlayBeginFrame(void);
void overlayBeginFrameGL(void);
void* overlayEndFrameUI(void);
void overlayRender(SDL_GPUCommandBuffer* cmd, SDL_GPUTexture* target, void* drawData);
void overlayRenderGL(void* drawData);
void overlayFreeDrawData(void* drawData);
bool overlayIsVisible(void);
void overlaySetVisible(bool visible);
void overlaySetFpsCounterVisible(bool visible);
bool overlayWantsInput(void);
void overlaySetHostCallbacks(void (*overlayFn)(void), void (*frameFn)(void), void (*menuFn)(void));
void overlayPushFrameSample(float loopMs);
void overlaySetRenderStats(float renderMs, float renderWaitMs, u32 draws, u32 preMerge);

} // namespace rainfall::dev

#else

namespace rainfall::dev {

static inline void overlayInit(void* d, void* w) { (void)d; (void)w; }
static inline void overlayInitGL(void* w) { (void)w; }
static inline void overlayShutdown(void) {}
static inline void overlayProcessEvent(void* e) { (void)e; }
static inline void overlayBeginFrame(void) {}
static inline void overlayBeginFrameGL(void) {}
static inline void* overlayEndFrameUI(void) { return (void*)0; }
static inline void overlayRender(void* c, void* t, void* d) { (void)c; (void)t; (void)d; }
static inline void overlayRenderGL(void* d) { (void)d; }
static inline void overlayFreeDrawData(void* d) { (void)d; }
static inline bool overlayIsVisible(void) { return false; }
static inline void overlaySetVisible(bool v) { (void)v; }
static inline void overlaySetFpsCounterVisible(bool v) { (void)v; }
static inline bool overlayWantsInput(void) { return false; }
static inline void overlaySetHostCallbacks(void (*a)(void), void (*b)(void), void (*c)(void)) { (void)a; (void)b; (void)c; }
static inline void overlayPushFrameSample(float loopMs) { (void)loopMs; }
static inline void overlaySetRenderStats(float renderMs, float renderWaitMs, u32 draws, u32 preMerge) { (void)renderMs; (void)renderWaitMs; (void)draws; (void)preMerge; }

} // namespace rainfall::dev

#endif

#endif
