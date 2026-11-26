#include "rainfall/render/common/efb_dest_table.h"

#include <string.h>

static void efbDestroyHandle(RFEfbDestTable* table, RFEfbTexHandle handle, RFEfbDestroyMode mode) {
    if (!table || handle == RF_EFB_TEX_NULL || !table->ops.destroy)
        return;
    table->ops.destroy(handle, mode, table->ops.ctx);
}

static void efbNotifyLost(RFEfbDestTable* table, const void* destPtr) {
    if (!table || !destPtr || !table->ops.onContentLost)
        return;
    table->ops.onContentLost(destPtr, table->ops.ctx);
}

static void efbClearSlotMeta(RFEfbDestSlot* slot) {
    slot->destPtr = nullptr;
    slot->texture = RF_EFB_TEX_NULL;
    slot->prevTexture = RF_EFB_TEX_NULL;
    slot->width = 0;
    slot->height = 0;
    slot->logicalW = 0;
    slot->logicalH = 0;
    slot->hasContent = 0;
    slot->lastUsedFrame = 0;
}

static int efbFindEvictionSlot(RFEfbDestTable* table) {
    const u32 curFrame = table->currentFrame;

    if (table->preferColdEviction) {
        for (int i = 0; i < table->count; i++) {
            if (table->entries[i].destPtr == nullptr)
                return i;
        }
        int oldestIdx = -1;
        u32 oldestFrame = curFrame;
        for (int i = 0; i < table->count; i++) {
            if (table->entries[i].lastUsedFrame + RF_GPU_FRAME_QUEUE_DEPTH >= curFrame)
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

namespace rainfall::efb {
void destTableInit(RFEfbDestTable* table, const RFEfbDestTableOps* ops, u8 keepPrevOnResize,
                        u8 preferColdEviction) {
    if (!table)
        return;
    memset(table, 0, sizeof(*table));
    if (ops)
        table->ops = *ops;
    table->keepPrevOnResize = keepPrevOnResize ? 1 : 0;
    table->preferColdEviction = preferColdEviction ? 1 : 0;
}

RFEfbTexHandle destTableGetOrCreate(RFEfbDestTable* table, const void* destPtr, u16 logicalW,
                                         u16 logicalH, u16 uw, u16 uh, u8 isDepth) {
    if (!table || !table->ops.create)
        return RF_EFB_TEX_NULL;

    for (int i = 0; i < table->count; i++) {
        RFEfbDestSlot* slot = &table->entries[i];
        if (slot->destPtr != destPtr || slot->isDepth != isDepth)
            continue;

        if (slot->width == uw && slot->height == uh) {
            slot->logicalW = logicalW;
            slot->logicalH = logicalH;
            slot->lastUsedFrame = table->currentFrame;
            return slot->texture;
        }

        if (table->keepPrevOnResize) {
            if (slot->prevTexture != RF_EFB_TEX_NULL) {
                efbDestroyHandle(table, slot->prevTexture, RF_EFB_DESTROY_DEFER);
                slot->prevTexture = RF_EFB_TEX_NULL;
            }
            if (slot->hasContent && slot->texture != RF_EFB_TEX_NULL) {
                slot->prevTexture = slot->texture;
            } else {
                efbDestroyHandle(table, slot->texture, RF_EFB_DESTROY_DEFER);
            }
        } else {
            efbDestroyHandle(table, slot->texture, RF_EFB_DESTROY_DEFER);
            slot->prevTexture = RF_EFB_TEX_NULL;
        }

        RFEfbTexHandle created = table->ops.create(uw, uh, isDepth, table->ops.ctx);
        slot->texture = created;
        slot->hasContent = 0;
        slot->width = created != RF_EFB_TEX_NULL ? uw : 0;
        slot->height = created != RF_EFB_TEX_NULL ? uh : 0;
        slot->logicalW = logicalW;
        slot->logicalH = logicalH;
        slot->lastUsedFrame = table->currentFrame;
        return created;
    }

    int idx;
    if (table->count >= RF_GPU_MAX_EFB_COPIES) {
        idx = efbFindEvictionSlot(table);
        if (idx < 0)
            return RF_EFB_TEX_NULL;
        RFEfbDestSlot* slot = &table->entries[idx];
        if (slot->destPtr && slot->destPtr != destPtr)
            efbNotifyLost(table, slot->destPtr);
        efbDestroyHandle(table, slot->texture, RF_EFB_DESTROY_DEFER);
        efbDestroyHandle(table, slot->prevTexture, RF_EFB_DESTROY_DEFER);
        efbClearSlotMeta(slot);
        slot->isCtf = 0;
    } else {
        idx = table->count++;
        memset(&table->entries[idx], 0, sizeof(table->entries[idx]));
    }

    RFEfbTexHandle created = table->ops.create(uw, uh, isDepth, table->ops.ctx);
    RFEfbDestSlot* slot = &table->entries[idx];
    slot->destPtr = destPtr;
    slot->texture = created;
    slot->prevTexture = RF_EFB_TEX_NULL;
    slot->hasContent = 0;
    slot->width = created != RF_EFB_TEX_NULL ? uw : 0;
    slot->height = created != RF_EFB_TEX_NULL ? uh : 0;
    slot->logicalW = logicalW;
    slot->logicalH = logicalH;
    slot->isDepth = isDepth;
    slot->isCtf = 0;
    slot->lastUsedFrame = table->currentFrame;
    return created;
}

RFEfbTexHandle destTableLookupEx(RFEfbDestTable* table, const void* destPtr, u16 w, u16 h,
                                      int* outIsColorCopy) {
    if (outIsColorCopy)
        *outIsColorCopy = 0;
    if (!table || !destPtr)
        return RF_EFB_TEX_NULL;

    RFEfbDestSlot* found = nullptr;
    for (int i = 0; i < table->count; i++) {
        RFEfbDestSlot* slot = &table->entries[i];
        if (slot->destPtr == destPtr && slot->texture != RF_EFB_TEX_NULL && slot->width == w &&
            slot->height == h) {
            found = slot;
            break;
        }
    }
    if (!found) {
        for (int i = 0; i < table->count; i++) {
            RFEfbDestSlot* slot = &table->entries[i];
            if (slot->destPtr == destPtr && slot->texture != RF_EFB_TEX_NULL && !slot->isDepth) {
                found = slot;
                break;
            }
        }
    }
    if (!found)
        return RF_EFB_TEX_NULL;
    found->lastUsedFrame = table->currentFrame;
    if (outIsColorCopy)
        *outIsColorCopy = (!found->isDepth && !found->isCtf) ? 1 : 0;
    return found->texture;
}

RFEfbTexHandle destTableLookup(RFEfbDestTable* table, const void* destPtr, u16 w, u16 h) {
    return rainfall::efb::destTableLookupEx(table, destPtr, w, h, nullptr);
}

void destTableNoteIsCtf(RFEfbDestTable* table, const void* destPtr, u8 isCtf) {
    if (!table)
        return;
    for (int i = 0; i < table->count; i++) {
        if (table->entries[i].destPtr == destPtr) {
            table->entries[i].isCtf = isCtf;
            return;
        }
    }
}

int destTableIsCtfDest(const RFEfbDestTable* table, const void* destPtr) {
    if (!table)
        return 0;
    for (int i = 0; i < table->count; i++) {
        if (table->entries[i].destPtr == destPtr)
            return table->entries[i].isCtf ? 1 : 0;
    }
    return 0;
}

int destTableQuery(const RFEfbDestTable* table, const void* destPtr, int* outIsColorCopy) {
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

int destTableIsColorCopy(const RFEfbDestTable* table, const void* destPtr) {
    int isColor = 0;
    return rainfall::efb::destTableQuery(table, destPtr, &isColor) ? isColor : 0;
}

int destTableIsKnownDest(const RFEfbDestTable* table, const void* destPtr) {
    return rainfall::efb::destTableQuery(table, destPtr, nullptr);
}

void destTableInvalidateRange(RFEfbDestTable* table, uintptr_t start, uintptr_t end) {
    if (!table)
        return;
    for (int i = 0; i < table->count; i++) {
        RFEfbDestSlot* slot = &table->entries[i];
        uintptr_t p = (uintptr_t)slot->destPtr;
        if (p < start || p >= end)
            continue;
        if (slot->destPtr)
            efbNotifyLost(table, slot->destPtr);
        efbDestroyHandle(table, slot->texture, RF_EFB_DESTROY_DEFER);
        efbDestroyHandle(table, slot->prevTexture, RF_EFB_DESTROY_DEFER);
        efbClearSlotMeta(slot);
    }
}

void destTableMarkContent(RFEfbDestTable* table, const void* destPtr, u8 isDepth) {
    if (!table || !destPtr || !table->keepPrevOnResize)
        return;
    for (int i = 0; i < table->count; i++) {
        RFEfbDestSlot* slot = &table->entries[i];
        if (slot->destPtr != destPtr || slot->isDepth != isDepth ||
            slot->texture == RF_EFB_TEX_NULL)
            continue;
        slot->hasContent = 1;
        if (slot->prevTexture != RF_EFB_TEX_NULL) {
            efbDestroyHandle(table, slot->prevTexture, RF_EFB_DESTROY_DEFER);
            slot->prevTexture = RF_EFB_TEX_NULL;
        }
        break;
    }
}

void destTableGetTextureSize(const RFEfbDestTable* table, const void* destPtr, u16* w,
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

void destTableCleanup(RFEfbDestTable* table) {
    if (!table)
        return;
    for (int i = 0; i < table->count; i++) {
        RFEfbDestSlot* slot = &table->entries[i];
        if (slot->destPtr)
            efbNotifyLost(table, slot->destPtr);
        efbDestroyHandle(table, slot->texture, RF_EFB_DESTROY_NOW);
        efbDestroyHandle(table, slot->prevTexture, RF_EFB_DESTROY_NOW);
        efbClearSlotMeta(slot);
    }
    table->count = 0;
    table->currentFrame = 0;
}

void destTableAdvanceFrame(RFEfbDestTable* table) {
    if (table)
        table->currentFrame++;
}
} // namespace rainfall::efb

