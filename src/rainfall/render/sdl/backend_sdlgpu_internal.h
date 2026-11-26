#pragma once

#include "dolphin/types.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/gpu/gpu.h"

#if PLATFORM_ANDROID || PLATFORM_IOS
#define RF_SDL_MAX_DRAW_INSTANCES 1
#else
#define RF_SDL_MAX_DRAW_INSTANCES RF_GPU_MAX_DRAW_INSTANCES
#endif

extern "C" {
bool sdlgpu_rendererInit(const RFBackendInitParams* params);
void sdlgpu_rendererShutdown();
}

namespace rainfall::sdlgpu {
void rendererQuiesce(void);
} // namespace rainfall::sdlgpu

extern "C" {

bool sdlgpu_rendererBeginFrame();
void sdlgpu_rendererEndFrame();
bool sdlgpu_rendererProcessEvents();
void sdlgpu_setGameAspectRatio(float aspect);
bool sdlgpu_requestScreenshot(RFScreenshotCallback callback, void* user);

bool sdlgpu_allocPersistentVertices(const void* data, u32 size,
                                    u64* outBufferHandle, u32* outOffset);
void sdlgpu_resetPersistentVertices(void* state);
void* sdlgpu_getIndexBuffer(void);
}
