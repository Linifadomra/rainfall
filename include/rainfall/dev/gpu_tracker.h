#pragma once

#ifndef RF_DEV_GPU_TRACKER_H
#define RF_DEV_GPU_TRACKER_H

#include "dolphin/types.h"

typedef enum RFGpuResType {
    RF_GPU_RES_TEXTURE = 0,
    RF_GPU_RES_BUFFER,
    RF_GPU_RES_TRANSFER_BUFFER,
    RF_GPU_RES_PIPELINE,
    RF_GPU_RES_SHADER,
    RF_GPU_RES_SAMPLER,
    RF_GPU_RES_FENCE,
    RF_GPU_RES_COUNT
} RFGpuResType;

typedef struct RFGpuResTypeEntry {
    RFGpuResType type;
    size_t       count;
    size_t       bytes;
} RFGpuResTypeEntry;

typedef struct RFGpuResSiteEntry {
    const char* file;
    int         line;
    RFGpuResType type;
    size_t      count;
    size_t      bytes;
} RFGpuResSiteEntry;

typedef struct RFGpuResSummary {
    void*       handle;
    size_t      bytes;
    RFGpuResType type;
    const char* file;
    int         line;
    u32         serial;
} RFGpuResSummary;

#if RAINFALL_DEV_MODE

namespace rainfall::dev {

void gpuTrackerRecord(RFGpuResType type, void* handle, size_t bytes,
                         const char* file, int line);
bool gpuTrackerRemove(RFGpuResType type, void* handle);

size_t   gpuTrackerGetLiveCount(void);
size_t   gpuTrackerGetLiveBytes(void);
u32      gpuTrackerGetTotalSerial(void);
size_t   gpuTrackerCollectByType(RFGpuResTypeEntry* out, size_t maxEntries);
size_t   gpuTrackerCollectBySite(RFGpuResSiteEntry* out, size_t maxEntries);
size_t   gpuTrackerCollectLargest(RFGpuResSummary* out, size_t maxEntries);
const char* gpuTrackerTypeName(RFGpuResType type);

#define RF_GPU_TRACK(type, handle, bytes) \
    gpuTrackerRecord((type), (void*)(handle), (size_t)(bytes), __FILE__, __LINE__)

#define RF_GPU_UNTRACK(type, handle) \
    gpuTrackerRemove((type), (void*)(handle))

} // namespace rainfall::dev

#else

namespace rainfall::dev {

static inline void gpuTrackerRecord(RFGpuResType type, void* handle, size_t bytes,
                                       const char* file, int line) {
    (void)type; (void)handle; (void)bytes; (void)file; (void)line;
}
static inline bool gpuTrackerRemove(RFGpuResType type, void* handle) {
    (void)type; (void)handle;
    return false;
}

#define RF_GPU_TRACK(type, handle, bytes) ((void)0)
#define RF_GPU_UNTRACK(type, handle)      ((void)0)

} // namespace rainfall::dev

#endif

#endif
