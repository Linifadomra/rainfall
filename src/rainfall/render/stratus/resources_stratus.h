#pragma once

#include <stratus/stratus.h>
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/texture/texture_pack_backend.h"

namespace rainfall::stratusgpu {

inline void* toPointer(stratus::TextureHandle texture) {
    return reinterpret_cast<void*>(static_cast<uintptr_t>(texture.id));
}

inline stratus::TextureHandle toTexture(const void* pointer) {
    return {static_cast<uint32_t>(reinterpret_cast<uintptr_t>(pointer))};
}

void resourcesInit(stratus::Device& device);
void resourcesShutdown();
IRFTexturePackBackend* texturePackStore();

stratus::SamplerHandle samplerFor(const rainfall::gpu::TexBinding& binding, float drawLodBias,
                                  bool smallEfbLod, bool clampToEdge);
void* resolveTexture(const rainfall::gpu::FrameData& frame,
                     const rainfall::gpu::TexBinding& binding, bool* clampToEdge);

stratus::TextureHandle efbTarget(const void* destPtr, uint32_t width, uint32_t height);
void efbStandIn(const void* destPtr);
void efbNoteColorCopy(const void* destPtr, bool colorCopy);
bool efbIsColorCopyDest(const void* destPtr);
stratus::TextureHandle efbTexture(const void* destPtr);
uint32_t efbWidth(const void* destPtr);
uint32_t efbHeight(const void* destPtr);
void efbCollectRetired();

}  // namespace rainfall::stratusgpu
