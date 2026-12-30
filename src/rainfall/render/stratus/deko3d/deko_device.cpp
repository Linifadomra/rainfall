#include "deko_device.h"

#include <stratus/log.h>

#include <algorithm>
#include <cstring>

namespace rainfall::stratusgpu::deko {
namespace {

constexpr uint32_t kTransientBytes = 8 * 1024 * 1024;
constexpr uint32_t kBufferFlags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached;
constexpr uint32_t kImageFlags = DkMemBlockFlags_GpuCached | DkMemBlockFlags_Image;
constexpr uint32_t kMaxTextureSize = 16384;
constexpr uint32_t kMaxTextureLayers = 2048;
constexpr uint32_t kCubeFaces = 6;

bool isDepth(stratus::TextureFormat format) {
    return format == stratus::TextureFormat::DepthStencil ||
           format == stratus::TextureFormat::Depth32F;
}

bool isCompressed(stratus::TextureFormat format) {
    using Format = stratus::TextureFormat;
    switch (format) {
        case Format::BC1:
        case Format::BC1Srgb:
        case Format::BC2:
        case Format::BC2Srgb:
        case Format::BC3:
        case Format::BC3Srgb:
        case Format::BC7:
        case Format::BC7Srgb:
        case Format::ASTC4x4:
        case Format::ASTC4x4Srgb:
            return true;
        default:
            return false;
    }
}

DkImageSwizzle imageSwizzle(stratus::Swizzle swizzle, DkImageSwizzle identity) {
    switch (swizzle) {
        case stratus::Swizzle::Identity:
            return identity;
        case stratus::Swizzle::Zero:
            return DkImageSwizzle_Zero;
        case stratus::Swizzle::One:
            return DkImageSwizzle_One;
        case stratus::Swizzle::Red:
            return DkImageSwizzle_Red;
        case stratus::Swizzle::Green:
            return DkImageSwizzle_Green;
        case stratus::Swizzle::Blue:
            return DkImageSwizzle_Blue;
        case stratus::Swizzle::Alpha:
            return DkImageSwizzle_Alpha;
    }
    return identity;
}

DkWrapMode wrapMode(stratus::AddressMode mode) {
    switch (mode) {
        case stratus::AddressMode::Repeat:
            return DkWrapMode_Repeat;
        case stratus::AddressMode::ClampToEdge:
            return DkWrapMode_ClampToEdge;
        case stratus::AddressMode::MirroredRepeat:
            return DkWrapMode_MirroredRepeat;
    }
    return DkWrapMode_ClampToEdge;
}

DkCompareOp compareOp(stratus::CompareOp op) {
    switch (op) {
        case stratus::CompareOp::Never:
            return DkCompareOp_Never;
        case stratus::CompareOp::Less:
            return DkCompareOp_Less;
        case stratus::CompareOp::Equal:
            return DkCompareOp_Equal;
        case stratus::CompareOp::LessEqual:
            return DkCompareOp_Lequal;
        case stratus::CompareOp::Greater:
            return DkCompareOp_Greater;
        case stratus::CompareOp::NotEqual:
            return DkCompareOp_NotEqual;
        case stratus::CompareOp::GreaterEqual:
            return DkCompareOp_Gequal;
        case stratus::CompareOp::Always:
            return DkCompareOp_Always;
    }
    return DkCompareOp_Always;
}

DkStencilOp stencilOp(stratus::StencilOp op) {
    switch (op) {
        case stratus::StencilOp::Keep:
            return DkStencilOp_Keep;
        case stratus::StencilOp::Zero:
            return DkStencilOp_Zero;
        case stratus::StencilOp::Replace:
            return DkStencilOp_Replace;
        case stratus::StencilOp::IncrementClamp:
            return DkStencilOp_Incr;
        case stratus::StencilOp::DecrementClamp:
            return DkStencilOp_Decr;
        case stratus::StencilOp::Invert:
            return DkStencilOp_Invert;
    }
    return DkStencilOp_Keep;
}

DkBlendFactor blendFactor(stratus::BlendFactor factor) {
    switch (factor) {
        case stratus::BlendFactor::Zero:
            return DkBlendFactor_Zero;
        case stratus::BlendFactor::One:
            return DkBlendFactor_One;
        case stratus::BlendFactor::SrcColor:
            return DkBlendFactor_SrcColor;
        case stratus::BlendFactor::InvSrcColor:
            return DkBlendFactor_InvSrcColor;
        case stratus::BlendFactor::SrcAlpha:
            return DkBlendFactor_SrcAlpha;
        case stratus::BlendFactor::InvSrcAlpha:
            return DkBlendFactor_InvSrcAlpha;
        case stratus::BlendFactor::DstColor:
            return DkBlendFactor_DstColor;
        case stratus::BlendFactor::InvDstColor:
            return DkBlendFactor_InvDstColor;
        case stratus::BlendFactor::DstAlpha:
            return DkBlendFactor_DstAlpha;
        case stratus::BlendFactor::InvDstAlpha:
            return DkBlendFactor_InvDstAlpha;
    }
    return DkBlendFactor_One;
}

DkBlendOp blendOp(stratus::BlendOp op) {
    switch (op) {
        case stratus::BlendOp::Add:
            return DkBlendOp_Add;
        case stratus::BlendOp::Subtract:
            return DkBlendOp_Sub;
        case stratus::BlendOp::ReverseSubtract:
            return DkBlendOp_RevSub;
        case stratus::BlendOp::Min:
            return DkBlendOp_Min;
        case stratus::BlendOp::Max:
            return DkBlendOp_Max;
    }
    return DkBlendOp_Add;
}

DkPrimitive primitive(stratus::PrimitiveTopology topology) {
    switch (topology) {
        case stratus::PrimitiveTopology::Triangles:
            return DkPrimitive_Triangles;
        case stratus::PrimitiveTopology::TriangleStrip:
            return DkPrimitive_TriangleStrip;
        case stratus::PrimitiveTopology::Lines:
            return DkPrimitive_Lines;
        case stratus::PrimitiveTopology::LineStrip:
            return DkPrimitive_LineStrip;
        case stratus::PrimitiveTopology::Points:
            return DkPrimitive_Points;
    }
    return DkPrimitive_Triangles;
}

DkVtxAttribState attribute(const stratus::VertexAttribute& source) {
    DkVtxAttribState state = {};
    state.bufferId = source.buffer;
    state.offset = source.offset;
    switch (source.format) {
        case stratus::VertexFormat::Float:
            state.size = DkVtxAttribSize_1x32;
            state.type = DkVtxAttribType_Float;
            break;
        case stratus::VertexFormat::Float2:
            state.size = DkVtxAttribSize_2x32;
            state.type = DkVtxAttribType_Float;
            break;
        case stratus::VertexFormat::Float3:
            state.size = DkVtxAttribSize_3x32;
            state.type = DkVtxAttribType_Float;
            break;
        case stratus::VertexFormat::Float4:
            state.size = DkVtxAttribSize_4x32;
            state.type = DkVtxAttribType_Float;
            break;
        case stratus::VertexFormat::UByte4Norm:
            state.size = DkVtxAttribSize_4x8;
            state.type = DkVtxAttribType_Unorm;
            break;
        case stratus::VertexFormat::UInt:
            state.size = DkVtxAttribSize_1x32;
            state.type = DkVtxAttribType_Uint;
            break;
        case stratus::VertexFormat::Byte4Norm:
            state.size = DkVtxAttribSize_4x8;
            state.type = DkVtxAttribType_Snorm;
            break;
    }
    return state;
}

}  // namespace

DkImageFormat imageFormat(stratus::TextureFormat format) {
    using Format = stratus::TextureFormat;
    switch (format) {
        case Format::RGBA8:
            return DkImageFormat_RGBA8_Unorm;
        case Format::DepthStencil:
            return DkImageFormat_ZF32_X24S8;
        case Format::R8:
            return DkImageFormat_R8_Unorm;
        case Format::RG8:
            return DkImageFormat_RG8_Unorm;
        case Format::RGB565:
            return DkImageFormat_RGB565_Unorm;
        case Format::R16F:
            return DkImageFormat_R16_Float;
        case Format::RGBA16F:
            return DkImageFormat_RGBA16_Float;
        case Format::BC1:
            return DkImageFormat_RGBA_BC1;
        case Format::BC3:
            return DkImageFormat_RGBA_BC3;
        case Format::BC7:
            return DkImageFormat_RGBA_BC7_Unorm;
        case Format::ASTC4x4:
            return DkImageFormat_RGBA_ASTC_4x4;
        case Format::RGBA8Srgb:
            return DkImageFormat_RGBA8_Unorm_sRGB;
        case Format::BC1Srgb:
            return DkImageFormat_RGBA_BC1_sRGB;
        case Format::BC2:
            return DkImageFormat_RGBA_BC2;
        case Format::BC2Srgb:
            return DkImageFormat_RGBA_BC2_sRGB;
        case Format::BC3Srgb:
            return DkImageFormat_RGBA_BC3_sRGB;
        case Format::BC7Srgb:
            return DkImageFormat_RGBA_BC7_Unorm_sRGB;
        case Format::ASTC4x4Srgb:
            return DkImageFormat_RGBA_ASTC_4x4_sRGB;
        case Format::R32F:
            return DkImageFormat_R32_Float;
        case Format::RG16F:
            return DkImageFormat_RG16_Float;
        case Format::Depth32F:
            return DkImageFormat_ZF32;
        case Format::R32Uint:
            return DkImageFormat_R32_Uint;
        case Format::RG32F:
            return DkImageFormat_RG32_Float;
        case Format::RGBA32F:
            return DkImageFormat_RGBA32_Float;
        case Format::R16Snorm:
            return DkImageFormat_R16_Snorm;
    }
    return DkImageFormat_RGBA8_Unorm;
}

std::unique_ptr<DekoDevice> DekoDevice::create(const stratus::DeviceDesc& desc) {
    useCustomShaders();
    std::unique_ptr<DekoDevice> device(new DekoDevice());
    if (!device->init(desc))
        return nullptr;
    return device;
}

bool DekoDevice::init(const stratus::DeviceDesc& desc) {
    DkDeviceMaker deviceMaker;
    dkDeviceMakerDefaults(&deviceMaker);
    m_device = dkDeviceCreate(&deviceMaker);
    if (!m_device)
        return false;
    m_memory.init(m_device);

    DkQueueMaker queueMaker;
    dkQueueMakerDefaults(&queueMaker, m_device);
    queueMaker.flags = DkQueueFlags_Graphics;
    m_queue = dkQueueCreate(&queueMaker);
    if (!m_queue)
        return false;

    for (Frame& slot : m_frames) {
        if (!slot.uploads.create(m_device, m_memory) || !slot.commands.create(m_device, m_memory))
            return false;
    }
    m_imageDescriptors = m_memory.allocate(kMaxImages * sizeof(DkImageDescriptor),
                                           DK_IMAGE_DESCRIPTOR_ALIGNMENT, kBufferFlags);
    m_samplerDescriptors = m_memory.allocate(kMaxSamplers * sizeof(DkSamplerDescriptor),
                                             DK_IMAGE_DESCRIPTOR_ALIGNMENT, kBufferFlags);
    m_pushConstants =
        m_memory.allocate(kPushConstantBytes, DK_UNIFORM_BUF_ALIGNMENT, kBufferFlags);
    if (!m_imageDescriptors || !m_samplerDescriptors || !m_pushConstants)
        return false;

    m_limits.maxTextureSize = kMaxTextureSize;
    m_limits.maxCubeSize = kMaxTextureSize;
    m_limits.maxTextureLayers = kMaxTextureLayers;
    m_limits.maxUniformBytes = DK_UNIFORM_BUF_MAX_SIZE;
    m_limits.maxAnisotropy = 16.0f;
    m_limits.textureSlots = stratus::kMaxTextureSlots;

    m_defaultSampler = createSampler({});
    m_vsync = desc.vsync;
    m_window = static_cast<NWindow*>(desc.window.window);
    m_list.beginFrame();
    return !m_window || createSwapchain(desc.width, desc.height);
}

DekoDevice::~DekoDevice() {
    if (m_queue)
        dkQueueWaitIdle(m_queue);
    destroySwapchain();
    for (Frame& slot : m_frames) {
        slot.uploads.destroy();
        slot.commands.destroy();
    }
    if (m_queue)
        dkQueueDestroy(m_queue);
    m_memory.shutdown();
    if (m_device)
        dkDeviceDestroy(m_device);
}

bool DekoDevice::createSwapchain(uint32_t width, uint32_t height) {
    DkImageLayoutMaker maker;
    dkImageLayoutMakerDefaults(&maker, m_device);
    maker.flags = DkImageFlags_UsageRender | DkImageFlags_UsagePresent | DkImageFlags_Usage2DEngine;
    maker.format = DkImageFormat_RGBA8_Unorm;
    maker.dimensions[0] = width;
    maker.dimensions[1] = height;
    DkImageLayout layout;
    dkImageLayoutInitialize(&layout, &maker);
    const uint32_t alignment = dkImageLayoutGetAlignment(&layout);
    const uint32_t size =
        alignUp(static_cast<uint32_t>(dkImageLayoutGetSize(&layout)), alignment);

    std::array<const DkImage*, kSwapchainImages> images = {};
    for (uint32_t i = 0; i < kSwapchainImages; i++) {
        Texture& texture = m_backbuffers[i];
        texture.memory = m_memory.allocate(size, alignment, kImageFlags);
        if (!texture.memory)
            return false;
        dkImageInitialize(&texture.image, &layout, texture.memory.block, texture.memory.offset);
        texture.desc.width = width;
        texture.desc.height = height;
        images[i] = &texture.image;
    }
    DkSwapchainMaker swapchain;
    dkSwapchainMakerDefaults(&swapchain, m_device, m_window, images.data(), kSwapchainImages);
    m_swapchain = dkSwapchainCreate(&swapchain);
    if (!m_swapchain)
        return false;
    m_width = width;
    m_height = height;
    dkSwapchainSetSwapInterval(m_swapchain, m_vsync ? 1 : 0);
    return true;
}

void DekoDevice::destroySwapchain() {
    if (m_swapchain)
        dkSwapchainDestroy(m_swapchain);
    m_swapchain = nullptr;
    for (Texture& texture : m_backbuffers)
        m_memory.free(texture.memory);
}

void DekoDevice::resize(uint32_t width, uint32_t height) {
    const std::lock_guard lock(m_mutex);
    if (!m_window || (width == m_width && height == m_height) || !width || !height)
        return;
    dkQueueWaitIdle(m_queue);
    destroySwapchain();
    createSwapchain(width, height);
}

void DekoDevice::setVsync(bool vsync) {
    m_vsync = vsync;
    if (m_swapchain)
        dkSwapchainSetSwapInterval(m_swapchain, vsync ? 1 : 0);
}

stratus::BufferHandle DekoDevice::createBuffer(const stratus::BufferDesc& desc) {
    if (desc.data.empty())
        return {};
    const std::lock_guard lock(m_mutex);
    Buffer buffer;
    buffer.size = static_cast<uint32_t>(desc.data.size());
    buffer.memory = m_memory.allocate(alignUp(buffer.size, DK_UNIFORM_BUF_ALIGNMENT),
                                      DK_UNIFORM_BUF_ALIGNMENT, kBufferFlags);
    if (!buffer.memory)
        return {};
    std::memcpy(buffer.memory.cpu(), desc.data.data(), desc.data.size());
    m_bufferBytes += buffer.size;
    return {m_buffers.add(buffer)};
}

bool DekoDevice::updateBuffer(stratus::BufferHandle handle, uint32_t offset,
                              std::span<const std::byte> data) {
    const std::lock_guard lock(m_mutex);
    Buffer* buffer = m_buffers.find(handle.id);
    if (!buffer || offset + data.size() > buffer->size)
        return false;
    std::memcpy(buffer->memory.cpu() + offset, data.data(), data.size());
    return true;
}

void DekoDevice::destroy(stratus::BufferHandle handle) {
    const std::lock_guard lock(m_mutex);
    Buffer* buffer = m_buffers.find(handle.id);
    if (!buffer || buffer->transient)
        return;
    m_bufferBytes -= buffer->size;
    frame().releasedMemory.push_back(buffer->memory);
    m_buffers.erase(handle.id);
}

stratus::BufferSlice DekoDevice::transient(uint32_t size, uint32_t alignment) {
    Frame& slot = frame();
    while (true) {
        if (slot.transientIndex < slot.transientBuffers.size()) {
            const uint32_t id = slot.transientBuffers[slot.transientIndex];
            const Buffer* buffer = m_buffers.find(id);
            const uint32_t offset = alignUp(slot.transientUsed, alignment);
            if (offset + size <= buffer->size) {
                slot.transientUsed = offset + size;
                return {{id}, offset};
            }
            slot.transientIndex++;
            slot.transientUsed = 0;
            continue;
        }
        Buffer buffer;
        buffer.transient = true;
        buffer.size = std::max(kTransientBytes, alignUp(size, DK_MEMBLOCK_ALIGNMENT));
        buffer.memory = m_memory.allocate(buffer.size, DK_MEMBLOCK_ALIGNMENT, kBufferFlags);
        if (!buffer.memory)
            return {};
        slot.transientBuffers.push_back(m_buffers.add(buffer));
    }
}

stratus::TextureHandle DekoDevice::createTexture(const stratus::TextureDesc& desc) {
    if (!desc.width || !desc.height || desc.samples > 1 || desc.storage)
        return {};
    const std::lock_guard lock(m_mutex);
    Texture texture;
    texture.desc = desc;
    texture.desc.data = {};
    texture.desc.name = nullptr;
    texture.mipLevels = desc.mipLevels == stratus::kFullMipChain
                            ? stratus::fullMipCount(desc.width, desc.height)
                            : desc.mipLevels;

    DkImageLayoutMaker maker;
    dkImageLayoutMakerDefaults(&maker, m_device);
    maker.format = imageFormat(desc.format);
    maker.dimensions[0] = desc.width;
    maker.dimensions[1] = desc.height;
    maker.mipLevels = texture.mipLevels;
    if (desc.type == stratus::TextureType::Texture2DArray) {
        maker.type = DkImageType_2DArray;
        maker.dimensions[2] = desc.layers;
    } else if (desc.type == stratus::TextureType::Cube) {
        maker.type = DkImageType_Cubemap;
        texture.desc.layers = kCubeFaces;
    }
    if (desc.renderTarget)
        maker.flags = DkImageFlags_UsageRender;
    if (!isCompressed(desc.format) && !isDepth(desc.format))
        maker.flags |= DkImageFlags_Usage2DEngine;

    DkImageLayout layout;
    dkImageLayoutInitialize(&layout, &maker);
    const uint32_t alignment = dkImageLayoutGetAlignment(&layout);
    texture.memory = m_memory.allocate(
        alignUp(static_cast<uint32_t>(dkImageLayoutGetSize(&layout)), alignment), alignment,
        kImageFlags);
    if (!texture.memory)
        return {};
    if (!m_imageSlots.take(&texture.imageId)) {
        stratus::logging::error("deko3d", "out of image descriptors");
        m_memory.free(texture.memory);
        return {};
    }
    dkImageInitialize(&texture.image, &layout, texture.memory.block, texture.memory.offset);

    DkImageView view;
    dkImageViewDefaults(&view, &texture.image);
    view.swizzle[0] = imageSwizzle(desc.swizzle.r, DkImageSwizzle_Red);
    view.swizzle[1] = imageSwizzle(desc.swizzle.g, DkImageSwizzle_Green);
    view.swizzle[2] = imageSwizzle(desc.swizzle.b, DkImageSwizzle_Blue);
    view.swizzle[3] = imageSwizzle(desc.swizzle.a, DkImageSwizzle_Alpha);
    auto* descriptors = reinterpret_cast<DkImageDescriptor*>(m_imageDescriptors.cpu());
    dkImageDescriptorInitialize(&descriptors[texture.imageId], &view, false, false);
    m_descriptorsDirty = true;

    if (!desc.data.empty()) {
        const DkCmdBuf commands = frame().uploads.buffer;
        const uint32_t levels = desc.generateMipmaps ? 1 : texture.mipLevels;
        size_t offset = 0;
        for (uint32_t level = 0; level < levels; level++) {
            const uint32_t width = std::max(desc.width >> level, 1u);
            const uint32_t height = std::max(desc.height >> level, 1u);
            const size_t bytes = stratus::textureBytes(desc.format, width, height);
            for (uint32_t layer = 0; layer < texture.desc.layers; layer++) {
                if (offset + bytes > desc.data.size())
                    break;
                upload(commands, texture, {0, 0, width, height, layer, level},
                       desc.data.subspan(offset, bytes));
                offset += bytes;
            }
        }
        if (desc.generateMipmaps)
            mipmaps(commands, texture);
    }
    m_textureBytes +=
        stratus::textureBytes(desc.format, desc.width, desc.height) * texture.desc.layers;
    return {m_textures.add(texture)};
}

bool DekoDevice::upload(DkCmdBuf commands, Texture& texture, const stratus::TextureRegion& region,
                        std::span<const std::byte> data) {
    if (data.empty() || isDepth(texture.desc.format))
        return false;
    const stratus::BufferSlice slice =
        transient(static_cast<uint32_t>(data.size()), DK_UNIFORM_BUF_ALIGNMENT);
    if (!slice)
        return false;
    const Buffer* staging = m_buffers.find(slice.buffer.id);
    std::memcpy(staging->memory.cpu() + slice.offset, data.data(), data.size());

    DkImageView view;
    dkImageViewDefaults(&view, &texture.image);
    view.mipLevelOffset = region.mipLevel;
    view.mipLevelCount = 1;
    const DkCopyBuf source = {staging->memory.gpu() + slice.offset, 0, 0};
    const DkImageRect target = {region.x, region.y, region.layer, region.width, region.height, 1};
    dkCmdBufCopyBufferToImage(commands, &source, &view, &target, 0);
    return true;
}

void DekoDevice::mipmaps(DkCmdBuf commands, Texture& texture) {
    if (isCompressed(texture.desc.format) || isDepth(texture.desc.format))
        return;
    for (uint32_t level = 1; level < texture.mipLevels; level++) {
        dkCmdBufBarrier(commands, DkBarrier_Full, DkInvalidateFlags_Image);
        for (uint32_t layer = 0; layer < texture.desc.layers; layer++) {
            DkImageView source;
            dkImageViewDefaults(&source, &texture.image);
            source.mipLevelOffset = level - 1;
            source.mipLevelCount = 1;
            DkImageView target = source;
            target.mipLevelOffset = level;
            const DkImageRect from = {0, 0, layer,
                                      std::max(texture.desc.width >> (level - 1), 1u),
                                      std::max(texture.desc.height >> (level - 1), 1u), 1};
            const DkImageRect to = {0, 0, layer, std::max(texture.desc.width >> level, 1u),
                                    std::max(texture.desc.height >> level, 1u), 1};
            dkCmdBufBlitImage(commands, &source, &from, &target, &to, DkBlitFlag_FilterLinear, 0);
        }
    }
    dkCmdBufBarrier(commands, DkBarrier_Full, DkInvalidateFlags_Image);
}

void DekoDevice::destroy(stratus::TextureHandle handle) {
    const std::lock_guard lock(m_mutex);
    Texture* texture = m_textures.find(handle.id);
    if (!texture)
        return;
    m_textureBytes -= stratus::textureBytes(texture->desc.format, texture->desc.width,
                                            texture->desc.height) *
                      texture->desc.layers;
    frame().releasedMemory.push_back(texture->memory);
    frame().releasedImages.push_back(texture->imageId);
    m_textures.erase(handle.id);
}

stratus::SamplerHandle DekoDevice::createSampler(const stratus::SamplerDesc& desc) {
    const std::lock_guard lock(m_mutex);
    Sampler sampler;
    if (!m_samplerSlots.take(&sampler.samplerId)) {
        stratus::logging::error("deko3d", "out of sampler descriptors");
        return {};
    }
    DkSampler source;
    dkSamplerDefaults(&source);
    source.minFilter =
        desc.minFilter == stratus::Filter::Linear ? DkFilter_Linear : DkFilter_Nearest;
    source.magFilter =
        desc.magFilter == stratus::Filter::Linear ? DkFilter_Linear : DkFilter_Nearest;
    source.mipFilter =
        desc.mipFilter == stratus::Filter::Linear ? DkMipFilter_Linear : DkMipFilter_Nearest;
    source.wrapMode[0] = wrapMode(desc.addressU);
    source.wrapMode[1] = wrapMode(desc.addressV);
    source.wrapMode[2] = DkWrapMode_ClampToEdge;
    source.maxAnisotropy = std::max(desc.maxAnisotropy, 1.0f);
    source.lodBias = desc.lodBias;
    source.lodClampMin = desc.minLod;
    source.lodClampMax = desc.maxLod;
    auto* descriptors = reinterpret_cast<DkSamplerDescriptor*>(m_samplerDescriptors.cpu());
    dkSamplerDescriptorInitialize(&descriptors[sampler.samplerId], &source);
    m_descriptorsDirty = true;
    return {m_samplers.add(sampler)};
}

void DekoDevice::destroy(stratus::SamplerHandle handle) {
    const std::lock_guard lock(m_mutex);
    Sampler* sampler = m_samplers.find(handle.id);
    if (!sampler)
        return;
    frame().releasedSamplers.push_back(sampler->samplerId);
    m_samplers.erase(handle.id);
}

stratus::PipelineHandle DekoDevice::createPipeline(const stratus::PipelineDesc& desc) {
    const std::lock_guard lock(m_mutex);
    const Shader* vertex = m_shaders.find(desc.vertex.id);
    const Shader* fragment = m_shaders.find(desc.fragment.id);
    if (!vertex || !fragment || desc.attributes.size() > stratus::kMaxVertexAttributes ||
        desc.vertexBuffers.size() > stratus::kMaxVertexBuffers || desc.samples > 1)
        return {};

    Pipeline pipeline;
    pipeline.vertex = *vertex;
    pipeline.fragment = *fragment;
    pipeline.topology = primitive(desc.topology);

    dkRasterizerStateDefaults(&pipeline.rasterizer);
    pipeline.rasterizer.cullMode = desc.cull == stratus::CullMode::Front  ? DkFace_Front
                                   : desc.cull == stratus::CullMode::Back ? DkFace_Back
                                                                          : DkFace_None;
    pipeline.rasterizer.frontFace = DkFrontFace_CCW;
    pipeline.rasterizer.depthClampEnable = !desc.depthClip;
    if (desc.fill == stratus::FillMode::Wireframe) {
        pipeline.rasterizer.polygonModeFront = DkPolygonMode_Line;
        pipeline.rasterizer.polygonModeBack = DkPolygonMode_Line;
    }
    pipeline.depthBias = desc.depth.bias;
    pipeline.slopeBias = desc.depth.slopeBias;
    if (desc.depth.bias != 0.0f || desc.depth.slopeBias != 0.0f)
        pipeline.rasterizer.depthBiasEnableMask = 7;

    dkDepthStencilStateDefaults(&pipeline.depthStencil);
    pipeline.depthStencil.depthTestEnable = desc.depthStencil && desc.depth.test;
    pipeline.depthStencil.depthWriteEnable = desc.depthStencil && desc.depth.write;
    pipeline.depthStencil.depthCompareOp = compareOp(desc.depth.compare);
    pipeline.depthStencil.stencilTestEnable = desc.depthStencil && desc.stencil.enabled;
    pipeline.stencil = desc.stencil;
    pipeline.depthStencil.stencilFrontFailOp = stencilOp(desc.stencil.fail);
    pipeline.depthStencil.stencilFrontPassOp = stencilOp(desc.stencil.pass);
    pipeline.depthStencil.stencilFrontDepthFailOp = stencilOp(desc.stencil.depthFail);
    pipeline.depthStencil.stencilFrontCompareOp = compareOp(desc.stencil.compare);
    pipeline.depthStencil.stencilBackFailOp = stencilOp(desc.stencil.fail);
    pipeline.depthStencil.stencilBackPassOp = stencilOp(desc.stencil.pass);
    pipeline.depthStencil.stencilBackDepthFailOp = stencilOp(desc.stencil.depthFail);
    pipeline.depthStencil.stencilBackCompareOp = compareOp(desc.stencil.compare);

    dkColorStateDefaults(&pipeline.color);
    dkColorWriteStateDefaults(&pipeline.colorWrite);
    pipeline.colorTargets = 1 + static_cast<uint32_t>(desc.extraTargets.size());
    uint32_t blendMask = 0;
    for (uint32_t i = 0; i < pipeline.colorTargets; i++) {
        const stratus::BlendState& blend = i ? desc.extraTargets[i - 1].blend : desc.blend;
        const uint8_t mask = i ? desc.extraTargets[i - 1].writeMask : desc.colorWriteMask;
        dkColorWriteStateSetMask(&pipeline.colorWrite, i, mask);
        if (blend.enabled)
            blendMask |= 1u << i;
        dkBlendStateDefaults(&pipeline.blend[i]);
        pipeline.blend[i].colorBlendOp = blendOp(blend.colorOp);
        pipeline.blend[i].srcColorBlendFactor = blendFactor(blend.srcColor);
        pipeline.blend[i].dstColorBlendFactor = blendFactor(blend.dstColor);
        pipeline.blend[i].alphaBlendOp = blendOp(blend.alphaOp);
        pipeline.blend[i].srcAlphaBlendFactor = blendFactor(blend.srcAlpha);
        pipeline.blend[i].dstAlphaBlendFactor = blendFactor(blend.dstAlpha);
    }
    pipeline.color.blendEnableMask = blendMask;

    pipeline.attributeCount = static_cast<uint32_t>(desc.attributes.size());
    for (const stratus::VertexAttribute& source : desc.attributes) {
        if (source.location >= stratus::kMaxVertexAttributes)
            return {};
        pipeline.attributeCount = std::max(pipeline.attributeCount, source.location + 1);
    }
    for (uint32_t i = 0; i < pipeline.attributeCount; i++) {
        pipeline.attributes[i] = {};
        pipeline.attributes[i].isFixed = 1;
        pipeline.attributes[i].size = DkVtxAttribSize_1x32;
        pipeline.attributes[i].type = DkVtxAttribType_Float;
    }
    for (const stratus::VertexAttribute& source : desc.attributes)
        pipeline.attributes[source.location] = attribute(source);
    pipeline.bufferCount = static_cast<uint32_t>(desc.vertexBuffers.size());
    for (uint32_t i = 0; i < pipeline.bufferCount; i++)
        pipeline.buffers[i] = {desc.vertexBuffers[i].stride,
                               desc.vertexBuffers[i].perInstance ? 1u : 0u};
    return {m_pipelines.add(pipeline)};
}

void DekoDevice::destroy(stratus::PipelineHandle pipeline) {
    const std::lock_guard lock(m_mutex);
    m_pipelines.erase(pipeline.id);
}

bool DekoDevice::supportsFormat(stratus::TextureFormat) const {
    return true;
}

stratus::MemoryStats DekoDevice::memoryStats() {
    const std::lock_guard lock(m_mutex);
    return {m_bufferBytes, m_textureBytes, 0, 0};
}

const Texture* DekoDevice::windowImage() {
    if (!m_swapchain)
        return nullptr;
    if (m_backbuffer < 0)
        m_backbuffer = dkQueueAcquireImage(m_queue, m_swapchain);
    return m_backbuffer < 0 ? nullptr : &m_backbuffers[m_backbuffer];
}

void DekoDevice::submitUploads() {
    Frame& slot = frame();
    dkCmdBufBarrier(slot.uploads.buffer, DkBarrier_Full, DkInvalidateFlags_Image);
    dkQueueSubmitCommands(m_queue, dkCmdBufFinishList(slot.uploads.buffer));
}

void DekoDevice::submit(bool present) {
    submitUploads();
    Frame& slot = frame();
    dkCmdBufSignalFence(slot.commands.buffer, &slot.fence, true);
    dkQueueSubmitCommands(m_queue, dkCmdBufFinishList(slot.commands.buffer));
    if (present && m_backbuffer >= 0) {
        dkQueuePresentImage(m_queue, m_swapchain, m_backbuffer);
        m_backbuffer = -1;
    }
    dkQueueFlush(m_queue);
    slot.submitted = true;
    slot.serial = m_serial++;
}

void DekoDevice::recycle(Frame& slot) {
    if (slot.submitted) {
        dkFenceWait(&slot.fence, -1);
        slot.submitted = false;
        m_completedSerial = std::max(m_completedSerial, slot.serial);
    }
    for (Memory& memory : slot.releasedMemory)
        m_memory.free(memory);
    for (const uint32_t image : slot.releasedImages)
        m_imageSlots.give(image);
    for (const uint32_t sampler : slot.releasedSamplers)
        m_samplerSlots.give(sampler);
    slot.releasedMemory.clear();
    slot.releasedImages.clear();
    slot.releasedSamplers.clear();
    slot.transientIndex = 0;
    slot.transientUsed = 0;
    slot.uploads.reset();
    slot.commands.reset();
}

stratus::CommandList* DekoDevice::beginFrame() {
    const std::lock_guard lock(m_mutex);
    if (m_recording)
        return nullptr;
    m_recording = true;
    m_list.beginFrame();
    return &m_list;
}

bool DekoDevice::record(uint32_t parts,
                        const std::function<void(stratus::CommandList&, uint32_t)>& draw) {
    if (!m_recording)
        return false;
    for (uint32_t part = 0; part < parts; part++)
        draw(m_list, part);
    return true;
}

bool DekoDevice::endFrame() {
    const std::lock_guard lock(m_mutex);
    if (!m_recording)
        return false;
    m_recording = false;
    submit(true);
    m_frameIndex = (m_frameIndex + 1) % kFramesInFlight;
    recycle(frame());
    return !dkQueueIsInErrorState(m_queue);
}

bool DekoDevice::isLost() const {
    return dkQueueIsInErrorState(m_queue);
}

void DekoDevice::waitIdle() {
    const std::lock_guard lock(m_mutex);
    if (!m_recording) {
        submit(false);
        dkQueueWaitIdle(m_queue);
        for (Frame& slot : m_frames) {
            if (&slot != &frame() && slot.submitted) {
                dkFenceWait(&slot.fence, -1);
                slot.submitted = false;
                m_completedSerial = std::max(m_completedSerial, slot.serial);
            }
        }
        recycle(frame());
    } else {
        dkQueueWaitIdle(m_queue);
    }
}

bool DekoDevice::readTexture(stratus::TextureHandle texture, std::span<std::byte> pixels) {
    const std::lock_guard lock(m_mutex);
    if (m_recording)
        return false;
    m_list.beginFrame();
    const stratus::ReadbackHandle handle = m_list.readback(texture, {});
    if (!handle)
        return false;
    waitIdle();
    return collectReadback(handle, pixels) == stratus::ReadbackStatus::Ready;
}

stratus::ReadbackStatus DekoDevice::collectReadback(stratus::ReadbackHandle handle,
                                                    std::span<std::byte> pixels) {
    const std::lock_guard lock(m_mutex);
    Readback* readback = m_readbacks.find(handle.id);
    if (!readback)
        return stratus::ReadbackStatus::Failed;
    if (readback->serial > m_completedSerial)
        return stratus::ReadbackStatus::Pending;

    const std::byte* source = readback->memory.cpu();
    size_t written = 0;
    for (const Readback::Area& area : readback->areas) {
        const size_t bytes = size_t{area.pixels} * readback->targetStride;
        if (written + bytes > pixels.size())
            return stratus::ReadbackStatus::Failed;
        for (uint32_t i = 0; i < area.pixels; i++)
            std::memcpy(pixels.data() + written + size_t{i} * readback->targetStride,
                        source + area.offset + size_t{i} * readback->sourceStride,
                        readback->targetStride);
        written += bytes;
    }
    destroy(handle);
    return stratus::ReadbackStatus::Ready;
}

void DekoDevice::destroy(stratus::ReadbackHandle handle) {
    const std::lock_guard lock(m_mutex);
    Readback* readback = m_readbacks.find(handle.id);
    if (!readback)
        return;
    frame().releasedMemory.push_back(readback->memory);
    m_readbacks.erase(handle.id);
}

}  // namespace rainfall::stratusgpu::deko
