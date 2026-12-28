#pragma once

#include "dolphin/types.h"

#include <SDL3/SDL_gpu.h>

namespace rainfall::gpu {
struct FrameData;
}

namespace rainfall::efb {
void pokeZSDLInit(SDL_GPUDevice* device, SDL_GPUTextureFormat colorFormat,
                       SDL_GPUTextureFormat depthFormat);
void pokeZSDLShutdown();

bool pokeZSDLPrepare(SDL_GPUCommandBuffer* cmdBuf, const rainfall::gpu::FrameData* frameData,
                          int renderWidth, int renderHeight, int gameWidth, int gameHeight);

void pokeZSDLApply(SDL_GPUCommandBuffer* cmdBuf, SDL_GPURenderPass* renderPass,
                        u32 numColorTargets, int renderWidth, int renderHeight);
} // namespace rainfall::efb

