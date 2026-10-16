#pragma once
#ifndef RAINFALL_EXTRAS_BLOOM_BLUR_INTERNAL_H
#define RAINFALL_EXTRAS_BLOOM_BLUR_INTERNAL_H

#include "dolphin/types.h"

int rfBloomBlurRadius(u16 dstW, u16 dstH, u16 capW);

#if HAS_SDL3_GPU
#include <SDL3/SDL_gpu.h>
void rfBloomBlurSDL3(SDL_GPUDevice* device, SDL_GPUCommandBuffer* cmdBuf, SDL_GPUTextureFormat format, SDL_GPUTexture* tex,
                     u16 dstW, u16 dstH, u16 capW, u16 capH);
void rfBloomBlurSDL3Shutdown(void);
#endif

#if HAS_OPENGL_BACKEND
void rfBloomBlurGL(unsigned int texture, u16 dstW, u16 dstH, u16 capW, u16 capH);
void rfBloomBlurGLShutdown(void);
#endif

#endif
