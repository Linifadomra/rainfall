#pragma once

#include "dolphin/types.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/gpu/gpu.h"

struct SDL_GPUTexture;

#if PLATFORM_ANDROID || PLATFORM_IOS
namespace rainfall::sdlgpu {
inline constexpr int kMaxDrawInstances = 1;
} // namespace rainfall::sdlgpu
#else
namespace rainfall::sdlgpu {
inline constexpr int kMaxDrawInstances = rainfall::gpu::kMaxDrawInstances;
} // namespace rainfall::sdlgpu
#endif

namespace rainfall::gpu {
struct TextureMipSource {
    const u8* data;
    u32 size;
    u16 width;
    u16 height;
    u8 mipLevel;
};

bool textureStageMips(SDL_GPUTexture* tex, const TextureMipSource* mips, u32 mipCount,
                      bool generateMips);
} // namespace rainfall::gpu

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
