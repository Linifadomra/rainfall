#include "rainfall/render/backend.h"
#include "rainfall/render/gpu/gpu_pipeline.h"
#include "backend_sdlgpu_internal.h"
#include <SDL3/SDL.h>
#include <string.h>

extern "C" bool rfGPUShaderGetOrCreate(u64 hash, const void* config,
                                        SDL_GPUShader** outVS, SDL_GPUShader** outFS,
                                        u32* outNumSamplers);
extern "C" void rfGPUShaderInit(SDL_GPUDevice* device);
extern "C" void rfGPUShaderShutdown(void);
extern "C" void rfGPUSetCustomHLSLSourceSDL(const char* source);
extern "C" void rfGPUSetCustomHLSLSourcesSDL(const char* vsSource, const char* fsSource);
extern "C" void rfGPUShaderPrecompileCustomHLSLSDL(const char* customVS, const char* customFS);
extern "C" void rfGPUShaderPrecompile(void);

IRFTexturePackBackend* rfTexturePackBackendCreate_SDL3();

class RFBackendSDL final : public IRFBackend {
public:
    RFBackendSDL() { kind = RF_BACKEND_KIND_SDL3GPU; name = "sdl3gpu"; reversedDepth = true; }

    bool init(const RFBackendInitParams* params) override {
        if (!sdlgpu_rendererInit(params))
            return false;
        lodBiasInShader = (strcmp(g_rfRenderState.backendName, "metal") == 0);
        return true;
    }
    void shutdown() override { sdlgpu_rendererShutdown(); }
    bool beginFrame() override { return sdlgpu_rendererBeginFrame(); }
    void endFrame() override { sdlgpu_rendererEndFrame(); }
    bool processEvents() override { return sdlgpu_rendererProcessEvents(); }

    RFGPUHandle textureCreate(u16 w, u16 h, const u8* rgbaData, int numLevels) override {
        return (RFGPUHandle)(uintptr_t)rfGPUTextureCreate(w, h, rgbaData, numLevels);
    }
    void textureDestroy(RFGPUHandle tex) override {
        rfGPUTextureDestroy((SDL_GPUTexture*)(uintptr_t)tex);
    }
    void textureFlushUploads() override { rfGPUTextureFlushUploads(); }

    RFGPUHandle samplerGetOrCreate(u8 wrapS, u8 wrapT, u8 minFilter, u8 magFilter,
                                   f32 lodBias, u8 maxAniso,
                                   f32 minLOD, f32 maxLOD) override {
        return (RFGPUHandle)(uintptr_t)rfGPUSamplerGetOrCreate(
            wrapS, wrapT, minFilter, magFilter, lodBias, maxAniso, minLOD, maxLOD);
    }

    bool shaderGetOrCreate(u64 hash, const RFShaderConfig* config,
                           RFGPUHandle* outVS, RFGPUHandle* outFS,
                           u32* outNumSamplers) override {
        SDL_GPUShader* vs = nullptr;
        SDL_GPUShader* fs = nullptr;
        bool ok = rfGPUShaderGetOrCreate(hash, config, &vs, &fs, outNumSamplers);
        if (outVS) *outVS = (RFGPUHandle)(uintptr_t)vs;
        if (outFS) *outFS = (RFGPUHandle)(uintptr_t)fs;
        return ok;
    }
    void shaderInit() override { rfGPUShaderInit(rfGPUGetDevice()); }
    void shaderShutdown() override { rfGPUShaderShutdown(); }
    void shaderPrecompile() override { rfGPUShaderPrecompile(); }

    RFGPUHandle efbGetOrCreate(const void* destPtr, u16 w, u16 h, u8 isDepth) override {
        return (RFGPUHandle)(uintptr_t)rfGPUEFBGetOrCreateTexture(
            rfGPUGetDevice(), destPtr, w, h, isDepth);
    }
    void efbSetCreateMipLevels(u8 levels) override {
        rainfall::render::efb::setCreateMipLevels(levels);
    }
    RFGPUHandle efbLookup(const void* destPtr, u16 w, u16 h) override {
        return (RFGPUHandle)(uintptr_t)rfGPUEFBLookupTexture(destPtr, w, h);
    }
    RFGPUHandle efbLookupEx(const void* destPtr, u16 w, u16 h, int* outIsColorCopy) override {
        return (RFGPUHandle)(uintptr_t)rfGPUEFBLookupTextureEx(destPtr, w, h, outIsColorCopy);
    }
    int efbIsKnownDest(const void* destPtr) override {
        return rfGPUEFBIsKnownDest(destPtr);
    }
    int efbIsColorCopy(const void* destPtr) override {
        return rfGPUEFBIsColorCopyDest(destPtr);
    }
    bool supportsDepthAwareRefraction() override {
        return sdlgpu_supportsDepthAwareRefraction();
    }
    void efbCopyCleanup() override { rfGPUEFBCopyCleanup(); }
    void efbFlushDeferredDestroy() override { rfGPUEFBFlushDeferredDestroy(); }

    bool allocPersistentVertices(const void* data, u32 size,
                                 u64* outBufferHandle, u32* outOffset) override {
        return sdlgpu_allocPersistentVertices(data, size, outBufferHandle, outOffset);
    }
    void resetPersistentVertices() override {
        sdlgpu_resetPersistentVertices(nullptr);
    }
    void flushDrawCommands(RFGPUFrameData* frame) override { (void)frame; }
    void flushDrawCommandRange(RFGPUFrameData* frame, u32 startCmd, u32 endCmd) override {
        (void)frame; (void)startCmd; (void)endCmd;
    }
    u64 hashPipelineKey(u64 shaderHash, u8 primType,
                        const RFGPURenderState* renderState) override {
        return rfGPUHashPipelineKey(shaderHash, primType, renderState);
    }

    void setWindowViewport(int x, int y, int w, int h) override {
        rfGPUSetWindowViewport(x, y, w, h);
    }
    void setGameAspectRatio(float aspect) override {
        sdlgpu_setGameAspectRatio(aspect);
    }

    bool requestScreenshot(RFScreenshotCallback callback, void* user) override {
        return sdlgpu_requestScreenshot(callback, user);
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

    RFGPUHandle getNativeDevice() override {
        return (RFGPUHandle)(uintptr_t)rfGPUGetDevice();
    }

    IRFTexturePackBackend* texturePackBackend() override {
        return rfTexturePackBackendCreate_SDL3();
    }

    void setCustomHLSLSource(const char* source) override {
        rfGPUSetCustomHLSLSourcesSDL(nullptr, source);
    }
    void precompileCustomHLSL(const char* source) override {
        rfGPUShaderPrecompileCustomHLSLSDL(nullptr, source);
    }
    void setCustomHLSLSources(const char* vsSource, const char* fsSource) override {
        rfGPUSetCustomHLSLSourcesSDL(vsSource, fsSource);
    }
    void precompileCustomHLSLSources(const char* vsSource, const char* fsSource) override {
        rfGPUShaderPrecompileCustomHLSLSDL(vsSource, fsSource);
    }
};

static RFBackendSDL s_sdlBackend;

IRFBackend* rfBackendCreate_SDL3() {
    return &s_sdlBackend;
}
