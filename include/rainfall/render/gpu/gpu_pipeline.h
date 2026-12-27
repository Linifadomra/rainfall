#pragma once

#ifndef RAINFALL_GPU_PIPELINE_H
#define RAINFALL_GPU_PIPELINE_H

#include "dolphin/types.h"
#include "rainfall/render/gpu/gpu.h"
#include <SDL3/SDL.h>

namespace rainfall::gpu {
struct PipelineCallbacks {
    void (*textureTrackValid)(SDL_GPUTexture* tex);
    void (*textureUntrackValid)(SDL_GPUTexture* tex);
    u32 (*textureGetCacheSize)();
    int (*getRenderWidth)();
    int (*getRenderHeight)();
    void (*efbContentLost)(const void* destPtr);
    SDL_GPUTexture* (*getSceneDepthSnapshot)();
};
} // namespace rainfall::gpu

namespace rainfall::gpu {
struct PipelineConfig {
    rainfall::gpu::PipelineCallbacks callbacks;
    const char* shaderCacheDir;
};
} // namespace rainfall::gpu


namespace rainfall::gpu {
void pipelineInit(SDL_GPUDevice* device,
                        SDL_GPUTextureFormat swapchainFormat,
                        SDL_GPUTextureFormat depthFormat,
                        const PipelineConfig* config);
void pipelineShutdown();
void pipelineStopBuildThreads();

SDL_GPUDevice* getDevice();

SDL_GPUGraphicsPipeline* pipelineGetBootstrap(u8 primitiveType);

void pipelineReportFailures();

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
int asyncPipelineCompileEnabled();

void shaderPrecompileBegin();
u32 shaderPrecompileStep(float budgetMs);
u32 shaderPrecompileRemaining();
u32 shaderPrecompileTotal();
u32 shaderPrecompileTakeBatch(u64* outHashes, void* outConfigs, u32 maxCount);
void shaderPrecompileProgress(unsigned* outDone, unsigned* outTotal);
void precompileArm();
int  precompilePump(float budgetMs);

u32 pipelinePrewarmFromDisk();
u32 pipelinePrewarmPump();
u32 pipelineSeedImport(const char* seedDir);
u32 shaderSeedImportSDL(const char* seedDir);
} // namespace rainfall::gpu

namespace rainfall::gpu {
inline constexpr int kIdle = 0;
inline constexpr int kRunning = 1;
inline constexpr int kComplete = 2;
inline constexpr int kCancelled = 3;
} // namespace rainfall::gpu

namespace rainfall::gpu {
struct PrebuildProgress {
    bool pipelines;
    u32  done;
    u32  total;
};

void shaderPrebuildBegin(const char* seedDir);
void shaderPrebuildCancel();
u32  shaderPrebuildStep(float budgetMs);
u32  shaderPrebuildRemaining();
u32  shaderPrebuildTotal();
u32  shaderPrebuildCompleted();
int  shaderPrebuildState();
int  shaderPrebuildActive();
PrebuildProgress shaderPrebuildProgress();

void setCustomHLSLSource(const char* source);
void setCustomHLSLSources(const char* vsSource, const char* fsSource);
void shaderPrecompileCustomHLSLSources(const char* vsSource, const char* fsSource);
void clearPipelineCache();

const char* getShaderCacheDir();

SDL_GPUSampler* samplerGetOrCreate(u8 wrapS, u8 wrapT, u8 minFilter, u8 magFilter,
                                         f32 lodBias, u8 maxAniso,
                                         f32 minLOD = 0.0f, f32 maxLOD = 16.0f);

SDL_GPUTexture* textureCreate(u16 width, u16 height, const u8* rgbaData, int numLevels);
SDL_GPUTexture* textureCreateFmt(u16 width, u16 height, u8 gpuFormat, const u8* data, int numLevels);
SDL_GPUTexture* textureCreateExplicitFmt(u16 width, u16 height, u8 gpuFormat, int numLevels,
                                         const u8* const* mipData);
SDL_GPUTexture* textureCreateExplicit(u16 width, u16 height, int numLevels,
                                            const u8* const* mipData);
void textureDestroy(SDL_GPUTexture* tex);
void textureDeferRelease(SDL_GPUTexture* tex);
void textureFlushUploads();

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
void efbCopyCleanup();
void efbGetTextureSize(const void* destPtr, u16* w, u16* h);
void efbFlushDeferredDestroy();
void textureFlushDeferredRelease();
} // namespace rainfall::gpu

namespace rainfall::deferred {
void deferRelease(void (*callback)(void*), void* userdata);
void flushDeferredReleases();
} // namespace rainfall::deferred

namespace rainfall::gpu {
void deviceLock();
void deviceUnlock();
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
