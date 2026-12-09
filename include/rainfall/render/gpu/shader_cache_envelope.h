#pragma once

#ifndef RAINFALL_SHADER_CACHE_ENVELOPE_H
#define RAINFALL_SHADER_CACHE_ENVELOPE_H

#include "dolphin/types.h"
#include "rainfall/render/rf_host_alloc.h"

#include <string>
#include <unordered_map>

namespace rainfall::shadercache {
std::string getTargetHookTag(const std::string& source, const std::string& defaultTag);
} // namespace rainfall::shadercache


namespace rainfall::shader {
template <typename Entry>
class CacheEnvelope {
public:
    using Map = std::unordered_map<u64, Entry, std::hash<u64>, std::equal_to<u64>,
                                   rainfall::HostAllocator<std::pair<const u64, Entry> > >;

    Map& cache() { return m_cache; }
    const Map& cache() const { return m_cache; }

    void switchCache(u64 newSourceHash) {
        m_multiCaches[m_currentSourceHash] = std::move(m_cache);
        m_cache.clear();

        auto it = m_multiCaches.find(newSourceHash);
        if (it != m_multiCaches.end()) {
            m_cache = std::move(it->second);
            m_multiCaches.erase(it);
        }
        m_currentSourceHash = newSourceHash;
    }

    template <typename DestroyFn>
    void clear(DestroyFn destroy) {
        for (auto& entry : m_cache) destroy(entry.second);
        m_cache.clear();
        for (auto& sub : m_multiCaches) {
            for (auto& entry : sub.second) destroy(entry.second);
        }
        m_multiCaches.clear();
        m_currentSourceHash = 0;
    }

    u64 currentSourceHash() const { return m_currentSourceHash; }

private:
    Map m_cache;
    std::unordered_map<u64, Map, std::hash<u64>, std::equal_to<u64>,
                       rainfall::HostAllocator<std::pair<const u64, Map> > > m_multiCaches;
    u64 m_currentSourceHash = 0;
};
} // namespace rainfall::shader

#endif
