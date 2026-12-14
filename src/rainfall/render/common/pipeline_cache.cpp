#include "rainfall/render/gpu/pipeline_cache.h"
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/gx_internal/internal.h"

rainfall::PipelineCache g_rfPipelineCache;

void rainfall::PipelineCache::init(rainfall::PipelineCacheCallbacks callbacks) {
    m_callbacks = callbacks;
}

void rainfall::PipelineCache::shutdown() {
    clear();
    m_callbacks = rainfall::PipelineCacheCallbacks{};
}

u64 rainfall::PipelineCache::hashKey(u64 shaderHash, u8 primType, const rainfall::gpu::RenderState* state) {
    u64 stateKey = 0;
    if (state) {
        stateKey |= (u64)state->colorWrite      << 0;
        stateKey |= (u64)state->alphaWrite      << 1;
        stateKey |= (u64)state->depthTest       << 2;
        stateKey |= (u64)state->depthWrite      << 3;
        stateKey |= (u64)state->depthFunc       << 4;
        stateKey |= (u64)state->cullMode        << 7;
        stateKey |= (u64)state->blendMode       << 9;
        stateKey |= (u64)state->srcFactor       << 11;
        stateKey |= (u64)state->dstFactor       << 15;
        stateKey |= (u64)state->logicOp         << 19;
        stateKey |= (u64)state->dstAlphaEnabled << 23;
        stateKey |= (u64)state->depthClip       << 27;
    }
    stateKey |= (u64)primType << 24;

    u64 h = shaderHash;
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdULL;
    h ^= h >> 33;
    return h ^ stateKey;
}

void* rainfall::PipelineCache::getOrCreate(u64 shaderHash, u8 primType, const rainfall::gpu::RenderState* state,
                                           const rainfall::shader::Config* shaderConfig) {
    u64 key = hashKey(shaderHash, primType, state);
    void* cached = nullptr;
    if (find(key, &cached)) return cached;

    if (!m_callbacks.createPipelineWithState) return nullptr;
    void* pipeline = m_callbacks.createPipelineWithState(shaderHash, primType, state, shaderConfig);
    if (pipeline) {
        insert(key, pipeline);
    }
    return pipeline;
}

bool rainfall::PipelineCache::find(u64 key, void** outPipeline) const {
    auto it = m_cache.find(key);
    if (it == m_cache.end()) return false;
    if (outPipeline) *outPipeline = it->second;
    return true;
}

void rainfall::PipelineCache::insert(u64 key, void* pipeline) {
    m_cache[key] = pipeline;
}

void rainfall::PipelineCache::switchCache(u64 newSourceHash) {
    m_multiCaches[m_currentSourceHash] = std::move(m_cache);
    m_cache.clear();

    auto it = m_multiCaches.find(newSourceHash);
    if (it != m_multiCaches.end()) {
        m_cache = std::move(it->second);
        m_multiCaches.erase(it);
    }
    m_currentSourceHash = newSourceHash;
}

void rainfall::PipelineCache::clear() {
    if (m_callbacks.destroyPipeline) {
        for (auto& entry : m_cache) {
            m_callbacks.destroyPipeline(entry.second);
        }
        for (auto& sub : m_multiCaches) {
            for (auto& entry : sub.second) {
                m_callbacks.destroyPipeline(entry.second);
            }
        }
    }
    m_cache.clear();
    m_multiCaches.clear();
    m_currentSourceHash = 0;
}
