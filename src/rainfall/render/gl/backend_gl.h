#pragma once

#include "rainfall/render/backend.h"

namespace rainfall::backend {
class GL final : public IRFBackend {
public:
    GL();

    bool init(const rainfall::backend::InitParams* params) override;
    void shutdown() override;
    bool beginFrame() override;
    void endFrame() override;
    bool processEvents() override;

    rainfall::gpu::Handle textureCreate(u16 width, u16 height,
                              const u8* rgbaData, int numLevels) override;
    void textureDestroy(rainfall::gpu::Handle tex) override;
    void textureFlushUploads() override;

    rainfall::gpu::Handle samplerGetOrCreate(u8 wrapS, u8 wrapT,
                                   u8 minFilter, u8 magFilter,
                                   f32 lodBias, u8 maxAniso,
                                   f32 minLOD = 0.0f, f32 maxLOD = 16.0f) override;

    bool shaderGetOrCreate(u64 hash, const rainfall::shader::Config* config,
                           rainfall::gpu::Handle* outVS, rainfall::gpu::Handle* outFS,
                           u32* outNumSamplers) override;
    void shaderInit() override;
    void shaderShutdown() override;
    void shaderPrecompile() override;

    rainfall::gpu::Handle efbGetOrCreate(const void* destPtr,
                               u16 w, u16 h, u8 isDepth) override;
    rainfall::gpu::Handle efbLookup(const void* destPtr, u16 w, u16 h) override;
    rainfall::gpu::Handle efbLookupEx(const void* destPtr, u16 w, u16 h, int* outIsColorCopy) override;
    int  efbIsKnownDest(const void* destPtr) override;
    int  efbIsColorCopy(const void* destPtr) override;
    bool supportsDepthAwareRefraction() override;
    void efbCopyCleanup() override;
    void efbFlushDeferredDestroy() override;

    bool allocPersistentVertices(const void* data, u32 size,
                                 u64* outBufferHandle, u32* outOffset) override;
    void resetPersistentVertices() override;
    void flushDrawCommands(rainfall::gpu::FrameData* frame) override;
    void flushDrawCommandRange(rainfall::gpu::FrameData* frame,
                               u32 startCmd, u32 endCmd) override;
    u64  hashPipelineKey(u64 shaderHash, u8 primType,
                         const rainfall::gpu::RenderState* renderState) override;

    void setWindowViewport(int x, int y, int w, int h) override;
    void setGameAspectRatio(float aspect) override;

    bool depthIsSampleable() override;
    bool hasStencil() override;

    float* getCPUDepthBuffer() override;
    u32 getDepthBufferWidth() override;
    u32 getDepthBufferHeight() override;

    void getStats(u32* drawCount, u32* preMergeCount, u32* vertexBytes) override;
    rainfall::gpu::Handle getNativeDevice() override;
    IRFTexturePackBackend* texturePackBackend() override;
    bool requestScreenshot(rainfall::ScreenshotCallback callback, void* user) override;

    void setCustomHLSLSource(const char* source) override;
    void precompileCustomHLSL(const char* source) override;
    void setCustomHLSLSources(const char* vsSource, const char* fsSource) override;
    void precompileCustomHLSLSources(const char* vsSource, const char* fsSource) override;
};
} // namespace rainfall::backend
