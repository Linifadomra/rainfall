#pragma once

#ifndef RAINFALL_BACKEND_H
#define RAINFALL_BACKEND_H

#include "dolphin/types.h"
#include "rainfall/window.h"
#include "rainfall/rf_export.h"
#include <atomic>

namespace rainfall::gpu {
struct FrameData;
struct RenderState;
struct Viewport;
struct Scissor;
struct TexBinding;
} // namespace rainfall::gpu
namespace rainfall::shader {
struct Config;
} // namespace rainfall::shader
namespace rainfall {
class Window;
} // namespace rainfall
class IRFTexturePackBackend;

namespace rainfall::gpu {
using Handle = u64;
} // namespace rainfall::gpu

namespace rainfall {
using ScreenshotCallback = void (*)(const unsigned char* rgba, int width, int height, void* user);
} // namespace rainfall

namespace rainfall::gpu {
inline constexpr rainfall::gpu::Handle kHandleNull = ((rainfall::gpu::Handle)0);
} // namespace rainfall::gpu

namespace rainfall {
using PrimitiveType = u8;
} // namespace rainfall
namespace rainfall::backend {
inline constexpr int kTrianglelist = 0;
inline constexpr int kTrianglestrip = 1;
inline constexpr int kLinelist = 2;
inline constexpr int kLinestrip = 3;
inline constexpr int kPointlist = 4;
} // namespace rainfall::backend

namespace rainfall::backend {
enum class Kind {
    None = 0,
    Sdl3gpu = 1,
    Opengl = 2,
    Deko3d = 3,
    Stratus = 4,
};
} // namespace rainfall::backend

namespace rainfall::backend {
enum class Choice {
    Auto = 0,
    Sdl3gpu = 1,
    Opengl = 2,
    Deko3d = 3,
};
} // namespace rainfall::backend

namespace rainfall::backend {
struct InitParams {
    int gameWidth;
    int gameHeight;
    int windowWidth;
    int windowHeight;
    float renderScale;
    rainfall::WindowMode windowMode;
    const char* windowTitle;
    const char* gpuDriver;
    const char* shaderCacheDir;
    rainfall::Window* window;

    void (*getClearColor)(float* r, float* g, float* b, float* a);
    void (*onEvent)(void* sdlEvent);
    void* onDepthEFBCopy;

    void* onSwapchainOverlay;

    void (*onGLPresentOverlay)(int fbWidth, int fbHeight);

    void (*onDeko3dPresentOverlay)(void* colorTargetView, int fbWidth, int fbHeight);

    void (*onStratusPresentOverlay)(void* commandList, int fbWidth, int fbHeight);

    void (*onRenderThreadStart)(void* userData);
    void* renderThreadUserData;
};
} // namespace rainfall::backend

class IRFBackend {
public:
    rainfall::backend::Kind kind;
    const char*   name;
    bool          reversedDepth = false;
    bool          lodBiasInShader = false;

    virtual ~IRFBackend() = default;

    virtual bool init(const rainfall::backend::InitParams* params) = 0;
    virtual void shutdown() = 0;
    virtual bool beginFrame() = 0;
    virtual void endFrame() = 0;
    virtual bool processEvents() = 0;

    virtual rainfall::gpu::Handle textureCreate(u16 width, u16 height,
                                      const u8* rgbaData, int numLevels) = 0;
    virtual void textureDestroy(rainfall::gpu::Handle tex) = 0;
    virtual void textureFlushUploads() = 0;

    virtual rainfall::gpu::Handle samplerGetOrCreate(u8 wrapS, u8 wrapT,
                                           u8 minFilter, u8 magFilter,
                                           f32 lodBias, u8 maxAniso,
                                           f32 minLOD = 0.0f, f32 maxLOD = 16.0f) = 0;

    virtual bool shaderGetOrCreate(u64 hash, const rainfall::shader::Config* config,
                                   rainfall::gpu::Handle* outVS, rainfall::gpu::Handle* outFS,
                                   u32* outNumSamplers) = 0;
    virtual void shaderInit() = 0;
    virtual void shaderShutdown() = 0;
    virtual void shaderPrecompile() = 0;

    virtual rainfall::gpu::Handle efbGetOrCreate(const void* destPtr,
                                       u16 w, u16 h, u8 isDepth) = 0;
    virtual rainfall::gpu::Handle efbLookup(const void* destPtr, u16 w, u16 h) = 0;
    virtual rainfall::gpu::Handle efbLookupEx(const void* destPtr, u16 w, u16 h, int* outIsColorCopy) {
        rainfall::gpu::Handle handle = efbLookup(destPtr, w, h);
        if (outIsColorCopy)
            *outIsColorCopy = (handle != rainfall::gpu::kHandleNull) ? efbIsColorCopy(destPtr) : 0;
        return handle;
    }
    virtual int  efbIsKnownDest(const void* destPtr) = 0;
    virtual int  efbIsColorCopy(const void* destPtr) { (void)destPtr; return 0; }
    virtual bool supportsDepthAwareRefraction() { return false; }
    virtual void efbCopyCleanup() = 0;
    virtual void efbFlushDeferredDestroy() = 0;

    virtual bool allocPersistentVertices(const void* data, u32 size,
                                         u64* outBufferHandle, u32* outOffset) = 0;
    virtual void resetPersistentVertices() = 0;
    virtual void flushDrawCommands(rainfall::gpu::FrameData* frame) = 0;
    virtual void flushDrawCommandRange(rainfall::gpu::FrameData* frame,
                                       u32 startCmd, u32 endCmd) = 0;
    virtual u64  hashPipelineKey(u64 shaderHash, u8 primType,
                                 const rainfall::gpu::RenderState* renderState) = 0;

    virtual void setWindowViewport(int x, int y, int w, int h) = 0;
    virtual void setGameAspectRatio(float aspect) = 0;

    virtual bool depthIsSampleable() = 0;
    virtual bool hasStencil() = 0;

    virtual float* getCPUDepthBuffer() = 0;
    virtual u32    getDepthBufferWidth() = 0;
    virtual u32    getDepthBufferHeight() = 0;

    virtual void getStats(u32* drawCount, u32* preMergeCount,
                          u32* vertexBytes) = 0;

    virtual rainfall::gpu::Handle getNativeDevice() = 0;

    virtual IRFTexturePackBackend* texturePackBackend() { return nullptr; }

    virtual bool requestScreenshot(rainfall::ScreenshotCallback callback, void* user) {
        (void)callback; (void)user;
        return false;
    }

    virtual void setCustomHLSLSource(const char* source) = 0;
    virtual void precompileCustomHLSL(const char* source) = 0;
    virtual void setCustomHLSLSources(const char* vsSource, const char* fsSource) = 0;
    virtual void precompileCustomHLSLSources(const char* vsSource, const char* fsSource) = 0;
};

namespace rainfall {
struct RendererSharedState {
    int gameWidth, gameHeight;
    int windowWidth, windowHeight;
    int renderWidth, renderHeight;
    int viewportX, viewportY, viewportWidth, viewportHeight;
    float gameAspectRatio;

    std::atomic<u32> lastDrawCount;
    std::atomic<u32> lastPreMergeCount;
    std::atomic<u32> lastVertexBytes;
    std::atomic<float> lastRenderFrameMs;
    std::atomic<float> lastGameThreadWaitMs;
    std::atomic<float> lastRenderThreadWaitMs;
    std::atomic<u32> lastGameThreadWaitCount;

    bool initialized;
    char backendName[32];
    bool depthIsSampleable;
    bool hasStencil;

    float* cpuDepthBuffer;
    u32 peekZWidth;
    u32 peekZHeight;
    u32 peekZSparseCount;
    u32 peekZSparsePx[64];
    u32 peekZSparsePyTop[64];
    float peekZSparseDepth[64];

    struct rainfall::gpu::FrameData* frameData;
};
} // namespace rainfall

RF_EXPORT extern rainfall::RendererSharedState g_rfRenderState;

namespace rainfall::renderer {
RF_EXPORT u32 getResourceGeneration();
RF_EXPORT void bumpResourceGeneration();
void publishDepthSamples(u32 count, const s16* px, const s16* py,
                                   const float* depth);
u32 copyPublishedDepthSamples(u32 capacity, u32* px, u32* py,
                                        float* depth);
void resetDepthCache();
} // namespace rainfall::renderer

RF_EXPORT extern IRFBackend* g_rfBackend;

extern std::atomic<int> s_pendingVSync;
extern std::atomic<float> s_pendingRenderScale;

namespace rainfall::backend {
RF_EXPORT IRFBackend* createSDL3();
RF_EXPORT IRFBackend* createStratus(bool useOpenGL);
RF_EXPORT IRFBackend* createDeko3d();
} // namespace rainfall::backend

namespace rainfall::backend {
RF_EXPORT IRFBackend* backendSelect(Choice choice,
                                      const InitParams* params);
} // namespace rainfall::backend

#endif
