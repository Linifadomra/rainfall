#pragma once

#include "rainfall/render/backend.h"

class RFBackendGL final : public IRFBackend {
public:
    RFBackendGL();

    bool init(const RFBackendInitParams* params) override;
    void shutdown() override;
    bool beginFrame() override;
    void endFrame() override;
    bool processEvents() override;

    RFGPUHandle textureCreate(u16 width, u16 height,
                              const u8* rgbaData, int numLevels) override;
    void textureDestroy(RFGPUHandle tex) override;
    void textureFlushUploads() override;

    RFGPUHandle samplerGetOrCreate(u8 wrapS, u8 wrapT,
                                   u8 minFilter, u8 magFilter,
                                   f32 lodBias, u8 maxAniso,
                                   f32 minLOD = 0.0f, f32 maxLOD = 16.0f) override;

    bool shaderGetOrCreate(u64 hash, const RFShaderConfig* config,
                           RFGPUHandle* outVS, RFGPUHandle* outFS,
                           u32* outNumSamplers) override;
    void shaderInit() override;
    void shaderShutdown() override;
    void shaderPrecompile() override;

    RFGPUHandle efbGetOrCreate(const void* destPtr,
                               u16 w, u16 h, u8 isDepth) override;
    void efbSetCreateMipLevels(u8 levels) override;
    RFGPUHandle efbLookup(const void* destPtr, u16 w, u16 h) override;
    RFGPUHandle efbLookupEx(const void* destPtr, u16 w, u16 h, int* outIsColorCopy) override;
    int  efbIsKnownDest(const void* destPtr) override;
    int  efbIsColorCopy(const void* destPtr) override;
    bool supportsDepthAwareRefraction() override;
    void efbCopyCleanup() override;
    void efbFlushDeferredDestroy() override;

    bool allocPersistentVertices(const void* data, u32 size,
                                 u64* outBufferHandle, u32* outOffset) override;
    void resetPersistentVertices() override;
    void flushDrawCommands(RFGPUFrameData* frame) override;
    void flushDrawCommandRange(RFGPUFrameData* frame,
                               u32 startCmd, u32 endCmd) override;
    u64  hashPipelineKey(u64 shaderHash, u8 primType,
                         const RFGPURenderState* renderState) override;

    void setWindowViewport(int x, int y, int w, int h) override;
    void setGameAspectRatio(float aspect) override;

    bool depthIsSampleable() override;
    bool hasStencil() override;

    float* getCPUDepthBuffer() override;
    u32 getDepthBufferWidth() override;
    u32 getDepthBufferHeight() override;

    void getStats(u32* drawCount, u32* preMergeCount, u32* vertexBytes) override;
    RFGPUHandle getNativeDevice() override;
    IRFTexturePackBackend* texturePackBackend() override;
    bool requestScreenshot(RFScreenshotCallback callback, void* user) override;

    void setCustomHLSLSource(const char* source) override;
    void precompileCustomHLSL(const char* source) override;
    void setCustomHLSLSources(const char* vsSource, const char* fsSource) override;
    void precompileCustomHLSLSources(const char* vsSource, const char* fsSource) override;
};
