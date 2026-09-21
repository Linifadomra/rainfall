#pragma once

#ifndef RAINFALL_PIPELINE_CACHE_H
#define RAINFALL_PIPELINE_CACHE_H

#include "dolphin/types.h"

#ifdef __cplusplus
#include <unordered_map>

#include "rainfall/render/rf_host_alloc.h"
#endif

struct RFGPURenderState;
struct RFShaderConfig;

#ifdef __cplusplus
extern "C" {
#endif

typedef struct RFPipelineCacheCallbacks {
    void* (*createPipelineWithState)(u64 shaderHash, u8 primType,
                                      const struct RFGPURenderState* state,
                                      const struct RFShaderConfig* shaderConfig);
    void (*destroyPipeline)(void* pipeline);
} RFPipelineCacheCallbacks;

#ifdef __cplusplus
}

using RFPipelineMap = std::unordered_map<u64, void*, std::hash<u64>, std::equal_to<u64>,
                                         RFHostAllocator<std::pair<const u64, void*> > >;
using RFPipelineMultiCache =
    std::unordered_map<u64, RFPipelineMap, std::hash<u64>, std::equal_to<u64>,
                       RFHostAllocator<std::pair<const u64, RFPipelineMap> > >;

class RFPipelineCache {
public:
    void init(RFPipelineCacheCallbacks callbacks);
    void shutdown();

    static u64 hashKey(u64 shaderHash, u8 primType, const RFGPURenderState* state);

    void* getOrCreate(u64 shaderHash, u8 primType, const RFGPURenderState* state,
                      const RFShaderConfig* shaderConfig);

    bool find(u64 key, void** outPipeline) const;
    void insert(u64 key, void* pipeline);

    void switchCache(u64 newSourceHash);
    void clear();

private:
    RFPipelineCacheCallbacks m_callbacks{};
    RFPipelineMap m_cache;
    RFPipelineMultiCache m_multiCaches;
    u64 m_currentSourceHash = 0;
};

extern RFPipelineCache g_rfPipelineCache;

#endif

#endif
