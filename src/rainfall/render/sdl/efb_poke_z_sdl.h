#pragma once

#include "dolphin/types.h"

#include <SDL3/SDL_gpu.h>

void rfEfbPokeZSDLInit(SDL_GPUDevice* device, SDL_GPUTextureFormat colorFormat,
                       SDL_GPUTextureFormat depthFormat);
void rfEfbPokeZSDLShutdown(void);

bool rfEfbPokeZSDLPrepare(SDL_GPUCommandBuffer* cmdBuf, bool willClearDepth,
                          int renderWidth, int renderHeight, int gameWidth, int gameHeight);

void rfEfbPokeZSDLApply(SDL_GPUCommandBuffer* cmdBuf, SDL_GPURenderPass* renderPass,
                        u32 numColorTargets, int renderWidth, int renderHeight);
