#pragma once

#ifndef RF_DEV_GPU_TRACKER_H
#define RF_DEV_GPU_TRACKER_H

#include "dolphin/types.h"

namespace rainfall::gpu {
enum class ResType {
    Texture = 0,
    Buffer,
    TransferBuffer,
    Pipeline,
    Shader,
    Sampler,
    Fence,
    Count,
};
} // namespace rainfall::gpu

namespace rainfall::gpu {
struct ResTypeEntry {
    ResType type;
    size_t       count;
    size_t       bytes;
};
} // namespace rainfall::gpu

namespace rainfall::gpu {
struct ResSiteEntry {
    const char* file;
    int         line;
    ResType type;
    size_t      count;
    size_t      bytes;
};
} // namespace rainfall::gpu

namespace rainfall::gpu {
struct ResSummary {
    void*       handle;
    size_t      bytes;
    ResType type;
    const char* file;
    int         line;
    u32         serial;
};
} // namespace rainfall::gpu

#if RAINFALL_DEV_MODE

namespace rainfall::dev {

void gpuTrackerRecord(rainfall::gpu::ResType type, void* handle, size_t bytes,
                         const char* file, int line);
bool gpuTrackerRemove(rainfall::gpu::ResType type, void* handle);

size_t   gpuTrackerGetLiveCount(void);
size_t   gpuTrackerGetLiveBytes(void);
u32      gpuTrackerGetTotalSerial(void);
size_t   gpuTrackerCollectByType(rainfall::gpu::ResTypeEntry* out, size_t maxEntries);
size_t   gpuTrackerCollectBySite(rainfall::gpu::ResSiteEntry* out, size_t maxEntries);
size_t   gpuTrackerCollectLargest(rainfall::gpu::ResSummary* out, size_t maxEntries);
const char* gpuTrackerTypeName(rainfall::gpu::ResType type);

#define RF_GPU_TRACK(type, handle, bytes) \
    gpuTrackerRecord((type), (void*)(handle), (size_t)(bytes), __FILE__, __LINE__)

#define RF_GPU_UNTRACK(type, handle) \
    gpuTrackerRemove((type), (void*)(handle))

} // namespace rainfall::dev

#else

namespace rainfall::dev {

static inline void gpuTrackerRecord(rainfall::gpu::ResType type, void* handle, size_t bytes,
                                       const char* file, int line) {
    (void)type; (void)handle; (void)bytes; (void)file; (void)line;
}
static inline bool gpuTrackerRemove(rainfall::gpu::ResType type, void* handle) {
    (void)type; (void)handle;
    return false;
}

#define RF_GPU_TRACK(type, handle, bytes) ((void)0)
#define RF_GPU_UNTRACK(type, handle)      ((void)0)

} // namespace rainfall::dev

#endif

#endif
