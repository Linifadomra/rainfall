#pragma once

#include "dolphin/types.h"
#include <SDL3/SDL_gpu.h>

void rfPostProcessSDL3Init(SDL_GPUDevice* device, SDL_GPUTextureFormat colorFmt);
void rfPostProcessSDL3Shutdown(void);
bool rfPostProcessSDL3RegisterEffect(u32 slotIndex, const char* hlslSource, u32 uniformDataSize, u32 flags);
void rfPostProcessSDL3SetDepthTexture(SDL_GPUTexture* depthTex, bool isSampleable);
void rfPostProcessSDL3UnregisterEffect(u32 slotIndex);
bool rfPostProcessSDL3Execute(SDL_GPUCommandBuffer* cmdBuf,
                               SDL_GPUTexture* src,
                               u32 renderW, u32 renderH,
                               SDL_GPUTexture** outTex);
void rfPostProcessSDL3OnResize(u32 newW, u32 newH);
