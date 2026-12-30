#pragma once

#include <span>
#include <stratus/stratus.h>
#include <vector>
#include "rainfall/render/common/efb_poke_z.h"
#include "rainfall/render/gpu/gpu.h"

namespace rainfall::stratusgpu {

struct PreparedCopy {
    stratus::Rect area = {};
    stratus::TextureHandle target;
    uint32_t width = 0;
    uint32_t height = 0;
    stratus::TextureHandle temporary;
    int radius = 0;
    bool enabled = false;
};

#if RAINFALL_DEV_MODE
class FrameReplay;

struct FrameArchive {
    struct Info {
        u32 width, height;
        float baseWidth, baseHeight;
        u64 pixelHash;
        render::efb::PokeZDirtyRect poke;
        float clearColor[4];
        u32 recorded, merged;
    } info{};

    std::vector<u8> vertices, indices, uniforms;
    std::vector<gpu::DrawCommand> draws;
    std::vector<gpu::EFBCopyCmd> copies;
    std::vector<PreparedCopy> prepared;
    std::vector<gpu::TexBinding> bindings;
    std::vector<float> depths;
    std::vector<stratus::BufferHandle> pages;
    stratus::TextureHandle savedColor;

    bool write(const char* path, stratus::Device& device, const FrameReplay& replay,
               const gpu::FrameData& frame, std::span<const stratus::BufferHandle> buffers);
    bool read(const char* path, stratus::Device& device, gpu::FrameData& frame);
};

void rememberTexture(stratus::TextureHandle handle, const stratus::TextureDesc& desc);
void rememberSampler(stratus::SamplerHandle handle, const stratus::SamplerDesc& desc);
void rememberVertices(stratus::BufferHandle handle, u32 offset, std::span<const std::byte> data);
void forgetTexture(stratus::TextureHandle handle);
void forgetVertices(stratus::BufferHandle handle);
void clearFrameResources();
#endif

}  // namespace rainfall::stratusgpu
