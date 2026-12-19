#pragma once

#include "dolphin/types.h"

#include <atomic>
#include <cstring>
#include <mutex>
#include <new>

namespace rainfall::gpu {

inline u32 persistentVertexPageCapacity(u32 baseCapacity, u32 size) {
    u32 capacity = baseCapacity;
    while (capacity < size) {
        if (capacity > 0x80000000u) return 0;
        capacity <<= 1;
    }
    return capacity;
}

template <class Page, u32 MaxPages>
struct PersistentVertexPool {
    Page pages[MaxPages];
    std::mutex mutex;
    alignas(64) std::atomic<u32> count{0};
    alignas(64) std::atomic<u32> generation{1};
    u64 frame = 0;

    template <class OnFull>
    bool alloc(const void* data, u32 size, u32 baseCapacity, u64* outBufferHandle,
               u32* outOffset, OnFull&& onFull) {
        std::lock_guard<std::mutex> lock(mutex);

        u32 pageIndex = count.load(std::memory_order_relaxed);
        if (pageIndex > 0) {
            Page& last = pages[pageIndex - 1];
            if (last.writeOffset + size <= last.capacity) pageIndex--;
        }

        if (pageIndex == count.load(std::memory_order_relaxed)) {
            if (pageIndex >= MaxPages) {
                if (!onFull()) return false;
                pageIndex = 0;
            }
            const u32 capacity = persistentVertexPageCapacity(baseCapacity, size);
            if (capacity < size) return false;
            Page& fresh = pages[pageIndex];
            fresh = {};
            try {
                fresh.shadow.resize(capacity);
            } catch (const std::bad_alloc&) {
                fresh = {};
                return false;
            }
            fresh.capacity = capacity;
            count.store(pageIndex + 1, std::memory_order_release);
        }

        Page& page = pages[pageIndex];
        const u32 offset = page.writeOffset;
        page.writeOffset += size;

        *outBufferHandle = ((u64)generation.load(std::memory_order_relaxed) << 32) |
                           ((u64)pageIndex + 1u);
        *outOffset = offset;
        memcpy(page.shadow.data() + offset, data, size);
        return true;
    }
};

} // namespace rainfall::gpu
