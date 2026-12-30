#pragma once

#include <stratus/stratus.h>
#include "rainfall/dev/snapshot.h"

namespace rainfall::stratusgpu {

class ReplayCommands final : public stratus::CommandList {
public:
    explicit ReplayCommands(stratus::CommandList& commands) : m_commands(commands) {}

    dev::CommandCounts counts;

    void beginRenderPass(const stratus::RenderPassDesc& desc) override {
        ++counts[__func__];
        m_commands.beginRenderPass(desc);
    }
    void endRenderPass() override {
        ++counts[__func__];
        m_commands.endRenderPass();
    }
    void pushGroup(const char* name) override {
        ++counts[__func__];
        m_commands.pushGroup(name);
    }
    void popGroup() override {
        ++counts[__func__];
        m_commands.popGroup();
    }
    void setPipeline(stratus::PipelineHandle pipeline) override {
        ++counts[__func__];
        m_commands.setPipeline(pipeline);
    }
    void setTexture(uint32_t slot, stratus::TextureHandle texture) override {
        ++counts[__func__];
        m_commands.setTexture(slot, texture);
    }
    void setSampler(uint32_t slot, stratus::SamplerHandle sampler) override {
        ++counts[__func__];
        m_commands.setSampler(slot, sampler);
    }
    void setBuffer(uint32_t slot, stratus::BufferHandle buffer, uint32_t offset) override {
        ++counts[__func__];
        m_commands.setBuffer(slot, buffer, offset);
    }
    void setStorageTexture(uint32_t slot, stratus::TextureHandle texture, uint32_t mipLevel) override {
        ++counts[__func__];
        m_commands.setStorageTexture(slot, texture, mipLevel);
    }
    void dispatch(uint32_t groupsX, uint32_t groupsY, uint32_t groupsZ) override {
        ++counts[__func__];
        m_commands.dispatch(groupsX, groupsY, groupsZ);
    }
    void setUniformBuffer(uint32_t slot, stratus::BufferHandle buffer, uint32_t offset) override {
        ++counts[__func__];
        m_commands.setUniformBuffer(slot, buffer, offset);
    }
    stratus::BufferSlice writeTransient(std::span<const std::byte> data,
                                        stratus::BufferUsage usage) override {
        ++counts[__func__];
        return m_commands.writeTransient(data, usage);
    }
    void setVertexBuffer(uint32_t slot, stratus::BufferHandle buffer, uint32_t offset) override {
        ++counts[__func__];
        m_commands.setVertexBuffer(slot, buffer, offset);
    }
    void setIndexBuffer(stratus::BufferHandle buffer, stratus::IndexType type, uint32_t offset) override {
        ++counts[__func__];
        m_commands.setIndexBuffer(buffer, type, offset);
    }
    void setConstants(std::span<const std::byte> data) override {
        ++counts[__func__];
        m_commands.setConstants(data);
    }
    void setStencilReference(uint8_t reference) override {
        ++counts[__func__];
        m_commands.setStencilReference(reference);
    }
    bool updateTexture(stratus::TextureHandle texture, const stratus::TextureRegion& region,
                       std::span<const std::byte> data) override {
        ++counts[__func__];
        return m_commands.updateTexture(texture, region, data);
    }
    bool generateMipmaps(stratus::TextureHandle texture) override {
        ++counts[__func__];
        return m_commands.generateMipmaps(texture);
    }
    bool clearTexture(stratus::TextureHandle texture, stratus::Color value) override {
        ++counts[__func__];
        return m_commands.clearTexture(texture, value);
    }
    bool buildAccelerationStructure(stratus::AccelerationStructureHandle structure,
                                    std::span<const float> positions,
                                    uint32_t opaqueTriangles) override {
        ++counts[__func__];
        return m_commands.buildAccelerationStructure(structure, positions, opaqueTriangles);
    }
    void setAccelerationStructure(stratus::AccelerationStructureHandle structure) override {
        ++counts[__func__];
        m_commands.setAccelerationStructure(structure);
    }
    bool blit(const stratus::BlitDesc& desc) override {
        ++counts[__func__];
        return m_commands.blit(desc);
    }
    stratus::ReadbackHandle readback(stratus::TextureHandle texture,
                                     std::span<const stratus::Rect> areas) override {
        ++counts[__func__];
        return m_commands.readback(texture, areas);
    }
    void setViewport(const stratus::Viewport& viewport) override {
        ++counts[__func__];
        m_commands.setViewport(viewport);
    }
    void setScissor(const stratus::Rect& scissor) override {
        ++counts[__func__];
        m_commands.setScissor(scissor);
    }
    void draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex,
              uint32_t firstInstance) override {
        ++counts[__func__];
        m_commands.draw(vertexCount, instanceCount, firstVertex, firstInstance);
    }
    void drawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex,
                     int32_t vertexOffset, uint32_t firstInstance) override {
        ++counts[__func__];
        m_commands.drawIndexed(indexCount, instanceCount, firstIndex, vertexOffset, firstInstance);
    }

private:
    stratus::CommandList& m_commands;
};

}  // namespace rainfall::stratusgpu
