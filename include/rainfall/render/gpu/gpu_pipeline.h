#pragma once

#ifndef RAINFALL_GPU_PIPELINE_H
#define RAINFALL_GPU_PIPELINE_H

#include "dolphin/types.h"
#include "rainfall/render/gpu/gpu.h"
#include <SDL3/SDL.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct RFGPUPipelineCallbacks {
    void (*textureTrackValid)(SDL_GPUTexture* tex);
    void (*textureUntrackValid)(SDL_GPUTexture* tex);
    u32 (*textureGetCacheSize)(void);
    int (*getRenderWidth)(void);
    int (*getRenderHeight)(void);
    void (*efbContentLost)(const void* destPtr);
    SDL_GPUTexture* (*getSceneDepthSnapshot)(void);
} RFGPUPipelineCallbacks;

typedef struct RFGPUPipelineConfig {
    RFGPUPipelineCallbacks callbacks;
    const char* shaderCacheDir;
} RFGPUPipelineConfig;

void rfGPUPipelineInit(SDL_GPUDevice* device,
                        SDL_GPUTextureFormat swapchainFormat,
                        SDL_GPUTextureFormat depthFormat,
                        const RFGPUPipelineConfig* config);
void rfGPUPipelineShutdown(void);
void rfGPUPipelineStopBuildThreads(void);

SDL_GPUDevice* rfGPUGetDevice(void);

SDL_GPUGraphicsPipeline* rfGPUPipelineGetBootstrap(u8 primitiveType);

void rfGPUPipelineReportFailures(void);

void rfGPUSetWindowViewport(int x, int y, int w, int h);
void rfGPUSetGameBase(float w, float h);

SDL_GPUShader* rfGPUCompileShaderFromHLSL(SDL_GPUDevice* device, const char* source,
                                           const char* entrypoint, SDL_GPUShaderStage stage,
                                           u32 numUniformBuffers, u32 numSamplers);

SDL_GPUShader* rfGPULoadShaderFromHLSLFile(const char* path, SDL_GPUShaderStage stage,
                                           u32 numUniformBuffers, u32 numSamplers);

u64 rfGPUHashShaderSource(const char* source);

SDL_GPUShader* rfGPUCreateShaderFromCachedSource(SDL_GPUDevice* device, u64 srcHash,
                                                 const char* entrypoint, SDL_GPUShaderStage stage,
                                                 u32 numUniformBuffers, u32 numSamplers);

void rfGPUSetAsyncPipelineCompileEnabled(int enabled);
int rfGPUAsyncPipelineCompileEnabled(void);

void rfGPUShaderPrecompileBegin(void);
u32 rfGPUShaderPrecompileStep(float budgetMs);
u32 rfGPUShaderPrecompileRemaining(void);
u32 rfGPUShaderPrecompileTotal(void);
u32 rfGPUShaderPrecompileTakeBatch(u64* outHashes, void* outConfigs, u32 maxCount);
void rfGPUShaderPrecompileProgress(unsigned* outDone, unsigned* outTotal);
void rfGPUPrecompileArm(void);
int  rfGPUPrecompilePump(float budgetMs);

u32 rfGPUPipelinePrewarmFromDisk(void);
u32 rfGPUPipelinePrewarmPump(void);
u32 rfGPUPipelineSeedImport(const char* seedDir);
u32 rfGPUShaderSeedImportSDL(const char* seedDir);

#define RF_PREBUILD_IDLE      0
#define RF_PREBUILD_RUNNING   1
#define RF_PREBUILD_COMPLETE  2
#define RF_PREBUILD_CANCELLED 3

void rfGPUShaderPrebuildBegin(const char* seedDir);
void rfGPUShaderPrebuildCancel(void);
u32  rfGPUShaderPrebuildStep(float budgetMs);
u32  rfGPUShaderPrebuildRemaining(void);
u32  rfGPUShaderPrebuildTotal(void);
u32  rfGPUShaderPrebuildCompleted(void);
int  rfGPUShaderPrebuildState(void);
int  rfGPUShaderPrebuildActive(void);

void rfGPUSetCustomHLSLSource(const char* source);
void rfGPUSetCustomHLSLSources(const char* vsSource, const char* fsSource);
void rfGPUShaderPrecompileCustomHLSLSources(const char* vsSource, const char* fsSource);
void rfGPUClearPipelineCache(void);

const char* rfGPUGetShaderCacheDir(void);

SDL_GPUSampler* rfGPUSamplerGetOrCreate(u8 wrapS, u8 wrapT, u8 minFilter, u8 magFilter,
                                         f32 lodBias, u8 maxAniso,
                                         f32 minLOD = 0.0f, f32 maxLOD = 16.0f);

SDL_GPUTexture* rfGPUTextureCreate(u16 width, u16 height, const u8* rgbaData, int numLevels);
SDL_GPUTexture* rfGPUTextureCreateExplicit(u16 width, u16 height, int numLevels,
                                            const u8* const* mipData);
void rfGPUTextureDestroy(SDL_GPUTexture* tex);
void rfGPUTextureDeferRelease(SDL_GPUTexture* tex);
void rfGPUTextureFlushUploads(void);

void rfGPUPrepareDrawCommands(RFGPUFrameData* frame, u32 startCmd, u32 endCmd);
void rfGPUPrepareAllDrawCommands(RFGPUFrameData* frame);

void rfGPUFlushDrawCommands(SDL_GPUCommandBuffer* cmdBuf, SDL_GPURenderPass* renderPass,
                             SDL_GPUBuffer* vertexBuffer, RFGPUFrameData* frame);
void rfGPUFlushDrawCommandRange(SDL_GPUCommandBuffer* cmdBuf, SDL_GPURenderPass* renderPass,
                                 SDL_GPUBuffer* vertexBuffer, RFGPUFrameData* frame,
                                 u32 startCmd, u32 endCmd);

u64 rfGPUHashPipelineKey(u64 shaderHash, u8 primType, const RFGPURenderState* state);

SDL_GPUTexture* rfGPUEFBGetOrCreateTexture(SDL_GPUDevice* device, const void* destPtr,
                                            u16 w, u16 h, u8 isDepth);
void rfGPUEFBGetCopyExtent(u16 w, u16 h, u16* outW, u16* outH);
SDL_GPUTexture* rfGPUEFBLookupTexture(const void* destPtr, u16 w, u16 h);
SDL_GPUTexture* rfGPUEFBLookupTextureEx(const void* destPtr, u16 w, u16 h, int* outIsColorCopy);
void rfGPUEFBMarkContent(const void* destPtr, u8 isDepth);
int rfGPUEFBIsKnownDest(const void* ptr);
void rfGPUEFBCopyCleanup(void);
void rfGPUEFBGetTextureSize(const void* destPtr, u16* w, u16* h);
void rfGPUEFBFlushDeferredDestroy(void);
void rfGPUTextureFlushDeferredRelease(void);
void rfDeferRelease(void (*callback)(void*), void* userdata);
void rfFlushDeferredReleases(void);
void rfGPUDeviceLock(void);
void rfGPUDeviceUnlock(void);
void rfGPUEFBNoteIsCtf(const void* destPtr, u8 isCtf);
int  rfGPUEFBIsCtfDest(const void* destPtr);
int  rfGPUEFBIsColorCopyDest(const void* destPtr);
int  rfGPUDrawRangeSamplesSceneDepth(const RFGPUFrameData* frame, u32 startCmd, u32 endCmd);
void rfGPUEFBInvalidateRange(uintptr_t start, uintptr_t end);
void rfGPUEFBSetContentLostCallback(void (*cb)(const void* destPtr));

#ifdef __cplusplus
}

namespace rainfall::render::efb {
void setCreateMipLevels(u8 levels);
}

class RFGPUDeviceScopeLock {
public:
    RFGPUDeviceScopeLock() { rfGPUDeviceLock(); }
    ~RFGPUDeviceScopeLock() { rfGPUDeviceUnlock(); }
    RFGPUDeviceScopeLock(const RFGPUDeviceScopeLock&) = delete;
    RFGPUDeviceScopeLock& operator=(const RFGPUDeviceScopeLock&) = delete;
};
#endif

#endif
