#pragma once

#include "dolphin/types.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/gpu/gpu.h"

#if PLATFORM_ANDROID || PLATFORM_IOS
#define RF_SDL_MAX_DRAW_INSTANCES 1
#else
#define RF_SDL_MAX_DRAW_INSTANCES RF_GPU_MAX_DRAW_INSTANCES
#endif


namespace rainfall::sdlgpu {
bool rendererInit(const rainfall::backend::InitParams* params);
void rendererShutdown();

void rendererQuiesce(void);

bool rendererBeginFrame();
void rendererEndFrame();
bool rendererProcessEvents();
void setGameAspectRatio(float aspect);
bool supportsDepthAwareRefraction(void);
bool requestScreenshot(rainfall::ScreenshotCallback callback, void* user);

bool allocPersistentVertices(const void* data, u32 size,
                                    u64* outBufferHandle, u32* outOffset);
void resetPersistentVertices(void* state);
void* getIndexBuffer(void);
} // namespace rainfall::sdlgpu


