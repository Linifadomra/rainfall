#include "rainfall/utility/enum_utils.h"
#include "rainfall/render/rf_host_alloc.h"
#include "rainfall/dev/gpu_tracker.h"

#if RAINFALL_DEV_MODE

#include <algorithm>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <utility>
#include <vector>

namespace rainfall::dev {
namespace {

struct GpuAllocEntry {
    size_t       bytes;
    rainfall::gpu::ResType type;
    const char*  file;
    int          line;
    u32          serial;
};

std::mutex s_mutex;
std::unordered_map<void*, GpuAllocEntry, std::hash<void*>, std::equal_to<void*>,
                   rainfall::HostAllocator<std::pair<void* const, GpuAllocEntry> > >
    s_live;
size_t s_liveBytes = 0;
u32    s_serial = 0;

}
} // namespace rainfall::dev


void rainfall::dev::gpuTrackerRecord(rainfall::gpu::ResType type, void* handle, size_t bytes,
                                     const char* file, int line) {
    if (!handle) return;

    std::lock_guard<std::mutex> lock(s_mutex);
    GpuAllocEntry entry{bytes, type, file, line, ++s_serial};
    s_live[handle] = entry;
    s_liveBytes += bytes;
}

bool rainfall::dev::gpuTrackerRemove(rainfall::gpu::ResType type, void* handle) {
    if (!handle) return false;

    std::lock_guard<std::mutex> lock(s_mutex);
    auto it = s_live.find(handle);
    if (it == s_live.end()) {
        return false;
    }
    (void)type;
    s_liveBytes -= it->second.bytes;
    s_live.erase(it);
    return true;
}

size_t rainfall::dev::gpuTrackerGetLiveCount() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_live.size();
}

size_t rainfall::dev::gpuTrackerGetLiveBytes() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_liveBytes;
}

u32 rainfall::dev::gpuTrackerGetTotalSerial() {
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_serial;
}

size_t rainfall::dev::gpuTrackerCollectByType(rainfall::gpu::ResTypeEntry* out, size_t maxEntries) {
    std::lock_guard<std::mutex> lock(s_mutex);

    rainfall::gpu::ResTypeEntry totals[rainfall::toUnderlying(rainfall::gpu::ResType::Count)] = {};
    for (int i = 0; i < rainfall::toUnderlying(rainfall::gpu::ResType::Count); ++i) {
        totals[i].type = (rainfall::gpu::ResType)i;
    }

    for (const auto& kv : s_live) {
        totals[rainfall::toUnderlying(kv.second.type)].count += 1;
        totals[rainfall::toUnderlying(kv.second.type)].bytes += kv.second.bytes;
    }

    size_t n = 0;
    for (int i = 0; i < rainfall::toUnderlying(rainfall::gpu::ResType::Count) && n < maxEntries; ++i) {
        if (totals[i].count > 0) {
            out[n++] = totals[i];
        }
    }
    return n;
}

size_t rainfall::dev::gpuTrackerCollectBySite(rainfall::gpu::ResSiteEntry* out, size_t maxEntries) {
    std::lock_guard<std::mutex> lock(s_mutex);

    std::unordered_map<uint64_t, rainfall::gpu::ResSiteEntry> bySite;
    bySite.reserve(64);

    for (const auto& kv : s_live) {
        const GpuAllocEntry& e = kv.second;
        uint64_t key = (uint64_t)(uintptr_t)e.file ^ ((uint64_t)e.line << 32) ^ ((uint64_t)e.type << 48);

        auto it = bySite.find(key);
        if (it == bySite.end()) {
            rainfall::gpu::ResSiteEntry entry{};
            entry.file = e.file;
            entry.line = e.line;
            entry.type = e.type;
            entry.count = 1;
            entry.bytes = e.bytes;
            bySite.emplace(key, entry);
        } else {
            it->second.count += 1;
            it->second.bytes += e.bytes;
        }
    }

    std::vector<rainfall::gpu::ResSiteEntry> sorted;
    sorted.reserve(bySite.size());
    for (auto& kv : bySite) sorted.push_back(kv.second);
    std::sort(sorted.begin(), sorted.end(), [](const rainfall::gpu::ResSiteEntry& a, const rainfall::gpu::ResSiteEntry& b) {
        return a.bytes > b.bytes;
    });

    size_t n = std::min(maxEntries, sorted.size());
    for (size_t i = 0; i < n; ++i) out[i] = sorted[i];
    return n;
}

size_t rainfall::dev::gpuTrackerCollectLargest(rainfall::gpu::ResSummary* out, size_t maxEntries) {
    std::lock_guard<std::mutex> lock(s_mutex);

    std::vector<std::pair<void*, GpuAllocEntry>> sorted(s_live.begin(), s_live.end());
    std::sort(sorted.begin(), sorted.end(), [](const auto& a, const auto& b) {
        return a.second.bytes > b.second.bytes;
    });

    size_t n = std::min(maxEntries, sorted.size());
    for (size_t i = 0; i < n; ++i) {
        const auto& kv = sorted[i];
        out[i] = rainfall::gpu::ResSummary{kv.first, kv.second.bytes, kv.second.type,
                                  kv.second.file, kv.second.line, kv.second.serial};
    }
    return n;
}

const char* rainfall::dev::gpuTrackerTypeName(rainfall::gpu::ResType type) {
    switch (type) {
    case rainfall::gpu::ResType::Texture:         return "Texture";
    case rainfall::gpu::ResType::Buffer:          return "Buffer";
    case rainfall::gpu::ResType::TransferBuffer: return "TransferBuffer";
    case rainfall::gpu::ResType::Pipeline:        return "Pipeline";
    case rainfall::gpu::ResType::Shader:          return "Shader";
    case rainfall::gpu::ResType::Sampler:         return "Sampler";
    case rainfall::gpu::ResType::Fence:           return "Fence";
    default:                         return "?";
    }
}

#endif
