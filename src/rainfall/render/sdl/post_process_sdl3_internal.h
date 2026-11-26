#pragma once

#include "dolphin/types.h"
#include <SDL3/SDL_gpu.h>

namespace rainfall::postprocess {
void sdl3Init(SDL_GPUDevice* device, SDL_GPUTextureFormat colorFmt);
void sdl3Shutdown(void);
bool sdl3RegisterEffect(u32 slotIndex, const char* hlslSource, u32 uniformDataSize, u32 flags);
void sdl3SetDepthTexture(SDL_GPUTexture* depthTex, bool isSampleable);
void sdl3UnregisterEffect(u32 slotIndex);
bool sdl3Execute(SDL_GPUCommandBuffer* cmdBuf,
                               SDL_GPUTexture* src,
                               u32 renderW, u32 renderH,
                               SDL_GPUTexture** outTex);
void sdl3OnResize(u32 newW, u32 newH);
} // namespace rainfall::postprocess

