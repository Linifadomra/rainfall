#pragma once

#include <SDL3/SDL_gpu.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

bool RF_MetalFXUpscale(
    SDL_GPUDevice* device,
    SDL_GPUCommandBuffer* commandBuffer,
    SDL_GPUTexture* color, Uint32 colorW, Uint32 colorH,
    SDL_GPUTexture* depth,
    SDL_GPUTexture* motion,
    SDL_GPUTexture* dest, Uint32 dstX, Uint32 dstY, Uint32 dstW, Uint32 dstH);

void RF_MetalFXShutdown(void);

bool RF_MetalFXIsSupported(SDL_GPUDevice* device);

void RF_MetalFXSetProjViewMtx(const float projViewRowMajor[16]);

void RF_MetalFXSetCameraEye(float x, float y, float z);

bool SDL_RF_MetalFXSpatial(
    SDL_GPUCommandBuffer* commandBuffer,
    SDL_GPUTexture* source, Uint32 srcW, Uint32 srcH,
    SDL_GPUTexture* dest, Uint32 dstX, Uint32 dstY, Uint32 dstW, Uint32 dstH);

#ifdef __cplusplus
}
#endif
