#pragma once

#ifndef RAINFALL_GPU_PIPELINE_H
#define RAINFALL_GPU_PIPELINE_H

#include "dolphin/types.h"
#include "rainfall/render/gpu/gpu.h"
#include <SDL3/SDL.h>

#ifdef __cplusplus
extern "C" {
#endif

namespace rainfall::gpu {
struct PipelineCallbacks {
    void (*textureTrackValid)(SDL_GPUTexture* tex);
    void (*textureUntrackValid)(SDL_GPUTexture* tex);
    u32 (*textureGetCacheSize)(void);
    int (*getRenderWidth)(void);
    int (*getRenderHeight)(void);
    void (*efbContentLost)(const void* destPtr);
    SDL_GPUTexture* (*getSceneDepthSnapshot)(void);
};
} // namespace rainfall::gpu

namespace rainfall::gpu {
struct PipelineConfig {
    rainfall::gpu::PipelineCallbacks callbacks;
    const char* shaderCacheDir;
};
} // namespace rainfall::gpu

}

namespace rainfall::gpu {
void pipelineInit(SDL_GPUDevice* device,
                        SDL_GPUTextureFormat swapchainFormat,
                        SDL_GPUTextureFormat depthFormat,
                        const PipelineConfig* config);
void pipelineShutdown(void);
void pipelineStopBuildThreads(void);

SDL_GPUDevice* getDevice(void);

SDL_GPUGraphicsPipeline* pipelineGetBootstrap(u8 primitiveType);

void pipelineReportFailures(void);

void setWindowViewport(int x, int y, int w, int h);
void setGameBase(float w, float h);

SDL_GPUShader* compileShaderFromHLSL(SDL_GPUDevice* device, const char* source,
                                           const char* entrypoint, SDL_GPUShaderStage stage,
                                           u32 numUniformBuffers, u32 numSamplers);

SDL_GPUShader* loadShaderFromHLSLFile(const char* path, SDL_GPUShaderStage stage,
                                           u32 numUniformBuffers, u32 numSamplers);

u64 hashShaderSource(const char* source);

SDL_GPUShader* createShaderFromCachedSource(SDL_GPUDevice* device, u64 srcHash,
                                                 const char* entrypoint, SDL_GPUShaderStage stage,
                                                 u32 numUniformBuffers, u32 numSamplers);

void setAsyncPipelineCompileEnabled(int enabled);
int asyncPipelineCompileEnabled(void);

void shaderPrecompileBegin(void);
u32 shaderPrecompileStep(float budgetMs);
u32 shaderPrecompileRemaining(void);
u32 shaderPrecompileTotal(void);
u32 shaderPrecompileTakeBatch(u64* outHashes, void* outConfigs, u32 maxCount);
void shaderPrecompileProgress(unsigned* outDone, unsigned* outTotal);
void precompileArm(void);
int  precompilePump(float budgetMs);

u32 pipelinePrewarmFromDisk(void);
u32 pipelinePrewarmPump(void);
u32 pipelineSeedImport(const char* seedDir);
u32 shaderSeedImportSDL(const char* seedDir);
} // namespace rainfall::gpu

#define RF_PREBUILD_IDLE      0
#define RF_PREBUILD_RUNNING   1
#define RF_PREBUILD_COMPLETE  2
#define RF_PREBUILD_CANCELLED 3

namespace rainfall::gpu {
void shaderPrebuildBegin(const char* seedDir);
void shaderPrebuildCancel(void);
u32  shaderPrebuildStep(float budgetMs);
u32  shaderPrebuildRemaining(void);
u32  shaderPrebuildTotal(void);
u32  shaderPrebuildCompleted(void);
int  shaderPrebuildState(void);
int  shaderPrebuildActive(void);

void setCustomHLSLSource(const char* source);
void setCustomHLSLSources(const char* vsSource, const char* fsSource);
void shaderPrecompileCustomHLSLSources(const char* vsSource, const char* fsSource);
void clearPipelineCache(void);

const char* getShaderCacheDir(void);

SDL_GPUSampler* samplerGetOrCreate(u8 wrapS, u8 wrapT, u8 minFilter, u8 magFilter,
                                         f32 lodBias, u8 maxAniso,
                                         f32 minLOD = 0.0f, f32 maxLOD = 16.0f);

SDL_GPUTexture* textureCreate(u16 width, u16 height, const u8* rgbaData, int numLevels);
SDL_GPUTexture* textureCreateExplicit(u16 width, u16 height, int numLevels,
                                            const u8* const* mipData);
void textureDestroy(SDL_GPUTexture* tex);
void textureDeferRelease(SDL_GPUTexture* tex);
void textureFlushUploads(void);

void prepareDrawCommands(FrameData* frame, u32 startCmd, u32 endCmd);
void prepareAllDrawCommands(FrameData* frame);

void flushDrawCommands(SDL_GPUCommandBuffer* cmdBuf, SDL_GPURenderPass* renderPass,
                             SDL_GPUBuffer* vertexBuffer, FrameData* frame);
void flushDrawCommandRange(SDL_GPUCommandBuffer* cmdBuf, SDL_GPURenderPass* renderPass,
                                 SDL_GPUBuffer* vertexBuffer, FrameData* frame,
                                 u32 startCmd, u32 endCmd);

u64 hashPipelineKey(u64 shaderHash, u8 primType, const RenderState* state);

SDL_GPUTexture* efbGetOrCreateTexture(SDL_GPUDevice* device, const void* destPtr,
                                            u16 w, u16 h, u8 isDepth);
void efbGetCopyExtent(u16 w, u16 h, u16* outW, u16* outH);
SDL_GPUTexture* efbLookupTexture(const void* destPtr, u16 w, u16 h);
SDL_GPUTexture* efbLookupTextureEx(const void* destPtr, u16 w, u16 h, int* outIsColorCopy);
void efbMarkContent(const void* destPtr, u8 isDepth);
int efbIsKnownDest(const void* ptr);
void efbCopyCleanup(void);
void efbGetTextureSize(const void* destPtr, u16* w, u16* h);
void efbFlushDeferredDestroy(void);
void textureFlushDeferredRelease(void);
} // namespace rainfall::gpu


namespace rainfall::deferred {
void deferRelease(void (*callback)(void*), void* userdata);
void flushDeferredReleases(void);
} // namespace rainfall::deferred


namespace rainfall::gpu {
void deviceLock(void);
void deviceUnlock(void);
void efbNoteIsCtf(const void* destPtr, u8 isCtf);
int  efbIsCtfDest(const void* destPtr);
int  efbIsColorCopyDest(const void* destPtr);
void efbInvalidateRange(uintptr_t start, uintptr_t end);
int  drawRangeSamplesSceneDepth(const FrameData* frame, u32 startCmd, u32 endCmd);
void efbSetContentLostCallback(void (*cb)(const void* destPtr));
} // namespace rainfall::gpu

#ifdef __cplusplus
namespace rainfall::gpu {
class DeviceScopeLock {
public:
    DeviceScopeLock() { rainfall::gpu::deviceLock(); }
    ~DeviceScopeLock() { rainfall::gpu::deviceUnlock(); }
    DeviceScopeLock(const rainfall::gpu::DeviceScopeLock&) = delete;
    rainfall::gpu::DeviceScopeLock& operator=(const rainfall::gpu::DeviceScopeLock&) = delete;
};
} // namespace rainfall::gpu
#endif

#endif
