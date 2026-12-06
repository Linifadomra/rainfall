#pragma once

#include <SDL3/SDL_gpu.h>

namespace rainfall::metalfx {

bool upscale(
    SDL_GPUDevice* device,
    SDL_GPUCommandBuffer* commandBuffer,
    SDL_GPUTexture* color, Uint32 colorW, Uint32 colorH,
    SDL_GPUTexture* depth,
    SDL_GPUTexture* motion,
    SDL_GPUTexture* dest, Uint32 dstX, Uint32 dstY, Uint32 dstW, Uint32 dstH);

void shutdown();

bool isSupported(SDL_GPUDevice* device);

void setProjViewMtx(const float projViewRowMajor[16]);

void setCameraEye(float x, float y, float z);

bool spatial(
    SDL_GPUCommandBuffer* commandBuffer,
    SDL_GPUTexture* source, Uint32 srcW, Uint32 srcH,
    SDL_GPUTexture* dest, Uint32 dstX, Uint32 dstY, Uint32 dstW, Uint32 dstH);

} // namespace rainfall::metalfx
