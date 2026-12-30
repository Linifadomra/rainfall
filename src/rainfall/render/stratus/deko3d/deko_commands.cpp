#include "deko_device.h"

#include <stratus/log.h>

#include <algorithm>
#include <cstring>

namespace rainfall::stratusgpu::deko {
namespace {

constexpr uint32_t kReadbackFlags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached;
constexpr uint32_t kDepthStencilStride = 8;
constexpr uint32_t kStencilMask = 0xFF;

DkImageRect wholeRect(const Texture& texture, const stratus::Rect& area) {
    if (!area.width || !area.height)
        return {0, 0, 0, texture.desc.width, texture.desc.height, 1};
    return {static_cast<uint32_t>(area.x), static_cast<uint32_t>(area.y), 0, area.width,
            area.height, 1};
}

bool isDepth(stratus::TextureFormat format) {
    return format == stratus::TextureFormat::DepthStencil ||
           format == stratus::TextureFormat::Depth32F;
}

}  // namespace

DkCmdBuf DekoCommandList::commands() const {
    return m_device.frame().commands.buffer;
}

void DekoCommandList::beginFrame() {
    m_pipeline = nullptr;
    m_textures = {};
    m_samplers = {};
    m_texturesDirty = true;
    m_stencilReference = 0;

    const DkCmdBuf buffer = commands();
    dkCmdBufBarrier(buffer, DkBarrier_Full,
                    DkInvalidateFlags_Image | DkInvalidateFlags_Descriptors |
                        DkInvalidateFlags_Shader);
    dkCmdBufBindImageDescriptorSet(buffer, m_device.m_imageDescriptors.gpu(), kMaxImages);
    dkCmdBufBindSamplerDescriptorSet(buffer, m_device.m_samplerDescriptors.gpu(), kMaxSamplers);
    for (const DkStage stage : {DkStage_Vertex, DkStage_Fragment})
        dkCmdBufBindUniformBuffer(buffer, stage, kPushConstantSlot,
                                  m_device.m_pushConstants.gpu(), kPushConstantBytes);
}

void DekoCommandList::beginRenderPass(const stratus::RenderPassDesc& desc) {
    const std::lock_guard lock(m_device.m_mutex);
    const Texture* target = desc.target ? m_device.m_textures.find(desc.target.id)
                                        : m_device.windowImage();
    if (!target)
        return;

    std::array<DkImageView, stratus::kMaxColorTargets> views;
    std::array<const DkImageView*, stratus::kMaxColorTargets> pointers = {};
    uint32_t count = 0;
    const auto add = [&](const Texture& texture) {
        dkImageViewDefaults(&views[count], &texture.image);
        pointers[count] = &views[count];
        count++;
    };
    add(*target);
    for (const stratus::TextureHandle extra : desc.extraTargets) {
        const Texture* texture = m_device.m_textures.find(extra.id);
        if (texture && count < stratus::kMaxColorTargets)
            add(*texture);
    }
    DkImageView depthView;
    const Texture* depth =
        desc.depthStencil ? m_device.m_textures.find(desc.depthStencil.id) : nullptr;
    if (depth)
        dkImageViewDefaults(&depthView, &depth->image);

    const DkCmdBuf buffer = commands();
    dkCmdBufBarrier(buffer, DkBarrier_Full, DkInvalidateFlags_Image);
    dkCmdBufBindRenderTargets(buffer, pointers.data(), count, depth ? &depthView : nullptr);
    m_pipeline = nullptr;
    m_stencilReference = 0;
    setViewport({0.0f, 0.0f, static_cast<float>(target->desc.width),
                 static_cast<float>(target->desc.height), 0.0f, 1.0f});
    setScissor({0, 0, target->desc.width, target->desc.height});

    if (desc.clear) {
        for (uint32_t i = 0; i < count; i++)
            dkCmdBufClearColorFloat(buffer, i, DkColorMask_RGBA, desc.clearColor.r,
                                    desc.clearColor.g, desc.clearColor.b, desc.clearColor.a);
    }
    if (depth && desc.clearDepthStencil)
        dkCmdBufClearDepthStencil(buffer, true, desc.clearDepth, kStencilMask, desc.clearStencil);
}

void DekoCommandList::endRenderPass() {
    m_pipeline = nullptr;
}

void DekoCommandList::setPipeline(stratus::PipelineHandle handle) {
    const std::lock_guard lock(m_device.m_mutex);
    m_pipeline = m_device.m_pipelines.find(handle.id);
    if (!m_pipeline)
        return;
    const DkCmdBuf buffer = commands();
    const DkShader* shaders[] = {&m_pipeline->vertex.shader, &m_pipeline->fragment.shader};
    dkCmdBufBindShaders(buffer, DkStageFlag_GraphicsMask, shaders, 2);
    dkCmdBufBindRasterizerState(buffer, &m_pipeline->rasterizer);
    dkCmdBufBindColorState(buffer, &m_pipeline->color);
    dkCmdBufBindColorWriteState(buffer, &m_pipeline->colorWrite);
    dkCmdBufBindBlendStates(buffer, 0, m_pipeline->blend.data(), m_pipeline->colorTargets);
    dkCmdBufBindDepthStencilState(buffer, &m_pipeline->depthStencil);
    dkCmdBufBindVtxAttribState(buffer, m_pipeline->attributes.data(), m_pipeline->attributeCount);
    dkCmdBufBindVtxBufferState(buffer, m_pipeline->buffers.data(), m_pipeline->bufferCount);
    dkCmdBufSetDepthBias(buffer, m_pipeline->depthBias, 0.0f, m_pipeline->slopeBias);
    applyStencil();
    m_texturesDirty = true;
}

void DekoCommandList::applyStencil() {
    if (m_pipeline && m_pipeline->stencil.enabled)
        dkCmdBufSetStencil(commands(), DkFace_FrontAndBack, m_pipeline->stencil.writeMask,
                           m_stencilReference, m_pipeline->stencil.readMask);
}

void DekoCommandList::setStencilReference(uint8_t reference) {
    m_stencilReference = reference;
    applyStencil();
}

void DekoCommandList::setTexture(uint32_t slot, stratus::TextureHandle texture) {
    if (slot >= m_textures.size())
        return;
    m_textures[slot] = texture;
    m_texturesDirty = true;
}

void DekoCommandList::setSampler(uint32_t slot, stratus::SamplerHandle sampler) {
    if (slot >= m_samplers.size())
        return;
    m_samplers[slot] = sampler;
    m_texturesDirty = true;
}

void DekoCommandList::bindTextures() {
    const DkCmdBuf buffer = commands();
    if (m_device.m_descriptorsDirty) {
        dkCmdBufBarrier(buffer, DkBarrier_None, DkInvalidateFlags_Descriptors);
        m_device.m_descriptorsDirty = false;
    }
    if (!m_texturesDirty)
        return;
    m_texturesDirty = false;
    const auto bind = [&](const Shader& shader, DkStage stage) {
        for (uint32_t slot = 0; slot < stratus::kMaxTextureSlots; slot++) {
            if (!(shader.textures & 1u << slot))
                continue;
            const Texture* texture = m_device.m_textures.find(m_textures[slot].id);
            if (!texture)
                continue;
            const Sampler* sampler =
                m_device.m_samplers.find(m_samplers[shader.samplerOfTexture[slot]].id);
            if (!sampler)
                sampler = m_device.m_samplers.find(m_device.m_defaultSampler.id);
            dkCmdBufBindTexture(buffer, stage, slot,
                                dkMakeTextureHandle(texture->imageId, sampler->samplerId));
        }
    };
    bind(m_pipeline->vertex, DkStage_Vertex);
    bind(m_pipeline->fragment, DkStage_Fragment);
}

void DekoCommandList::setBuffer(uint32_t slot, stratus::BufferHandle handle, uint32_t offset) {
    const std::lock_guard lock(m_device.m_mutex);
    const Buffer* buffer = m_device.m_buffers.find(handle.id);
    if (!buffer || offset >= buffer->size)
        return;
    for (const DkStage stage : {DkStage_Vertex, DkStage_Fragment})
        dkCmdBufBindStorageBuffer(commands(), stage, slot, buffer->memory.gpu() + offset,
                                  buffer->size - offset);
}

void DekoCommandList::setUniformBuffer(uint32_t slot, stratus::BufferHandle handle,
                                       uint32_t offset) {
    const std::lock_guard lock(m_device.m_mutex);
    const Buffer* buffer = m_device.m_buffers.find(handle.id);
    if (!buffer || offset >= buffer->size || slot >= stratus::kMaxUniformSlots)
        return;
    const uint32_t size =
        std::min(alignUp(buffer->size - offset, DK_UNIFORM_BUF_ALIGNMENT),
                 static_cast<uint32_t>(DK_UNIFORM_BUF_MAX_SIZE));
    for (const DkStage stage : {DkStage_Vertex, DkStage_Fragment})
        dkCmdBufBindUniformBuffer(commands(), stage, slot, buffer->memory.gpu() + offset, size);
}

stratus::BufferSlice DekoCommandList::writeTransient(std::span<const std::byte> data,
                                                     stratus::BufferUsage) {
    if (data.empty())
        return {};
    const std::lock_guard lock(m_device.m_mutex);
    const stratus::BufferSlice slice = m_device.transient(
        static_cast<uint32_t>(data.size()), stratus::kUniformOffsetAlignment);
    if (slice) {
        const Buffer* buffer = m_device.m_buffers.find(slice.buffer.id);
        std::memcpy(buffer->memory.cpu() + slice.offset, data.data(), data.size());
    }
    return slice;
}

void DekoCommandList::setVertexBuffer(uint32_t slot, stratus::BufferHandle handle,
                                      uint32_t offset) {
    const std::lock_guard lock(m_device.m_mutex);
    const Buffer* buffer = m_device.m_buffers.find(handle.id);
    if (!buffer || offset >= buffer->size)
        return;
    dkCmdBufBindVtxBuffer(commands(), slot, buffer->memory.gpu() + offset, buffer->size - offset);
}

void DekoCommandList::setIndexBuffer(stratus::BufferHandle handle, stratus::IndexType type,
                                     uint32_t offset) {
    const std::lock_guard lock(m_device.m_mutex);
    const Buffer* buffer = m_device.m_buffers.find(handle.id);
    if (!buffer || offset >= buffer->size)
        return;
    dkCmdBufBindIdxBuffer(commands(),
                          type == stratus::IndexType::Uint16 ? DkIdxFormat_Uint16
                                                             : DkIdxFormat_Uint32,
                          buffer->memory.gpu() + offset);
}

void DekoCommandList::setConstants(std::span<const std::byte> data) {
    if (data.empty() || data.size() > stratus::kMaxConstantBytes)
        return;
    dkCmdBufPushConstants(commands(), m_device.m_pushConstants.gpu(), kPushConstantBytes, 0,
                          static_cast<uint32_t>(data.size()), data.data());
}

bool DekoCommandList::updateTexture(stratus::TextureHandle handle,
                                    const stratus::TextureRegion& region,
                                    std::span<const std::byte> data) {
    const std::lock_guard lock(m_device.m_mutex);
    Texture* texture = m_device.m_textures.find(handle.id);
    if (!texture)
        return false;
    const DkCmdBuf buffer = commands();
    dkCmdBufBarrier(buffer, DkBarrier_Full, 0);
    const bool copied = m_device.upload(buffer, *texture, region, data);
    dkCmdBufBarrier(buffer, DkBarrier_Full, DkInvalidateFlags_Image);
    return copied;
}

bool DekoCommandList::generateMipmaps(stratus::TextureHandle handle) {
    const std::lock_guard lock(m_device.m_mutex);
    Texture* texture = m_device.m_textures.find(handle.id);
    if (!texture)
        return false;
    m_device.mipmaps(commands(), *texture);
    return true;
}

bool DekoCommandList::blit(const stratus::BlitDesc& desc) {
    const std::lock_guard lock(m_device.m_mutex);
    const Texture* source = m_device.m_textures.find(desc.source.id);
    const Texture* target =
        desc.target ? m_device.m_textures.find(desc.target.id) : m_device.windowImage();
    if (!source || !target)
        return false;
    DkImageView from;
    DkImageView to;
    dkImageViewDefaults(&from, &source->image);
    dkImageViewDefaults(&to, &target->image);
    const DkImageRect fromRect = wholeRect(*source, desc.sourceArea);
    const DkImageRect toRect = wholeRect(*target, desc.targetArea);

    const DkCmdBuf buffer = commands();
    dkCmdBufBarrier(buffer, DkBarrier_Full, DkInvalidateFlags_Image);
    if (isDepth(source->desc.format)) {
        dkCmdBufCopyImage(buffer, &from, &fromRect, &to, &toRect, 0);
    } else {
        uint32_t flags = desc.filter == stratus::Filter::Linear ? DkBlitFlag_FilterLinear
                                                                : DkBlitFlag_FilterNearest;
        if (desc.flipX)
            flags |= DkBlitFlag_FlipX;
        if (desc.flipY)
            flags |= DkBlitFlag_FlipY;
        dkCmdBufBlitImage(buffer, &from, &fromRect, &to, &toRect, flags, 0);
    }
    dkCmdBufBarrier(buffer, DkBarrier_Full, DkInvalidateFlags_Image);
    return true;
}

stratus::ReadbackHandle DekoCommandList::readback(stratus::TextureHandle handle,
                                                  std::span<const stratus::Rect> areas) {
    const std::lock_guard lock(m_device.m_mutex);
    const Texture* texture = m_device.m_textures.find(handle.id);
    if (!texture)
        return {};
    const stratus::Rect whole = {0, 0, texture->desc.width, texture->desc.height};
    if (areas.empty())
        areas = std::span(&whole, 1);

    Readback readback;
    readback.targetStride =
        static_cast<uint32_t>(stratus::textureBytes(texture->desc.format, 1, 1));
    if (texture->desc.format == stratus::TextureFormat::DepthStencil)
        readback.targetStride = sizeof(float);
    readback.sourceStride = texture->desc.format == stratus::TextureFormat::DepthStencil
                                ? kDepthStencilStride
                                : readback.targetStride;
    uint32_t bytes = 0;
    for (const stratus::Rect& area : areas) {
        readback.areas.push_back({bytes, area.width * area.height});
        bytes += alignUp(area.width * area.height * readback.sourceStride, DK_UNIFORM_BUF_ALIGNMENT);
    }
    readback.memory = m_device.m_memory.allocate(std::max(bytes, 1u), DK_UNIFORM_BUF_ALIGNMENT,
                                                 kReadbackFlags);
    if (!readback.memory)
        return {};

    DkImageView view;
    dkImageViewDefaults(&view, &texture->image);
    const DkCmdBuf buffer = commands();
    dkCmdBufBarrier(buffer, DkBarrier_Full, DkInvalidateFlags_Image);
    for (size_t i = 0; i < areas.size(); i++) {
        const DkImageRect from = wholeRect(*texture, areas[i]);
        const DkCopyBuf to = {readback.memory.gpu() + readback.areas[i].offset, 0, 0};
        dkCmdBufCopyImageToBuffer(buffer, &view, &from, &to, 0);
    }
    dkCmdBufBarrier(buffer, DkBarrier_Full, DkInvalidateFlags_L2Cache);
    readback.serial = m_device.m_serial;
    return {m_device.m_readbacks.add(std::move(readback))};
}

void DekoCommandList::setViewport(const stratus::Viewport& viewport) {
    const DkViewport converted = {viewport.x,      viewport.y,        viewport.width,
                                  viewport.height, viewport.minDepth, viewport.maxDepth};
    dkCmdBufSetViewports(commands(), 0, &converted, 1);
}

void DekoCommandList::setScissor(const stratus::Rect& scissor) {
    const DkScissor converted = {static_cast<uint32_t>(std::max(scissor.x, 0)),
                                 static_cast<uint32_t>(std::max(scissor.y, 0)), scissor.width,
                                 scissor.height};
    dkCmdBufSetScissors(commands(), 0, &converted, 1);
}

void DekoCommandList::draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex,
                           uint32_t firstInstance) {
    if (!m_pipeline)
        return;
    const std::lock_guard lock(m_device.m_mutex);
    bindTextures();
    dkCmdBufDraw(commands(), m_pipeline->topology, vertexCount, instanceCount, firstVertex,
                 firstInstance);
}

void DekoCommandList::drawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex,
                                  int32_t vertexOffset, uint32_t firstInstance) {
    if (!m_pipeline)
        return;
    const std::lock_guard lock(m_device.m_mutex);
    bindTextures();
    dkCmdBufDrawIndexed(commands(), m_pipeline->topology, indexCount, instanceCount, firstIndex,
                        vertexOffset, firstInstance);
}

}  // namespace rainfall::stratusgpu::deko
