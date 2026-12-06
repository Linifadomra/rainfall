#pragma once

#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_stdinc.h>
#include "rainfall/dev/gpu_tracker.h"
#include "rainfall/dev/cpu_tracker.h"

#if RAINFALL_DEV_MODE

namespace rainfall::tracked {
static inline void* sdlMalloc(size_t size, const char* file, int line) {
    void* p = SDL_malloc(size);
    if (p) rainfall::dev::cpuTrackerRecord(p, size, file, line);
    return p;
}

static inline void sdlFree(void* ptr) {
    if (ptr) rainfall::dev::cpuTrackerRemove(ptr);
    SDL_free(ptr);
}
} // namespace rainfall::tracked


#define SDL_malloc(size) rainfall::tracked::sdlMalloc((size), __FILE__, __LINE__)
#define SDL_free(ptr)    rainfall::tracked::sdlFree((ptr))

namespace rainfall::tracked {
static inline SDL_GPUTexture* createTexture(SDL_GPUDevice* device,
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
        rainfall::dev::gpuTrackerRecord(gpu::ResType::Texture, tex, bytes, file, line);
    }
    return tex;
}

static inline SDL_GPUBuffer* createBuffer(SDL_GPUDevice* device,
                                                    const SDL_GPUBufferCreateInfo* ci,
                                                    const char* file, int line) {
    SDL_GPUBuffer* buf = SDL_CreateGPUBuffer(device, ci);
    if (buf) {
        rainfall::dev::gpuTrackerRecord(gpu::ResType::Buffer, buf, ci->size, file, line);
    }
    return buf;
}

static inline SDL_GPUTransferBuffer* createTransferBuffer(SDL_GPUDevice* device,
                                                                    const SDL_GPUTransferBufferCreateInfo* ci,
                                                                    const char* file, int line) {
    SDL_GPUTransferBuffer* buf = SDL_CreateGPUTransferBuffer(device, ci);
    if (buf) {
        rainfall::dev::gpuTrackerRecord(gpu::ResType::TransferBuffer, buf, ci->size, file, line);
    }
    return buf;
}

static inline SDL_GPUGraphicsPipeline* createGraphicsPipeline(SDL_GPUDevice* device,
                                                                        const SDL_GPUGraphicsPipelineCreateInfo* ci,
                                                                        const char* file, int line) {
    SDL_GPUGraphicsPipeline* pipe = SDL_CreateGPUGraphicsPipeline(device, ci);
    if (pipe) {
        rainfall::dev::gpuTrackerRecord(gpu::ResType::Pipeline, pipe, 0, file, line);
    }
    return pipe;
}

static inline SDL_GPUShader* createShader(SDL_GPUDevice* device,
                                                    const SDL_GPUShaderCreateInfo* ci,
                                                    const char* file, int line) {
    SDL_GPUShader* shader = SDL_CreateGPUShader(device, ci);
    if (shader) {
        rainfall::dev::gpuTrackerRecord(gpu::ResType::Shader, shader, ci->code_size, file, line);
    }
    return shader;
}

static inline SDL_GPUSampler* createSampler(SDL_GPUDevice* device,
                                                      const SDL_GPUSamplerCreateInfo* ci,
                                                      const char* file, int line) {
    SDL_GPUSampler* sampler = SDL_CreateGPUSampler(device, ci);
    if (sampler) {
        rainfall::dev::gpuTrackerRecord(gpu::ResType::Sampler, sampler, 0, file, line);
    }
    return sampler;
}

static inline void releaseTexture(SDL_GPUDevice* device, SDL_GPUTexture* tex) {
    if (tex) rainfall::dev::gpuTrackerRemove(gpu::ResType::Texture, tex);
    SDL_ReleaseGPUTexture(device, tex);
}

static inline void releaseBuffer(SDL_GPUDevice* device, SDL_GPUBuffer* buf) {
    if (buf) rainfall::dev::gpuTrackerRemove(gpu::ResType::Buffer, buf);
    SDL_ReleaseGPUBuffer(device, buf);
}

static inline void releaseTransferBuffer(SDL_GPUDevice* device, SDL_GPUTransferBuffer* buf) {
    if (buf) rainfall::dev::gpuTrackerRemove(gpu::ResType::TransferBuffer, buf);
    SDL_ReleaseGPUTransferBuffer(device, buf);
}

static inline void releaseGraphicsPipeline(SDL_GPUDevice* device, SDL_GPUGraphicsPipeline* pipe) {
    if (pipe) rainfall::dev::gpuTrackerRemove(gpu::ResType::Pipeline, pipe);
    SDL_ReleaseGPUGraphicsPipeline(device, pipe);
}

static inline void releaseShader(SDL_GPUDevice* device, SDL_GPUShader* shader) {
    if (shader) rainfall::dev::gpuTrackerRemove(gpu::ResType::Shader, shader);
    SDL_ReleaseGPUShader(device, shader);
}

static inline void releaseSampler(SDL_GPUDevice* device, SDL_GPUSampler* sampler) {
    if (sampler) rainfall::dev::gpuTrackerRemove(gpu::ResType::Sampler, sampler);
    SDL_ReleaseGPUSampler(device, sampler);
}

static inline void releaseFence(SDL_GPUDevice* device, SDL_GPUFence* fence) {
    if (fence) rainfall::dev::gpuTrackerRemove(gpu::ResType::Fence, fence);
    SDL_ReleaseGPUFence(device, fence);
}
} // namespace rainfall::tracked


#define SDL_CreateGPUTexture(device, ci)              rainfall::tracked::createTexture((device), (ci), __FILE__, __LINE__)
#define SDL_CreateGPUBuffer(device, ci)                rainfall::tracked::createBuffer((device), (ci), __FILE__, __LINE__)
#define SDL_CreateGPUTransferBuffer(device, ci)        rainfall::tracked::createTransferBuffer((device), (ci), __FILE__, __LINE__)
#define SDL_CreateGPUGraphicsPipeline(device, ci)      rainfall::tracked::createGraphicsPipeline((device), (ci), __FILE__, __LINE__)
#define SDL_CreateGPUShader(device, ci)                rainfall::tracked::createShader((device), (ci), __FILE__, __LINE__)
#define SDL_CreateGPUSampler(device, ci)                rainfall::tracked::createSampler((device), (ci), __FILE__, __LINE__)

#define SDL_ReleaseGPUTexture(device, tex)              rainfall::tracked::releaseTexture((device), (tex))
#define SDL_ReleaseGPUBuffer(device, buf)                rainfall::tracked::releaseBuffer((device), (buf))
#define SDL_ReleaseGPUTransferBuffer(device, buf)        rainfall::tracked::releaseTransferBuffer((device), (buf))
#define SDL_ReleaseGPUGraphicsPipeline(device, pipe)     rainfall::tracked::releaseGraphicsPipeline((device), (pipe))
#define SDL_ReleaseGPUShader(device, shader)             rainfall::tracked::releaseShader((device), (shader))
#define SDL_ReleaseGPUSampler(device, sampler)           rainfall::tracked::releaseSampler((device), (sampler))
#define SDL_ReleaseGPUFence(device, fence)               rainfall::tracked::releaseFence((device), (fence))

#endif
