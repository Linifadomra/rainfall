#ifdef __SWITCH__
#include "deko3d/deko_device.h"
#else
#include <SDL3/SDL.h>
#endif
#ifdef __APPLE__
#include <SDL3/SDL_metal.h>
#endif
#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstdio>
#include <cstring>
#include <deque>
#include <memory>
#include <mutex>
#include <span>
#include <stratus/log.h>
#include <stratus/stratus.h>
#include <thread>
#include <unordered_map>
#include <vector>
#if RAINFALL_DEV_MODE
#include "frame_replay.h"
#endif
#include "frame_archive.h"
#include "pipelines_stratus.h"
#include "post_process_stratus.h"
#include "rainfall/dev/dev.h"
#include "rainfall/dev/overlay.h"
#include "rainfall/dev/snapshot.h"
#include "rainfall/dev/stats.h"
#include "rainfall/log.h"
#include "rainfall/platform.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/common/efb_copy_policy.h"
#include "rainfall/render/common/efb_poke_z.h"
#include "rainfall/render/common/gpu_threaded_internal.h"
#include "rainfall/render/common/renderer_helpers.h"
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/gpu/gpu_pipeline.h"
#include "rainfall/render/gpu/peekz_ring.h"
#include "rainfall/render/gpu/sampler_params.h"
#include "rainfall/render/gx_internal/internal.h"
#include "rainfall/render/gx_internal/shader.h"
#include "rainfall/render/rf/renderer.h"
#include "rainfall/render/texture/texture_cache.h"
#include "rainfall/window.h"
#include "resources_stratus.h"

namespace rainfall::stratusgpu {
namespace {

#if defined(__ANDROID__)
constexpr stratus::Backend kOpenGl = stratus::Backend::OpenGLES;
#else
constexpr stratus::Backend kOpenGl = stratus::Backend::OpenGL;
#endif

void forwardLog(stratus::LogLevel level, const char* tag, const char* message, void*) {
    switch (level) {
    case stratus::LogLevel::Error:
        rainfall::logging::error(tag, "%s", message);
        break;
    case stratus::LogLevel::Warn:
        rainfall::logging::warn(tag, "%s", message);
        break;
    default:
        rainfall::logging::info(tag, "%s", message);
        break;
    }
}

#if !defined(__APPLE__) && !defined(__SWITCH__)
stratus::NativeWindow nativeWindow(SDL_Window* window) {
    const SDL_PropertiesID properties = SDL_GetWindowProperties(window);
    const auto pointer = [properties](const char* name) {
        return SDL_GetPointerProperty(properties, name, nullptr);
    };
#if defined(SDL_PLATFORM_WIN32)
    return {stratus::WindowSystem::Win32, pointer(SDL_PROP_WINDOW_WIN32_INSTANCE_POINTER),
            pointer(SDL_PROP_WINDOW_WIN32_HWND_POINTER)};
#elif defined(SDL_PLATFORM_ANDROID)
    return {stratus::WindowSystem::Android, nullptr,
            pointer(SDL_PROP_WINDOW_ANDROID_WINDOW_POINTER)};
#else
    if (std::strcmp(SDL_GetCurrentVideoDriver(), "wayland") == 0)
        return {stratus::WindowSystem::Wayland, pointer(SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER),
                pointer(SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER)};
    const auto xid = static_cast<uintptr_t>(
        SDL_GetNumberProperty(properties, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0));
    return {stratus::WindowSystem::Xlib, pointer(SDL_PROP_WINDOW_X11_DISPLAY_POINTER),
            reinterpret_cast<void*>(xid)};
#endif
}
#endif

constexpr float kRasterOffset = 1.0f / 12.0f;
constexpr uint32_t kNoOffset = 0xFFFFFFFFu;
constexpr uint32_t kMaxBindings = shader::kMaxTextures;

std::span<gpu::TexBinding> textureBindings(gpu::FrameData& frame, const gpu::DrawCommand& command) {
    if (!command.numTexBindings || command.texBindingsOffset == gpu::kTexbindingsOffsetNone)
        return {};
    auto* bindings =
        reinterpret_cast<gpu::TexBinding*>(frame.texBindingsPool + command.texBindingsOffset);
    return {bindings, std::min<uint32_t>(command.numTexBindings, kMaxBindings)};
}

enum UniformSlot : uint32_t {
    kDrawSlot,
    kStateSlot,
    kBoneSlot,
    kFragmentSlot,
    kPaletteSlot,
};

rainfall::gpu::Handle efbHandle(stratus::TextureHandle texture) {
    return texture ?
               static_cast<rainfall::gpu::Handle>(reinterpret_cast<uintptr_t>(toPointer(texture))) :
               rainfall::gpu::kHandleNull;
}

constexpr uint32_t kFrameCount = 2;
constexpr uint32_t kVertexPageBytes = 16 * 1024 * 1024;
constexpr size_t kMaxVertexPages = 16;
constexpr int kGenerationShift = 32;

struct VertexPage {
    stratus::BufferHandle buffer;
    uint32_t used = 0;
};

struct BoundState {
    uint32_t pipeline = 0;
    uint32_t vertexBuffer = 0;
    uint32_t vertexOffset = 0;
    bool indexed = false;
    stratus::Viewport viewport = {-1.0f, -1.0f, -1.0f, -1.0f, 0.0f, 0.0f};
    stratus::Rect scissor = {-1, -1, 0, 0};
    uint32_t textures[kMaxBindings] = {};
    uint32_t samplers[kMaxBindings] = {};
};

class Backend final : public IRFBackend {
public:
    ~Backend() { stopRenderThread(); }

    Backend() {
        kind = rainfall::backend::Kind::Stratus;
        name = "stratus";
        reversedDepth = true;
    }

    void useApi(stratus::Backend api) { m_api = api; }
#if RAINFALL_DEV_MODE
    bool replayFile(const char* path, bool sustained = false);
#endif
    stratus::Device* device() const { return m_device.get(); }
    bool init(const rainfall::backend::InitParams* params) override;
    void shutdown() override;
    bool beginFrame() override;
    void endFrame() override;
    bool processEvents() override;

    rainfall::gpu::Handle textureCreate(u16, u16, const u8*, int) override {
        return rainfall::gpu::kHandleNull;
    }
    void textureDestroy(rainfall::gpu::Handle) override {}
    void textureFlushUploads() override {}
    rainfall::gpu::Handle samplerGetOrCreate(u8, u8, u8, u8, f32, u8, f32, f32) override {
        return rainfall::gpu::kHandleNull;
    }

    bool shaderGetOrCreate(u64, const rainfall::shader::Config*, rainfall::gpu::Handle*,
                           rainfall::gpu::Handle*, u32*) override {
        return false;
    }
    void shaderInit() override {}
    void shaderShutdown() override {}
    void shaderPrecompile() override {}

    rainfall::gpu::Handle efbGetOrCreate(const void* destPtr, u16 width, u16 height,
                                         u8 isDepth) override;
    rainfall::gpu::Handle efbLookup(const void* destPtr, u16, u16) override {
        return efbHandle(efbTexture(destPtr));
    }
    int efbIsKnownDest(const void* destPtr) override { return efbTexture(destPtr) ? 1 : 0; }
    int efbIsColorCopy(const void* destPtr) override { return efbIsColorCopyDest(destPtr); }
    IRFTexturePackBackend* texturePackBackend() override { return texturePackStore(); }
    bool requestScreenshot(rainfall::ScreenshotCallback callback, void* user) override;
    void efbCopyCleanup() override {}
    void efbFlushDeferredDestroy() override {}

    bool allocPersistentVertices(const void* data, u32 size, u64* outHandle,
                                 u32* outOffset) override;
    void resetPersistentVertices() override;
    void flushDrawCommands(rainfall::gpu::FrameData*) override {}
    void flushDrawCommandRange(rainfall::gpu::FrameData*, u32, u32) override {}
    u64 hashPipelineKey(u64 shaderHash, u8 primitive,
                        const rainfall::gpu::RenderState* state) override {
        return pipelineHash(shaderHash, primitive, state);
    }

    void setWindowViewport(int, int, int, int) override {}
    void setGameAspectRatio(float aspect) override {
        rainfall::renderer::helpers::setGameAspect(m_gameAspect, aspect);
    }

    bool depthIsSampleable() override { return false; }
    bool hasStencil() override { return true; }
    float* getCPUDepthBuffer() override { return nullptr; }
    u32 getDepthBufferWidth() override { return g_rfRenderState.peekZWidth; }
    u32 getDepthBufferHeight() override { return g_rfRenderState.peekZHeight; }

    void getStats(u32* drawCount, u32* preMergeCount, u32* vertexBytes) override {
        if (drawCount)
            *drawCount = g_rfRenderState.lastDrawCount;
        if (preMergeCount)
            *preMergeCount = g_rfRenderState.lastPreMergeCount;
        if (vertexBytes)
            *vertexBytes = g_rfRenderState.lastVertexBytes;
    }
    rainfall::gpu::Handle getNativeDevice() override {
        return static_cast<rainfall::gpu::Handle>(reinterpret_cast<uintptr_t>(m_device.get()));
    }

    void setCustomHLSLSource(const char*) override {}
    void precompileCustomHLSL(const char*) override {}
    void setCustomHLSLSources(const char*, const char*) override {}
    void precompileCustomHLSLSources(const char*, const char*) override {}

private:
    bool openWindow(const rainfall::backend::InitParams& params);
    void closeWindow();
    void resizeToWindow();
    void createTargets();
    void applyRenderSize();
    bool updateRenderSize();
    void startRenderThread();
    void stopRenderThread();
    void waitForRender();
    void renderLoop();
    void resetRenderStats();
    void present();
    void submitFrame(bool wait);
#if RAINFALL_DEV_MODE
    bool pipelinesReady() const;
    bool exportFrame(const char* path);
#endif
    void publishDepthReadbacks();
    void deliverScreenshot();
    void readScreenshot(stratus::CommandList& commands);
    void readDepthSamples(stratus::CommandList& commands);
    void recordFrame(rainfall::gpu::FrameData& frame);
    void collectVertexPages();
    stratus::BufferHandle vertexPage(u64 handle) const;
    void render(stratus::CommandList& commands);
    void prepare();
    void planScratchPasses();
    void resolvePipelines();
    void uploadScene(stratus::CommandList& commands);
    void renderScene(stratus::CommandList& commands);
    void resetPassBindings();
    void beginScenePass(stratus::CommandList& commands, bool clear, const float* color);
    void takePokedDepth();
    void uploadPokedDepth(stratus::CommandList& commands);
    void applyPokedDepth(stratus::CommandList& commands);
    void clearArea(stratus::CommandList& commands, const rainfall::gpu::EFBCopyCmd& copy);
    void drawRange(stratus::CommandList& commands, uint32_t first, uint32_t last);
    void copyEfb(stratus::CommandList& commands, uint32_t index,
                 stratus::TextureHandle colorSource = {});
    void blurCopy(stratus::CommandList& commands, const PreparedCopy& copy,
                  stratus::TextureHandle firstSource, int originX, int originY);
    void copyDepth(stratus::CommandList& commands, const PreparedCopy& copy,
                   const PreparedCopy* colorCopy = nullptr, bool nearestColor = false);
    stratus::TextureHandle targetForSize(
        std::unordered_map<uint64_t, stratus::TextureHandle>& cache, uint32_t width,
        uint32_t height);
    void destroyTargets(std::unordered_map<uint64_t, stratus::TextureHandle>& cache);
    stratus::Rect efbRect(const rainfall::gpu::EFBCopyCmd& copy) const;
    void bindUniform(stratus::CommandList& commands, uint32_t slot, uint32_t offset);

    stratus::Backend m_api = stratus::Backend::Vulkan;
#ifdef __APPLE__
    SDL_MetalView m_metalView = nullptr;
#endif
    std::unique_ptr<stratus::Device> m_device;
    bool m_headless = false;
    rainfall::Window m_ownedWindow;
    rainfall::Window* m_window = nullptr;
    bool m_ownsWindow = false;
    int m_width = 0;
    int m_height = 0;
    std::atomic<float> m_gameAspect{4.0f / 3.0f};
    rainfall::gpu::FrameData m_frames[kFrameCount] = {};
    rainfall::gpu::FrameData* m_submit = nullptr;
    uint32_t m_writeIndex = 0;
    std::vector<VertexPage> m_pages;
    std::vector<VertexPage> m_previousPages;
    std::vector<stratus::BufferHandle> m_retiredPages;
    std::vector<stratus::BufferHandle> m_expiredPages;
    std::vector<stratus::BufferHandle> m_commandPages;
    BoundState m_bound;
    uint32_t m_generation = 1;
    bool m_sceneEnded = false;
    std::thread m_thread;
    std::mutex m_threadMutex;
    std::condition_variable m_threadSignal;
    bool m_pending = false;
    bool m_quit = false;
    void (*m_onEvent)(void*) = nullptr;
    void (*m_onPresentOverlay)(void*, int, int) = nullptr;
    void (*m_getClearColor)(float*, float*, float*, float*) = nullptr;
    void (*m_onRenderThreadStart)(void*) = nullptr;
    void* m_renderThreadUserData = nullptr;

    struct DepthReadback {
        stratus::ReadbackHandle handle;
        uint32_t count = 0;
        s16 x[rainfall::gpu::kPeekzMax] = {};
        s16 y[rainfall::gpu::kPeekzMax] = {};
    };

    struct ScratchPass {
        stratus::TextureHandle target;
        bool clear = true;
    };

    std::vector<PreparedCopy> m_copies;
    std::vector<ScratchPass> m_scratchPasses;
    std::vector<uint8_t> m_commandColorOnly;
    std::unordered_map<uint64_t, stratus::TextureHandle> m_blurTargets;
    std::unordered_map<uint64_t, stratus::TextureHandle> m_scratchTargets;
    std::deque<DepthReadback> m_depthReadbacks;

    struct Screenshot {
        rainfall::ScreenshotCallback callback = nullptr;
        void* user = nullptr;
        stratus::ReadbackHandle handle;
        int width = 0;
        int height = 0;
        bool mirrored = false;
    };

    std::mutex m_screenshotMutex;
    Screenshot m_screenshot;
    std::vector<std::byte> m_screenshotScratch;
#if RAINFALL_DEV_MODE
    std::unique_ptr<FrameReplay> m_replay;
#endif
    void* m_overlayDrawData = nullptr;
    u64 m_gameWaitWindowStartNs = 0;
    double m_gameWaitAccumMs = 0.0;
    u32 m_gameWaitCountAccum = 0;
    u64 m_renderStatsWindowStartNs = 0;
    double m_renderWaitAccumMs = 0.0;
    double m_renderFrameAccumMs = 0.0;
    u32 m_renderFrameAccumCount = 0;
    bool m_renderFramePublished = false;
    stratus::TextureHandle m_color;
    stratus::TextureHandle m_depth;
    stratus::TextureHandle m_pokeTexture;
    rainfall::render::efb::PokeZDirtyRect m_pokeRect = {};
    std::vector<float> m_pokeDepths;
    stratus::SamplerHandle m_nearest;
    stratus::SamplerHandle m_linear;
    stratus::TextureHandle m_savedColor;
    std::vector<stratus::PipelineHandle> m_resolved;
    stratus::BufferSlice m_vertices;
    stratus::BufferSlice m_indices;
    stratus::BufferSlice m_uniforms;
    uint32_t m_uniformOffsets[stratus::kMaxUniformSlots] = {};
    float m_renderScale = 1.0f;
    int m_renderWidth = 0;
    int m_renderHeight = 0;
    float m_baseWidth = 640.0f;
    float m_baseHeight = 480.0f;
};

rainfall::gpu::Handle Backend::efbGetOrCreate(const void* destPtr, u16 width, u16 height,
                                              u8 isDepth) {
    if (!m_device || !destPtr || !width || !height)
        return rainfall::gpu::kHandleNull;
    const float scaleX = m_renderWidth / m_baseWidth;
    const float scaleY = m_renderHeight / m_baseHeight;
    const stratus::TextureHandle target =
        efbTarget(destPtr, std::lround(width * scaleX), std::lround(height * scaleY));
    efbNoteDepthCopy(destPtr, isDepth != 0);
    return efbHandle(target);
}

bool Backend::allocPersistentVertices(const void* data, u32 size, u64* outHandle, u32* outOffset) {
    if (!m_device || !data || !size || size > kVertexPageBytes || !outHandle || !outOffset)
        return false;
    constexpr uint32_t stride = rainfall::gpu::kFixedVertexStride;
    uint32_t offset = 0;
    if (!m_pages.empty())
        offset = (m_pages.back().used + stride - 1) / stride * stride;
    if (m_pages.empty() || offset + size > kVertexPageBytes) {
        if (m_pages.size() >= kMaxVertexPages)
            return false;
        const std::vector<std::byte> zeros(kVertexPageBytes);
        const stratus::BufferHandle buffer =
            m_device->createBuffer({zeros, stratus::BufferUsage::Vertex});
        if (!buffer)
            return false;
        m_pages.push_back({buffer, 0});
        offset = 0;
    }
    VertexPage& page = m_pages.back();
    if (!m_device->updateBuffer(page.buffer, offset,
                                std::span(static_cast<const std::byte*>(data), size)))
        return false;
#if RAINFALL_DEV_MODE
    rememberVertices(page.buffer, offset, std::span(static_cast<const std::byte*>(data), size));
#endif
    page.used = offset + size;
    *outHandle = static_cast<u64>(m_generation) << kGenerationShift | m_pages.size();
    *outOffset = offset;
    return true;
}

void Backend::resetPersistentVertices() {
    if (m_pages.empty())
        return;
    for (const VertexPage& page : m_pages)
        m_retiredPages.push_back(page.buffer);
    m_previousPages = std::move(m_pages);
    m_pages.clear();
    m_generation++;
}

stratus::BufferHandle Backend::vertexPage(u64 handle) const {
    const uint32_t generation = static_cast<uint32_t>(handle >> kGenerationShift);
    const uint32_t index = static_cast<uint32_t>(handle) - 1;
    const std::vector<VertexPage>* pages = nullptr;
    if (generation == m_generation)
        pages = &m_pages;
    else if (generation + 1 == m_generation)
        pages = &m_previousPages;
    if (!pages || index >= pages->size())
        return {};
    return (*pages)[index].buffer;
}

void Backend::collectVertexPages() {
    for (const stratus::BufferHandle buffer : m_expiredPages) {
#if RAINFALL_DEV_MODE
        forgetVertices(buffer);
#endif
        m_device->destroy(buffer);
    }
    m_expiredPages.clear();
    m_expiredPages.swap(m_retiredPages);
}

bool Backend::openWindow(const rainfall::backend::InitParams& params) {
    m_window = params.window ? params.window : &m_ownedWindow;
    m_ownsWindow = params.window == nullptr;
    if (m_ownsWindow) {
        u32 flags = rainfall::window_flags::Resizable;
        if (params.windowMode == rainfall::WindowMode::Borderless)
            flags = rainfall::window_flags::Borderless;
        else if (params.windowMode == rainfall::WindowMode::Fullscreen)
            flags = rainfall::window_flags::Fullscreen;
        if (!rainfall::window::initSubsystem() ||
            !m_window->create(params.windowTitle, params.windowWidth, params.windowHeight, flags))
        {
            rainfall::logging::error("stratus", "window creation failed");
            return false;
        }
    }
    if (!m_window->isValid() ||
        !rainfall::renderer::helpers::queryWindowPixelSize(m_window, &m_width, &m_height))
    {
        rainfall::logging::error("stratus", "window is not usable");
        return false;
    }
    rainfall::window::setActive(m_window);
    return true;
}

void Backend::closeWindow() {
    rainfall::renderer::helpers::releaseOwnedWindow(m_window, m_ownsWindow);
}

bool Backend::init(const rainfall::backend::InitParams* params) {
    if (!params)
        return false;
    stratus::logging::setCallback(forwardLog);
    m_onEvent = params->onEvent;
    m_onPresentOverlay = params->onStratusPresentOverlay;
    m_getClearColor = params->getClearColor;
    m_onRenderThreadStart = params->onRenderThreadStart;
    m_renderThreadUserData = params->renderThreadUserData;
    if (!openWindow(*params))
        return false;

#ifdef __SWITCH__
    const stratus::NativeWindow surface{stratus::WindowSystem::None, nullptr,
                                        m_window->getNativeHandle()};
#else
    SDL_Window* window = static_cast<SDL_Window*>(m_window->getNativeHandle());
    const char* driver = SDL_GetCurrentVideoDriver();
    m_headless = driver && (!std::strcmp(driver, "offscreen") || !std::strcmp(driver, "dummy"));
    stratus::NativeWindow surface;
    if (!m_headless) {
#ifdef __APPLE__
        m_metalView = SDL_Metal_CreateView(window);
        if (!m_metalView) {
            rainfall::logging::error("stratus", "Metal view creation failed: %s", SDL_GetError());
            return false;
        }
        surface = {stratus::WindowSystem::MetalLayer, nullptr, SDL_Metal_GetLayer(m_metalView)};
#else
        surface = nativeWindow(window);
#endif
    }
#endif
    const std::string cacheDirectory =
        params->shaderCacheDir && params->shaderCacheDir[0] ?
            std::string(params->shaderCacheDir) + "/stratus" :
            std::string();
    stratus::DeviceDesc description;
    description.window = surface;
    description.width = static_cast<uint32_t>(m_width);
    description.height = static_cast<uint32_t>(m_height);
#if RAINFALL_DEV_MODE
    description.gpuTimings = m_headless && m_api == stratus::Backend::Metal;
#endif
    description.cacheDirectory = cacheDirectory.empty() ? nullptr : cacheDirectory.c_str();
#ifdef __SWITCH__
    m_device = deko::DekoDevice::create(description);
#else
    description.backend = m_api;
    m_device = stratus::createDevice(description);
#endif
    if (!m_device)
        return false;

    const float scale = std::max(params->renderScale, 1.0f);
    const float windowAspect = static_cast<float>(m_width) / static_cast<float>(m_height);
    m_baseWidth = static_cast<float>(params->gameWidth);
    m_baseHeight = static_cast<float>(params->gameHeight);
    m_renderScale = scale;
    m_renderWidth = 0;
    m_gameAspect.store(windowAspect > 4.0f / 3.0f + 0.01f ? windowAspect :
                                                            m_baseWidth / m_baseHeight);
    g_rfRenderState.gameHeight = params->gameHeight;
    g_rfRenderState.gameAspectRatio = m_gameAspect.load();
    updateRenderSize();
    g_rfRenderState.windowWidth = m_width;
    g_rfRenderState.windowHeight = m_height;
    g_rfRenderState.hasStencil = true;
    std::snprintf(g_rfRenderState.backendName, sizeof(g_rfRenderState.backendName), "%s",
#ifdef __SWITCH__
                  "deko3d");
#else
                  m_api == stratus::Backend::Metal  ? "metal" :
                  m_api == kOpenGl ? "opengl" :
                  m_api == stratus::Backend::D3D12  ? "d3d12" :
                                                      "vulkan");
#endif

    resourcesInit(*m_device);
    pipelinesInit(*m_device, params->shaderCacheDir);
#if RF_POST_PROCESSING
    postProcessInit(*m_device, params->shaderCacheDir);
#endif
    createTargets();
    namespace efb = rainfall::render::efb;
    m_pokeDepths.resize(size_t{efb::kPokeZWidth} * efb::kPokeZHeight);
    m_pokeTexture = m_device->createTexture({.format = stratus::TextureFormat::R32F,
                                             .width = efb::kPokeZWidth,
                                             .height = efb::kPokeZHeight});
    m_nearest = m_device->createSampler(
        {.minFilter = stratus::Filter::Nearest, .magFilter = stratus::Filter::Nearest});
    m_linear = m_device->createSampler(
        {.minFilter = stratus::Filter::Linear, .magFilter = stratus::Filter::Linear});
    for (rainfall::gpu::FrameData& frame : m_frames) {
        rainfall::frame::init(&frame, rainfall::gpu::kRingBufferSize,
                              rainfall::gpu::kUniformBufferSize, rainfall::gpu::kMaxDrawCommands);
        frame.uniformAlignment = stratus::kUniformOffsetAlignment;
    }
    m_writeIndex = 0;
    recordFrame(m_frames[m_writeIndex]);
    resetRenderStats();
    startRenderThread();
#if RAINFALL_DEV_MODE
    if (rainfall::dev::commonInit(!params->disableDevCrashHandler) && !m_headless)
        rainfall::dev::overlayInit(*m_device, static_cast<SDL_Window*>(m_window->getNativeHandle()));
#endif
    rainfall::logging::info("stratus", "adapter: %s", m_device->adapterName());
    return true;
}

void Backend::recordFrame(rainfall::gpu::FrameData& frame) {
    g_rfRenderState.frameData = &frame;
    rainfall::gpu::setGPUFrameData(&frame);
}

void Backend::startRenderThread() {
    m_pending = false;
    m_quit = false;
    m_thread = std::thread([this] { renderLoop(); });
    rainfall::renderthread::noteRenderThreadActive(true);
}

void Backend::stopRenderThread() {
    if (!m_thread.joinable())
        return;
    {
        const std::lock_guard lock(m_threadMutex);
        m_quit = true;
    }
    m_threadSignal.notify_all();
    m_thread.join();
    rainfall::renderthread::noteRenderThreadActive(false);
}

void Backend::resetRenderStats() {
    g_rfRenderState.lastDrawCount.store(0, std::memory_order_relaxed);
    g_rfRenderState.lastPreMergeCount.store(0, std::memory_order_relaxed);
    g_rfRenderState.lastVertexBytes.store(0, std::memory_order_relaxed);
    g_rfRenderState.lastRenderFrameMs.store(0.0f, std::memory_order_relaxed);
    g_rfRenderState.lastGameThreadWaitMs.store(0.0f, std::memory_order_relaxed);
    g_rfRenderState.lastRenderThreadWaitMs.store(0.0f, std::memory_order_relaxed);
    g_rfRenderState.lastGameThreadWaitCount.store(0, std::memory_order_relaxed);
    m_gameWaitWindowStartNs = 0;
    m_gameWaitAccumMs = 0.0;
    m_gameWaitCountAccum = 0;
    m_renderStatsWindowStartNs = 0;
    m_renderWaitAccumMs = 0.0;
    m_renderFrameAccumMs = 0.0;
    m_renderFrameAccumCount = 0;
    m_renderFramePublished = false;
}

void Backend::waitForRender() {
    std::unique_lock lock(m_threadMutex);
    const u64 waitStartNs = m_pending ? rainfall::platform::getTicksNS() : 0;
    m_threadSignal.wait(lock, [this] { return !m_pending; });
    const u64 nowNs = rainfall::platform::getTicksNS();
    if (waitStartNs != 0) {
        m_gameWaitAccumMs += rainfall::gpu::threadedNsToMs(nowNs - waitStartNs);
        m_gameWaitCountAccum++;
    }
    if (m_gameWaitWindowStartNs == 0)
        m_gameWaitWindowStartNs = nowNs;
    if (nowNs - m_gameWaitWindowStartNs >= 1000000000ull) {
        g_rfRenderState.lastGameThreadWaitMs.store(static_cast<float>(m_gameWaitAccumMs),
                                                   std::memory_order_relaxed);
        g_rfRenderState.lastGameThreadWaitCount.store(m_gameWaitCountAccum,
                                                      std::memory_order_relaxed);
        m_gameWaitAccumMs = 0.0;
        m_gameWaitCountAccum = 0;
        m_gameWaitWindowStartNs = nowNs;
    }
}

void Backend::renderLoop() {
    if (m_onRenderThreadStart)
        m_onRenderThreadStart(m_renderThreadUserData);
    std::unique_lock lock(m_threadMutex);
    while (true) {
        const u64 waitStartNs = rainfall::platform::getTicksNS();
        m_threadSignal.wait(lock, [this] { return m_pending || m_quit; });
        if (!m_pending)
            return;
        const u64 frameStartNs = rainfall::platform::getTicksNS();
        m_renderWaitAccumMs += rainfall::gpu::threadedNsToMs(frameStartNs - waitStartNs);
        lock.unlock();
        present();
        const u64 frameEndNs = rainfall::platform::getTicksNS();
        const float frameMs = rainfall::gpu::threadedNsToMs(frameEndNs - frameStartNs);
        m_renderFrameAccumMs += frameMs;
        m_renderFrameAccumCount++;
        if (m_renderStatsWindowStartNs == 0)
            m_renderStatsWindowStartNs = frameEndNs;
        if (!m_renderFramePublished) {
            g_rfRenderState.lastRenderFrameMs.store(frameMs, std::memory_order_relaxed);
            m_renderFramePublished = true;
        }
        if (frameEndNs - m_renderStatsWindowStartNs >= 1000000000ull) {
            g_rfRenderState.lastRenderFrameMs.store(
                m_renderFrameAccumCount > 0 ?
                    static_cast<float>(m_renderFrameAccumMs /
                                       static_cast<double>(m_renderFrameAccumCount)) :
                    0.0f,
                std::memory_order_relaxed);
            g_rfRenderState.lastRenderThreadWaitMs.store(
                m_renderFrameAccumCount > 0 ?
                    static_cast<float>(m_renderWaitAccumMs /
                                       static_cast<double>(m_renderFrameAccumCount)) :
                    0.0f,
                std::memory_order_relaxed);
            m_renderFrameAccumMs = 0.0;
            m_renderFrameAccumCount = 0;
            m_renderWaitAccumMs = 0.0;
            m_renderStatsWindowStartNs = frameEndNs;
        }
        rainfall::renderthread::noteFrameDone();
        lock.lock();
        m_pending = false;
        m_threadSignal.notify_all();
    }
}

void Backend::present() {
    if (m_api == kOpenGl) {
        const int vsync = ::s_pendingVSync.exchange(-1, std::memory_order_acq_rel);
        if (vsync >= 0)
            m_device->setVsync(vsync == 1);
    }
    stratus::CommandList* commands = m_device->beginFrame();
    if (!commands)
        return;
    publishDepthReadbacks();
    deliverScreenshot();
    render(*commands);
    if (m_onPresentOverlay && !m_headless)
        m_onPresentOverlay(commands, m_width, m_height);
#if RAINFALL_DEV_MODE
    if (!m_headless)
        rainfall::dev::overlayRender(*commands, m_overlayDrawData);
#endif
    if (!m_device->endFrame())
        return;
#if RAINFALL_DEV_MODE
    if (m_replay) {
        m_replay->verify(*m_submit);
        if (m_headless && m_api == stratus::Backend::Metal && dev::frameReplayResult().samples) {
            m_replay->measureGpu(m_color, [&](stratus::CommandList& scene) {
                uploadScene(scene);
                renderScene(scene);
            });
        }
        if (const char* path = dev::frameExportPath()) {
            if (dev::frameReplayResult().samples && exportFrame(path)) {
                logging::info("replay", "Saved %s", path);
            } else {
                logging::error("replay", "Cannot export %s", path);
            }
        }
    }
#endif
}

void Backend::publishDepthReadbacks() {
    while (!m_depthReadbacks.empty()) {
        const DepthReadback& pending = m_depthReadbacks.front();
        float depth[rainfall::gpu::kPeekzMax] = {};
        const stratus::ReadbackStatus status = m_device->collectReadback(
            pending.handle, std::as_writable_bytes(std::span(depth, pending.count)));
        if (status == stratus::ReadbackStatus::Pending)
            return;
        if (status == stratus::ReadbackStatus::Ready) {
            for (uint32_t i = 0; i < pending.count; i++)
                depth[i] = 1.0f - depth[i];
            rainfall::renderer::publishDepthSamples(pending.count, pending.x, pending.y, depth);
        }
        m_depthReadbacks.pop_front();
    }
}

void Backend::readDepthSamples(stratus::CommandList& commands) {
    const uint32_t count =
        std::min<uint32_t>(m_submit->peekZRequestCount, rainfall::gpu::kPeekzMax);
    if (!count || m_depthReadbacks.size() >= rainfall::gpu::kPeekzDlSlots)
        return;

    DepthReadback pending;
    pending.count = count;
    stratus::Rect areas[rainfall::gpu::kPeekzMax] = {};
    const float scaleX = m_renderWidth / m_baseWidth;
    const float scaleY = m_renderHeight / m_baseHeight;
    for (uint32_t i = 0; i < count; i++) {
        pending.x[i] = m_submit->peekZRequestX[i];
        pending.y[i] = m_submit->peekZRequestY[i];
        areas[i] = {std::clamp(static_cast<int>(pending.x[i] * scaleX), 0, m_renderWidth - 1),
                    std::clamp(static_cast<int>(pending.y[i] * scaleY), 0, m_renderHeight - 1), 1,
                    1};
    }
    pending.handle = commands.readback(m_depth, std::span(areas, count));
    if (pending.handle)
        m_depthReadbacks.push_back(pending);
}

bool Backend::requestScreenshot(rainfall::ScreenshotCallback callback, void* user) {
    if (!m_device || !callback)
        return false;
    const std::lock_guard lock(m_screenshotMutex);
    if (m_screenshot.callback)
        return false;
    m_screenshot = {callback, user};
    return true;
}

void Backend::readScreenshot(stratus::CommandList& commands) {
    const std::lock_guard lock(m_screenshotMutex);
    if (!m_screenshot.callback || m_screenshot.handle)
        return;
    m_screenshot.handle = commands.readback(m_color);
    m_screenshot.width = m_renderWidth;
    m_screenshot.height = m_renderHeight;
    m_screenshot.mirrored = m_submit->mirrorMode != 0;
    if (!m_screenshot.handle)
        m_screenshot = {};
}

void Backend::deliverScreenshot() {
    Screenshot ready;
    {
        const std::lock_guard lock(m_screenshotMutex);
        if (!m_screenshot.handle)
            return;
        const size_t required = size_t{4} * m_screenshot.width * m_screenshot.height;
        if (m_screenshotScratch.size() != required)
            m_screenshotScratch.resize(required);
        const stratus::ReadbackStatus status =
            m_device->collectReadback(m_screenshot.handle, m_screenshotScratch);
        if (status == stratus::ReadbackStatus::Pending)
            return;
        if (status == stratus::ReadbackStatus::Ready)
            ready = m_screenshot;
        m_screenshot = {};
    }
    if (ready.mirrored) {
        constexpr size_t kBytesPerPixel = 4;
        const size_t pitch = kBytesPerPixel * ready.width;
        for (auto row = m_screenshotScratch.begin(); row != m_screenshotScratch.end(); row += pitch) {
            for (size_t left = 0, right = pitch - kBytesPerPixel; left < right;
                 left += kBytesPerPixel, right -= kBytesPerPixel)
                std::swap_ranges(row + left, row + left + kBytesPerPixel, row + right);
        }
    }
    if (ready.callback)
        ready.callback(reinterpret_cast<const unsigned char*>(m_screenshotScratch.data()),
                       ready.width, ready.height, ready.user);
}

void Backend::shutdown() {
    stopRenderThread();
    resetRenderStats();
#if RAINFALL_DEV_MODE
    rainfall::dev::overlayFreeDrawData(m_overlayDrawData);
    m_overlayDrawData = nullptr;
    rainfall::dev::commonShutdown();
#endif
    if (g_rfRenderState.frameData == &m_frames[m_writeIndex]) {
        g_rfRenderState.frameData = nullptr;
        rainfall::gpu::setGPUFrameData(nullptr);
        for (rainfall::gpu::FrameData& frame : m_frames)
            rainfall::frame::shutdown(&frame);
    }
    m_submit = nullptr;
    m_depthReadbacks.clear();
    m_pokeRect = {};
    m_screenshot = {};
    m_screenshotScratch.clear();
    m_screenshotScratch.shrink_to_fit();
    m_onRenderThreadStart = nullptr;
    m_renderThreadUserData = nullptr;
    m_blurTargets.clear();
    m_scratchTargets.clear();
    m_pages.clear();
    m_previousPages.clear();
    m_retiredPages.clear();
    m_expiredPages.clear();
    if (m_device)
        m_device->waitIdle();
    pipelinesShutdown();
#if RF_POST_PROCESSING
    postProcessShutdown();
#endif
    resourcesShutdown();
    m_device.reset();
#ifdef __APPLE__
    if (m_metalView)
        SDL_Metal_DestroyView(m_metalView);
    m_metalView = nullptr;
#endif
    g_rfRenderState.backendName[0] = '\0';
    closeWindow();
}

void Backend::resizeToWindow() {
    int width = 0;
    int height = 0;
    if (!rainfall::renderer::helpers::queryWindowPixelSize(m_window, &width, &height))
        return;
    if (width == m_width && height == m_height)
        return;
    m_width = width;
    m_height = height;
    g_rfRenderState.windowWidth = width;
    g_rfRenderState.windowHeight = height;
    m_device->resize(static_cast<uint32_t>(width), static_cast<uint32_t>(height));
}

void Backend::createTargets() {
    const uint32_t width = static_cast<uint32_t>(m_renderWidth);
    const uint32_t height = static_cast<uint32_t>(m_renderHeight);
    m_color = m_device->createTexture({.width = width, .height = height, .renderTarget = true});
    m_savedColor =
        m_device->createTexture({.width = width, .height = height, .renderTarget = true});
    m_depth = m_device->createTexture({.format = stratus::TextureFormat::DepthStencil,
                                       .width = width,
                                       .height = height,
                                       .renderTarget = true});
    g_rfRenderState.peekZWidth = width;
    g_rfRenderState.peekZHeight = height;
}

bool Backend::beginFrame() {
    if (!m_device)
        return false;
#if RAINFALL_DEV_MODE
    rainfall::dev::overlayBeginFrame();
#endif
    return true;
}

bool Backend::updateRenderSize() {
    const float aspect = std::max(m_gameAspect.load(), m_baseWidth / m_baseHeight);
    const int width = static_cast<int>(std::lround(m_baseHeight * m_renderScale * aspect));
    const int height = static_cast<int>(m_baseHeight * m_renderScale);
    if (width == m_renderWidth && height == m_renderHeight)
        return false;
    m_renderWidth = width;
    m_renderHeight = height;
    g_rfRenderState.gameWidth = static_cast<int>(m_baseHeight * aspect);
    g_rfRenderState.renderWidth = width;
    g_rfRenderState.renderHeight = height;
    return true;
}

void Backend::applyRenderSize() {
    const float pending = ::s_pendingRenderScale.exchange(-1.0f, std::memory_order_acq_rel);
    if (pending >= 0.0f)
        m_renderScale = std::max(pending, 1.0f);
    if (!updateRenderSize())
        return;
    m_device->destroy(m_color);
    m_device->destroy(m_savedColor);
    m_device->destroy(m_depth);
    destroyTargets(m_blurTargets);
    destroyTargets(m_scratchTargets);
    efbTrimSizes();
#if RF_POST_PROCESSING
    postProcessResize();
#endif
    createTargets();
}

void Backend::endFrame() {
    if (!m_device)
        return;
    rainfall::gpu::FrameData& frame = m_frames[m_writeIndex];
#if RAINFALL_DEV_MODE
    rainfall::dev::frameSnapshotApply(&frame);
    auto* replay = dev::frameReplayBegin();
    const bool merge = !dev::frameSnapshotActive() || (replay && dev::frameExportPath());
#else
    const bool merge = true;
#endif
    rainfall::renderer::helpers::snapshotFrameClearColor(&frame, m_getClearColor);
    const uint32_t recorded = frame.commandCount;
    rainfall::frame::finalizeCommands(&frame);
    const uint32_t merged = merge ? rainfall::frame::mergeCommands(&frame) : 0;
    const uint32_t postMerge = recorded >= merged ? recorded - merged : 0;
    frame.preMergeCommandCount = recorded;
    frame.postMergeCommandCount = postMerge;
    g_rfRenderState.lastPreMergeCount.store(recorded, std::memory_order_relaxed);
    g_rfRenderState.lastDrawCount.store(postMerge, std::memory_order_relaxed);
    g_rfRenderState.lastVertexBytes.store(frame.cpuWriteOffset, std::memory_order_relaxed);

    waitForRender();
    if (m_api != kOpenGl) {
        const int vsync = ::s_pendingVSync.exchange(-1, std::memory_order_acq_rel);
        if (vsync >= 0)
            m_device->setVsync(vsync == 1);
    }
    resizeToWindow();
    applyRenderSize();
#if RAINFALL_DEV_MODE
    rainfall::dev::overlayFreeDrawData(m_overlayDrawData);
    m_overlayDrawData = nullptr;
#endif
    efbCollectRetired();
    collectVertexPages();
    rainfall::texturecache::flushDeferred();
    rainfall::deferred::flushDeferredReleases();

    m_submit = &frame;
    takePokedDepth();
    prepare();
    bool waitForSubmission = false;
#if RAINFALL_DEV_MODE
    rainfall::dev::overlaySetRenderStats(
        g_rfRenderState.lastRenderFrameMs.load(std::memory_order_relaxed),
        g_rfRenderState.lastRenderThreadWaitMs.load(std::memory_order_relaxed),
        postMerge, recorded);
    rainfall::dev::statsEndFrame(recorded, postMerge, frame.cpuWriteOffset,
                                 frame.uniformWriteOffset, rainfall::gpu::kRingBufferSize,
                                 rainfall::gpu::kUniformBufferSize);
    m_overlayDrawData = rainfall::dev::overlayEndFrameUI();
    rainfall::dev::endFrame();
    rainfall::dev::captureEndFrame();
    rainfall::dev::beginFrame();
    rainfall::dev::statsBeginFrame();
    rainfall::dev::captureBeginFrame();
    if (replay)
        m_replay = std::make_unique<FrameReplay>(*m_device, m_renderWidth, m_renderHeight, *replay);
    waitForSubmission = m_replay || rainfall::dev::overlayHasTextureUpdates(m_overlayDrawData);
#endif
    submitFrame(waitForSubmission);

    m_writeIndex = (m_writeIndex + 1) % kFrameCount;
    bool frozen = false;
#if RAINFALL_DEV_MODE
    frozen = rainfall::dev::tweakerGetOverrides()->freezeFrame;
#endif
    if (!frozen)
        rainfall::frame::reset(&m_frames[m_writeIndex]);
    recordFrame(m_frames[m_writeIndex]);
}

void Backend::submitFrame(bool wait) {
    {
        const std::lock_guard lock(m_threadMutex);
        m_pending = true;
        rainfall::renderthread::noteFrameSubmitted();
    }
    m_threadSignal.notify_all();
    if (wait) {
        waitForRender();
#if RAINFALL_DEV_MODE
        m_replay.reset();
#endif
    }
}

void Backend::prepare() {
#if RF_POST_PROCESSING
    const bool hasSceneEffects = postProcessSnapshot();
    m_sceneEnded = false;
#endif
    m_copies.assign(m_submit->efbCopyCount, {});
    for (uint32_t i = 0; i < m_submit->efbCopyCount; i++) {
        const rainfall::gpu::EFBCopyCmd& copy = m_submit->efbCopies[i];
        PreparedCopy& prepared = m_copies[i];
        if (copy.kind == rainfall::efb::kCopyKindSaveColor ||
            copy.kind == rainfall::efb::kCopyKindRestoreColor) {
            prepared.enabled = true;
            continue;
        }
#if RF_POST_PROCESSING
        if (copy.kind == rainfall::efb::kCopyKindSceneEnd) {
            prepared.enabled = hasSceneEffects && !m_sceneEnded;
            m_sceneEnded = true;
            continue;
        }
#endif
        if (!copy.destPtr || copy.kind != rainfall::efb::kCopyKindTexture)
            continue;
        prepared.area = efbRect(copy);
        if (!prepared.area.width || !prepared.area.height)
            continue;
        const uint32_t width = std::lround(copy.dstW * (m_renderWidth / m_baseWidth));
        const uint32_t height = std::lround(copy.dstH * (m_renderHeight / m_baseHeight));
        prepared.target = efbTarget(copy.destPtr, width, height);
        prepared.enabled = bool(prepared.target);
        prepared.width = width;
        prepared.height = height;
        if (copy.isDepth)
            continue;
        efbNoteCtfCopy(copy.destPtr, copy.isCtf);
        if (!prepared.target)
            continue;
        const int radius =
            rainfall::efb::copyBloomBlurRadius(rainfall::renderer::isBloomBlurEnabled(), copy.isCtf,
                                               copy.dstW, copy.dstH, static_cast<u16>(width));
        if (radius <= 0)
            continue;
        prepared.temporary = targetForSize(m_blurTargets, width, height);
        prepared.radius = radius;
    }

    m_commandPages.assign(m_submit->commandCount, {});
    const float resolutionBias =
        rainfall::gpu::resolutionLodBias(m_renderWidth, rainfall::renderer::getGameWidth());
    for (uint32_t i = 0; i < m_submit->commandCount; i++) {
        rainfall::gpu::DrawCommand& command = m_submit->commands[i];
        if (command.vertexCount == 0)
            continue;
        if (command.vertexBufferHandle)
            m_commandPages[i] = vertexPage(command.vertexBufferHandle);
        for (auto& binding : textureBindings(*m_submit, command)) {
            bool clampToEdge = false;
            const void* source = binding.sourceData;
            const bool smallEfbLod = !binding.texture && source && binding.width > 0 &&
                                     efbIsColorCopyDest(source);
            binding.texture = resolveTexture(*m_submit, binding, &clampToEdge);
            if (!binding.sampler && binding.texture)
                binding.sampler = reinterpret_cast<void*>(static_cast<uintptr_t>(
                    samplerFor(binding, rainfall::gpu::drawLodBiasFor(command, resolutionBias),
                               smallEfbLod, clampToEdge)
                        .id));
        }
    }
    resolvePipelines();
    m_previousPages.clear();
}

void Backend::planScratchPasses() {
    m_scratchPasses.assign(m_submit->efbCopyCount, {});
    m_commandColorOnly.assign(m_submit->commandCount, 0);
    const auto isOriginColorCopy = [](const rainfall::gpu::EFBCopyCmd& copy,
                                      const PreparedCopy& prepared) {
        return prepared.enabled && !copy.isDepth && copy.kind == rainfall::efb::kCopyKindTexture &&
               !copy.clear && prepared.area.x == 0 && prepared.area.y == 0;
    };

    for (uint32_t saveIndex = 0; saveIndex < m_submit->efbCopyCount; saveIndex++) {
        const rainfall::gpu::EFBCopyCmd& save = m_submit->efbCopies[saveIndex];
        const PreparedCopy& saveCopy = m_copies[saveIndex];
        if (!isOriginColorCopy(save, saveCopy) || saveCopy.area.width != saveCopy.width ||
            saveCopy.area.height != saveCopy.height ||
            (saveCopy.area.width >= static_cast<uint32_t>(m_renderWidth) &&
             saveCopy.area.height >= static_cast<uint32_t>(m_renderHeight)))
            continue;

        struct Entry {
            uint32_t copyIndex;
            uint32_t first;
            uint32_t until;
            uint32_t width;
            uint32_t height;
            bool clear;
        };
        std::vector<Entry> chain;
        uint32_t cursor = std::min(save.afterCommandIndex, m_submit->commandCount);
        for (uint32_t index = saveIndex + 1; index < m_submit->efbCopyCount; index++) {
            const rainfall::gpu::EFBCopyCmd& copy = m_submit->efbCopies[index];
            const PreparedCopy& prepared = m_copies[index];
            if (!prepared.enabled && !copy.clear)
                continue;
            const uint32_t until = std::min(copy.afterCommandIndex, m_submit->commandCount);
            if (!isOriginColorCopy(copy, prepared) ||
                prepared.area.width > saveCopy.area.width ||
                prepared.area.height > saveCopy.area.height || until <= cursor)
                break;
            bool valid = true;
            bool seenDraw = false;
            bool clear = true;
            for (uint32_t drawIndex = cursor; drawIndex < until; drawIndex++) {
                const rainfall::gpu::DrawCommand& command = m_submit->commands[drawIndex];
                if (command.vertexCount == 0)
                    continue;
                if (command.renderState.depthTest || command.renderState.depthWrite) {
                    valid = false;
                    break;
                }
                if (!seenDraw && command.renderState.blendMode != 0) {
                    if (chain.empty() || chain.back().width != prepared.area.width ||
                        chain.back().height != prepared.area.height) {
                        valid = false;
                        break;
                    }
                    clear = false;
                }
                seenDraw = true;
            }
            if (!valid || !seenDraw)
                break;
            chain.push_back(
                {index, cursor, until, prepared.area.width, prepared.area.height, clear});
            cursor = until;
        }
        if (chain.empty() || cursor >= m_submit->commandCount)
            continue;
        const rainfall::gpu::DrawCommand& restore = m_submit->commands[cursor];
        if (restore.vertexCount == 0 || restore.renderState.blendMode != 0 ||
            restore.renderState.depthTest || restore.renderState.depthWrite)
            continue;
        const auto bindings = textureBindings(*m_submit, restore);
        if (std::none_of(bindings.begin(), bindings.end(), [&](const gpu::TexBinding& binding) {
                return toTexture(binding.texture).id == saveCopy.target.id;
            }))
            continue;
        for (const Entry& entry : chain) {
            const stratus::TextureHandle scratch =
                targetForSize(m_scratchTargets, entry.width, entry.height);
            if (!scratch)
                continue;
            m_scratchPasses[entry.copyIndex] = {scratch, entry.clear};
            std::fill(m_commandColorOnly.begin() + entry.first,
                      m_commandColorOnly.begin() + entry.until, 1);
        }
        saveIndex = chain.back().copyIndex;
    }
}

void Backend::resolvePipelines() {
    planScratchPasses();
    m_resolved.assign(m_submit->commandCount, {});
    const auto resolveMissing = [&] {
        for (uint32_t i = 0; i < m_submit->commandCount; i++) {
            const auto& command = m_submit->commands[i];
            if (m_resolved[i] || !command.vertexCount ||
                (command.vertexBufferHandle && !m_commandPages[i]))
                continue;
            m_resolved[i] = pipelineFor(*m_submit, command, !m_commandColorOnly[i]);
        }
    };
    resolveMissing();
    if (pipelinesWait())
        resolveMissing();
}

void Backend::resetPassBindings() {
    std::fill_n(m_uniformOffsets, stratus::kMaxUniformSlots, kNoOffset);
    m_bound = {};
}

void Backend::beginScenePass(stratus::CommandList& commands, bool clear, const float* color) {
    commands.beginRenderPass({.target = m_color,
                              .clear = clear,
                              .clearColor = {color[0], color[1], color[2], color[3]},
                              .depthStencil = m_depth,
                              .clearDepthStencil = clear,
                              .clearDepth = 0.0f});
    resetPassBindings();
}

void Backend::takePokedDepth() {
    m_pokeRect = {};
    if (!m_submit->pokeZData || !m_submit->pokeZW || !m_submit->pokeZH)
        return;
    m_pokeRect = {m_submit->pokeZX, m_submit->pokeZY, m_submit->pokeZW, m_submit->pokeZH};
    const size_t count = size_t{m_pokeRect.w} * m_pokeRect.h;
    for (size_t i = 0; i < count; i++)
        m_pokeDepths[i] = rainfall::render::efb::gxZ24ToReversedDepth(m_submit->pokeZData[i]);
}

void Backend::uploadPokedDepth(stratus::CommandList& commands) {
    if (!m_pokeRect.w)
        return;
    commands.updateTexture(m_pokeTexture, {.width = m_pokeRect.w, .height = m_pokeRect.h},
                           std::as_bytes(std::span(m_pokeDepths.data(),
                                                   size_t{m_pokeRect.w} * m_pokeRect.h)));
}

void Backend::applyPokedDepth(stratus::CommandList& commands) {
    if (!m_pokeRect.w || !pokeDepthPipeline())
        return;
    const float scaleX = m_renderWidth / m_baseWidth;
    const float scaleY = m_renderHeight / m_baseHeight;
    const float poke[4] = {1.0f / scaleX, 1.0f / scaleY, static_cast<float>(m_pokeRect.x),
                           static_cast<float>(m_pokeRect.y)};
    const int left = std::clamp<int>(std::lround(m_pokeRect.x * scaleX), 0, m_renderWidth);
    const int top = std::clamp<int>(std::lround(m_pokeRect.y * scaleY), 0, m_renderHeight);
    const int right = std::clamp<int>(std::lround((m_pokeRect.x + m_pokeRect.w) * scaleX), left,
                                      m_renderWidth);
    const int bottom = std::clamp<int>(std::lround((m_pokeRect.y + m_pokeRect.h) * scaleY), top,
                                       m_renderHeight);
    const stratus::BufferSlice slice =
        commands.writeTransient(std::as_bytes(std::span(poke)), stratus::BufferUsage::Uniform);
    commands.setPipeline(pokeDepthPipeline());
    commands.setViewport({0.0f, 0.0f, static_cast<float>(m_renderWidth),
                          static_cast<float>(m_renderHeight), 0.0f, 1.0f});
    commands.setScissor(
        {left, top, static_cast<uint32_t>(right - left), static_cast<uint32_t>(bottom - top)});
    commands.setTexture(0, m_pokeTexture);
    commands.setUniformBuffer(kDrawSlot, slice.buffer, slice.offset);
    commands.draw(3);
    m_bound = {};
}

void Backend::uploadScene(stratus::CommandList& commands) {
    const auto upload = [&](const void* data, size_t size, stratus::BufferUsage usage) {
        if (!size)
            return stratus::BufferSlice{};
        return commands.writeTransient(std::span(static_cast<const std::byte*>(data), size), usage);
    };
    m_vertices = upload(m_submit->cpuBuffer, m_submit->cpuWriteOffset, stratus::BufferUsage::Vertex);
    m_indices = upload(m_submit->cpuIndexBuffer, m_submit->indexWriteOffset,
                       stratus::BufferUsage::Index);
    m_uniforms = upload(m_submit->uniformBuffer, m_submit->uniformWriteOffset,
                        stratus::BufferUsage::Uniform);
}

void Backend::render(stratus::CommandList& commands) {
    uploadScene(commands);
    uploadPokedDepth(commands);
#if RAINFALL_DEV_MODE
    if (m_replay) {
        for (uint32_t i = 0; i < m_copies.size(); ++i) {
            const PreparedCopy& copy = m_copies[i];
            if (copy.target)
                m_replay->save(commands, copy.target, copy.width, copy.height);
            if (m_submit->efbCopies[i].kind == rainfall::efb::kCopyKindSaveColor)
                m_replay->save(commands, m_savedColor, m_renderWidth, m_renderHeight);
        }
        m_replay->record(commands, [&](stratus::CommandList& scene) {
            renderScene(scene);
            return m_color;
        });
    } else
#endif
    {
        renderScene(commands);
    }
    readDepthSamples(commands);
    readScreenshot(commands);
    if (m_headless)
        return;

    rainfall::renderer::helpers::ViewportRect window;
    rainfall::renderer::helpers::applyLetterbox(m_width, m_height, m_gameAspect.load(), &window);
    const bool black = m_submit->viBlack != 0;
    if (black || window.x || window.y || window.width != m_width || window.height != m_height) {
        commands.beginRenderPass({.clearColor = {0.0f, 0.0f, 0.0f, 1.0f}});
        commands.endRenderPass();
    }
    if (black)
        return;
    stratus::TextureHandle presented = m_color;
#if RF_POST_PROCESSING
    postProcessRun(commands, presented, m_depth, static_cast<uint32_t>(m_renderWidth),
                   static_cast<uint32_t>(m_renderHeight),
                   m_sceneEnded ? PostProcessStage::Frame : PostProcessStage::Everything);
#endif
    commands.blit({.source = presented,
                   .targetArea = {window.x, window.y, static_cast<uint32_t>(window.width),
                                  static_cast<uint32_t>(window.height)},
                   .flipX = m_submit->mirrorMode != 0});
}

void Backend::renderScene(stratus::CommandList& commands) {
    beginScenePass(commands, true, m_submit->clearColor);
    applyPokedDepth(commands);

    bool sceneOpen = true;
    const auto resumeScene = [&] {
        if (sceneOpen)
            return;
        beginScenePass(commands, false, m_submit->clearColor);
        sceneOpen = true;
    };

    uint32_t next = 0;
    for (uint32_t i = 0; i < m_submit->efbCopyCount; i++) {
        const rainfall::gpu::EFBCopyCmd& copy = m_submit->efbCopies[i];
        if (!m_copies[i].enabled && !copy.clear)
            continue;
        const uint32_t until = std::min(copy.afterCommandIndex, m_submit->commandCount);
        const ScratchPass scratch = i < m_scratchPasses.size() ? m_scratchPasses[i] : ScratchPass{};
        if (until > next) {
            if (scratch.target) {
                if (sceneOpen)
                    commands.endRenderPass();
                sceneOpen = false;
                commands.beginRenderPass({.target = scratch.target, .clear = scratch.clear});
                resetPassBindings();
                drawRange(commands, next, until);
                commands.endRenderPass();
            } else {
                resumeScene();
                drawRange(commands, next, until);
            }
            next = until;
        }
        if (m_copies[i].enabled) {
            if (sceneOpen)
                commands.endRenderPass();
            sceneOpen = false;
            if (!copy.clear && copy.isDepth && i + 1 < m_submit->efbCopyCount) {
                const rainfall::gpu::EFBCopyCmd& nextCopy = m_submit->efbCopies[i + 1];
                const PreparedCopy& a = m_copies[i];
                const PreparedCopy& b = m_copies[i + 1];
                if (b.enabled && !nextCopy.isDepth && nextCopy.kind == rainfall::efb::kCopyKindTexture &&
                    nextCopy.afterCommandIndex == copy.afterCommandIndex && !b.radius &&
                    a.area.x == b.area.x && a.area.y == b.area.y && a.area.width == b.area.width &&
                    a.area.height == b.area.height && a.width == b.width && a.height == b.height &&
                    a.target.id != b.target.id && depthColorCopyPipeline()) {
                    copyDepth(commands, a, &b, nextCopy.nearestFilter != 0);
                    ++i;
                    if (nextCopy.clear) {
                        resumeScene();
                        clearArea(commands, nextCopy);
                    }
                    continue;
                }
            }
            copyEfb(commands, i, scratch.target);
        }
        if (copy.clear) {
            resumeScene();
            clearArea(commands, copy);
        }
    }
    if (next < m_submit->commandCount) {
        resumeScene();
        drawRange(commands, next, m_submit->commandCount);
    }
    if (sceneOpen)
        commands.endRenderPass();
}

void Backend::clearArea(stratus::CommandList& commands, const rainfall::gpu::EFBCopyCmd& copy) {
    const stratus::Rect area = efbRect(copy);
    if (!area.width || !area.height || !clearPipeline())
        return;
    const float color[4] = {copy.clearR / 255.0f, copy.clearG / 255.0f, copy.clearB / 255.0f,
                            copy.clearA / 255.0f};
    const stratus::BufferSlice slice =
        commands.writeTransient(std::as_bytes(std::span(color)), stratus::BufferUsage::Uniform);
    commands.setPipeline(clearPipeline());
    commands.setViewport({0.0f, 0.0f, static_cast<float>(m_renderWidth),
                          static_cast<float>(m_renderHeight), 0.0f, 1.0f});
    commands.setScissor(area);
    commands.setUniformBuffer(kDrawSlot, slice.buffer, slice.offset);
    commands.draw(3);
    m_uniformOffsets[kDrawSlot] = kNoOffset;
    m_bound = {};
}

stratus::Rect Backend::efbRect(const rainfall::gpu::EFBCopyCmd& copy) const {
    const float scaleX = m_renderWidth / m_baseWidth;
    const float scaleY = m_renderHeight / m_baseHeight;
    const int left = std::clamp<int>(std::lround(copy.srcX * scaleX), 0, m_renderWidth);
    const int top = std::clamp<int>(std::lround(copy.srcY * scaleY), 0, m_renderHeight);
    const int right =
        std::clamp<int>(std::lround((copy.srcX + copy.srcW) * scaleX), left, m_renderWidth);
    const int bottom =
        std::clamp<int>(std::lround((copy.srcY + copy.srcH) * scaleY), top, m_renderHeight);
    return {left, top, static_cast<uint32_t>(right - left), static_cast<uint32_t>(bottom - top)};
}

void Backend::copyEfb(stratus::CommandList& commands, uint32_t index,
                      stratus::TextureHandle colorSource) {
    const rainfall::gpu::EFBCopyCmd& copy = m_submit->efbCopies[index];
    if (copy.kind == rainfall::efb::kCopyKindSaveColor) {
        commands.blit({.source = m_color, .target = m_savedColor});
        return;
    }
    if (copy.kind == rainfall::efb::kCopyKindRestoreColor) {
        commands.blit({.source = m_savedColor, .target = m_color});
        return;
    }
#if RF_POST_PROCESSING
    if (copy.kind == rainfall::efb::kCopyKindSceneEnd) {
        postProcessRun(commands, m_color, m_depth, static_cast<uint32_t>(m_renderWidth),
                       static_cast<uint32_t>(m_renderHeight), PostProcessStage::Scene);
        return;
    }
#endif
    const PreparedCopy& prepared = m_copies[index];
    if (copy.isDepth) {
        copyDepth(commands, prepared);
        return;
    }
    const stratus::TextureHandle source = colorSource ? colorSource : m_color;
    const bool directBlur = prepared.radius > 0 && prepared.temporary && blurPipeline() &&
                            prepared.area.width == prepared.width &&
                            prepared.area.height == prepared.height;
    if (directBlur) {
        blurCopy(commands, prepared, source, prepared.area.x, prepared.area.y);
        return;
    }
    commands.blit(
        {.source = source,
         .target = prepared.target,
         .sourceArea = prepared.area,
         .filter = copy.nearestFilter ? stratus::Filter::Nearest : stratus::Filter::Linear});
    blurCopy(commands, prepared, prepared.target, 0, 0);
}

void Backend::copyDepth(stratus::CommandList& commands, const PreparedCopy& copy,
                        const PreparedCopy* colorCopy, bool nearestColor) {
    const stratus::PipelineHandle pipeline =
        colorCopy ? depthColorCopyPipeline() : depthCopyPipeline();
    if (!pipeline)
        return;
    const float width = static_cast<float>(m_renderWidth);
    const float height = static_cast<float>(m_renderHeight);
    const stratus::Rect& area = copy.area;
    const float parameters[6] = {area.x / width,
                                 area.y / height,
                                 area.width / width,
                                 area.height / height,
                                 static_cast<float>(copy.width),
                                 static_cast<float>(copy.height)};
    const stratus::BufferSlice slice = commands.writeTransient(std::as_bytes(std::span(parameters)),
                                                               stratus::BufferUsage::Uniform);
    const stratus::TextureHandle extra = colorCopy ? colorCopy->target : stratus::TextureHandle{};
    commands.beginRenderPass(
        {.target = copy.target,
         .extraTargets = colorCopy ? std::span(&extra, 1) : std::span<const stratus::TextureHandle>{}});
    commands.setPipeline(pipeline);
    commands.setTexture(0, m_depth);
    commands.setSampler(0, m_nearest);
    if (colorCopy) {
        commands.setTexture(1, m_color);
        commands.setSampler(1, nearestColor ? m_nearest : m_linear);
    }
    commands.setUniformBuffer(0, slice.buffer, slice.offset);
    commands.draw(3);
    commands.endRenderPass();
}

void Backend::blurCopy(stratus::CommandList& commands, const PreparedCopy& copy,
                       stratus::TextureHandle firstSource, int originX, int originY) {
    if (!copy.radius || !copy.temporary)
        return;
    const stratus::PipelineHandle pipeline = blurPipeline();
    if (!pipeline)
        return;
    const auto pass = [&](stratus::TextureHandle source, stratus::TextureHandle target, int x, int y,
                          int ox, int oy) {
        const int parameters[8] = {x, y, copy.radius, 0, ox, oy, static_cast<int>(copy.width),
                                   static_cast<int>(copy.height)};
        commands.beginRenderPass({.target = target});
        commands.setPipeline(pipeline);
        commands.setTexture(0, source);
        commands.setSampler(0, m_linear);
        commands.setConstants(std::as_bytes(std::span(parameters)));
        commands.draw(3);
        commands.endRenderPass();
    };
    pass(firstSource, copy.temporary, 1, 0, originX, originY);
    pass(copy.temporary, copy.target, 0, 1, 0, 0);
}

stratus::TextureHandle Backend::targetForSize(
    std::unordered_map<uint64_t, stratus::TextureHandle>& cache, uint32_t width, uint32_t height) {
    const uint64_t key = static_cast<uint64_t>(height) << 32 | width;
    stratus::TextureHandle& texture = cache[key];
    if (!texture)
        texture = m_device->createTexture({.width = width, .height = height, .renderTarget = true});
    return texture;
}

void Backend::destroyTargets(std::unordered_map<uint64_t, stratus::TextureHandle>& cache) {
    for (const auto& [size, texture] : cache)
        m_device->destroy(texture);
    cache.clear();
}

void Backend::bindUniform(stratus::CommandList& commands, uint32_t slot, uint32_t offset) {
    if (offset == kNoOffset || m_uniformOffsets[slot] == offset)
        return;
    commands.setUniformBuffer(slot, m_uniforms.buffer, m_uniforms.offset + offset);
    m_uniformOffsets[slot] = offset;
}

void Backend::drawRange(stratus::CommandList& commands, uint32_t first, uint32_t last) {
    const float scaleX = m_renderWidth / m_baseWidth;
    const float scaleY = m_renderHeight / m_baseHeight;
    const float width = static_cast<float>(m_renderWidth);
    const float height = static_cast<float>(m_renderHeight);

    for (uint32_t i = first; i < last; i++) {
        const rainfall::gpu::DrawCommand& command = m_submit->commands[i];
        if (command.vertexCount == 0 || !m_resolved[i])
            continue;
        const bool triangles = command.primitiveType == rainfall::backend::kTrianglelist ||
                               command.primitiveType == rainfall::backend::kTrianglestrip;
        if (triangles && (command.renderState.cullMode & 3u) == 3u)
            continue;

        if (m_bound.pipeline != m_resolved[i].id) {
            commands.setPipeline(m_resolved[i]);
            m_bound.pipeline = m_resolved[i].id;
#if RAINFALL_DEV_MODE
            rainfall::dev::statsRecordPipelineSwitch();
#endif
        }

        const rainfall::gpu::Viewport& view = command.viewport;
        stratus::Viewport viewport = {0.0f, 0.0f, width, height, 0.0f, 1.0f};
        if (view.w > 0 && view.h > 0)
            viewport = {(view.x - kRasterOffset) * scaleX,
                        (view.y - kRasterOffset) * scaleY,
                        view.w * scaleX,
                        view.h * scaleY,
                        1.0f - view.maxDepth,
                        1.0f - view.minDepth};
        if (std::memcmp(&m_bound.viewport, &viewport, sizeof(viewport)) != 0) {
            commands.setViewport(viewport);
            m_bound.viewport = viewport;
        }

        const rainfall::gpu::Scissor& scissor = command.scissor;
        int left = 0, top = 0, right = m_renderWidth, bottom = m_renderHeight;
        if (scissor.w > 0 && scissor.h > 0) {
            left = std::clamp<int>(std::lround(scissor.x * scaleX), 0, m_renderWidth);
            top = std::clamp<int>(std::lround(scissor.y * scaleY), 0, m_renderHeight);
            right =
                std::clamp<int>(std::lround((scissor.x + scissor.w) * scaleX), left, m_renderWidth);
            bottom =
                std::clamp<int>(std::lround((scissor.y + scissor.h) * scaleY), top, m_renderHeight);
        }
        if (right == left || bottom == top)
            continue;
        const stratus::Rect clip = {left, top, static_cast<uint32_t>(right - left),
                                    static_cast<uint32_t>(bottom - top)};
        if (std::memcmp(&m_bound.scissor, &clip, sizeof(clip)) != 0) {
            commands.setScissor(clip);
            m_bound.scissor = clip;
        }

        bindUniform(commands, kDrawSlot, command.drawVtxUniformOffset);
        bindUniform(commands, kStateSlot, command.stateVtxUniformOffset);
        bindUniform(commands, kBoneSlot, command.boneVtxUniformOffset);
        bindUniform(commands, kFragmentSlot, command.fragUniformOffset);
        bindUniform(commands, kPaletteSlot, command.fragPaletteUniformOffset);

        const auto bindings = textureBindings(*m_submit, command);
        bool texturesChanged = false;
        for (uint32_t t = 0; t < kMaxBindings; t++) {
            const bool used = t < bindings.size();
            const stratus::TextureHandle texture =
                used ? toTexture(bindings[t].texture) : stratus::TextureHandle{};
            const stratus::SamplerHandle sampler = {
                used ? static_cast<uint32_t>(reinterpret_cast<uintptr_t>(bindings[t].sampler)) : 0};
            if (m_bound.textures[t] != texture.id) {
                texturesChanged = true;
                commands.setTexture(t, texture);
                m_bound.textures[t] = texture.id;
            }
            if (m_bound.samplers[t] != sampler.id) {
                commands.setSampler(t, sampler);
                m_bound.samplers[t] = sampler.id;
            }
        }
#if RAINFALL_DEV_MODE
        if (texturesChanged)
            rainfall::dev::statsRecordTextureSwitch();
#else
        (void)texturesChanged;
#endif

        const stratus::BufferHandle page = m_commandPages[i];
        const stratus::BufferHandle vertices = page ? page : m_vertices.buffer;
        const uint32_t base = page ? 0 : m_vertices.offset;
        const uint32_t start = command.indexCount > 0 ? base : base + command.vertexOffset;
        if (m_bound.vertexBuffer != vertices.id || m_bound.vertexOffset != start) {
            commands.setVertexBuffer(0, vertices, start);
            m_bound.vertexBuffer = vertices.id;
            m_bound.vertexOffset = start;
        }
        if (command.indexCount > 0) {
            if (!m_bound.indexed) {
                commands.setIndexBuffer(m_indices.buffer, stratus::IndexType::Uint32,
                                        m_indices.offset);
                m_bound.indexed = true;
            }
            commands.drawIndexed(command.indexCount, 1, command.indexOffset / 4);
        } else {
            commands.draw(command.vertexCount);
        }
    }
}

bool Backend::processEvents() {
    if (!m_device)
        return false;
    if (!m_ownsWindow)
        return true;
    return rainfall::window::pollEvent(
        [](void* event, void* userdata) {
            auto* backend = static_cast<Backend*>(userdata);
#if RAINFALL_DEV_MODE
            rainfall::dev::overlayProcessEvent(static_cast<SDL_Event*>(event));
#endif
            if (backend->m_onEvent)
                backend->m_onEvent(event);
        },
        this);
}

#if RAINFALL_DEV_MODE
bool Backend::pipelinesReady() const {
    for (u32 i = 0; i < m_submit->commandCount; ++i) {
        const auto& draw = m_submit->commands[i];
        if (draw.vertexCount && draw.shaderHash && !m_resolved[i])
            return false;
    }
    return true;
}

bool Backend::exportFrame(const char* path) {
    FrameArchive archive;
    archive.info.width = m_renderWidth;
    archive.info.height = m_renderHeight;
    archive.info.baseWidth = m_baseWidth;
    archive.info.baseHeight = m_baseHeight;
    archive.info.pixelHash = dev::frameReplayResult().pixelHash;
    archive.info.recorded = m_submit->preMergeCommandCount;
    archive.info.merged = m_submit->postMergeCommandCount;
    archive.info.poke = m_pokeRect;
    archive.depths.assign(m_pokeDepths.begin(), m_pokeDepths.begin() + size_t(m_pokeRect.w) * m_pokeRect.h);
    std::copy_n(m_submit->clearColor, 4, archive.info.clearColor);
    archive.prepared = m_copies;
    for (u32 i = 0; i < m_copies.size(); ++i) {
        const auto kind = m_submit->efbCopies[i].kind;
        if (kind == efb::kCopyKindRestoreColor)
            archive.savedColor = m_savedColor;
        if (kind == efb::kCopyKindSceneEnd && m_copies[i].enabled) {
            logging::error("replay", "Disable scene post-processing before exporting");
            return false;
        }
    }
    if (!pipelinesReady() || !archive.write(path, *m_device, *m_replay, *m_submit, m_commandPages))
        return false;
    m_replay->markExported();
    return true;
}

bool Backend::replayFile(const char* path, bool sustained) {
    if (!m_headless || m_submit)
        return false;
    FrameArchive archive;
    gpu::FrameData frame = {};
    if (!archive.read(path, *m_device, frame)) {
        logging::error("replay", "Invalid or incompatible frame: %s", path);
        return false;
    }
    m_baseWidth = archive.info.baseWidth;
    m_baseHeight = archive.info.baseHeight;
    m_renderWidth = archive.info.width;
    m_renderHeight = archive.info.height;
    m_device->destroy(m_color);
    m_device->destroy(m_depth);
    m_device->destroy(m_savedColor);
    createTargets();
    if (archive.savedColor) {
        m_device->destroy(m_savedColor);
        m_savedColor = archive.savedColor;
    }
    m_pokeRect = archive.info.poke;
    m_pokeDepths = std::move(archive.depths);
    m_copies = std::move(archive.prepared);
    m_commandPages = std::move(archive.pages);
    m_submit = &frame;
    resolvePipelines();
    if (!pipelinesReady()) {
        logging::error("replay", "Failed to resolve frame pipelines");
        m_submit = nullptr;
        return false;
    }
    dev::frameReplayRequest();
    auto* result = dev::frameReplayBegin();
    m_replay = std::make_unique<FrameReplay>(*m_device, m_renderWidth, m_renderHeight, *result,
                                             sustained);
    submitFrame(true);
    m_submit = nullptr;
    if (!result->samples || result->pixelHash != archive.info.pixelHash) {
        result->samples = 0;
        logging::error("replay", "Frame does not match the exported pixel hash");
        return false;
    }
    return true;
}
#endif

Backend s_backend;

}  // namespace
}  // namespace rainfall::stratusgpu

namespace rainfall::backend {
IRFBackend* createStratus(Choice choice) {
#ifdef __APPLE__
    (void)choice;
    rainfall::stratusgpu::s_backend.useApi(stratus::Backend::Metal);
#else
    rainfall::stratusgpu::s_backend.useApi(choice == Choice::Opengl  ? rainfall::stratusgpu::kOpenGl :
                                           choice == Choice::D3d12 ? stratus::Backend::D3D12 :
                                                                     stratus::Backend::Vulkan);
#endif
    return &rainfall::stratusgpu::s_backend;
}
}  // namespace rainfall::backend

void* rainfall::renderer::getDevice() {
    return rainfall::stratusgpu::s_backend.device();
}
void* rainfall::renderer::getQueue() {
    return nullptr;
}

#if RAINFALL_DEV_MODE
bool rainfall::dev::replayFrameFile(const char* path, bool sustained) {
    return rainfall::stratusgpu::s_backend.replayFile(path, sustained);
}
#endif
