#pragma once

#include "dolphin/types.h"
#include "rainfall/render/common/efb_copy_policy.h"

#include <SDL3/SDL_gpu.h>

namespace rainfall::efb {
void bloomBlurSDL3(SDL_GPUDevice* device, SDL_GPUCommandBuffer* cmdBuf, SDL_GPUTextureFormat format, SDL_GPUTexture* tex, u16 width,
                        u16 height, int radius);
void depthAwareBlurSDL3(SDL_GPUDevice* device, SDL_GPUCommandBuffer* cmdBuf, SDL_GPUTextureFormat format, SDL_GPUTexture* tex, u16 width,
                       u16 height, int radius, SDL_GPUTexture* depth, const ScaledSrcRect& depthRect);
void bloomBlurSDL3Shutdown();
} // namespace rainfall::efb

