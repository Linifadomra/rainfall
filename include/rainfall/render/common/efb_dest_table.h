#pragma once

#include "dolphin/types.h"
#include "rainfall/render/gpu/gpu.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef u64 RFEfbTexHandle;
#define RF_EFB_TEX_NULL ((RFEfbTexHandle)0)



typedef enum RFEfbDestroyMode {
    RF_EFB_DESTROY_DEFER = 0,
    RF_EFB_DESTROY_NOW = 1,
} RFEfbDestroyMode;

typedef struct RFEfbDestSlot {
    const void* destPtr;
    RFEfbTexHandle texture;
    RFEfbTexHandle prevTexture;
    u16 width;
    u16 height;
    u16 logicalW;
    u16 logicalH;
    u8 isDepth;
    u8 isCtf;
    u8 hasContent;
    u32 lastUsedFrame;
} RFEfbDestSlot;

typedef struct RFEfbDestTableOps {
    void* ctx;
    RFEfbTexHandle (*create)(u16 w, u16 h, u8 isDepth, void* ctx);
    void (*destroy)(RFEfbTexHandle handle, RFEfbDestroyMode mode, void* ctx);
    void (*onContentLost)(const void* destPtr, void* ctx);
} RFEfbDestTableOps;

typedef struct RFEfbDestTable {
    RFEfbDestSlot entries[RF_GPU_MAX_EFB_COPIES];
    int count;
    u32 currentFrame;
    u8 keepPrevOnResize;
    u8 preferColdEviction;
    RFEfbDestTableOps ops;
} RFEfbDestTable;

}

namespace rainfall::efb {
void destTableInit(RFEfbDestTable* table, const RFEfbDestTableOps* ops, u8 keepPrevOnResize,
                        u8 preferColdEviction);

RFEfbTexHandle destTableGetOrCreate(RFEfbDestTable* table, const void* destPtr, u16 logicalW,
                                         u16 logicalH, u16 uw, u16 uh, u8 isDepth);

RFEfbTexHandle destTableLookup(RFEfbDestTable* table, const void* destPtr, u16 w, u16 h);
RFEfbTexHandle destTableLookupEx(RFEfbDestTable* table, const void* destPtr, u16 w, u16 h,
                                      int* outIsColorCopy);
int destTableQuery(const RFEfbDestTable* table, const void* destPtr, int* outIsColorCopy);

void destTableNoteIsCtf(RFEfbDestTable* table, const void* destPtr, u8 isCtf);
int destTableIsCtfDest(const RFEfbDestTable* table, const void* destPtr);
int destTableIsColorCopy(const RFEfbDestTable* table, const void* destPtr);
int destTableIsKnownDest(const RFEfbDestTable* table, const void* destPtr);

void destTableInvalidateRange(RFEfbDestTable* table, uintptr_t start, uintptr_t end);
void destTableMarkContent(RFEfbDestTable* table, const void* destPtr, u8 isDepth);
void destTableGetTextureSize(const RFEfbDestTable* table, const void* destPtr, u16* w,
                                  u16* h);

void destTableCleanup(RFEfbDestTable* table);
void destTableAdvanceFrame(RFEfbDestTable* table);
} // namespace rainfall::efb
