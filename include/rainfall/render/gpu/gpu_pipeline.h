#pragma once

#ifndef RAINFALL_GPU_PIPELINE_H
#define RAINFALL_GPU_PIPELINE_H

#include "dolphin/types.h"
#include "rainfall/render/gpu/gpu.h"
#if HAS_SDL3
#include <SDL3/SDL.h>
#endif

namespace rainfall::gpu {
void setCustomHLSLSource(const char* source);
void setCustomHLSLSources(const char* vsSource, const char* fsSource);
void shaderPrecompileCustomHLSLSources(const char* vsSource, const char* fsSource);
} // namespace rainfall::gpu

namespace rainfall::deferred {
void deferRelease(void (*callback)(void*), void* userdata);
void flushDeferredReleases();
} // namespace rainfall::deferred

namespace rainfall::gpu {
void deviceLock();
void deviceUnlock();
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
