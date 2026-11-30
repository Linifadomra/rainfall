#include "rainfall/log.h"
#include "rainfall/render/gpu/gpu_pipeline.h"
#include "rainfall/render/rf_host_alloc.h"
#include "rainfall/render/texture/texture_pack_backend.h"

#include <SDL3/SDL.h>

#include <cstring>
#include <vector>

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
    SDL_GPUDevice* dev = rainfall::gpu::getDevice();
    if (dev && userdata) {
        SDL_ReleaseGPUTexture(dev, (SDL_GPUTexture*)userdata);
    }
}

void releaseTransferCallback(void* userdata)
{
    SDL_GPUDevice* dev = rainfall::gpu::getDevice();
    if (dev && userdata) {
        SDL_ReleaseGPUTransferBuffer(dev, (SDL_GPUTransferBuffer*)userdata);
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
        rainfall::gpu::DeviceScopeLock lock;
        SDL_GPUDevice* dev = rainfall::gpu::getDevice();
        if (!dev) {
            return nullptr;
        }

        SDL_GPUTextureCreateInfo tci = {};
        tci.type                 = SDL_GPU_TEXTURETYPE_2D;
        tci.format               = toSDLFormat(upload.format);
        tci.width                = upload.levelWidth[0];
        tci.height               = upload.levelHeight[0];
        tci.layer_count_or_depth = 1;
        tci.num_levels           = upload.totalLevels;
        tci.usage                = SDL_GPU_TEXTUREUSAGE_SAMPLER;
        if (upload.generateMips) {
            tci.usage |= SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
        }

        SDL_GPUTexture* tex = SDL_CreateGPUTexture(dev, &tci);
        if (!tex) {
            return nullptr;
        }

        SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(dev);
        if (!cmd) {
            rainfall::deferred::deferRelease(releaseTextureCallback, tex);
            return nullptr;
        }

        std::vector<SDL_GPUTransferBuffer*, rainfall::HostAllocator<SDL_GPUTransferBuffer*> > xfers;
        SDL_GPUCopyPass* cp = SDL_BeginGPUCopyPass(cmd);
        for (u32 i = 0; i < upload.levelCount; i++) {
            SDL_GPUTransferBufferCreateInfo tbci = {};
            tbci.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
            tbci.size  = upload.levelSize[i];
            SDL_GPUTransferBuffer* xfer = SDL_CreateGPUTransferBuffer(dev, &tbci);
            if (!xfer) {
                continue;
            }
            void* mapped = SDL_MapGPUTransferBuffer(dev, xfer, false);
            if (!mapped) {
                SDL_ReleaseGPUTransferBuffer(dev, xfer);
                continue;
            }
            memcpy(mapped, upload.levelData[i], upload.levelSize[i]);
            SDL_UnmapGPUTransferBuffer(dev, xfer);

            SDL_GPUTextureTransferInfo src = {};
            src.transfer_buffer            = xfer;
            SDL_GPUTextureRegion dst       = {};
            dst.texture                    = tex;
            dst.mip_level                  = i;
            dst.w                          = upload.levelWidth[i] > 0 ? upload.levelWidth[i] : 1;
            dst.h                          = upload.levelHeight[i] > 0 ? upload.levelHeight[i] : 1;
            dst.d                          = 1;
            SDL_UploadToGPUTexture(cp, &src, &dst, false);
            xfers.push_back(xfer);
        }
        SDL_EndGPUCopyPass(cp);

        if (upload.generateMips) {
            SDL_GenerateMipmapsForGPUTexture(cmd, tex);
        }

        SDL_SubmitGPUCommandBuffer(cmd);
        for (SDL_GPUTransferBuffer* xfer : xfers) {
            rainfall::deferred::deferRelease(releaseTransferCallback, xfer);
        }

        return tex;
    }

    void releaseTexture(void* texture) override
    {
        if (texture) {
            rainfall::deferred::deferRelease(releaseTextureCallback, texture);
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

