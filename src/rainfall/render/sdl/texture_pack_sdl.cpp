#include "backend_sdlgpu_internal.h"
#include "gpu_track_sdl.h"
#include "rainfall/log.h"
#include "rainfall/render/gpu/gpu_pipeline.h"
#include "rainfall/render/texture/texture_pack_backend.h"

#include <SDL3/SDL.h>

namespace rainfall::texturepack {
IRFTexturePackBackend* createBackendSDL3();
} // namespace rainfall::texturepack


namespace rainfall::texturepack {
namespace {

SDL_GPUTextureFormat toSDLFormat(rainfall::texpack::TexFormat fmt)
{
    switch (fmt) {
    case rainfall::texpack::TexFormat::Rgba8:     return SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    case rainfall::texpack::TexFormat::Bc1:       return SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM;
    case rainfall::texpack::TexFormat::Bc1Srgb:  return SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM_SRGB;
    case rainfall::texpack::TexFormat::Bc2:       return SDL_GPU_TEXTUREFORMAT_BC2_RGBA_UNORM;
    case rainfall::texpack::TexFormat::Bc2Srgb:  return SDL_GPU_TEXTUREFORMAT_BC2_RGBA_UNORM_SRGB;
    case rainfall::texpack::TexFormat::Bc3:       return SDL_GPU_TEXTUREFORMAT_BC3_RGBA_UNORM;
    case rainfall::texpack::TexFormat::Bc3Srgb:  return SDL_GPU_TEXTUREFORMAT_BC3_RGBA_UNORM_SRGB;
    case rainfall::texpack::TexFormat::Bc7:       return SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM;
    case rainfall::texpack::TexFormat::Bc7Srgb:  return SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM_SRGB;
    default:                   return SDL_GPU_TEXTUREFORMAT_INVALID;
    }
}

void releaseTextureCallback(void* userdata)
{
    if (userdata) {
        rainfall::gpu::textureDestroy((SDL_GPUTexture*)userdata);
    }
}

 class BackendSDL final : public IRFTexturePackBackend {
public:
    bool supportsFormat(rainfall::texpack::TexFormat format) override
    {
        const SDL_GPUTextureFormat fmt = toSDLFormat(format);
        if (fmt == SDL_GPU_TEXTUREFORMAT_INVALID) {
            return false;
        }
        rainfall::gpu::DeviceScopeLock lock;
        SDL_GPUDevice* dev = rainfall::gpu::getDevice();
        return dev && SDL_GPUTextureSupportsFormat(dev, fmt, SDL_GPU_TEXTURETYPE_2D,
                                                   SDL_GPU_TEXTUREUSAGE_SAMPLER);
    }

    bool canGenerateMips(rainfall::texpack::TexFormat format) override
    {
        const SDL_GPUTextureFormat fmt = toSDLFormat(format);
        if (fmt == SDL_GPU_TEXTUREFORMAT_INVALID) {
            return false;
        }
        rainfall::gpu::DeviceScopeLock lock;
        SDL_GPUDevice* dev = rainfall::gpu::getDevice();
        return dev && SDL_GPUTextureSupportsFormat(dev, fmt, SDL_GPU_TEXTURETYPE_2D,
                                                   SDL_GPU_TEXTUREUSAGE_SAMPLER |
                                                       SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);
    }

    void* createTexture(const rainfall::PackTexUpload& upload) override
    {
        const SDL_GPUTextureFormat fmt = toSDLFormat(upload.format);
        if (fmt == SDL_GPU_TEXTUREFORMAT_INVALID || upload.levelCount == 0 ||
            !upload.levelData || !upload.levelSize || !upload.levelWidth || !upload.levelHeight ||
            upload.levelWidth[0] == 0 || upload.levelHeight[0] == 0) {
            return nullptr;
        }

        rainfall::gpu::DeviceScopeLock lock;
        SDL_GPUDevice* dev = rainfall::gpu::getDevice();
        if (!dev) {
            return nullptr;
        }

        const u32 numLevels =
            upload.totalLevels >= upload.levelCount ? upload.totalLevels : upload.levelCount;
        const bool genMips = upload.generateMips && numLevels > 1;

        SDL_GPUTextureCreateInfo tci = {};
        tci.type                 = SDL_GPU_TEXTURETYPE_2D;
        tci.format               = fmt;
        tci.width                = upload.levelWidth[0];
        tci.height               = upload.levelHeight[0];
        tci.layer_count_or_depth = 1;
        tci.num_levels           = numLevels;
        tci.usage                = SDL_GPU_TEXTUREUSAGE_SAMPLER;
        if (genMips) {
            tci.usage |= SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
        }

        SDL_GPUTexture* tex = SDL_CreateGPUTexture(dev, &tci);
        if (!tex) {
            return nullptr;
        }

        const u32 levelCount = upload.levelCount <= 16 ? upload.levelCount : 16;
        rainfall::gpu::TextureMipSource mips[16];
        u32 validCount = 0;
        for (u32 i = 0; i < levelCount; i++) {
            if (!upload.levelData[i] || upload.levelSize[i] == 0) {
                continue;
            }
            mips[validCount].data     = upload.levelData[i];
            mips[validCount].size     = upload.levelSize[i];
            mips[validCount].width    = upload.levelWidth[i] > 0 ? upload.levelWidth[i] : 1;
            mips[validCount].height   = upload.levelHeight[i] > 0 ? upload.levelHeight[i] : 1;
            mips[validCount].mipLevel = (u8)i;
            validCount++;
        }

        if (validCount == 0 ||
            !rainfall::gpu::textureStageMips(tex, mips, validCount, genMips)) {
            rainfall::deferred::deferRelease(releaseTextureCallback, tex);
            return nullptr;
        }

        return tex;
    }

    void releaseTexture(void* texture) override
    {
        if (texture) {
            rainfall::gpu::textureDeferRelease((SDL_GPUTexture*)texture);
        }
    }
}; 

BackendSDL s_backend;

}
} // namespace rainfall::texturepack


namespace rainfall::texturepack {
IRFTexturePackBackend* createBackendSDL3()
{
    return &s_backend;
}
} // namespace rainfall::texturepack

