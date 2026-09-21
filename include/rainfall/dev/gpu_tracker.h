#pragma once

#ifndef RF_DEV_GPU_TRACKER_H
#define RF_DEV_GPU_TRACKER_H

#include "dolphin/types.h"

#ifdef __cplusplus
extern "C" {
#endif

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

void rfGpuTrackerRecord(RFGpuResType type, void* handle, size_t bytes,
                         const char* file, int line);
bool rfGpuTrackerRemove(RFGpuResType type, void* handle);

size_t   rfGpuTrackerGetLiveCount(void);
size_t   rfGpuTrackerGetLiveBytes(void);
u32      rfGpuTrackerGetTotalSerial(void);
size_t   rfGpuTrackerCollectByType(RFGpuResTypeEntry* out, size_t maxEntries);
size_t   rfGpuTrackerCollectBySite(RFGpuResSiteEntry* out, size_t maxEntries);
size_t   rfGpuTrackerCollectLargest(RFGpuResSummary* out, size_t maxEntries);
const char* rfGpuTrackerTypeName(RFGpuResType type);

#define RF_GPU_TRACK(type, handle, bytes) \
    rfGpuTrackerRecord((type), (void*)(handle), (size_t)(bytes), __FILE__, __LINE__)

#define RF_GPU_UNTRACK(type, handle) \
    rfGpuTrackerRemove((type), (void*)(handle))

#else

static inline void rfGpuTrackerRecord(RFGpuResType type, void* handle, size_t bytes,
                                       const char* file, int line) {
    (void)type; (void)handle; (void)bytes; (void)file; (void)line;
}
static inline bool rfGpuTrackerRemove(RFGpuResType type, void* handle) {
    (void)type; (void)handle;
    return false;
}

#define RF_GPU_TRACK(type, handle, bytes) ((void)0)
#define RF_GPU_UNTRACK(type, handle)      ((void)0)

#endif

#ifdef __cplusplus
}
#endif

#endif
