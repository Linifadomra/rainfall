#pragma once

#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_stdinc.h>
#include "rainfall/dev/gpu_tracker.h"
#include "rainfall/dev/cpu_tracker.h"

#if RAINFALL_DEV_MODE

static inline void* rfTrackedSDLMalloc(size_t size, const char* file, int line) {
    void* p = SDL_malloc(size);
    if (p) rainfall::dev::cpuTrackerRecord(p, size, file, line);
    return p;
}

static inline void rfTrackedSDLFree(void* ptr) {
    if (ptr) rainfall::dev::cpuTrackerRemove(ptr);
    SDL_free(ptr);
}

#define SDL_malloc(size) rfTrackedSDLMalloc((size), __FILE__, __LINE__)
#define SDL_free(ptr)    rfTrackedSDLFree((ptr))

static inline SDL_GPUTexture* rfTrackedCreateTexture(SDL_GPUDevice* device,
                                                      const SDL_GPUTextureCreateInfo* ci,
                                                      const char* file, int line) {
    SDL_GPUTexture* tex = SDL_CreateGPUTexture(device, ci);
    if (tex) {
        Uint32 levels = ci->num_levels ? ci->num_levels : 1;
        size_t bytes = 0;
        Uint32 w = ci->width, h = ci->height;
        for (Uint32 i = 0; i < levels; ++i) {
            bytes += SDL_CalculateGPUTextureFormatSize(ci->format, w, h, ci->layer_count_or_depth ? ci->layer_count_or_depth : 1);
            w = w > 1 ? w / 2 : 1;
            h = h > 1 ? h / 2 : 1;
        }
        rainfall::dev::gpuTrackerRecord(RF_GPU_RES_TEXTURE, tex, bytes, file, line);
    }
    return tex;
}

static inline SDL_GPUBuffer* rfTrackedCreateBuffer(SDL_GPUDevice* device,
                                                    const SDL_GPUBufferCreateInfo* ci,
                                                    const char* file, int line) {
    SDL_GPUBuffer* buf = SDL_CreateGPUBuffer(device, ci);
    if (buf) {
        rainfall::dev::gpuTrackerRecord(RF_GPU_RES_BUFFER, buf, ci->size, file, line);
    }
    return buf;
}

static inline SDL_GPUTransferBuffer* rfTrackedCreateTransferBuffer(SDL_GPUDevice* device,
                                                                    const SDL_GPUTransferBufferCreateInfo* ci,
                                                                    const char* file, int line) {
    SDL_GPUTransferBuffer* buf = SDL_CreateGPUTransferBuffer(device, ci);
    if (buf) {
        rainfall::dev::gpuTrackerRecord(RF_GPU_RES_TRANSFER_BUFFER, buf, ci->size, file, line);
    }
    return buf;
}

static inline SDL_GPUGraphicsPipeline* rfTrackedCreateGraphicsPipeline(SDL_GPUDevice* device,
                                                                        const SDL_GPUGraphicsPipelineCreateInfo* ci,
                                                                        const char* file, int line) {
    SDL_GPUGraphicsPipeline* pipe = SDL_CreateGPUGraphicsPipeline(device, ci);
    if (pipe) {
        rainfall::dev::gpuTrackerRecord(RF_GPU_RES_PIPELINE, pipe, 0, file, line);
    }
    return pipe;
}

static inline SDL_GPUShader* rfTrackedCreateShader(SDL_GPUDevice* device,
                                                    const SDL_GPUShaderCreateInfo* ci,
                                                    const char* file, int line) {
    SDL_GPUShader* shader = SDL_CreateGPUShader(device, ci);
    if (shader) {
        rainfall::dev::gpuTrackerRecord(RF_GPU_RES_SHADER, shader, ci->code_size, file, line);
    }
    return shader;
}

static inline SDL_GPUSampler* rfTrackedCreateSampler(SDL_GPUDevice* device,
                                                      const SDL_GPUSamplerCreateInfo* ci,
                                                      const char* file, int line) {
    SDL_GPUSampler* sampler = SDL_CreateGPUSampler(device, ci);
    if (sampler) {
        rainfall::dev::gpuTrackerRecord(RF_GPU_RES_SAMPLER, sampler, 0, file, line);
    }
    return sampler;
}

static inline void rfTrackedReleaseTexture(SDL_GPUDevice* device, SDL_GPUTexture* tex) {
    if (tex) rainfall::dev::gpuTrackerRemove(RF_GPU_RES_TEXTURE, tex);
    SDL_ReleaseGPUTexture(device, tex);
}

static inline void rfTrackedReleaseBuffer(SDL_GPUDevice* device, SDL_GPUBuffer* buf) {
    if (buf) rainfall::dev::gpuTrackerRemove(RF_GPU_RES_BUFFER, buf);
    SDL_ReleaseGPUBuffer(device, buf);
}

static inline void rfTrackedReleaseTransferBuffer(SDL_GPUDevice* device, SDL_GPUTransferBuffer* buf) {
    if (buf) rainfall::dev::gpuTrackerRemove(RF_GPU_RES_TRANSFER_BUFFER, buf);
    SDL_ReleaseGPUTransferBuffer(device, buf);
}

static inline void rfTrackedReleaseGraphicsPipeline(SDL_GPUDevice* device, SDL_GPUGraphicsPipeline* pipe) {
    if (pipe) rainfall::dev::gpuTrackerRemove(RF_GPU_RES_PIPELINE, pipe);
    SDL_ReleaseGPUGraphicsPipeline(device, pipe);
}

static inline void rfTrackedReleaseShader(SDL_GPUDevice* device, SDL_GPUShader* shader) {
    if (shader) rainfall::dev::gpuTrackerRemove(RF_GPU_RES_SHADER, shader);
    SDL_ReleaseGPUShader(device, shader);
}

static inline void rfTrackedReleaseSampler(SDL_GPUDevice* device, SDL_GPUSampler* sampler) {
    if (sampler) rainfall::dev::gpuTrackerRemove(RF_GPU_RES_SAMPLER, sampler);
    SDL_ReleaseGPUSampler(device, sampler);
}

static inline void rfTrackedReleaseFence(SDL_GPUDevice* device, SDL_GPUFence* fence) {
    if (fence) rainfall::dev::gpuTrackerRemove(RF_GPU_RES_FENCE, fence);
    SDL_ReleaseGPUFence(device, fence);
}

#define SDL_CreateGPUTexture(device, ci)              rfTrackedCreateTexture((device), (ci), __FILE__, __LINE__)
#define SDL_CreateGPUBuffer(device, ci)                rfTrackedCreateBuffer((device), (ci), __FILE__, __LINE__)
#define SDL_CreateGPUTransferBuffer(device, ci)        rfTrackedCreateTransferBuffer((device), (ci), __FILE__, __LINE__)
#define SDL_CreateGPUGraphicsPipeline(device, ci)      rfTrackedCreateGraphicsPipeline((device), (ci), __FILE__, __LINE__)
#define SDL_CreateGPUShader(device, ci)                rfTrackedCreateShader((device), (ci), __FILE__, __LINE__)
#define SDL_CreateGPUSampler(device, ci)                rfTrackedCreateSampler((device), (ci), __FILE__, __LINE__)

#define SDL_ReleaseGPUTexture(device, tex)              rfTrackedReleaseTexture((device), (tex))
#define SDL_ReleaseGPUBuffer(device, buf)                rfTrackedReleaseBuffer((device), (buf))
#define SDL_ReleaseGPUTransferBuffer(device, buf)        rfTrackedReleaseTransferBuffer((device), (buf))
#define SDL_ReleaseGPUGraphicsPipeline(device, pipe)     rfTrackedReleaseGraphicsPipeline((device), (pipe))
#define SDL_ReleaseGPUShader(device, shader)             rfTrackedReleaseShader((device), (shader))
#define SDL_ReleaseGPUSampler(device, sampler)           rfTrackedReleaseSampler((device), (sampler))
#define SDL_ReleaseGPUFence(device, fence)               rfTrackedReleaseFence((device), (fence))

#endif
