#include "rainfall/render/backend.h"
#include "rainfall/render/gpu/gpu_pipeline.h"
#include "backend_sdlgpu_internal.h"
#include <SDL3/SDL.h>
#include <cstring>

namespace rainfall::gpu {
bool shaderGetOrCreate(u64 hash, const void* config,
                                        SDL_GPUShader** outVS, SDL_GPUShader** outFS,
                                        u32* outNumSamplers);
void shaderInit(SDL_GPUDevice* device);
void shaderShutdown();
void setCustomHLSLSourceSDL(const char* source);
void setCustomHLSLSourcesSDL(const char* vsSource, const char* fsSource);
void shaderPrecompileCustomHLSLSDL(const char* customVS, const char* customFS);
void shaderPrecompile();
} // namespace rainfall::gpu


namespace rainfall::texturepack {
IRFTexturePackBackend* createBackendSDL3();
} // namespace rainfall::texturepack


namespace rainfall::backend {
class SDL final : public IRFBackend {
public:
    SDL() { kind = Kind::Sdl3gpu; name = "sdl3gpu"; reversedDepth = true; }

    bool init(const rainfall::backend::InitParams* params) override {
        if (!rainfall::sdlgpu::rendererInit(params))
            return false;
        lodBiasInShader = (strcmp(g_rfRenderState.backendName, "metal") == 0);
        return true;
    }
    void shutdown() override { rainfall::sdlgpu::rendererShutdown(); }
    bool beginFrame() override { return rainfall::sdlgpu::rendererBeginFrame(); }
    void endFrame() override { rainfall::sdlgpu::rendererEndFrame(); }
    bool processEvents() override { return rainfall::sdlgpu::rendererProcessEvents(); }

    rainfall::gpu::Handle textureCreate(u16 w, u16 h, const u8* rgbaData, int numLevels) override {
        return (rainfall::gpu::Handle)(uintptr_t)rainfall::gpu::textureCreate(w, h, rgbaData, numLevels);
    }
    void textureDestroy(rainfall::gpu::Handle tex) override {
        rainfall::gpu::textureDestroy((SDL_GPUTexture*)(uintptr_t)tex);
    }
    void textureFlushUploads() override { rainfall::gpu::textureFlushUploads(); }

    rainfall::gpu::Handle samplerGetOrCreate(u8 wrapS, u8 wrapT, u8 minFilter, u8 magFilter,
                                   f32 lodBias, u8 maxAniso,
                                   f32 minLOD, f32 maxLOD) override {
        return (rainfall::gpu::Handle)(uintptr_t)rainfall::gpu::samplerGetOrCreate(
            wrapS, wrapT, minFilter, magFilter, lodBias, maxAniso, minLOD, maxLOD);
    }

    bool shaderGetOrCreate(u64 hash, const rainfall::shader::Config* config,
                           rainfall::gpu::Handle* outVS, rainfall::gpu::Handle* outFS,
                           u32* outNumSamplers) override {
        SDL_GPUShader* vs = nullptr;
        SDL_GPUShader* fs = nullptr;
        bool ok = rainfall::gpu::shaderGetOrCreate(hash, config, &vs, &fs, outNumSamplers);
        if (outVS) *outVS = (rainfall::gpu::Handle)(uintptr_t)vs;
        if (outFS) *outFS = (rainfall::gpu::Handle)(uintptr_t)fs;
        return ok;
    }
    void shaderInit() override { rainfall::gpu::shaderInit(rainfall::gpu::getDevice()); }
    void shaderShutdown() override { rainfall::gpu::shaderShutdown(); }
    void shaderPrecompile() override { rainfall::gpu::shaderPrecompile(); }

    rainfall::gpu::Handle efbGetOrCreate(const void* destPtr, u16 w, u16 h, u8 isDepth) override {
        return (rainfall::gpu::Handle)(uintptr_t)rainfall::gpu::efbGetOrCreateTexture(
            rainfall::gpu::getDevice(), destPtr, w, h, isDepth);
    }
    rainfall::gpu::Handle efbLookup(const void* destPtr, u16 w, u16 h) override {
        return (rainfall::gpu::Handle)(uintptr_t)rainfall::gpu::efbLookupTexture(destPtr, w, h);
    }
    rainfall::gpu::Handle efbLookupEx(const void* destPtr, u16 w, u16 h, int* outIsColorCopy) override {
        return (rainfall::gpu::Handle)(uintptr_t)rainfall::gpu::efbLookupTextureEx(destPtr, w, h, outIsColorCopy);
    }
    int efbIsKnownDest(const void* destPtr) override {
        return rainfall::gpu::efbIsKnownDest(destPtr);
    }
    int efbIsColorCopy(const void* destPtr) override {
        return rainfall::gpu::efbIsColorCopyDest(destPtr);
    }
    bool supportsDepthAwareRefraction() override {
        return rainfall::sdlgpu::supportsDepthAwareRefraction();
    }
    void efbCopyCleanup() override { rainfall::gpu::efbCopyCleanup(); }
    void efbFlushDeferredDestroy() override { rainfall::gpu::efbFlushDeferredDestroy(); }

    bool allocPersistentVertices(const void* data, u32 size,
                                 u64* outBufferHandle, u32* outOffset) override {
        return rainfall::sdlgpu::allocPersistentVertices(data, size, outBufferHandle, outOffset);
    }
    void resetPersistentVertices() override {
        rainfall::sdlgpu::resetPersistentVertices(nullptr);
    }
    void flushDrawCommands(rainfall::gpu::FrameData* frame) override { (void)frame; }
    void flushDrawCommandRange(rainfall::gpu::FrameData* frame, u32 startCmd, u32 endCmd) override {
        (void)frame; (void)startCmd; (void)endCmd;
    }
    u64 hashPipelineKey(u64 shaderHash, u8 primType,
                        const rainfall::gpu::RenderState* renderState) override {
        return rainfall::gpu::hashPipelineKey(shaderHash, primType, renderState);
    }

    void setWindowViewport(int x, int y, int w, int h) override {
        rainfall::gpu::setWindowViewport(x, y, w, h);
    }
    void setGameAspectRatio(float aspect) override {
        rainfall::sdlgpu::setGameAspectRatio(aspect);
    }

    bool requestScreenshot(rainfall::ScreenshotCallback callback, void* user) override {
        return rainfall::sdlgpu::requestScreenshot(callback, user);
    }

    bool depthIsSampleable() override { return g_rfRenderState.depthIsSampleable; }
    bool hasStencil() override { return g_rfRenderState.hasStencil; }

    float* getCPUDepthBuffer() override { return g_rfRenderState.cpuDepthBuffer; }
    u32 getDepthBufferWidth() override  { return g_rfRenderState.peekZWidth; }
    u32 getDepthBufferHeight() override { return g_rfRenderState.peekZHeight; }

    void getStats(u32* drawCount, u32* preMergeCount, u32* vertexBytes) override {
        if (drawCount)     *drawCount     = g_rfRenderState.lastDrawCount;
        if (preMergeCount) *preMergeCount = g_rfRenderState.lastPreMergeCount;
        if (vertexBytes)   *vertexBytes   = g_rfRenderState.lastVertexBytes;
    }

    rainfall::gpu::Handle getNativeDevice() override {
        return (rainfall::gpu::Handle)(uintptr_t)rainfall::gpu::getDevice();
    }

    IRFTexturePackBackend* texturePackBackend() override {
        return rainfall::texturepack::createBackendSDL3();
    }

    void setCustomHLSLSource(const char* source) override {
        rainfall::gpu::setCustomHLSLSourcesSDL(nullptr, source);
    }
    void precompileCustomHLSL(const char* source) override {
        rainfall::gpu::shaderPrecompileCustomHLSLSDL(nullptr, source);
    }
    void setCustomHLSLSources(const char* vsSource, const char* fsSource) override {
        rainfall::gpu::setCustomHLSLSourcesSDL(vsSource, fsSource);
    }
    void precompileCustomHLSLSources(const char* vsSource, const char* fsSource) override {
        rainfall::gpu::shaderPrecompileCustomHLSLSDL(vsSource, fsSource);
    }
};
} // namespace rainfall::backend

namespace rainfall::backend {
static rainfall::backend::SDL s_sdlBackend;
} // namespace rainfall::backend


namespace rainfall::backend {
IRFBackend* createSDL3() {
    return &s_sdlBackend;
}
} // namespace rainfall::backend

