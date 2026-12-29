#pragma once

#include <stratus/stratus.h>

#include <deko3d.h>
#include <switch/display/native_window.h>

#include <array>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace rainfall::stratusgpu::deko {

inline constexpr uint32_t kFramesInFlight = 2;
inline constexpr uint32_t kSwapchainImages = 2;
inline constexpr uint32_t kPushConstantSlot = stratus::kMaxUniformSlots;
inline constexpr uint32_t kPushConstantBytes = DK_UNIFORM_BUF_ALIGNMENT;
inline constexpr uint32_t kMaxImages = 8192;
inline constexpr uint32_t kMaxSamplers = 1024;

inline constexpr uint32_t alignUp(uint32_t value, uint32_t alignment) {
    return (value + alignment - 1) / alignment * alignment;
}

struct Memory {
    DkMemBlock block = nullptr;
    uint32_t offset = 0;
    uint32_t size = 0;
    int heap = -1;

    explicit operator bool() const { return block != nullptr; }
    DkGpuAddr gpu() const { return dkMemBlockGetGpuAddr(block) + offset; }
    std::byte* cpu() const {
        return static_cast<std::byte*>(dkMemBlockGetCpuAddr(block)) + offset;
    }
};

class Allocator {
public:
    void init(DkDevice device) { m_device = device; }
    Memory allocate(uint32_t size, uint32_t alignment, uint32_t flags);
    void free(Memory& memory);
    void shutdown();

private:
    struct Range {
        uint32_t offset;
        uint32_t size;
    };
    struct Heap {
        DkMemBlock block = nullptr;
        void* storage = nullptr;
        uint32_t flags = 0;
        bool dedicated = false;
        std::vector<Range> free;
    };

    int addHeap(uint32_t size, uint32_t flags, bool dedicated);
    void destroyHeap(Heap& heap);

    std::mutex m_mutex;
    DkDevice m_device = nullptr;
    std::vector<Heap> m_heaps;
};

struct Buffer {
    Memory memory;
    uint32_t size = 0;
    bool transient = false;
};

struct Texture {
    Memory memory;
    DkImage image = {};
    stratus::TextureDesc desc;
    uint32_t mipLevels = 1;
    uint32_t imageId = 0;
};

struct Sampler {
    uint32_t samplerId = 0;
};

struct Shader {
    DkShader shader = {};
    stratus::ShaderStage stage = stratus::ShaderStage::Vertex;
    std::array<uint8_t, stratus::kMaxTextureSlots> samplerOfTexture = {};
    uint32_t textures = 0;
};

struct Pipeline {
    Shader vertex;
    Shader fragment;
    DkRasterizerState rasterizer;
    DkColorState color;
    DkColorWriteState colorWrite;
    DkDepthStencilState depthStencil;
    std::array<DkBlendState, stratus::kMaxColorTargets> blend;
    std::array<DkVtxAttribState, stratus::kMaxVertexAttributes> attributes;
    std::array<DkVtxBufferState, stratus::kMaxVertexBuffers> buffers;
    uint32_t colorTargets = 1;
    uint32_t attributeCount = 0;
    uint32_t bufferCount = 0;
    stratus::StencilState stencil;
    float depthBias = 0.0f;
    float slopeBias = 0.0f;
    DkPrimitive topology = DkPrimitive_Triangles;
};

struct Readback {
    struct Area {
        uint32_t offset;
        uint32_t pixels;
    };
    Memory memory;
    std::vector<Area> areas;
    uint32_t sourceStride = 4;
    uint32_t targetStride = 4;
    uint64_t serial = 0;
};

template <typename Item>
class Table {
public:
    uint32_t add(Item item) {
        const uint32_t id = ++m_last;
        m_items.emplace(id, std::move(item));
        return id;
    }
    Item* find(uint32_t id) {
        const auto found = m_items.find(id);
        return found == m_items.end() ? nullptr : &found->second;
    }
    void erase(uint32_t id) { m_items.erase(id); }
    auto& items() { return m_items; }

private:
    std::unordered_map<uint32_t, Item> m_items;
    uint32_t m_last = 0;
};

class SlotPool {
public:
    explicit SlotPool(uint32_t capacity) : m_capacity(capacity) {}
    bool take(uint32_t* slot) {
        if (!m_free.empty()) {
            *slot = m_free.back();
            m_free.pop_back();
            return true;
        }
        if (m_next >= m_capacity)
            return false;
        *slot = m_next++;
        return true;
    }
    void give(uint32_t slot) { m_free.push_back(slot); }

private:
    std::vector<uint32_t> m_free;
    uint32_t m_next = 0;
    uint32_t m_capacity;
};

struct CommandStream {
    DkCmdBuf buffer = nullptr;
    std::vector<Memory> chunks;
    size_t used = 0;
    Allocator* allocator = nullptr;

    bool create(DkDevice device, Allocator& memory);
    void reset();
    void destroy();
    static void grow(void* userData, DkCmdBuf buffer, size_t required);
};

struct Frame {
    CommandStream uploads;
    CommandStream commands;
    std::vector<uint32_t> transientBuffers;
    size_t transientIndex = 0;
    uint32_t transientUsed = 0;
    DkFence fence = {};
    bool submitted = false;
    uint64_t serial = 0;
    std::vector<Memory> releasedMemory;
    std::vector<uint32_t> releasedImages;
    std::vector<uint32_t> releasedSamplers;
};

void useCustomShaders();

class DekoDevice;

class DekoCommandList final : public stratus::CommandList {
public:
    explicit DekoCommandList(DekoDevice& device) : m_device(device) {}

    void beginFrame();
    void beginRenderPass(const stratus::RenderPassDesc& desc) override;
    void endRenderPass() override;
    void pushGroup(const char*) override {}
    void popGroup() override {}
    void setPipeline(stratus::PipelineHandle pipeline) override;
    void setTexture(uint32_t slot, stratus::TextureHandle texture) override;
    void setSampler(uint32_t slot, stratus::SamplerHandle sampler) override;
    void setBuffer(uint32_t slot, stratus::BufferHandle buffer, uint32_t offset) override;
    void setUniformBuffer(uint32_t slot, stratus::BufferHandle buffer, uint32_t offset) override;
    stratus::BufferSlice writeTransient(std::span<const std::byte> data,
                                        stratus::BufferUsage usage) override;
    void setVertexBuffer(uint32_t slot, stratus::BufferHandle buffer, uint32_t offset) override;
    void setIndexBuffer(stratus::BufferHandle buffer, stratus::IndexType type,
                        uint32_t offset) override;
    void setConstants(std::span<const std::byte> data) override;
    void setStencilReference(uint8_t reference) override;
    bool updateTexture(stratus::TextureHandle texture, const stratus::TextureRegion& region,
                       std::span<const std::byte> data) override;
    bool generateMipmaps(stratus::TextureHandle texture) override;
    bool blit(const stratus::BlitDesc& desc) override;
    stratus::ReadbackHandle readback(stratus::TextureHandle texture,
                                     std::span<const stratus::Rect> areas) override;
    void setViewport(const stratus::Viewport& viewport) override;
    void setScissor(const stratus::Rect& scissor) override;
    void draw(uint32_t vertexCount, uint32_t instanceCount, uint32_t firstVertex,
              uint32_t firstInstance) override;
    void drawIndexed(uint32_t indexCount, uint32_t instanceCount, uint32_t firstIndex,
                     int32_t vertexOffset, uint32_t firstInstance) override;

private:
    void bindTextures();
    void applyStencil();
    DkCmdBuf commands() const;

    DekoDevice& m_device;
    const Pipeline* m_pipeline = nullptr;
    std::array<stratus::TextureHandle, stratus::kMaxTextureSlots> m_textures = {};
    std::array<stratus::SamplerHandle, stratus::kMaxSamplerSlots> m_samplers = {};
    bool m_texturesDirty = true;
    uint8_t m_stencilReference = 0;
};

class DekoDevice final : public stratus::Device {
public:
    static std::unique_ptr<DekoDevice> create(const stratus::DeviceDesc& desc);
    ~DekoDevice() override;

    stratus::BufferHandle createBuffer(const stratus::BufferDesc& desc) override;
    bool updateBuffer(stratus::BufferHandle buffer, uint32_t offset,
                      std::span<const std::byte> data) override;
    stratus::TextureHandle createTexture(const stratus::TextureDesc& desc) override;
    stratus::SamplerHandle createSampler(const stratus::SamplerDesc& desc) override;
    stratus::ShaderHandle createShader(const stratus::ShaderDesc& desc) override;
    stratus::PipelineHandle createPipeline(const stratus::PipelineDesc& desc) override;
    void destroy(stratus::BufferHandle buffer) override;
    void destroy(stratus::TextureHandle texture) override;
    void destroy(stratus::SamplerHandle sampler) override;
    void destroy(stratus::ShaderHandle shader) override;
    void destroy(stratus::PipelineHandle pipeline) override;
    void destroy(stratus::ReadbackHandle readback) override;
    bool supportsFormat(stratus::TextureFormat format) const override;
    bool supportsWireframe() const override { return true; }
    bool supportsDepthClamp() const override { return true; }
    uint32_t maxSamples() const override { return 1; }
    const stratus::DeviceLimits& limits() const override { return m_limits; }
    std::vector<stratus::GpuTiming> timings() override { return {}; }
    stratus::MemoryStats memoryStats() override;
    void resize(uint32_t width, uint32_t height) override;
    void setVsync(bool vsync) override;
    stratus::CommandList* beginFrame() override;
    bool record(uint32_t parts, const std::function<void(stratus::CommandList&, uint32_t)>& draw)
        override;
    bool endFrame() override;
    bool isLost() const override;
    bool readTexture(stratus::TextureHandle texture, std::span<std::byte> pixels) override;
    stratus::ReadbackStatus collectReadback(stratus::ReadbackHandle readback,
                                            std::span<std::byte> pixels) override;
    void waitIdle() override;
    const char* adapterName() const override { return "Tegra X1 (deko3d)"; }

private:
    friend class DekoCommandList;

    DekoDevice() = default;
    bool init(const stratus::DeviceDesc& desc);
    bool createSwapchain(uint32_t width, uint32_t height);
    void destroySwapchain();
    Frame& frame() { return m_frames[m_frameIndex]; }
    stratus::BufferSlice transient(uint32_t size, uint32_t alignment);
    bool upload(DkCmdBuf commands, Texture& texture, const stratus::TextureRegion& region,
                std::span<const std::byte> data);
    void mipmaps(DkCmdBuf commands, Texture& texture);
    const Texture* windowImage();
    void submitUploads();
    void submit(bool present);
    void recycle(Frame& frame);
    bool loadShader(const std::vector<std::byte>& dksh, DkShader* shader);

    std::recursive_mutex m_mutex;
    DkDevice m_device = nullptr;
    DkQueue m_queue = nullptr;
    Allocator m_memory;
    stratus::DeviceLimits m_limits;

    Table<Buffer> m_buffers;
    Table<Texture> m_textures;
    Table<Sampler> m_samplers;
    Table<Shader> m_shaders;
    Table<Pipeline> m_pipelines;
    Table<Readback> m_readbacks;
    SlotPool m_imageSlots{kMaxImages};
    SlotPool m_samplerSlots{kMaxSamplers};
    Memory m_imageDescriptors;
    Memory m_samplerDescriptors;
    bool m_descriptorsDirty = true;
    stratus::SamplerHandle m_defaultSampler;
    Memory m_pushConstants;
    Memory m_code;
    uint32_t m_codeUsed = 0;
    std::vector<Memory> m_codeBlocks;

    std::array<Frame, kFramesInFlight> m_frames;
    uint32_t m_frameIndex = 0;
    uint64_t m_serial = 1;
    uint64_t m_completedSerial = 0;
    DekoCommandList m_list{*this};

    NWindow* m_window = nullptr;
    DkSwapchain m_swapchain = nullptr;
    std::array<Texture, kSwapchainImages> m_backbuffers;
    int m_backbuffer = -1;
    uint32_t m_width = 0;
    uint32_t m_height = 0;
    bool m_vsync = true;
    bool m_recording = false;
    uint64_t m_bufferBytes = 0;
    uint64_t m_textureBytes = 0;
};

DkImageFormat imageFormat(stratus::TextureFormat format);

}  // namespace rainfall::stratusgpu::deko
