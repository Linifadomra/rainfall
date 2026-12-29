#pragma once

#ifndef RF_DEV_OVERLAY_H
#define RF_DEV_OVERLAY_H

#include "dolphin/types.h"

struct SDL_Window;
union SDL_Event;

#if HAS_STRATUS_RENDERER
namespace stratus {
class Device;
class CommandList;
}  // namespace stratus
#endif

#if RAINFALL_DEV_MODE

namespace rainfall::dev {

void overlayShutdown();
#if HAS_STRATUS_RENDERER
void overlayInit(stratus::Device& device, SDL_Window* window);
void overlayRender(stratus::CommandList& commands, void* drawData);
bool overlayHasTextureUpdates(void* drawData);
#endif
void overlayProcessEvent(SDL_Event* event);
void overlayBeginFrame();
void overlayBeginFrameGL();
void* overlayEndFrameUI();
void overlayFreeDrawData(void* drawData);
bool overlayIsVisible();
void overlaySetVisible(bool visible);
void overlaySetFpsCounterVisible(bool visible);
bool overlayWantsInput();
bool overlayWantsTextInput();
void overlaySetIniPath(const char* path);
void overlaySetHostCallbacks(void (*overlayFn)(), void (*frameFn)(), void (*menuFn)());
void overlayPushFrameSample(float loopMs);
void overlaySetRenderStats(float renderMs, float renderWaitMs, u32 draws, u32 preMerge);

} // namespace rainfall::dev

#else

namespace rainfall::dev {

static inline void overlayInit(void* d, void* w) { (void)d; (void)w; }
static inline void overlayShutdown() {}
static inline void overlayProcessEvent(void* e) { (void)e; }
static inline void overlayBeginFrame() {}
static inline void overlayBeginFrameGL() {}
static inline void* overlayEndFrameUI() { return (void*)0; }
static inline void overlayFreeDrawData(void* d) { (void)d; }
static inline bool overlayIsVisible() { return false; }
static inline void overlaySetVisible(bool v) { (void)v; }
static inline void overlaySetFpsCounterVisible(bool v) { (void)v; }
static inline bool overlayWantsInput() { return false; }
static inline bool overlayWantsTextInput() { return false; }
static inline void overlaySetIniPath(const char* p) { (void)p; }
static inline void overlaySetHostCallbacks(void (*a)(), void (*b)(), void (*c)()) { (void)a; (void)b; (void)c; }
static inline void overlayPushFrameSample(float loopMs) { (void)loopMs; }
static inline void overlaySetRenderStats(float renderMs, float renderWaitMs, u32 draws, u32 preMerge) { (void)renderMs; (void)renderWaitMs; (void)draws; (void)preMerge; }

} // namespace rainfall::dev

#endif

#endif
