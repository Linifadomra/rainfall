#include "rainfall/render/common/efb_dest_table.h"
#include "rainfall/render/texture/texture_cache.h"

#include <cstring>

namespace rainfall::efb {
static void efbDestroyHandle(rainfall::efb::DestTable* table, rainfall::efb::TexHandle handle, rainfall::efb::DestroyMode mode) {
    if (!table || handle == rainfall::efb::kTexNull || !table->ops.destroy)
        return;
    table->ops.destroy(handle, mode, table->ops.ctx);
}

static void efbNotifyLost(rainfall::efb::DestTable* table, const void* destPtr) {
    if (!table || !destPtr || !table->ops.onContentLost)
        return;
    table->ops.onContentLost(destPtr, table->ops.ctx);
}

static void efbClearSlotMeta(rainfall::efb::DestSlot* slot) {
    if (slot->destPtr)
        g_rfTextureCache.untrackExternalRange(slot->destPtr, 1);
    slot->destPtr = nullptr;
    slot->texture = rainfall::efb::kTexNull;
    slot->prevTexture = rainfall::efb::kTexNull;
    slot->width = 0;
    slot->height = 0;
    slot->logicalW = 0;
    slot->logicalH = 0;
    slot->hasContent = 0;
    slot->lastUsedFrame = 0;
}

static int efbFindEvictionSlot(rainfall::efb::DestTable* table) {
    const u32 curFrame = table->currentFrame;

    if (table->preferColdEviction) {
        for (int i = 0; i < table->count; i++) {
            if (table->entries[i].destPtr == nullptr)
                return i;
        }
        int oldestIdx = -1;
        u32 oldestFrame = curFrame;
        for (int i = 0; i < table->count; i++) {
            if (table->entries[i].lastUsedFrame + rainfall::gpu::kFrameQueueDepth >= curFrame)
                continue;
            if (table->entries[i].lastUsedFrame < oldestFrame) {
                oldestFrame = table->entries[i].lastUsedFrame;
                oldestIdx = i;
            }
        }
        if (oldestIdx >= 0)
            return oldestIdx;
        oldestFrame = 0xFFFFFFFFu;
        oldestIdx = -1;
        for (int i = 0; i < table->count; i++) {
            if (table->entries[i].lastUsedFrame < oldestFrame) {
                oldestFrame = table->entries[i].lastUsedFrame;
                oldestIdx = i;
            }
        }
        return oldestIdx;
    }

    int oldestIdx = -1;
    u32 oldestFrame = curFrame;
    for (int i = 0; i < table->count; i++) {
        if (table->entries[i].lastUsedFrame < oldestFrame) {
            oldestFrame = table->entries[i].lastUsedFrame;
            oldestIdx = i;
        }
    }
    return oldestIdx;
}
} // namespace rainfall::efb


namespace rainfall::efb {
void destTableInit(DestTable* table, const DestTableOps* ops, u8 keepPrevOnResize,
                        u8 preferColdEviction) {
    if (!table)
        return;
    memset(table, 0, sizeof(*table));
    if (ops)
        table->ops = *ops;
    table->keepPrevOnResize = keepPrevOnResize ? 1 : 0;
    table->preferColdEviction = preferColdEviction ? 1 : 0;
}

TexHandle destTableGetOrCreate(DestTable* table, const void* destPtr, u16 logicalW,
                                         u16 logicalH, u16 uw, u16 uh, u8 isDepth) {
    if (!table || !table->ops.create)
        return kTexNull;

    for (int i = 0; i < table->count; i++) {
        DestSlot* slot = &table->entries[i];
        if (slot->destPtr != destPtr || slot->isDepth != isDepth)
            continue;

        if (slot->width == uw && slot->height == uh) {
            slot->logicalW = logicalW;
            slot->logicalH = logicalH;
            slot->lastUsedFrame = table->currentFrame;
            return slot->texture;
        }

        if (table->keepPrevOnResize) {
            if (slot->prevTexture != kTexNull) {
                efbDestroyHandle(table, slot->prevTexture, DestroyMode::Defer);
                slot->prevTexture = kTexNull;
            }
            if (slot->hasContent && slot->texture != kTexNull) {
                slot->prevTexture = slot->texture;
            } else {
                efbDestroyHandle(table, slot->texture, DestroyMode::Defer);
            }
        } else {
            efbDestroyHandle(table, slot->texture, DestroyMode::Defer);
            slot->prevTexture = kTexNull;
        }

        TexHandle created = table->ops.create(uw, uh, isDepth, table->ops.ctx);
        slot->texture = created;
        slot->hasContent = 0;
        slot->width = created != kTexNull ? uw : 0;
        slot->height = created != kTexNull ? uh : 0;
        slot->logicalW = logicalW;
        slot->logicalH = logicalH;
        slot->lastUsedFrame = table->currentFrame;
        return created;
    }

    int idx;
    if (table->count >= gpu::kMaxEfbCopies) {
        idx = efbFindEvictionSlot(table);
        if (idx < 0)
            return kTexNull;
        DestSlot* slot = &table->entries[idx];
        if (slot->destPtr && slot->destPtr != destPtr)
            efbNotifyLost(table, slot->destPtr);
        efbDestroyHandle(table, slot->texture, DestroyMode::Defer);
        efbDestroyHandle(table, slot->prevTexture, DestroyMode::Defer);
        efbClearSlotMeta(slot);
        slot->isCtf = 0;
    } else {
        idx = table->count++;
        memset(&table->entries[idx], 0, sizeof(table->entries[idx]));
    }

    TexHandle created = table->ops.create(uw, uh, isDepth, table->ops.ctx);
    DestSlot* slot = &table->entries[idx];
    slot->destPtr = destPtr;
    if (destPtr)
        g_rfTextureCache.trackExternalRange(destPtr, 1);
    slot->texture = created;
    slot->prevTexture = kTexNull;
    slot->hasContent = 0;
    slot->width = created != kTexNull ? uw : 0;
    slot->height = created != kTexNull ? uh : 0;
    slot->logicalW = logicalW;
    slot->logicalH = logicalH;
    slot->isDepth = isDepth;
    slot->isCtf = 0;
    slot->lastUsedFrame = table->currentFrame;
    return created;
}

TexHandle destTableLookupEx(DestTable* table, const void* destPtr, u16 w, u16 h,
                                      int* outIsColorCopy) {
    if (outIsColorCopy)
        *outIsColorCopy = 0;
    if (!table || !destPtr)
        return kTexNull;

    DestSlot* found = nullptr;
    for (int i = 0; i < table->count; i++) {
        DestSlot* slot = &table->entries[i];
        if (slot->destPtr == destPtr && slot->texture != kTexNull && slot->width == w &&
            slot->height == h) {
            found = slot;
            break;
        }
    }
    if (!found) {
        for (int i = 0; i < table->count; i++) {
            DestSlot* slot = &table->entries[i];
            if (slot->destPtr == destPtr && slot->texture != kTexNull && !slot->isDepth) {
                found = slot;
                break;
            }
        }
    }
    if (!found)
        return kTexNull;
    found->lastUsedFrame = table->currentFrame;
    if (outIsColorCopy)
        *outIsColorCopy = (!found->isDepth && !found->isCtf) ? 1 : 0;
    return found->texture;
}

TexHandle destTableLookup(DestTable* table, const void* destPtr, u16 w, u16 h) {
    return rainfall::efb::destTableLookupEx(table, destPtr, w, h, nullptr);
}

void destTableNoteIsCtf(DestTable* table, const void* destPtr, u8 isCtf) {
    if (!table)
        return;
    for (int i = 0; i < table->count; i++) {
        if (table->entries[i].destPtr == destPtr) {
            table->entries[i].isCtf = isCtf;
            return;
        }
    }
}

int destTableIsCtfDest(const DestTable* table, const void* destPtr) {
    if (!table)
        return 0;
    for (int i = 0; i < table->count; i++) {
        if (table->entries[i].destPtr == destPtr)
            return table->entries[i].isCtf ? 1 : 0;
    }
    return 0;
}

int destTableQuery(const DestTable* table, const void* destPtr, int* outIsColorCopy) {
    if (outIsColorCopy)
        *outIsColorCopy = 0;
    if (!table)
        return 0;
    for (int i = 0; i < table->count; i++) {
        if (table->entries[i].destPtr != destPtr)
            continue;
        if (outIsColorCopy)
            *outIsColorCopy =
                (!table->entries[i].isDepth && !table->entries[i].isCtf) ? 1 : 0;
        return 1;
    }
    return 0;
}

int destTableIsColorCopy(const DestTable* table, const void* destPtr) {
    int isColor = 0;
    return rainfall::efb::destTableQuery(table, destPtr, &isColor) ? isColor : 0;
}

int destTableIsKnownDest(const DestTable* table, const void* destPtr) {
    return rainfall::efb::destTableQuery(table, destPtr, nullptr);
}

void destTableInvalidateRange(DestTable* table, uintptr_t start, uintptr_t end) {
    if (!table)
        return;
    for (int i = 0; i < table->count; i++) {
        DestSlot* slot = &table->entries[i];
        uintptr_t p = (uintptr_t)slot->destPtr;
        if (p < start || p >= end)
            continue;
        if (slot->destPtr)
            efbNotifyLost(table, slot->destPtr);
        efbDestroyHandle(table, slot->texture, DestroyMode::Defer);
        efbDestroyHandle(table, slot->prevTexture, DestroyMode::Defer);
        efbClearSlotMeta(slot);
    }
}

void destTableMarkContent(DestTable* table, const void* destPtr, u8 isDepth) {
    if (!table || !destPtr || !table->keepPrevOnResize)
        return;
    for (int i = 0; i < table->count; i++) {
        DestSlot* slot = &table->entries[i];
        if (slot->destPtr != destPtr || slot->isDepth != isDepth ||
            slot->texture == kTexNull)
            continue;
        slot->hasContent = 1;
        if (slot->prevTexture != kTexNull) {
            efbDestroyHandle(table, slot->prevTexture, DestroyMode::Defer);
            slot->prevTexture = kTexNull;
        }
        break;
    }
}

void destTableGetTextureSize(const DestTable* table, const void* destPtr, u16* w,
                                  u16* h) {
    if (w)
        *w = 0;
    if (h)
        *h = 0;
    if (!table)
        return;
    for (int i = 0; i < table->count; i++) {
        if (table->entries[i].destPtr == destPtr) {
            if (w)
                *w = table->entries[i].width;
            if (h)
                *h = table->entries[i].height;
            return;
        }
    }
}

void destTableCleanup(DestTable* table) {
    if (!table)
        return;
    for (int i = 0; i < table->count; i++) {
        DestSlot* slot = &table->entries[i];
        if (slot->destPtr)
            efbNotifyLost(table, slot->destPtr);
        efbDestroyHandle(table, slot->texture, DestroyMode::Now);
        efbDestroyHandle(table, slot->prevTexture, DestroyMode::Now);
        efbClearSlotMeta(slot);
    }
    table->count = 0;
    table->currentFrame = 0;
}

void destTableAdvanceFrame(DestTable* table) {
    if (table)
        table->currentFrame++;
}
} // namespace rainfall::efb

