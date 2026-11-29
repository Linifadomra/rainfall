#pragma once

#include "dolphin/types.h"
#include "rainfall/render/gpu/gpu.h"

#ifdef __cplusplus
extern "C" {
#endif

namespace rainfall::efb {
using TexHandle = u64;
inline constexpr rainfall::efb::TexHandle kTexNull = ((rainfall::efb::TexHandle)0);
} // namespace rainfall::efb



namespace rainfall::efb {
enum class DestroyMode {
    Defer = 0,
    Now = 1,
};
} // namespace rainfall::efb

namespace rainfall::efb {
struct DestSlot {
    const void* destPtr;
    rainfall::efb::TexHandle texture;
    rainfall::efb::TexHandle prevTexture;
    u16 width;
    u16 height;
    u16 logicalW;
    u16 logicalH;
    u8 isDepth;
    u8 isCtf;
    u8 hasContent;
    u32 lastUsedFrame;
};
} // namespace rainfall::efb

namespace rainfall::efb {
struct DestTableOps {
    void* ctx;
    rainfall::efb::TexHandle (*create)(u16 w, u16 h, u8 isDepth, void* ctx);
    void (*destroy)(rainfall::efb::TexHandle handle, DestroyMode mode, void* ctx);
    void (*onContentLost)(const void* destPtr, void* ctx);
};
} // namespace rainfall::efb

namespace rainfall::efb {
struct DestTable {
    rainfall::efb::DestSlot entries[gpu::kMaxEfbCopies];
    int count;
    u32 currentFrame;
    u8 keepPrevOnResize;
    u8 preferColdEviction;
    rainfall::efb::DestTableOps ops;
};
} // namespace rainfall::efb

}

namespace rainfall::efb {
void destTableInit(DestTable* table, const DestTableOps* ops, u8 keepPrevOnResize,
                        u8 preferColdEviction);

TexHandle destTableGetOrCreate(DestTable* table, const void* destPtr, u16 logicalW,
                                         u16 logicalH, u16 uw, u16 uh, u8 isDepth);

TexHandle destTableLookup(DestTable* table, const void* destPtr, u16 w, u16 h);
TexHandle destTableLookupEx(DestTable* table, const void* destPtr, u16 w, u16 h,
                                      int* outIsColorCopy);
int destTableQuery(const DestTable* table, const void* destPtr, int* outIsColorCopy);

void destTableNoteIsCtf(DestTable* table, const void* destPtr, u8 isCtf);
int destTableIsCtfDest(const DestTable* table, const void* destPtr);
int destTableIsColorCopy(const DestTable* table, const void* destPtr);
int destTableIsKnownDest(const DestTable* table, const void* destPtr);

void destTableInvalidateRange(DestTable* table, uintptr_t start, uintptr_t end);
void destTableMarkContent(DestTable* table, const void* destPtr, u8 isDepth);
void destTableGetTextureSize(const DestTable* table, const void* destPtr, u16* w,
                                  u16* h);

void destTableCleanup(DestTable* table);
void destTableAdvanceFrame(DestTable* table);
} // namespace rainfall::efb
