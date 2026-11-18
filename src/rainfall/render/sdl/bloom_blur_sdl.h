#pragma once

#include "dolphin/types.h"

#include <SDL3/SDL_gpu.h>

void rfEfbBloomBlurSDL3(SDL_GPUDevice* device, SDL_GPUCommandBuffer* cmdBuf, SDL_GPUTextureFormat format, SDL_GPUTexture* tex, u16 width,
                        u16 height, int radius);
void rfEfbDepthAwareBlurSDL3(SDL_GPUDevice* device, SDL_GPUCommandBuffer* cmdBuf, SDL_GPUTextureFormat format, SDL_GPUTexture* tex,
                             u16 width, u16 height, int radius, SDL_GPUTexture* depth, int depthX, int depthY, int depthW,
                             int depthH);
void rfEfbBloomBlurSDL3Shutdown(void);
