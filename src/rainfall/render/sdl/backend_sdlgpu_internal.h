#pragma once

#include "dolphin/types.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/gpu/gpu.h"

#if PLATFORM_ANDROID || PLATFORM_IOS
namespace rainfall::sdlgpu {
inline constexpr int kMaxDrawInstances = 1;
} // namespace rainfall::sdlgpu
#else
namespace rainfall::sdlgpu {
inline constexpr int kMaxDrawInstances = rainfall::gpu::kMaxDrawInstances;
} // namespace rainfall::sdlgpu
#endif


namespace rainfall::sdlgpu {
bool rendererInit(const rainfall::backend::InitParams* params);
void rendererShutdown();

void rendererQuiesce();

bool rendererBeginFrame();
void rendererEndFrame();
bool rendererProcessEvents();
void setGameAspectRatio(float aspect);
bool supportsDepthAwareRefraction();
bool requestScreenshot(rainfall::ScreenshotCallback callback, void* user);

bool allocPersistentVertices(const void* data, u32 size,
                                    u64* outBufferHandle, u32* outOffset);
void resetPersistentVertices(void* state);
void* getIndexBuffer();
} // namespace rainfall::sdlgpu


