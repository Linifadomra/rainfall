#include "rainfall/render/rf_host_alloc.h"
#include "rainfall/dev/cpu_tracker.h"

#if RAINFALL_DEV_MODE

#include <algorithm>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace rainfall::dev {
namespace {

std::atomic<bool> s_enabled(false);

struct CpuAllocEntry {
    size_t      bytes;
    const char* file;
    int         line;
};

std::mutex s_mutex;
std::unordered_map<void*, CpuAllocEntry, std::hash<void*>, std::equal_to<void*>,
                   rainfall::HostAllocator<std::pair<void* const, CpuAllocEntry> > >
    s_live;
size_t s_liveBytes = 0;

}
} // namespace rainfall::dev


void rainfall::dev::cpuTrackerRecord(void* ptr, size_t bytes, const char* file, int line) {
    if (!ptr) return;
    if (!s_enabled.load(std::memory_order_relaxed)) return;

    std::lock_guard<std::mutex> lock(s_mutex);
    s_live[ptr] = CpuAllocEntry{bytes, file, line};
    s_liveBytes += bytes;
}

void rainfall::dev::cpuTrackerRemove(void* ptr) {
    if (!ptr) return;
    if (!s_enabled.load(std::memory_order_relaxed)) return;

    std::lock_guard<std::mutex> lock(s_mutex);
    auto it = s_live.find(ptr);
    if (it == s_live.end()) return;
    s_liveBytes -= it->second.bytes;
    s_live.erase(it);
}

size_t rainfall::dev::cpuTrackerGetLiveCount() {
    s_enabled.store(true, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_live.size();
}

size_t rainfall::dev::cpuTrackerGetLiveBytes() {
    s_enabled.store(true, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_liveBytes;
}

size_t rainfall::dev::cpuTrackerCollectBySite(rainfall::CpuAllocSiteEntry* out, size_t maxEntries) {
    s_enabled.store(true, std::memory_order_relaxed);
    std::lock_guard<std::mutex> lock(s_mutex);

    std::unordered_map<uint64_t, rainfall::CpuAllocSiteEntry> bySite;
    bySite.reserve(64);

    for (const auto& kv : s_live) {
        const CpuAllocEntry& e = kv.second;
        uint64_t key = (uint64_t)(uintptr_t)e.file ^ ((uint64_t)e.line << 32);

        auto it = bySite.find(key);
        if (it == bySite.end()) {
            rainfall::CpuAllocSiteEntry entry{};
            entry.file = e.file;
            entry.line = e.line;
            entry.count = 1;
            entry.bytes = e.bytes;
            bySite.emplace(key, entry);
        } else {
            it->second.count += 1;
            it->second.bytes += e.bytes;
        }
    }

    std::vector<rainfall::CpuAllocSiteEntry> sorted;
    sorted.reserve(bySite.size());
    for (auto& kv : bySite) sorted.push_back(kv.second);
    std::sort(sorted.begin(), sorted.end(), [](const rainfall::CpuAllocSiteEntry& a, const rainfall::CpuAllocSiteEntry& b) {
        return a.bytes > b.bytes;
    });

    size_t n = std::min(maxEntries, sorted.size());
    for (size_t i = 0; i < n; ++i) out[i] = sorted[i];
    return n;
}

#endif
