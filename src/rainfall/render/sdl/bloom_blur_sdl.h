#pragma once

#include "dolphin/types.h"

#include <SDL3/SDL_gpu.h>

void rfEfbBloomBlurSDL3(SDL_GPUDevice* device, SDL_GPUCommandBuffer* cmdBuf, SDL_GPUTextureFormat format, SDL_GPUTexture* tex, u16 width,
                        u16 height, int radius);
void rfEfbBloomBlurSDL3Shutdown(void);
