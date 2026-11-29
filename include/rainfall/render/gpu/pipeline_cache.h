#pragma once

#ifndef RAINFALL_PIPELINE_CACHE_H
#define RAINFALL_PIPELINE_CACHE_H

#include "dolphin/types.h"

#ifdef __cplusplus
#include <unordered_map>

#include "rainfall/render/rf_host_alloc.h"
#endif

namespace rainfall::gpu {
struct RenderState;
} // namespace rainfall::gpu
namespace rainfall::shader {
struct Config;
} // namespace rainfall::shader

#ifdef __cplusplus
extern "C" {
#endif

namespace rainfall {
struct PipelineCacheCallbacks {
    void* (*createPipelineWithState)(u64 shaderHash, u8 primType,
                                      const struct rainfall::gpu::RenderState* state,
                                      const struct rainfall::shader::Config* shaderConfig);
    void (*destroyPipeline)(void* pipeline);
};
} // namespace rainfall

#ifdef __cplusplus
}

namespace rainfall {
using PipelineMap = std::unordered_map<u64, void*, std::hash<u64>, std::equal_to<u64>,
                                         rainfall::HostAllocator<std::pair<const u64, void*> > >;
} // namespace rainfall
namespace rainfall {
using PipelineMultiCache =
    std::unordered_map<u64, rainfall::PipelineMap, std::hash<u64>, std::equal_to<u64>,
                       rainfall::HostAllocator<std::pair<const u64, rainfall::PipelineMap> > >;
} // namespace rainfall

namespace rainfall {
class PipelineCache {
public:
    void init(rainfall::PipelineCacheCallbacks callbacks);
    void shutdown();

    static u64 hashKey(u64 shaderHash, u8 primType, const rainfall::gpu::RenderState* state);

    void* getOrCreate(u64 shaderHash, u8 primType, const rainfall::gpu::RenderState* state,
                      const rainfall::shader::Config* shaderConfig);

    bool find(u64 key, void** outPipeline) const;
    void insert(u64 key, void* pipeline);

    void switchCache(u64 newSourceHash);
    void clear();

private:
    rainfall::PipelineCacheCallbacks m_callbacks{};
    rainfall::PipelineMap m_cache;
    rainfall::PipelineMultiCache m_multiCaches;
    u64 m_currentSourceHash = 0;
};
} // namespace rainfall

extern rainfall::PipelineCache g_rfPipelineCache;

#endif

#endif
