#ifdef __3DS__

#include "rainfall/render/backend.h"
#include "rainfall/render/texture/texture_cache.h"
#include "rainfall/render/gpu/rf_overflow_log.h"
#include "dolphin/gx/GXEnum.h"
#include "backend_c3d_internal.h"
#include "backend_c3d.h"
#include "index_pack_c3d.h"
#include "tev_translate_c3d.h"

#define RF_CTRU_COMPAT_CITRO3D
#include <rainfall/platform/ctru_compat.h>

#include <atomic>
#include <mutex>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RF_C3D_PERSISTENT_VERTEX_PAGE_SIZE (1u * 1024u * 1024u)
#define RF_C3D_PERSISTENT_INDEX_PAGE_SIZE (256u * 1024u)
#define RF_C3D_MAX_PERSISTENT_PAGES 32u
#define RF_C3D_MAX_RETIRED_PAGES (2u * RF_C3D_MAX_PERSISTENT_PAGES)
#define RF_C3D_PERSISTENT_SLOT_NONE 0xFFFFFFFFu

struct RFC3DPersistentPage {
    u8* base;
    u32 capacity;
    u32 writeOffset;
    u32 liveBytes;
    u8  dead;
};

struct RFC3DPersistentPool {
    RFC3DPersistentPage pages[RF_C3D_MAX_PERSISTENT_PAGES];
    std::atomic<u32> slotCount;
    u32 current;
    u32 pageSize;
    u32 budget;
    u32 deadBytes;
};

static std::mutex s_persistentVertexMutex;
static RFC3DPersistentPool s_persistentVertexPool = {
    {}, 0, RF_C3D_PERSISTENT_SLOT_NONE, RF_C3D_PERSISTENT_VERTEX_PAGE_SIZE,
    RF_C3D_PERSISTENT_VERTEX_BUDGET, 0};
static RFC3DPersistentPool s_persistentIndexPool = {
    {}, 0, RF_C3D_PERSISTENT_SLOT_NONE, RF_C3D_PERSISTENT_INDEX_PAGE_SIZE,
    RF_C3D_PERSISTENT_INDEX_BUDGET, 0};
static u8* s_retiredPages[RF_C3D_MAX_RETIRED_PAGES];
static u32 s_retiredPageCount = 0;
static u32 s_retiredPageBytes = 0;

static void rfC3DRetirePageLocked(u8* base, u32 capacity) {
    if (!base) return;
    if (s_retiredPageCount < RF_C3D_MAX_RETIRED_PAGES) {
        s_retiredPages[s_retiredPageCount++] = base;
        s_retiredPageBytes += capacity;
    } else {
        linearFree(base);
    }
}

static void rfC3DFreeRetiredPagesLocked(void) {
    for (u32 i = 0; i < s_retiredPageCount; i++) {
        linearFree(s_retiredPages[i]);
        s_retiredPages[i] = nullptr;
    }
    s_retiredPageCount = 0;
    s_retiredPageBytes = 0;
}

static u32 rfC3DPoolBytesLocked(const RFC3DPersistentPool& pool) {
    const u32 slotCount = pool.slotCount.load(std::memory_order_relaxed);
    u32 total = 0;
    for (u32 i = 0; i < slotCount; i++) {
        if (pool.pages[i].base) total += pool.pages[i].capacity;
    }
    return total;
}

static u32 rfC3DPoolLiveBytesLocked(const RFC3DPersistentPool& pool) {
    const u32 slotCount = pool.slotCount.load(std::memory_order_relaxed);
    u32 total = 0;
    for (u32 i = 0; i < slotCount; i++) {
        if (pool.pages[i].base) total += pool.pages[i].liveBytes;
    }
    return total;
}

static RFC3DPersistentPage* rfC3DPoolAllocLocked(RFC3DPersistentPool& pool, u32 size,
                                                 u32* outSlot, u32* outOffset) {
    u32 slot = pool.current;
    if (slot != RF_C3D_PERSISTENT_SLOT_NONE) {
        RFC3DPersistentPage& page = pool.pages[slot];
        if (!page.base || page.dead || page.writeOffset + size > page.capacity)
            slot = RF_C3D_PERSISTENT_SLOT_NONE;
    }

    if (slot == RF_C3D_PERSISTENT_SLOT_NONE) {
        u32 slotCount = pool.slotCount.load(std::memory_order_relaxed);
        for (u32 i = 0; i < slotCount; i++) {
            if (!pool.pages[i].base) { slot = i; break; }
        }
        if (slot == RF_C3D_PERSISTENT_SLOT_NONE) {
            if (slotCount >= RF_C3D_MAX_PERSISTENT_PAGES) return nullptr;
            slot = slotCount;
        }
        u32 capacity = pool.pageSize;
        while (capacity < size) capacity <<= 1;
        if (rfC3DPoolBytesLocked(pool) + capacity > pool.budget) return nullptr;
        u8* base = (u8*)linearAlloc(capacity);
        if (!base) return nullptr;
        RFC3DPersistentPage& page = pool.pages[slot];
        page = {};
        page.base = base;
        page.capacity = capacity;
        if (slot >= slotCount) pool.slotCount.store(slot + 1u, std::memory_order_release);
        pool.current = slot;
    }

    RFC3DPersistentPage& page = pool.pages[slot];
    *outSlot = slot;
    *outOffset = page.writeOffset;
    page.writeOffset += size;
    page.liveBytes += size;
    return &page;
}

static void rfC3DPoolReleaseLocked(RFC3DPersistentPool& pool, u32 slot, u32 size) {
    if (slot >= pool.slotCount.load(std::memory_order_relaxed)) return;
    RFC3DPersistentPage& page = pool.pages[slot];
    if (!page.base) return;
    page.liveBytes -= size < page.liveBytes ? size : page.liveBytes;
    if (page.liveBytes == 0 && !page.dead) {
        page.dead = 1;
        pool.deadBytes += page.capacity;
        if (pool.current == slot) pool.current = RF_C3D_PERSISTENT_SLOT_NONE;
    }
}

static void rfC3DPoolTrimSlotsLocked(RFC3DPersistentPool& pool) {
    u32 slotCount = pool.slotCount.load(std::memory_order_relaxed);
    while (slotCount > 0 && !pool.pages[slotCount - 1u].base) slotCount--;
    pool.slotCount.store(slotCount, std::memory_order_release);
}

static void rfC3DPoolSweepDeadLocked(RFC3DPersistentPool& pool) {
    const u32 slotCount = pool.slotCount.load(std::memory_order_relaxed);
    for (u32 i = 0; i < slotCount; i++) {
        RFC3DPersistentPage& page = pool.pages[i];
        if (!page.base || !page.dead) continue;
        rfC3DRetirePageLocked(page.base, page.capacity);
        page = {};
        if (pool.current == i) pool.current = RF_C3D_PERSISTENT_SLOT_NONE;
    }
    pool.deadBytes = 0;
    rfC3DPoolTrimSlotsLocked(pool);
}

static void rfC3DPoolRetireAllLocked(RFC3DPersistentPool& pool) {
    const u32 slotCount = pool.slotCount.load(std::memory_order_relaxed);
    for (u32 i = 0; i < slotCount; i++) {
        RFC3DPersistentPage& page = pool.pages[i];
        rfC3DRetirePageLocked(page.base, page.capacity);
        page = {};
    }
    pool.deadBytes = 0;
    pool.current = RF_C3D_PERSISTENT_SLOT_NONE;
    pool.slotCount.store(0, std::memory_order_release);
}

static u32 rfC3DIndexReservedBytes(u32 count) {
    const u32 size = count * (u32)sizeof(u16);
    return (size + 3u) & ~3u;
}

bool rfC3DAllocPersistentIndices(const u32* relativeIndices, u32 count,
                                 u32* outBufferHandle, u32* outOffset) {
    if (!relativeIndices || count == 0 || !outBufferHandle || !outOffset) return false;
    if (count > 0xFFFFFFFFu / (u32)sizeof(u16)) return false;
    const u32 size = count * (u32)sizeof(u16);
    const u32 reserved = rfC3DIndexReservedBytes(count);
    if (reserved < size) return false;

    RFC3DPersistentPage* targetPage = nullptr;
    u32 slot = 0;
    u32 offset = 0;
    {
        std::lock_guard<std::mutex> lock(s_persistentVertexMutex);
        targetPage = rfC3DPoolAllocLocked(s_persistentIndexPool, reserved, &slot, &offset);
        if (!targetPage) return false;
        *outBufferHandle = slot + 1u;
        *outOffset = offset;
    }
    u16* destination = reinterpret_cast<u16*>(targetPage->base + offset);
    for (u32 i = 0; i < count; i++) {
        destination[i] = static_cast<u16>(relativeIndices[i]);
    }
    GSPGPU_FlushDataCache(targetPage->base + offset, size);
    return true;
}

void rfC3DReleasePersistentIndices(u32 indexBufferHandle, u32 count) {
    if (indexBufferHandle == 0 || count == 0) return;
    std::lock_guard<std::mutex> lock(s_persistentVertexMutex);
    rfC3DPoolReleaseLocked(s_persistentIndexPool, indexBufferHandle - 1u,
                           rfC3DIndexReservedBytes(count));
}

static const u16* rfC3DResolvePersistentIndices(u32 indexBufferHandle, u32 byteOffset,
                                                u32 count) {
    if (indexBufferHandle == 0) return nullptr;
    const u32 pageIndex = indexBufferHandle - 1u;
    const u32 pageCount = s_persistentIndexPool.slotCount.load(std::memory_order_acquire);
    if (pageIndex >= pageCount) return nullptr;
    const RFC3DPersistentPage& page = s_persistentIndexPool.pages[pageIndex];
    if (!page.base || count > 0xFFFFFFFFu / (u32)sizeof(u16)) return nullptr;
    const u32 bytes = count * (u32)sizeof(u16);
    if (byteOffset > page.capacity || bytes > page.capacity - byteOffset) return nullptr;
    return reinterpret_cast<const u16*>(page.base + byteOffset);
}

static u32 s_skippedNonTriangleDraws = 0;

static u16* s_nativeIndexArena = nullptr;
static u32 s_nativeIndexCapacity = 0;
static u32 s_dbgMaxVtxPhys = 0;
static u32 s_nativeIndexBytesUsed = 0;
static u32 s_nativeIndexBytesPeak = 0;
static u32 s_nativeIndexOffsets[RF_C3D_MAX_DRAW_COMMANDS];
static u32 s_nativeIndexWindow[RF_C3D_MAX_DRAW_COMMANDS];
static u32 s_nativeIndexCommandCount = 0;
static bool s_nativeIndexReady = false;

static bool rfC3DIndexPackFailure(void) {
    g_rfOverflowStats.n3dsIndexPackFail++;
    s_nativeIndexBytesUsed = 0;
    s_nativeIndexCommandCount = 0;
    s_nativeIndexReady = false;
    return false;
}

static bool rfC3DEnsureIndexArena(u32 want) {
    if (want <= s_nativeIndexCapacity && s_nativeIndexArena != nullptr) return true;
    u32 cap = s_nativeIndexCapacity ? s_nativeIndexCapacity : (256u * 1024u);
    while (cap < want) cap <<= 1;
    u16* p = static_cast<u16*>(linearAlloc(cap));
    if (!p) return false;
    if (s_nativeIndexArena) linearFree(s_nativeIndexArena);
    s_nativeIndexArena = p;
    s_nativeIndexCapacity = cap;
    return true;
}

bool rfC3DPrepareIndices(RFGPUFrameData* frame) {
    if (!frame || frame->commandCount > RF_C3D_MAX_DRAW_COMMANDS ||
        (frame->commandCount > 0 && !frame->commands)) {
        return rfC3DIndexPackFailure();
    }

    s_nativeIndexBytesUsed = 0;
    s_nativeIndexCommandCount = 0;
    s_nativeIndexReady = false;
    for (u32 i = 0; i < frame->commandCount; i++) {
        s_nativeIndexOffsets[i] = 0xFFFFFFFFu;
    }

    u32 totalBytes = 0;
    for (u32 i = 0; i < frame->commandCount; i++) {
        const RFGPUDrawCommand& cmd = frame->commands[i];
        if (cmd.indexCount == 0 || cmd.indexBufferHandle != 0) continue;

        if (cmd.indexCount > 0xFFFFFFFFu / (u32)sizeof(u16)) {
            return rfC3DIndexPackFailure();
        }
        const u32 packedBytes = cmd.indexCount * (u32)sizeof(u16);
        if (totalBytes > 0xFFFFFFFFu - packedBytes) {
            return rfC3DIndexPackFailure();
        }
        totalBytes += packedBytes;

        if (!frame->cpuIndexBuffer || frame->indexWriteOffset > frame->indexBufferCapacity ||
            cmd.indexOffset > frame->indexWriteOffset ||
            cmd.indexCount > 0xFFFFFFFFu / (u32)sizeof(u32)) {
            return rfC3DIndexPackFailure();
        }
        const u32 sourceBytes = cmd.indexCount * (u32)sizeof(u32);
        if (sourceBytes > frame->indexWriteOffset - cmd.indexOffset ||
            (cmd.indexOffset % (u32)alignof(u32)) != 0) {
            return rfC3DIndexPackFailure();
        }
    }

    if (totalBytes > 0 && !rfC3DEnsureIndexArena(totalBytes)) {
        return rfC3DIndexPackFailure();
    }

    u32 writeOffset = 0;
    u32 ringWindow = 0xFFFFFFFFu;
    for (u32 i = 0; i < frame->commandCount; i++) {
        const RFGPUDrawCommand& cmd = frame->commands[i];
        if (cmd.indexCount == 0 || cmd.indexBufferHandle != 0) continue;

        const u32 cmdBytes = cmd.indexCount * (u32)sizeof(u16);
        const u32 sourceBytes = cmd.indexCount * (u32)sizeof(u32);
        if (!frame->cpuIndexBuffer || cmd.indexOffset > frame->indexWriteOffset ||
            sourceBytes > frame->indexWriteOffset - cmd.indexOffset) {
            writeOffset += cmdBytes;
            continue;
        }
        const uint32_t* source = reinterpret_cast<const uint32_t*>(
            frame->cpuIndexBuffer + cmd.indexOffset);
        u16* destination = s_nativeIndexArena + writeOffset / (u32)sizeof(u16);
        const u32 baseVertex = cmd.vertexOffset / RF_GPU_FIXED_VERTEX_STRIDE;
        u32 window = baseVertex;
        if (cmd.vertexBufferHandle == 0 &&
            (cmd.vertexOffset % RF_GPU_FIXED_VERTEX_STRIDE) == 0 &&
            cmd.vertexCount <= 65535u) {
            if (ringWindow == 0xFFFFFFFFu || baseVertex < ringWindow ||
                baseVertex - ringWindow > 65535u - cmd.vertexCount) {
                ringWindow = baseVertex;
            }
            window = ringWindow;
        }
        const RFC3DIndexPackResult result = rfC3DPackIndicesU16Window(
            source, cmd.indexCount, baseVertex, cmd.vertexCount, window, destination);
        if (result.status != RF_C3D_INDEX_PACK_OK ||
            result.written != cmd.indexCount) {
            writeOffset += cmdBytes;
            continue;
        }
        s_nativeIndexOffsets[i] = writeOffset;
        s_nativeIndexWindow[i]  = (window == baseVertex)
            ? cmd.vertexOffset
            : window * RF_GPU_FIXED_VERTEX_STRIDE;
        writeOffset += cmdBytes;
    }

    if (writeOffset != totalBytes) return rfC3DIndexPackFailure();
    if (writeOffset > 0) GSPGPU_FlushDataCache(s_nativeIndexArena, writeOffset);
    s_nativeIndexBytesUsed = writeOffset;
    if (writeOffset > s_nativeIndexBytesPeak) s_nativeIndexBytesPeak = writeOffset;
    s_nativeIndexCommandCount = frame->commandCount;
    s_nativeIndexReady = true;
    return true;
}

void rfC3DShutdownIndices(void) {
    {
        std::lock_guard<std::mutex> lock(s_persistentVertexMutex);
        rfC3DPoolRetireAllLocked(s_persistentIndexPool);
        rfC3DPoolRetireAllLocked(s_persistentVertexPool);
        rfC3DFreeRetiredPagesLocked();
    }
    if (s_nativeIndexArena) linearFree(s_nativeIndexArena);
    s_nativeIndexArena = nullptr;
    s_nativeIndexCapacity = 0;
    s_nativeIndexBytesUsed = 0;
    s_nativeIndexBytesPeak = 0;
    s_nativeIndexCommandCount = 0;
    s_nativeIndexReady = false;
}

u32 rfC3DIndexBytesUsed(void) {
    return s_nativeIndexBytesUsed;
}

u32 rfC3DIndexBytesPeak(void) {
    return s_nativeIndexBytesPeak;
}

const u16* rfC3DNativeIndices(u32 commandIndex) {
    if (!s_nativeIndexReady || !s_nativeIndexArena ||
        commandIndex >= s_nativeIndexCommandCount ||
        s_nativeIndexOffsets[commandIndex] == 0xFFFFFFFFu) {
        return nullptr;
    }
    return s_nativeIndexArena + s_nativeIndexOffsets[commandIndex] / (u32)sizeof(u16);
}

static u32 rfC3DNativeIndexVertexOffset(u32 commandIndex, u32 fallback) {
    if (!s_nativeIndexReady || commandIndex >= s_nativeIndexCommandCount ||
        s_nativeIndexOffsets[commandIndex] == 0xFFFFFFFFu) {
        return fallback;
    }
    return s_nativeIndexWindow[commandIndex];
}

struct RFC3DDrawStateCache {
    bool valid;
    RFC3DShaderProgram* program;
    u8 depthTest;
    u8 depthFunc;
    u8 depthWrite;
    u8 colorWrite;
    u8 alphaWrite;
    u8 blendMode;
    u8 srcFactor;
    u8 dstFactor;
    u8 logicOp;
    u8 dstAlphaEnabled;
    u8 cullMode;
    bool cullFlip;
    u32 stateVtxOffset;
    u32 drawVtxOffset;
    u32 boneVtxOffset;
    u32 lightStateOffset;
    u32 lightStateMask;
    u32 matCfgOffset;
    u64 matCfgHash;
    RFGPUViewport viewport;
    bool viewportSet;
    RFGPUScissor scissor;
    bool scissorSet;
    RFC3DTexture* boundTexture;
    u8* vertexBase;
    const RFC3DTevPlan* tevProgram;
    u32 tevFragOffset;
    float uvScaleU;
    float uvScaleV;
    float uvScaleU1;
    float uvScaleV1;
    bool lightStateNeeded;
    float uvScaleU2;
    float uvScaleV2;
    bool  uvScaleSet;
    RFC3DTexture* boundUnitTex[3];
    u8 boundUnitWrapS[3];
    u8 boundUnitWrapT[3];
    u8 boundUnitMin[3];
    u8 boundUnitMag[3];
    bool unitOff[3];
    u8 boundUnit0Proj;
    u8 fogStage;
    u8 fogVsOn;
    u8 vsLightCount;
    u8 vsTgMask;
    u32 fogColor;
    float fogK1;
    float fogK2;
    float fogC;
};

static RFC3DDrawStateCache s_drawState = {};

static u8 s_vsUnifKnown[C3D_FVUNIF_COUNT];
static bool s_depthMapKnown = false;
static bool s_depthMapLastZ = false;
static float s_depthMapLastScale = 0.0f;

static void rfC3DVsUnifWrite(int id, const C3D_FVec* src, int n) {
    if (id < 0 || n <= 0 || id + n > C3D_FVUNIF_COUNT) return;
    for (int i = 0; i < n; i++) {
        const int r = id + i;
        if (s_vsUnifKnown[r] &&
            memcmp(&C3D_FVUnif[GPU_VERTEX_SHADER][r], &src[i], sizeof(C3D_FVec)) == 0) {
            continue;
        }
        *C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, r, 1) = src[i];
        s_vsUnifKnown[r] = 1;
    }
}

static void rfC3DVsUnifSet(int id, float x, float y, float z, float w) {
    C3D_FVec v;
    v.x = x;
    v.y = y;
    v.z = z;
    v.w = w;
    rfC3DVsUnifWrite(id, &v, 1);
}

static void rfC3DFogInvalidate(void);

void rfC3DInvalidateCachedDrawState(void) {
    rfC3DFogInvalidate();
    rfC3DTevShadowInvalidate();
    memset(s_vsUnifKnown, 0, sizeof(s_vsUnifKnown));
    s_depthMapKnown = false;
    memset(&s_drawState, 0, sizeof(s_drawState));
    s_drawState.depthTest       = 0xFF;
    s_drawState.depthFunc       = 0xFF;
    s_drawState.depthWrite      = 0xFF;
    s_drawState.colorWrite      = 0xFF;
    s_drawState.alphaWrite      = 0xFF;
    s_drawState.blendMode       = 0xFF;
    s_drawState.srcFactor       = 0xFF;
    s_drawState.dstFactor       = 0xFF;
    s_drawState.logicOp         = 0xFF;
    s_drawState.dstAlphaEnabled = 0xFF;
    s_drawState.cullMode        = 0xFF;
    s_drawState.stateVtxOffset  = 0xFFFFFFFFu;
    s_drawState.drawVtxOffset   = 0xFFFFFFFFu;
    s_drawState.boneVtxOffset   = 0xFFFFFFFFu;
    s_drawState.lightStateOffset = 0xFFFFFFFFu;
    s_drawState.lightStateMask   = 0xFFFFFFFFu;
    s_drawState.matCfgOffset     = 0xFFFFFFFFu;
    s_drawState.matCfgHash       = 0xFFFFFFFFFFFFFFFFull;
    s_drawState.tevProgram      = nullptr;
    s_drawState.tevFragOffset   = 0xFFFFFFFFu;
    s_drawState.fogStage        = 0xFF;
    s_drawState.fogVsOn         = 0xFF;
    s_drawState.vsLightCount    = 0xFF;
    s_drawState.vsTgMask        = 0xFF;
}

u32 rfC3DGetSkippedPrimCount(void) {
    return s_skippedNonTriangleDraws;
}

bool RFBackendC3D::allocPersistentVertices(const void* data, u32 size,
                                           u64* outBufferHandle, u32* outOffset) {
    if (!data || size == 0 || !outBufferHandle || !outOffset) return false;

    RFC3DPersistentPage* targetPage = nullptr;
    u32 slot = 0;
    u32 offset = 0;
    {
        std::lock_guard<std::mutex> lock(s_persistentVertexMutex);
        targetPage = rfC3DPoolAllocLocked(s_persistentVertexPool, size, &slot, &offset);
        if (!targetPage) return false;
        *outBufferHandle = (u64)slot + 1u;
        *outOffset = offset;
    }
    memcpy(targetPage->base + offset, data, size);
    GSPGPU_FlushDataCache(targetPage->base + offset, size);
    return true;
}

void rfC3DReleasePersistentVertices(u64 vertexBufferHandle, u32 size) {
    if (vertexBufferHandle == 0 || size == 0) return;
    std::lock_guard<std::mutex> lock(s_persistentVertexMutex);
    rfC3DPoolReleaseLocked(s_persistentVertexPool, (u32)(vertexBufferHandle - 1u), size);
}

void rfC3DDestroyPersistentVertexPages(void) {
    std::lock_guard<std::mutex> lock(s_persistentVertexMutex);
    rfC3DPoolRetireAllLocked(s_persistentVertexPool);
    rfC3DPoolRetireAllLocked(s_persistentIndexPool);
}

void rfC3DReclaimDeadPersistentPages(void) {
    std::lock_guard<std::mutex> lock(s_persistentVertexMutex);
    rfC3DPoolSweepDeadLocked(s_persistentVertexPool);
    rfC3DPoolSweepDeadLocked(s_persistentIndexPool);
}

void rfC3DGetPersistentPageStats(u32* vertexBytes, u32* vertexLiveBytes, u32* vertexDeadBytes,
                                 u32* indexBytes, u32* indexLiveBytes, u32* indexDeadBytes,
                                 u32* retiredBytes) {
    std::lock_guard<std::mutex> lock(s_persistentVertexMutex);
    if (vertexBytes) *vertexBytes = rfC3DPoolBytesLocked(s_persistentVertexPool);
    if (vertexLiveBytes) *vertexLiveBytes = rfC3DPoolLiveBytesLocked(s_persistentVertexPool);
    if (vertexDeadBytes) *vertexDeadBytes = s_persistentVertexPool.deadBytes;
    if (indexBytes) *indexBytes = rfC3DPoolBytesLocked(s_persistentIndexPool);
    if (indexLiveBytes) *indexLiveBytes = rfC3DPoolLiveBytesLocked(s_persistentIndexPool);
    if (indexDeadBytes) *indexDeadBytes = s_persistentIndexPool.deadBytes;
    if (retiredBytes) *retiredBytes = s_retiredPageBytes;
}

static void rfC3DFreeRetiredPersistentPages(void) {
    std::lock_guard<std::mutex> lock(s_persistentVertexMutex);
    rfC3DFreeRetiredPagesLocked();
}

static std::atomic<bool> s_persistentVertexResetPending = false;

extern "C" void rfRendererBumpResourceGeneration(void);

void rfC3DRequestPersistentVertexReset(void) {
    s_persistentVertexResetPending.store(true, std::memory_order_release);
}

void rfC3DApplyPersistentVertexResetIfPending(void) {
    rfC3DFreeRetiredPersistentPages();
    if (!s_persistentVertexResetPending.exchange(false, std::memory_order_acq_rel)) {
        return;
    }
    rfC3DDestroyPersistentVertexPages();
    rfRendererBumpResourceGeneration();
}

u8* rfC3DResolvePersistentVertexBase(u64 vertexBufferHandle) {
    if (vertexBufferHandle == 0) return nullptr;
    const u32 pageIndex = (u32)(vertexBufferHandle - 1u);
    const u32 pageCount = s_persistentVertexPool.slotCount.load(std::memory_order_acquire);
    if (pageIndex >= pageCount) return nullptr;
    return s_persistentVertexPool.pages[pageIndex].base;
}

u64 RFBackendC3D::hashPipelineKey(u64 shaderHash, u8 primType,
                                  const RFGPURenderState* state) {
    u64 stateKey = 0;
    if (state) {
        stateKey |= (u64)state->colorWrite      << 0;
        stateKey |= (u64)state->alphaWrite      << 1;
        stateKey |= (u64)state->depthTest       << 2;
        stateKey |= (u64)state->depthWrite      << 3;
        stateKey |= (u64)state->depthFunc       << 4;
        stateKey |= (u64)state->cullMode        << 7;
        stateKey |= (u64)state->blendMode       << 9;
        stateKey |= (u64)state->srcFactor       << 11;
        stateKey |= (u64)state->dstFactor       << 15;
        stateKey |= (u64)state->logicOp         << 19;
        stateKey |= (u64)state->dstAlphaEnabled << 23;
    }
    stateKey |= (u64)primType << 24;

    u64 h = shaderHash;
    h ^= h >> 33;
    h *= 0xff51afd7ed558ccdULL;
    h ^= h >> 33;
    return h ^ stateKey;
}

RFGPUHandle RFBackendC3D::samplerGetOrCreate(u8 wrapS, u8 wrapT,
                                             u8 minFilter, u8 magFilter,
                                             f32 lodBias, u8 maxAniso,
                                             f32 minLOD, f32 maxLOD) {
    (void)lodBias;
    (void)maxAniso;
    (void)minLOD;
    (void)maxLOD;
    return (RFGPUHandle)(0x1u
        | ((u32)wrapS     << 4)
        | ((u32)wrapT     << 8)
        | ((u32)minFilter << 12)
        | ((u32)magFilter << 16));
}

bool RFBackendC3D::shaderGetOrCreate(u64 hash, const RFShaderConfig* config,
                                     RFGPUHandle* outVS, RFGPUHandle* outFS,
                                     u32* outNumSamplers) {
    (void)hash;
    (void)config;
    if (outVS) *outVS = RF_GPU_HANDLE_NULL;
    if (outFS) *outFS = RF_GPU_HANDLE_NULL;
    if (outNumSamplers) *outNumSamplers = 0;
    return false;
}

void RFBackendC3D::shaderInit() {}
void RFBackendC3D::shaderShutdown() {}
void RFBackendC3D::shaderPrecompile() {}
void RFBackendC3D::textureFlushUploads() {}

static GPU_TESTFUNC gxToC3DCompare(u8 gxFunc) {
    switch (gxFunc) {
        case 0: return GPU_NEVER;
        case 1: return GPU_LESS;
        case 2: return GPU_EQUAL;
        case 3: return GPU_LEQUAL;
        case 4: return GPU_GREATER;
        case 5: return GPU_NOTEQUAL;
        case 6: return GPU_GEQUAL;
        case 7: return GPU_ALWAYS;
        default: return GPU_LEQUAL;
    }
}

static GPU_BLENDFACTOR gxToC3DBlendFactor(u8 gxFactor, bool isSrcFactor) {
    switch (gxFactor) {
        case 0: return GPU_ZERO;
        case 1: return GPU_ONE;
        case 2: return isSrcFactor ? GPU_DST_COLOR : GPU_SRC_COLOR;
        case 3: return isSrcFactor ? GPU_ONE_MINUS_DST_COLOR : GPU_ONE_MINUS_SRC_COLOR;
        case 4: return GPU_SRC_ALPHA;
        case 5: return GPU_ONE_MINUS_SRC_ALPHA;
        case 6: return GPU_DST_ALPHA;
        case 7: return GPU_ONE_MINUS_DST_ALPHA;
        default: return GPU_ONE;
    }
}

static float s_projNear  = 1.0f;
static float s_projFar   = 160000.0f;
static bool  s_projPersp = false;

struct RFC3DFogApplied {
    u8 type;
    float a;
    float b;
    float c;
    float n;
    float f;
    u32 color;
    bool enabled;
    bool lutValid;
    bool known;
};

static C3D_FogLut s_fogLut;
static RFC3DFogApplied s_fogApplied = {};

static float rfC3DFogCurve(u8 type, float f) {
    switch (type) {
        case GX_FOG_PERSP_EXP:
        case GX_FOG_ORTHO_EXP:
            return 1.0f - exp2f(-8.0f * f);
        case GX_FOG_PERSP_EXP2:
        case GX_FOG_ORTHO_EXP2:
            return 1.0f - exp2f(-8.0f * f * f);
        case GX_FOG_PERSP_REVEXP:
        case GX_FOG_ORTHO_REVEXP:
            return exp2f(-8.0f * (1.0f - f));
        case GX_FOG_PERSP_REVEXP2:
        case GX_FOG_ORTHO_REVEXP2: {
            const float r = 1.0f - f;
            return exp2f(-8.0f * r * r);
        }
        default:
            return f;
    }
}

static void rfC3DFogInvalidate(void) {
    s_fogApplied.known    = false;
    s_fogApplied.lutValid = false;
}

extern "C" void rfC3DFogForceDisable(void) {
    C3D_FogGasMode(GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
    s_fogApplied.enabled = false;
    s_fogApplied.known   = true;
}

static const bool s_depthMapIsZ = true;
static bool s_fogEnable = true;

extern "C" void rfC3DSetVertexFogEnabled(int on) {
    s_fogEnable = on != 0;
}

static void rfC3DApplyFogState(u8 fogType, const RFGPUFragUniforms* frag) {
    if (!s_fogEnable || !s_projPersp || s_depthMapIsZ) fogType = GX_FOG_NONE;
    if (fogType == GX_FOG_NONE || !frag || frag->fogParams[0] == 0.0f) {
        if (!s_fogApplied.known || s_fogApplied.enabled) {
            C3D_FogGasMode(GPU_NO_FOG, GPU_PLAIN_DENSITY, false);
            s_fogApplied.enabled = false;
            s_fogApplied.known   = true;
        }
        return;
    }

    const float A  = frag->fogParams[0];
    const float B  = frag->fogParams[1];
    const float C  = frag->fogParams[2];
    const float nz = s_projNear;
    const float fz = s_projFar;

    u32 cr = (u32)(frag->fogColor[0] * 255.0f + 0.5f);
    u32 cg = (u32)(frag->fogColor[1] * 255.0f + 0.5f);
    u32 cb = (u32)(frag->fogColor[2] * 255.0f + 0.5f);
    if (cr > 255u) cr = 255u;
    if (cg > 255u) cg = 255u;
    if (cb > 255u) cb = 255u;
    const u32 col = cr | (cg << 8) | (cb << 16);

    const bool curveSame = s_fogApplied.lutValid &&
                           s_fogApplied.type == fogType &&
                           s_fogApplied.a == A &&
                           s_fogApplied.b == B &&
                           s_fogApplied.c == C &&
                           s_fogApplied.n == nz &&
                           s_fogApplied.f == fz;

    if (s_fogApplied.known && s_fogApplied.enabled && curveSame &&
        s_fogApplied.color == col) return;

    if (!curveSame) {
        float data[256];
        float prev = 0.0f;
        const float range = fz - nz;
        for (int i = 0; i <= 128; i++) {
            const float pica = (float)i / 128.0f;
            const float dist = fz - pica * range;
            const float z = (dist > 0.0f) ? (fz * (1.0f - pica) / dist) : 0.0f;
            const float d = B - z;
            float f = (d != 0.0f) ? (A / d - C) : 1.0f;
            if (f < 0.0f) f = 0.0f;
            if (f > 1.0f) f = 1.0f;
            float v = 1.0f - rfC3DFogCurve(fogType, f);
            if (v < 0.0f) v = 0.0f;
            if (v > 1.0f) v = 1.0f;
            if (i < 128) data[i] = v;
            if (i > 0) data[127 + i] = v - prev;
            prev = v;
        }
        FogLut_FromArray(&s_fogLut, data);
        s_fogApplied.lutValid = true;
    }

    C3D_FogLutBind(&s_fogLut);
    C3D_FogColor(col);
    C3D_FogGasMode(GPU_FOG, GPU_PLAIN_DENSITY, false);

    s_fogApplied.type    = fogType;
    s_fogApplied.a       = A;
    s_fogApplied.b       = B;
    s_fogApplied.c       = C;
    s_fogApplied.n       = nz;
    s_fogApplied.f       = fz;
    s_fogApplied.color   = col;
    s_fogApplied.enabled = true;
    s_fogApplied.known   = true;
}

#define RF_C3D_FOG_TC_LIMIT 64.0f
#define RF_C3D_FOG_RAMP_W 256u
#define RF_C3D_FOG_RAMP_H 8u
#define RF_C3D_FOG_CURVES 5

struct RFC3DVertexFog {
    bool on;
    u8 curve;
    float k1;
    float k2;
    float c;
    u32 color;
    RFC3DTexture* ramp;
};

static RFC3DTexture s_fogRamp[RF_C3D_FOG_CURVES];
static bool s_fogRampReady[RF_C3D_FOG_CURVES];
static const u8 s_fogCurveType[RF_C3D_FOG_CURVES] = {
    GX_FOG_PERSP_LIN, GX_FOG_PERSP_EXP, GX_FOG_PERSP_EXP2,
    GX_FOG_PERSP_REVEXP, GX_FOG_PERSP_REVEXP2
};

static u8 rfC3DFogCurveIndex(u8 fogType) {
    switch (fogType) {
        case GX_FOG_PERSP_EXP:
        case GX_FOG_ORTHO_EXP:     return 1;
        case GX_FOG_PERSP_EXP2:
        case GX_FOG_ORTHO_EXP2:    return 2;
        case GX_FOG_PERSP_REVEXP:
        case GX_FOG_ORTHO_REVEXP:  return 3;
        case GX_FOG_PERSP_REVEXP2:
        case GX_FOG_ORTHO_REVEXP2: return 4;
        default:                   return 0;
    }
}

static inline u32 rfC3DFogRampMorton(u32 x, u32 y) {
    return (x & 1) | ((y & 1) << 1) | ((x & 2) << 1) | ((y & 2) << 2) |
           ((x & 4) << 2) | ((y & 4) << 3);
}

static RFC3DTexture* rfC3DFogRamp(u8 curve) {
    if (curve >= RF_C3D_FOG_CURVES) curve = 0;
    RFC3DTexture* ramp = &s_fogRamp[curve];
    if (s_fogRampReady[curve]) return ramp;
    if (!C3D_TexInit(&ramp->tex, RF_C3D_FOG_RAMP_W, RF_C3D_FOG_RAMP_H, GPU_L8)) {
        return nullptr;
    }
    u8* data = (u8*)ramp->tex.data;
    for (u32 x = 0; x < RF_C3D_FOG_RAMP_W; x++) {
        float v = rfC3DFogCurve(s_fogCurveType[curve],
                                ((float)x + 0.5f) / (float)RF_C3D_FOG_RAMP_W);
        if (v < 0.0f) v = 0.0f;
        if (v > 1.0f) v = 1.0f;
        const u8 b = (u8)(v * 255.0f + 0.5f);
        u8* tile = data + (x >> 3) * 64u;
        for (u32 y = 0; y < RF_C3D_FOG_RAMP_H; y++) {
            tile[rfC3DFogRampMorton(x & 7u, y)] = b;
        }
    }
    GSPGPU_FlushDataCache(ramp->tex.data, ramp->tex.size);
    C3D_TexSetFilter(&ramp->tex, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&ramp->tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    ramp->origW  = (u16)RF_C3D_FOG_RAMP_W;
    ramp->origH  = (u16)RF_C3D_FOG_RAMP_H;
    ramp->uScale = 1.0f;
    ramp->vScale = 1.0f;
    s_fogRampReady[curve] = true;
    return ramp;
}

void rfC3DFogRampShutdown(void) {
    for (int i = 0; i < RF_C3D_FOG_CURVES; i++) {
        if (!s_fogRampReady[i]) continue;
        C3D_TexDelete(&s_fogRamp[i].tex);
        s_fogRampReady[i] = false;
    }
}

static void rfC3DComputeVertexFog(u8 fogType, const RFGPUFragUniforms* frag,
                                  const RFC3DTevPlan* tev, bool hasProjection,
                                  RFC3DVertexFog* out) {
    out->on    = false;
    out->curve = 0;
    out->k1    = 0.0f;
    out->k2    = 0.0f;
    out->c     = 0.0f;
    out->color = 0;
    out->ramp  = nullptr;
    if (!s_fogEnable || !hasProjection || !s_projPersp || !tev || !frag) return;
    if (fogType == GX_FOG_NONE || frag->fogParams[0] == 0.0f) return;
    if (tev->texMapForUnit[2] != 0xFF) return;
    if (tev->numStages == 0 || tev->numStages >= RF_C3D_TEV_MAX_STAGES) return;

    const float range = s_projFar - s_projNear;
    if (!(range > 0.0f)) return;
    const float alpha = s_projFar / range;
    const float q     = s_projNear * alpha;
    if (!(q > 0.0f)) return;

    RFC3DTexture* ramp = rfC3DFogRamp(rfC3DFogCurveIndex(fogType));
    if (!ramp) return;

    u32 cr = (u32)(frag->fogColor[0] * 255.0f + 0.5f);
    u32 cg = (u32)(frag->fogColor[1] * 255.0f + 0.5f);
    u32 cb = (u32)(frag->fogColor[2] * 255.0f + 0.5f);
    if (cr > 255u) cr = 255u;
    if (cg > 255u) cg = 255u;
    if (cb > 255u) cb = 255u;

    out->on    = true;
    out->curve = rfC3DFogCurveIndex(fogType);
    out->k1    = frag->fogParams[0] / q;
    out->k2    = (frag->fogParams[1] - alpha) / q;
    out->c     = frag->fogParams[2];
    out->color = cr | (cg << 8) | (cb << 16) | 0xFF000000u;
    out->ramp  = ramp;
}

static void rfC3DApplyFogTexEnv(u8 stage, u32 color) {
    C3D_TexEnv env;
    C3D_TexEnvInit(&env);
    C3D_TexEnvSrc(&env, C3D_RGB, GPU_CONSTANT, GPU_PREVIOUS, GPU_TEXTURE2);
    C3D_TexEnvOpRgb(&env, GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR,
                    GPU_TEVOP_RGB_SRC_COLOR);
    C3D_TexEnvSrc(&env, C3D_Alpha, GPU_PREVIOUS, GPU_PREVIOUS, GPU_PREVIOUS);
    C3D_TexEnvOpAlpha(&env, GPU_TEVOP_A_SRC_ALPHA, GPU_TEVOP_A_SRC_ALPHA,
                      GPU_TEVOP_A_SRC_ALPHA);
    C3D_TexEnvFunc(&env, C3D_RGB, GPU_INTERPOLATE);
    C3D_TexEnvFunc(&env, C3D_Alpha, GPU_REPLACE);
    C3D_TexEnvColor(&env, color);
    rfC3DTevWriteStage(stage, &env);
}

static void rfC3DResetTexEnvStage(int stage) {
    C3D_TexEnv env;
    C3D_TexEnvInit(&env);
    rfC3DTevWriteStage(stage, &env);
}

static void rfC3DApplyDepthState(const RFGPURenderState& state) {
    int writemask = 0;
    if (state.colorWrite) {
        writemask |= GPU_WRITE_RED | GPU_WRITE_GREEN | GPU_WRITE_BLUE;
    }
    if (state.alphaWrite) {
        writemask |= GPU_WRITE_ALPHA;
    }
    if (state.depthTest && state.depthWrite) {
        writemask |= GPU_WRITE_DEPTH;
    }
    GPU_TESTFUNC df = GPU_ALWAYS;
    if (state.depthTest) {
        switch (state.depthFunc) {
            case 1: df = GPU_GREATER; break;
            case 3: df = GPU_GEQUAL;  break;
            case 4: df = GPU_LESS;    break;
            case 6: df = GPU_LEQUAL;  break;
            default: df = gxToC3DCompare(state.depthFunc); break;
        }
    }
    C3D_DepthTest(state.depthTest != 0, df, (GPU_WRITEMASK)writemask);
}

static void rfC3DApplyBlendState(const RFGPURenderState& state) {
    GPU_BLENDEQUATION eqColor = GPU_BLEND_ADD;
    GPU_BLENDEQUATION eqAlpha = GPU_BLEND_ADD;
    GPU_BLENDFACTOR srcColor = GPU_ONE;
    GPU_BLENDFACTOR dstColor = GPU_ZERO;
    GPU_BLENDFACTOR srcAlpha = GPU_ONE;
    GPU_BLENDFACTOR dstAlpha = GPU_ZERO;

    switch (state.blendMode) {
        case 1:
            srcColor = gxToC3DBlendFactor(state.srcFactor, true);
            dstColor = gxToC3DBlendFactor(state.dstFactor, false);
            srcAlpha = srcColor;
            dstAlpha = dstColor;
            break;
        case 2:
            switch (state.logicOp) {
                case 0:  srcColor = GPU_ZERO;                dstColor = GPU_ZERO; break;
                case 1:  srcColor = GPU_DST_COLOR;           dstColor = GPU_ZERO; break;
                case 3:  srcColor = GPU_ONE;                 dstColor = GPU_ZERO; break;
                case 4:  srcColor = GPU_ZERO;                dstColor = GPU_ONE;  break;
                case 5:  srcColor = GPU_ONE_MINUS_DST_COLOR; dstColor = GPU_ZERO; break;
                case 7:  srcColor = GPU_ONE;                 dstColor = GPU_ONE;  break;
                case 15:
                default: srcColor = GPU_ONE;                 dstColor = GPU_ZERO; break;
            }
            srcAlpha = srcColor;
            dstAlpha = dstColor;
            break;
        case 3:
            srcColor = GPU_ONE;
            dstColor = GPU_ONE;
            eqColor  = GPU_BLEND_REVERSE_SUBTRACT;
            srcAlpha = GPU_ONE;
            dstAlpha = GPU_ONE;
            eqAlpha  = GPU_BLEND_REVERSE_SUBTRACT;
            break;
        default:
            break;
    }

    if (state.dstAlphaEnabled && state.blendMode != 0) {
        srcAlpha = GPU_ONE;
        dstAlpha = GPU_ZERO;
        eqAlpha  = GPU_BLEND_ADD;
    }

    C3D_AlphaBlend(eqColor, eqAlpha, srcColor, dstColor, srcAlpha, dstAlpha);
}

static void rfC3DApplyCullState(const RFGPURenderState& state, bool flip) {
    u32 m = state.cullMode & 3u;
    if (flip && (m == 1u || m == 2u)) m ^= 3u;
    switch (m) {
        case 1:  C3D_CullFace(GPU_CULL_FRONT_CCW); break;
        case 2:  C3D_CullFace(GPU_CULL_BACK_CCW);  break;
        default: C3D_CullFace(GPU_CULL_NONE);      break;
    }
}

static void rfC3DMapRect(float gameX, float gameY, float gameW, float gameH,
                         u32* outX, u32* outY, u32* outW, u32* outH,
                         bool conservative, bool clampExtent) {
    const float scaleX = (float)RF_C3D_SCREEN_W / RF_C3D_EFB_SRC_W;
    const float scaleY = (float)RF_C3D_SCREEN_H / RF_C3D_EFB_SRC_H;
    float sx = gameX * scaleX;
    float sy = gameY * scaleY;
    float sw = gameW * scaleX;
    float sh = gameH * scaleY;

    float fbX = (float)RF_C3D_SCREEN_H - (sy + sh);
    float fbY = (float)RF_C3D_SCREEN_W - (sx + sw);
    float fbW = sh;
    float fbH = sw;

    float x0 = fbX;
    float x1 = fbX + fbW;
    float y0 = fbY;
    float y1 = fbY + fbH;

    if (x0 < 0.0f) x0 = 0.0f;
    if (y0 < 0.0f) y0 = 0.0f;
    if (x1 < 0.0f) x1 = 0.0f;
    if (y1 < 0.0f) y1 = 0.0f;

    int ix0, ix1, iy0, iy1;
    if (conservative) {
        ix0 = (int)floorf(x0);
        iy0 = (int)floorf(y0);
        ix1 = (int)ceilf(x1);
        iy1 = (int)ceilf(y1);
    } else {
        ix0 = (int)(x0 + 0.5f);
        ix1 = (int)(x1 + 0.5f);
        iy0 = (int)(y0 + 0.5f);
        iy1 = (int)(y1 + 0.5f);
    }

    if (ix0 < 0) ix0 = 0;
    if (iy0 < 0) iy0 = 0;
    if (clampExtent) {
        if (ix1 > (int)RF_C3D_SCREEN_H) ix1 = (int)RF_C3D_SCREEN_H;
        if (iy1 > (int)RF_C3D_SCREEN_W) iy1 = (int)RF_C3D_SCREEN_W;
    }
    if (ix1 < ix0) ix1 = ix0;
    if (iy1 < iy0) iy1 = iy0;

    *outX = (u32)ix0;
    *outY = (u32)iy0;
    *outW = (u32)(ix1 - ix0);
    *outH = (u32)(iy1 - iy0);
}

static void rfC3DApplyViewport(const RFGPUViewport& vp) {
    u32 x, y, w, h;
    if (vp.w > 0.0f && vp.h > 0.0f) {
        rfC3DMapRect(vp.x, vp.y, vp.w, vp.h, &x, &y, &w, &h, false, false);
    } else {
        x = 0;
        y = 0;
        w = RF_C3D_SCREEN_H;
        h = RF_C3D_SCREEN_W;
    }
    if (w == 0 || h == 0) {
        w = RF_C3D_SCREEN_H;
        h = RF_C3D_SCREEN_W;
        x = 0;
        y = 0;
    }
    C3D_SetViewport(x, y, w, h);
}

static void rfC3DApplyScissor(const RFGPUScissor& sc) {
    u32 x, y, w, h;
    if (sc.w > 0 && sc.h > 0) {
        rfC3DMapRect((float)sc.x, (float)sc.y, (float)sc.w, (float)sc.h, &x, &y, &w, &h, true, true);
    } else {
        x = 0;
        y = 0;
        w = RF_C3D_SCREEN_H;
        h = RF_C3D_SCREEN_W;
    }
    C3D_SetScissor(GPU_SCISSOR_NORMAL, x, y, x + w, y + h);
}

static void rfC3DDecodeSamplerHandle(const void* sampler,
                                     u8* wrapS, u8* wrapT, u8* minFilter, u8* magFilter) {
    u32 bits = (u32)(uintptr_t)sampler;
    *wrapS     = (u8)((bits >> 4)  & 0xF);
    *wrapT     = (u8)((bits >> 8)  & 0xF);
    *minFilter = (u8)((bits >> 12) & 0xF);
    *magFilter = (u8)((bits >> 16) & 0xF);
}

struct RFC3DTexResolveMemoEntry {
    const void* src;
    RFC3DTexture* tex;
    u32 gen;
    u32 epoch;
    u16 w;
    u16 h;
    u8  format;
    u8  tlutIdx;
    u8  maxLOD;
    u8  failed;
    u16 palSnap;
};

static u32 s_texResolveEpoch = 0;
static RFC3DTexResolveMemoEntry s_texResolveMemo[256];
static u32 s_texTev = 0;
static u32 s_texRequested = 0;
static u32 s_texResolved = 0;
static u32 s_texFallback = 0;
static u32 s_texGraySkipped = 0;
static u32 s_texDirect = 0;
static u32 s_texInvalid = 0;
static u32 s_texCacheMiss = 0;
static u32 s_texCacheMissFormat[16] = {};
static u32 s_dbgDrawTotal = 0;
static u32 s_dbgDrawCfg = 0;
static u32 s_dbgDrawTevNull = 0;
static u32 s_dbgDrawBigVtx = 0;
static u32 s_dbgCullFlipN = 0;
static u32 s_dbgCmdSeen = 0;
static u32 s_dbgSkipVtx0 = 0;
static u32 s_dbgSkipNoIdx = 0;
static u32 s_dbgSkipCull = 0;
static u32 s_dbgSkipNonTri = 0;
static float s_dbgBigVp[4] = {0,0,0,0};
static float s_dbgBigSc[4] = {0,0,0,0};
static u32 s_dbgBigMapVp[4] = {0,0,0,0};
static u32 s_dbgBigOrtho = 0;
static float s_dbgBigV0[3] = {0,0,0};
static float s_dbgBigClipY = 0.0f;
static float s_dbgBigClipZ = 0.0f;
static float s_dbgBigClipW = 0.0f;
static u32 s_dbgBigDepth = 0;
static float s_dbgBigProjZW[8] = {0,0,0,0,0,0,0,0};
static u32 s_dbgBigLightMask = 0;
static u32 s_dbgBigVColor = 0;
static u32 s_dbgBigVOff = 0;
static float s_dbgBigTriArea = 0;
static u32 s_dbgBigIdx0 = 0, s_dbgBigIdx1 = 0, s_dbgBigIdx2 = 0;
static u32 s_dbgBigReached = 0;
static u32 s_dbgBigLastVBH = 0;
static u32 s_dbgBigIdxPhys = 0;
static u32 s_dbgBigVtxPhys = 0;

void rfC3DGetBigDrawProjZW(float* out8) {
    for (int k = 0; k < 8; k++) out8[k] = s_dbgBigProjZW[k];
}

void rfC3DGetBigDrawLight(u32* lightMask, u32* vColor) {
    if (lightMask) *lightMask = s_dbgBigLightMask;
    if (vColor) *vColor = s_dbgBigVColor;
}

void rfC3DGetBigDrawVtx(u32* vOff, float* triArea, u32* reached, u32* idxPhys, u32* vtxPhys) {
    if (vOff) *vOff = s_dbgBigVOff;
    if (triArea) *triArea = s_dbgBigTriArea;
    if (reached) *reached = s_dbgBigReached;
    if (idxPhys) *idxPhys = s_dbgBigIdxPhys;
    if (vtxPhys) *vtxPhys = s_dbgBigVtxPhys;
}

void rfC3DGetBigDrawInfo(float* vp, float* sc, u32* mapVp, u32* ortho,
                         float* v0, float* clipYZW, u32* depth) {
    if (vp) { vp[0]=s_dbgBigVp[0]; vp[1]=s_dbgBigVp[1]; vp[2]=s_dbgBigVp[2]; vp[3]=s_dbgBigVp[3]; }
    if (sc) { sc[0]=s_dbgBigSc[0]; sc[1]=s_dbgBigSc[1]; sc[2]=s_dbgBigSc[2]; sc[3]=s_dbgBigSc[3]; }
    if (mapVp) { mapVp[0]=s_dbgBigMapVp[0]; mapVp[1]=s_dbgBigMapVp[1]; mapVp[2]=s_dbgBigMapVp[2]; mapVp[3]=s_dbgBigMapVp[3]; }
    if (ortho) *ortho = s_dbgBigOrtho;
    if (v0) { v0[0]=s_dbgBigV0[0]; v0[1]=s_dbgBigV0[1]; v0[2]=s_dbgBigV0[2]; }
    if (clipYZW) { clipYZW[0]=s_dbgBigClipY; clipYZW[1]=s_dbgBigClipZ; clipYZW[2]=s_dbgBigClipW; }
    if (depth) *depth = s_dbgBigDepth;
}

void rfC3DResetTextureFrameStats(void) {
    s_texTev = 0;
    s_texRequested = 0;
    s_texResolved = 0;
    s_texFallback = 0;
    s_texGraySkipped = 0;
    s_texDirect = 0;
    s_texInvalid = 0;
    s_texCacheMiss = 0;
    memset(s_texCacheMissFormat, 0, sizeof(s_texCacheMissFormat));
    s_dbgDrawTotal = 0;
    s_dbgDrawCfg = 0;
    s_dbgDrawTevNull = 0;
    s_dbgDrawBigVtx = 0;
    s_dbgCullFlipN = 0;
    s_dbgCmdSeen = 0;
    s_dbgSkipVtx0 = 0;
    s_dbgSkipNoIdx = 0;
    s_dbgSkipCull = 0;
    s_dbgSkipNonTri = 0;
    s_dbgBigReached = 0;
}

void rfC3DGetTextureFrameStats(u32* tev, u32* requested, u32* resolved, u32* fallback,
                               u32* graySkipped, u32* direct, u32* invalid, u32* cacheMiss,
                               u32* cacheMissFormat) {
    if (tev) *tev = s_texTev;
    if (requested) *requested = s_texRequested;
    if (resolved) *resolved = s_texResolved;
    if (fallback) *fallback = s_texFallback;
    if (graySkipped) *graySkipped = s_texGraySkipped;
    if (direct) *direct = s_texDirect;
    if (invalid) *invalid = s_texInvalid;
    if (cacheMiss) *cacheMiss = s_texCacheMiss;
    if (cacheMissFormat) memcpy(cacheMissFormat, s_texCacheMissFormat,
                                sizeof(s_texCacheMissFormat));
}

void rfC3DGetDrawDbgStats(u32* total, u32* cfg, u32* tevNull, u32* bigVtx) {
    if (total) *total = s_dbgDrawTotal;
    if (cfg) *cfg = s_dbgDrawCfg;
    if (tevNull) *tevNull = s_dbgCullFlipN;
    if (bigVtx) *bigVtx = s_dbgDrawBigVtx;
}

void rfC3DGetDrawSkipStats(u32* seen, u32* vtx0, u32* noIdx, u32* cull, u32* nonTri) {
    if (seen) *seen = s_dbgCmdSeen;
    if (vtx0) *vtx0 = s_dbgSkipVtx0;
    if (noIdx) *noIdx = s_dbgSkipNoIdx;
    if (cull) *cull = s_dbgSkipCull;
    if (nonTri) *nonTri = s_dbgSkipNonTri;
}

void rfC3DResolveMemoBeginFrame(void) {
    s_texResolveEpoch++;
}

static void rfC3DApplyTexProjection(RFC3DTexture* tex, bool projective) {
    const u32 mode = GPU_TEXTURE_MODE(projective ? GPU_TEX_PROJECTION : GPU_TEX_2D);
    tex->tex.param = (tex->tex.param & ~GPU_TEXTURE_MODE(7)) | mode;
}

static RFC3DTexture* rfC3DResolveTextureBinding(const RFGPUFrameData* frame,
                                               const RFGPUTexBinding& binding) {
    if (binding.texture && binding.texture != binding.sourceData &&
        g_rfTextureCache.isValid(binding.texture)) {
        s_texDirect++;
        return (RFC3DTexture*)binding.texture;
    }

    if (!binding.sourceData || binding.width == 0 || binding.height == 0 ||
        binding.width > 4096 || binding.height > 4096) {
        s_texInvalid++;
        return nullptr;
    }

    const u32 curGen = g_rfTextureCache.getGeneration();
    const u32 idx = (u32)(((uintptr_t)binding.sourceData >> 5) & 255u);
    RFC3DTexResolveMemoEntry& e = s_texResolveMemo[idx];
    if (e.src == binding.sourceData && e.gen == curGen &&
        e.epoch == s_texResolveEpoch && (e.tex || e.failed) &&
        e.w == (u16)binding.width && e.h == (u16)binding.height &&
        e.format == (u8)binding.format && e.tlutIdx == (u8)binding.tlutIdx &&
        e.maxLOD == (u8)binding.maxLOD &&
        e.palSnap == binding.paletteSnapshotIdx) {
        if (e.failed) s_texCacheMiss++;
        return e.tex;
    }

    bool isEFB = false;
    const u8* snapRGBA = nullptr;
    u8 snapFmt = 0;
    u16 snapEntries = 0;
    u64 snapHash = 0;
    if (frame && binding.paletteSnapshotIdx != RF_GPU_PALETTE_SNAPSHOT_NONE) {
        snapRGBA = rainfall::frame::getPaletteSnapshot(frame, binding.paletteSnapshotIdx,
                                                       &snapFmt, &snapEntries, &snapHash);
    }
    void* gpuTex = nullptr;
    if (snapRGBA) {
        gpuTex = g_rfTextureCache.getOrDecodeWithPalette(
            binding.sourceData, binding.width, binding.height, binding.format,
            binding.wrapS, binding.wrapT, binding.minFilter, binding.magFilter,
            snapRGBA, snapFmt, snapEntries, snapHash, binding.maxLOD, &isEFB);
    } else {
        gpuTex = g_rfTextureCache.getOrDecode(binding.sourceData, binding.width,
                                              binding.height, binding.format,
                                              binding.wrapS, binding.wrapT,
                                              binding.minFilter, binding.magFilter,
                                              binding.tlutIdx, binding.maxLOD, &isEFB);
    }
    e.src     = binding.sourceData;
    e.tex     = (RFC3DTexture*)gpuTex;
    e.failed  = gpuTex ? 0 : 1;
    e.gen     = curGen;
    e.epoch   = s_texResolveEpoch;
    e.w       = (u16)binding.width;
    e.h       = (u16)binding.height;
    e.format  = (u8)binding.format;
    e.tlutIdx = (u8)binding.tlutIdx;
    e.maxLOD  = (u8)binding.maxLOD;
    e.palSnap = binding.paletteSnapshotIdx;
    if (!gpuTex) {
        s_texCacheMiss++;
        s_texCacheMissFormat[binding.format & 15u]++;
    }
    return (RFC3DTexture*)gpuTex;
}

static void rfC3DConfigureAttrInfo(void) {
    C3D_AttrInfo* attrInfo = C3D_GetAttrInfo();
    AttrInfo_Init(attrInfo);
    AttrInfo_AddLoader(attrInfo, 0, GPU_FLOAT, 3);
    AttrInfo_AddLoader(attrInfo, 1, GPU_FLOAT, 3);
    AttrInfo_AddLoader(attrInfo, 2, GPU_UNSIGNED_BYTE, 4);
    AttrInfo_AddLoader(attrInfo, 3, GPU_UNSIGNED_BYTE, 4);
    AttrInfo_AddLoader(attrInfo, 4, GPU_FLOAT, 2);
    AttrInfo_AddLoader(attrInfo, 5, GPU_FLOAT, 2);
    AttrInfo_AddLoader(attrInfo, 6, GPU_UNSIGNED_BYTE, 4);
}

static void rfC3DConfigureTexEnvUntextured(void) {
    C3D_TexEnv env;
    C3D_TexEnvInit(&env);
    C3D_TexEnvSrc(&env, C3D_Both, GPU_PRIMARY_COLOR, GPU_PRIMARY_COLOR, GPU_PREVIOUS);
    C3D_TexEnvFunc(&env, C3D_Both, GPU_REPLACE);
    rfC3DTevWriteStage(0, &env);
}

static void rfC3DResetTexEnvStages(void) {
    for (int i = 1; i < 6; i++) {
        rfC3DResetTexEnvStage(i);
    }
}

void rfC3DLoadMtx(C3D_Mtx* out, const float src[16]) {
    for (int i = 0; i < 4; i++) {
        out->r[i].x = src[i * 4 + 0];
        out->r[i].y = src[i * 4 + 1];
        out->r[i].z = src[i * 4 + 2];
        out->r[i].w = src[i * 4 + 3];
    }
}

void rfC3DUpdateDepthMap(const float projGX[16]) {
    const float m22 = projGX[10];
    const float m23 = projGX[11];
    const float m32 = projGX[14];
    const float a   = -m22;
    s_projPersp = (m32 != 0.0f) && (a > 1.0f) && (m23 != 0.0f);
    if (s_projPersp) {
        s_projNear = m23 / m22;
        s_projFar  = a * s_projNear / (a - 1.0f);
        if (!(s_projNear > 0.0f) || !(s_projFar > s_projNear)) {
            s_projPersp = false;
        }
    }
    const float scale = s_depthMapIsZ ? -1.0f : (s_projPersp ? (-1.0f / s_projNear) : -1.0f);
    if (s_depthMapKnown && s_depthMapLastZ == s_depthMapIsZ && s_depthMapLastScale == scale) {
        return;
    }
    C3D_DepthMap(s_depthMapIsZ, scale, 0.0f);
    s_depthMapKnown = true;
    s_depthMapLastZ = s_depthMapIsZ;
    s_depthMapLastScale = scale;
}

void rfC3DBuildProjection(C3D_Mtx* out, const float projGX[16]) {
    C3D_Mtx proj;
    rfC3DLoadMtx(&proj, projGX);

    C3D_Mtx fix;
    Mtx_Zeros(&fix);
    fix.r[0].y = -1.0f;
    fix.r[1].x = -1.0f;
    fix.r[2].z = 1.0f;
    fix.r[2].w = -1.0f;
    fix.r[3].w = 1.0f;

    Mtx_Multiply(out, &fix, &proj);

    out->r[0].x = -out->r[0].x;
    out->r[0].y = -out->r[0].y;
    out->r[0].z = -out->r[0].z;
    out->r[0].w = -out->r[0].w;
}

static void rfC3DUploadBonePalette(RFC3DShaderProgram* prog,
                                   const RFGPUBoneVtxUniforms* bones) {
    if (!prog || prog->locBones < 0 || !bones) return;
    C3D_FVec* dst = C3D_FVUnifWritePtr(GPU_VERTEX_SHADER, prog->locBones,
                                       RF_GPU_MAX_BONE_MATRICES * 3);
    if (!dst) return;
    for (int m = 0; m < RF_GPU_MAX_BONE_MATRICES; m++) {
        for (int r = 0; r < 3; r++) {
            C3D_FVec* row = &dst[m * 3 + r];
            row->x = bones->boneMtx[m][r * 4 + 0];
            row->y = bones->boneMtx[m][r * 4 + 1];
            row->z = bones->boneMtx[m][r * 4 + 2];
            row->w = bones->boneMtx[m][r * 4 + 3];
        }
    }
}

struct RFC3DLightCfg {
    float colorLightEn, alphaLightEn;
    float colorMatVtx, alphaMatVtx;
    float colorAmbVtx, alphaAmbVtx;
    float attnNone, diffNone, diffClamp;
    u32 colorLightMask;
    bool needsLights;
};

static void rfC3DComputeLightCfg(const RFShaderConfig* tevCfg, RFC3DLightCfg* out) {
    out->colorLightEn = 0.0f; out->alphaLightEn = 0.0f;
    out->colorMatVtx = 1.0f;  out->alphaMatVtx = 1.0f;
    out->colorAmbVtx = 0.0f;  out->alphaAmbVtx = 0.0f;
    out->attnNone = 0.0f;     out->diffNone = 0.0f;  out->diffClamp = 0.0f;
    out->colorLightMask = 0;
    out->needsLights = false;

    if (!tevCfg) return;
    const RFShaderColorChanConfig& c0 = tevCfg->colorChans[0];
    const RFShaderColorChanConfig& c1 = tevCfg->colorChans[1];
    out->colorLightEn = c0.lightingEnabled ? 1.0f : 0.0f;
    out->alphaLightEn = c1.lightingEnabled ? 1.0f : 0.0f;
    out->colorMatVtx  = (c0.matSrc == GX_SRC_VTX) ? 1.0f : 0.0f;
    out->alphaMatVtx  = (c1.matSrc == GX_SRC_VTX) ? 1.0f : 0.0f;
    out->colorAmbVtx  = (c0.ambSrc == GX_SRC_VTX) ? 1.0f : 0.0f;
    out->alphaAmbVtx  = (c1.ambSrc == GX_SRC_VTX) ? 1.0f : 0.0f;
    out->attnNone     = (c0.attnFn == GX_AF_NONE) ? 1.0f : 0.0f;
    out->diffNone     = (c0.diffFn == GX_DF_NONE) ? 1.0f : 0.0f;
    out->diffClamp    = (c0.diffFn == GX_DF_CLAMP) ? 1.0f : 0.0f;
    out->colorLightMask = c0.lightMask;
    out->needsLights = (c0.lightingEnabled || c1.lightingEnabled);
}

static void rfC3DUploadLightCfg(RFC3DShaderProgram* prog, const RFC3DLightCfg& lc,
                                const RFC3DVertexFog& vf) {
    rfC3DVsUnifSet(prog->locCfgA,
                   lc.colorLightEn, lc.alphaLightEn, lc.colorMatVtx, lc.alphaMatVtx);
    rfC3DVsUnifSet(prog->locCfgB,
                   lc.colorAmbVtx, lc.alphaAmbVtx, lc.attnNone, lc.diffNone);
    rfC3DVsUnifSet(prog->locCfgC,
                   lc.diffClamp, -vf.k1, vf.k2, -vf.c);
}

static void rfC3DUploadLightState(RFC3DShaderProgram* prog,
                                  const RFGPUStateVtxUniforms* su,
                                  u32 colorLightMask, bool needsLights) {
    if (!prog || !su) return;

    rfC3DVsUnifSet(prog->locMatCol,
                   su->matColor[0][0], su->matColor[0][1],
                   su->matColor[0][2], su->matColor[0][3]);
    rfC3DVsUnifSet(prog->locAmbCol,
                   su->ambColor[0][0], su->ambColor[0][1],
                   su->ambColor[0][2], su->ambColor[0][3]);

    if (!needsLights) return;

    const int maxLights = (int)prog->maxLights;
    if (prog->locLights >= 0 && maxLights > 0 && maxLights <= 8) {
        C3D_FVec lp[8 * 4];
        {
            int slot = 0;
            for (int li = 0; li < 8 && slot < maxLights; li++) {
                if (!(colorLightMask & (1u << li))) continue;
                const RFGPULightData& L = su->lights[li];
                C3D_FVec* b = &lp[slot * 4];
                b[0].x = L.pos[0];     b[0].y = L.pos[1];     b[0].z = L.pos[2];     b[0].w = L.cosAtt[0];
                b[1].x = L.dir[0];     b[1].y = L.dir[1];     b[1].z = L.dir[2];     b[1].w = L.cosAtt[1];
                b[2].x = L.distAtt[0]; b[2].y = L.distAtt[1]; b[2].z = L.distAtt[2]; b[2].w = L.cosAtt[2];
                b[3].x = L.color[0];   b[3].y = L.color[1];   b[3].z = L.color[2];   b[3].w = L.color[3];
                slot++;
            }
            if (slot > 0) rfC3DVsUnifWrite(prog->locLights, lp, slot * 4);
        }
    }
}

static void rfC3DBuildTexGenChannel(const RFShaderConfig* cfg, int ch,
                                    const RFGPUStateVtxUniforms* su,
                                    float rows[3][4], float flags[4]) {
    for (int r = 0; r < 3; r++)
        for (int k = 0; k < 4; k++) rows[r][k] = 0.0f;
    float b0[4] = {1.0f, 0.0f, 0.0f, 0.0f};
    float b1[4] = {0.0f, 1.0f, 0.0f, 0.0f};
    float bq[4] = {0.0f, 0.0f, 0.0f, 1.0f};
    flags[0] = 0.0f;
    flags[1] = 0.0f;
    flags[2] = (ch == 1) ? 1.0f : 0.0f;
    flags[3] = 0.0f;

    if (cfg && ch < (int)cfg->numTexGens) {
        const RFShaderTexGenConfig& tg = cfg->texGens[ch];

        bool isPos = (tg.src == GX_TG_POS);
        bool isNrm = (tg.src == GX_TG_NRM);
        bool isTex1 = false;
        if (!isPos && !isNrm) {
            int ti = 0;
            if (tg.src >= GX_TG_TEX0 && tg.src <= GX_TG_TEX7)
                ti = tg.src - GX_TG_TEX0;
            isTex1 = (ti >= 1);
        }
        flags[0] = isPos ? 1.0f : 0.0f;
        flags[1] = isNrm ? 1.0f : 0.0f;
        flags[2] = isTex1 ? 1.0f : 0.0f;

        const bool is3x4 = (tg.type == GX_TG_MTX3x4);

        if (su && tg.mtx != GX_IDENTITY && tg.mtx >= GX_TEXMTX0) {
            int idx = (tg.mtx - GX_TEXMTX0) / 3;
            if (idx >= 0 && idx < 10) {
                const float* m = su->texMtx[idx];
                for (int k = 0; k < 4; k++) {
                    b0[k] = m[k];
                    b1[k] = m[4 + k];
                }
                if (is3x4) {
                    for (int k = 0; k < 4; k++) bq[k] = m[8 + k];
                }
            }
        }

        if (su && tg.postMtx != GX_PTIDENTITY && tg.postMtx >= GX_PTTEXMTX0) {
            int pidx = (tg.postMtx - GX_PTTEXMTX0) / 3;
            if (pidx >= 0 && pidx < 10) {
                const float* p = su->ptTexMtx[pidx];
                float preZ[4];
                for (int k = 0; k < 4; k++) preZ[k] = is3x4 ? bq[k] : 0.0f;
                float wrow[4] = {0.0f, 0.0f, 0.0f, 1.0f};
                float n0[4], n1[4], nq[4];
                for (int k = 0; k < 4; k++) {
                    n0[k] = p[0] * b0[k] + p[1] * b1[k] + p[2] * preZ[k] + p[3] * wrow[k];
                    n1[k] = p[4] * b0[k] + p[5] * b1[k] + p[6] * preZ[k] + p[7] * wrow[k];
                    if (is3x4)
                        nq[k] = p[8] * b0[k] + p[9] * b1[k] + p[10] * preZ[k] + p[11] * wrow[k];
                    else
                        nq[k] = wrow[k];
                }
                for (int k = 0; k < 4; k++) {
                    b0[k] = n0[k];
                    b1[k] = n1[k];
                    bq[k] = nq[k];
                }
            }
        }
    }

    for (int k = 0; k < 4; k++) {
        rows[0][k] = b0[k];
        rows[1][k] = b1[k];
        rows[2][k] = bq[k];
    }
}

static void rfC3DUploadTexGen(const RFC3DTevPlan* tev, RFC3DShaderProgram* prog,
                              const RFGPUStateVtxUniforms* su,
                              const RFShaderConfig* tevCfg) {
    if (!prog) return;

    float rows[RF_C3D_TEV_MAX_UNITS][3][4];
    float flags[RF_C3D_TEV_MAX_UNITS][4];
    for (int u = 0; u < RF_C3D_TEV_MAX_UNITS; u++) {
        int ch = u;
        if (tev && tev->texCoordForUnit[u] < 8) ch = tev->texCoordForUnit[u];
        rfC3DBuildTexGenChannel(tevCfg, ch, su, rows[u], flags[u]);
    }

    if (prog->locTexGen >= 0) {
        C3D_FVec tp[RF_C3D_TEV_MAX_UNITS * 3];
        for (int u = 0; u < RF_C3D_TEV_MAX_UNITS; u++) {
            for (int r = 0; r < 3; r++) {
                C3D_FVec* d = &tp[u * 3 + r];
                d->x = rows[u][r][0];
                d->y = rows[u][r][1];
                d->z = rows[u][r][2];
                d->w = rows[u][r][3];
            }
        }
        rfC3DVsUnifWrite(prog->locTexGen, tp, RF_C3D_TEV_MAX_UNITS * 3);
    }
    if (prog->locTgCfg >= 0) {
        C3D_FVec cp[RF_C3D_TEV_MAX_UNITS];
        for (int u = 0; u < RF_C3D_TEV_MAX_UNITS; u++) {
            cp[u].x = flags[u][0];
            cp[u].y = flags[u][1];
            cp[u].z = flags[u][2];
            cp[u].w = flags[u][3];
        }
        rfC3DVsUnifWrite(prog->locTgCfg, cp, RF_C3D_TEV_MAX_UNITS);
    }
}

extern "C" gxCmdQueue_s __C3D_Context;

#define RF_C3D_KICK_WORDS         (16u * 1024u)
#define RF_C3D_KICK_MAX_PER_FRAME 8u
#define RF_C3D_KICK_QUEUE_RESERVE 16u

static u32 s_kicksThisFrame = 0;

void rfC3DBeginKickFrame(void) {
    s_kicksThisFrame = 0;
}

static void rfC3DMaybeKickGPU(void) {
    if (s_kicksThisFrame >= RF_C3D_KICK_MAX_PER_FRAME) return;
    u32 pending = 0;
    GPUCMD_GetBuffer(nullptr, nullptr, &pending);
    if (pending < RF_C3D_KICK_WORDS) return;
    gxCmdQueue_s* queue = &__C3D_Context;
    if ((u32)queue->numEntries + RF_C3D_KICK_QUEUE_RESERVE >= (u32)queue->maxEntries) return;
    C3D_FrameSplit(GX_CMDLIST_FLUSH);
    gxCmdQueueRun(queue);
    s_kicksThisFrame++;
}

static C3D_RenderTarget* s_routeScreenTarget    = nullptr;
static C3D_RenderTarget* s_routeOffscreenTarget = nullptr;
static bool s_offscreenClearedThisFrame = false;
static bool s_lastFlushEndedOffscreen   = false;

void rfC3DSetRouteTargets(void* screenTarget, void* offscreenTarget) {
    s_routeScreenTarget    = (C3D_RenderTarget*)screenTarget;
    s_routeOffscreenTarget = (C3D_RenderTarget*)offscreenTarget;
}

void rfC3DBeginOffscreenFrame(void) {
    s_offscreenClearedThisFrame = false;
    s_lastFlushEndedOffscreen   = false;
}

bool rfC3DLastFlushEndedOffscreen(void) {
    return s_lastFlushEndedOffscreen;
}

static bool rfC3DCmdSamplesColorEFB(RFGPUFrameData* frame, const RFGPUDrawCommand& cmd) {
    if (cmd.numTexBindings == 0 ||
        cmd.texBindingsOffset == RF_GPU_TEXBINDINGS_OFFSET_NONE) {
        return false;
    }
    const RFGPUTexBinding* bindings =
        (const RFGPUTexBinding*)(frame->texBindingsPool + cmd.texBindingsOffset);
    for (int m = 0; m < (int)cmd.numTexBindings && m < 8; m++) {
        if (rfC3DEFBSourceIsColorEFB(bindings[m].sourceData)) return true;
    }
    return false;
}

static bool rfC3DCmdIsReduceQuad(RFGPUFrameData* frame, u32 i) {
    const RFGPUDrawCommand& cmd = frame->commands[i];
    if (cmd.vertexCount != 6) return false;
    if (!cmd.orthographicProjection) return false;
    if (cmd.stateVtxUniformOffset == 0xFFFFFFFFu) return false;
    if (!rfC3DCmdSamplesColorEFB(frame, cmd)) return false;

    u8* vertexBase = frame->cpuBuffer;
    if (cmd.vertexBufferHandle != 0) {
        u8* pb = rfC3DResolvePersistentVertexBase(cmd.vertexBufferHandle);
        if (!pb) return false;
        vertexBase = pb;
    }
    const int firstVertex = (int)(cmd.vertexOffset / RF_GPU_FIXED_VERTEX_STRIDE);
    const RFGPUStateVtxUniforms* su =
        (const RFGPUStateVtxUniforms*)(frame->uniformBuffer + cmd.stateVtxUniformOffset);
    const float* p  = su->projection;
    const float* vb = (const float*)(vertexBase + firstVertex * RF_GPU_FIXED_VERTEX_STRIDE);
    const float* qb = (const float*)((const u8*)vb + 2 * RF_GPU_FIXED_VERTEX_STRIDE);
    float spanX = p[0] * (qb[0] - vb[0]); if (spanX < 0.0f) spanX = -spanX;
    float spanY = p[5] * (qb[1] - vb[1]); if (spanY < 0.0f) spanY = -spanY;
    return (spanX < 1.5f || spanY < 1.5f);
}

void rfC3DFlushDrawCommandRangeInternal(RFGPUFrameData* frame,
                                        u32 startCmd, u32 endCmd,
                                        bool indicesReady) {
    if (!frame || startCmd >= endCmd) return;

    RFC3DDrawStateCache& st = s_drawState;
    if (!st.valid) {
        rfC3DInvalidateCachedDrawState();
        rfC3DResetTexEnvStages();
        rfC3DConfigureTexEnvUntextured();
        rfC3DTevSetAlphaTest(false, GPU_ALWAYS, 0);
        rfC3DConfigureAttrInfo();
        st.valid = true;
    }

    C3D_RenderTarget* curTarget = nullptr;

    for (u32 i = startCmd; i < endCmd; i++) {
        RFGPUDrawCommand& cmd = frame->commands[i];
        s_dbgCmdSeen++;
        if (cmd.vertexCount == 0) { s_dbgSkipVtx0++; continue; }
        if (cmd.indexCount > 0 && cmd.indexBufferHandle == 0 && !indicesReady) { s_dbgSkipNoIdx++; continue; }
        if ((cmd.renderState.cullMode & 3u) == 3u &&
            (cmd.primitiveType == RF_PRIM_TRIANGLELIST ||
             cmd.primitiveType == RF_PRIM_TRIANGLESTRIP)) {
            s_dbgSkipCull++;
            continue;
        }
        if (cmd.primitiveType != RF_PRIM_TRIANGLELIST &&
            cmd.primitiveType != RF_PRIM_TRIANGLESTRIP) {
            s_skippedNonTriangleDraws++;
            s_dbgSkipNonTri++;
            continue;
        }

        s_dbgDrawTotal++;
        if (cmd.shaderConfigOffset != 0xFFFFFFFFu) s_dbgDrawCfg++;


        bool reduceQuad = rfC3DCmdIsReduceQuad(frame, i);
        if (reduceQuad && !s_routeOffscreenTarget) {
            continue;
        }
        {
            C3D_RenderTarget* want = reduceQuad ? s_routeOffscreenTarget
                                                : s_routeScreenTarget;
            if (want && want != curTarget) {
                if (reduceQuad && !s_offscreenClearedThisFrame) {
                    C3D_RenderTargetClear(s_routeOffscreenTarget, C3D_CLEAR_ALL, 0, 0);
                    s_offscreenClearedThisFrame = true;
                }
                C3D_FrameDrawOn(want);
                rfC3DInvalidateCachedDrawState();
                curTarget = want;
            }
            s_lastFlushEndedOffscreen = reduceQuad;
        }

        if (cmd.renderState.depthTest  != st.depthTest ||
            cmd.renderState.depthFunc  != st.depthFunc ||
            cmd.renderState.depthWrite != st.depthWrite ||
            cmd.renderState.colorWrite != st.colorWrite ||
            cmd.renderState.alphaWrite != st.alphaWrite) {
            rfC3DApplyDepthState(cmd.renderState);
            st.depthTest  = cmd.renderState.depthTest;
            st.depthFunc  = cmd.renderState.depthFunc;
            st.depthWrite = cmd.renderState.depthWrite;
            st.colorWrite = cmd.renderState.colorWrite;
            st.alphaWrite = cmd.renderState.alphaWrite;
        }

        if (cmd.renderState.blendMode       != st.blendMode ||
            cmd.renderState.srcFactor       != st.srcFactor ||
            cmd.renderState.dstFactor       != st.dstFactor ||
            cmd.renderState.logicOp         != st.logicOp ||
            cmd.renderState.dstAlphaEnabled != st.dstAlphaEnabled) {
            rfC3DApplyBlendState(cmd.renderState);
            st.blendMode       = cmd.renderState.blendMode;
            st.srcFactor       = cmd.renderState.srcFactor;
            st.dstFactor       = cmd.renderState.dstFactor;
            st.logicOp         = cmd.renderState.logicOp;
            st.dstAlphaEnabled = cmd.renderState.dstAlphaEnabled;
        }

        const bool cmdCullFlip = false;
        if (cmd.renderState.cullMode != st.cullMode || cmdCullFlip != st.cullFlip) {
            rfC3DApplyCullState(cmd.renderState, cmdCullFlip);
            st.cullMode = cmd.renderState.cullMode;
            st.cullFlip = cmdCullFlip;
        }

        if (!st.viewportSet ||
            memcmp(&cmd.viewport, &st.viewport, sizeof(RFGPUViewport)) != 0) {
            rfC3DApplyViewport(cmd.viewport);
            st.viewport = cmd.viewport;
            st.viewportSet = true;
        }
        if (!st.scissorSet ||
            memcmp(&cmd.scissor, &st.scissor, sizeof(RFGPUScissor)) != 0) {
            rfC3DApplyScissor(cmd.scissor);
            st.scissor = cmd.scissor;
            st.scissorSet = true;
        }

        const RFShaderConfig* tevCfg = nullptr;
        if (cmd.shaderConfigOffset != 0xFFFFFFFFu) {
            tevCfg = (const RFShaderConfig*)(frame->uniformBuffer +
                                             cmd.shaderConfigOffset);
        }

        const RFC3DTevPlan* tev = nullptr;
        bool tevReapplied = false;
        if (tevCfg) {
            tev = rfC3DTevPlanCacheGet(cmd.shaderHash, tevCfg);
            if (!tev) s_dbgDrawTevNull++;
        }

        if (tev) {
            s_texTev++;
            const RFGPUFragUniforms* frag = nullptr;
            if (cmd.fragUniformOffset != 0xFFFFFFFFu) {
                frag = (const RFGPUFragUniforms*)(frame->uniformBuffer +
                                                  cmd.fragUniformOffset);
            }
            if (tev != st.tevProgram ||
                cmd.fragUniformOffset != st.tevFragOffset) {
                rfC3DTevApply(tev, frag);
                st.tevProgram    = tev;
                st.tevFragOffset = cmd.fragUniformOffset;
                tevReapplied     = true;
            }
        } else if (st.tevProgram != nullptr) {
            rfC3DResetTexEnvStages();
            rfC3DConfigureTexEnvUntextured();
            rfC3DTevSetAlphaTest(false, GPU_ALWAYS, 0);
            st.tevProgram    = nullptr;
            st.tevFragOffset = 0xFFFFFFFFu;
            tevReapplied     = true;
        }

        RFC3DTexture* firstTex = nullptr;
        RFC3DTexture* secondTex = nullptr;
        RFC3DTexture* thirdTex = nullptr;
        bool skipGrayDraw = false;
        if (cmd.numTexBindings > 0 &&
            cmd.texBindingsOffset != RF_GPU_TEXBINDINGS_OFFSET_NONE) {
            s_texRequested++;
            RFGPUTexBinding* bindings =
                (RFGPUTexBinding*)(frame->texBindingsPool + cmd.texBindingsOffset);

            bool unit0Proj = false;
            if (tevCfg) {
                int ch0 = 0;
                if (tev && tev->texCoordForUnit[0] < 8) ch0 = tev->texCoordForUnit[0];
                unit0Proj = ch0 < (int)tevCfg->numTexGens &&
                            tevCfg->texGens[ch0].type == GX_TG_MTX3x4;
            }

            for (int unit = 0; unit < RF_C3D_TEV_MAX_UNITS; unit++) {
                int map = -1;
                if (tev) {
                    if (tev->texMapForUnit[unit] < (u8)cmd.numTexBindings &&
                        tev->texMapForUnit[unit] < 8) {
                        map = tev->texMapForUnit[unit];
                    }
                } else if (unit == 0) {
                    map = 0;
                }
                if (map < 0) continue;

                RFC3DTexture* t = rfC3DResolveTextureBinding(frame, bindings[map]);
                if (unit == 0 && t && t == rfC3DGetGrayTexture()) {
                    skipGrayDraw = true;
                    s_texGraySkipped++;
                    break;
                }
                if (!t) t = rfC3DGetWhiteTexture();
                if (unit == 0) {
                    if (t && t != rfC3DGetWhiteTexture()) s_texResolved++;
                    else s_texFallback++;
                }
                if (!t) continue;
                rfC3DTextureMarkUsed(t);

                u8 wrapS = bindings[map].wrapS;
                u8 wrapT = bindings[map].wrapT;
                u8 minFilter = bindings[map].minFilter;
                u8 magFilter = bindings[map].magFilter;
                if (bindings[map].sampler) {
                    rfC3DDecodeSamplerHandle(bindings[map].sampler,
                                             &wrapS, &wrapT, &minFilter, &magFilter);
                }
                const bool projChanged = (unit == 0) && (st.boundUnit0Proj != (u8)unit0Proj);
                if (st.boundUnitTex[unit] != t ||
                    st.boundUnitWrapS[unit] != wrapS ||
                    st.boundUnitWrapT[unit] != wrapT ||
                    st.boundUnitMin[unit] != minFilter ||
                    st.boundUnitMag[unit] != magFilter || projChanged) {
                    rfC3DApplySamplerToTexture(t, wrapS, wrapT, minFilter, magFilter);
                    if (unit == 0) {
                        rfC3DApplyTexProjection(t, unit0Proj);
                        st.boundUnit0Proj = (u8)unit0Proj;
                    }
                    C3D_TexBind(unit, &t->tex);
                    st.unitOff[unit]        = false;
                    st.boundUnitTex[unit]   = t;
                    st.boundUnitWrapS[unit] = wrapS;
                    st.boundUnitWrapT[unit] = wrapT;
                    st.boundUnitMin[unit]   = minFilter;
                    st.boundUnitMag[unit]   = magFilter;
                }
                if (unit == 0) firstTex = t;
                if (unit == 1) secondTex = t;
                if (unit == 2) thirdTex = t;
            }
        }
        if (skipGrayDraw) continue;

        if (!firstTex) {
            RFC3DTexture* wtex = rfC3DGetWhiteTexture();
            if (wtex && st.boundUnitTex[0] != wtex) {
                C3D_TexBind(0, &wtex->tex);
                st.unitOff[0]      = false;
                st.boundUnitTex[0] = wtex;
            }
        }

        RFC3DTexture* tex = firstTex;
        st.boundTexture = firstTex;

        const RFGPUBoneVtxUniforms* bones = nullptr;
        if (cmd.boneVtxUniformOffset != 0xFFFFFFFFu) {
            bones = (const RFGPUBoneVtxUniforms*)(frame->uniformBuffer +
                                                  cmd.boneVtxUniformOffset);
            if (!bones->hasBones) bones = nullptr;
        }

        RFC3DLightCfg lc;
        rfC3DComputeLightCfg(tevCfg, &lc);
        const u32 lightCount =
            lc.needsLights ? (u32)__builtin_popcount(lc.colorLightMask) : 0u;

        RFC3DShaderProgram* prog = bones ? rfC3DGetSkinnedProgram()
                                         : rfC3DGetBasicProgram();
        if (!prog || !prog->valid) continue;

        bool programChanged = (prog != st.program);
        if (programChanged) {
            C3D_BindProgram(&prog->program);
            st.program = prog;
            st.stateVtxOffset = 0xFFFFFFFFu;
            st.drawVtxOffset  = 0xFFFFFFFFu;
            st.boneVtxOffset  = 0xFFFFFFFFu;
            st.uvScaleSet     = false;
            st.vsLightCount   = 0xFF;
            st.vsTgMask       = 0xFF;
        }

        {
            const u8 vsLights = (u8)(lightCount < prog->maxLights ? lightCount : prog->maxLights);
            if (vsLights != st.vsLightCount) {
                if (prog->locLightOn >= 0) {
                    C3D_BoolUnifSet(GPU_VERTEX_SHADER, prog->locLightOn, vsLights > 0);
                }
                if (prog->locLightLoop >= 0 && vsLights > 0) {
                    C3D_IVUnifSet(GPU_VERTEX_SHADER, prog->locLightLoop, vsLights - 1, 0, 4, 0);
                }
                st.vsLightCount = vsLights;
            }
            u8 tgMask = 0;
            if (tev) {
                if (tev->texMapForUnit[1] < 8) tgMask |= 1u;
                if (tev->texMapForUnit[2] < 8) tgMask |= 2u;
            }
            if (tgMask != st.vsTgMask) {
                if (prog->locTg1On >= 0) {
                    C3D_BoolUnifSet(GPU_VERTEX_SHADER, prog->locTg1On, (tgMask & 1u) != 0);
                }
                if (prog->locTg2On >= 0) {
                    C3D_BoolUnifSet(GPU_VERTEX_SHADER, prog->locTg2On, (tgMask & 2u) != 0);
                }
                st.vsTgMask = tgMask;
            }
        }

        if (cmd.stateVtxUniformOffset != st.stateVtxOffset) {
            const RFGPUStateVtxUniforms* su =
                (const RFGPUStateVtxUniforms*)(frame->uniformBuffer +
                                               cmd.stateVtxUniformOffset);
            rfC3DUpdateDepthMap(su->projection);
            if (prog->locProjection >= 0) {
                C3D_Mtx proj;
                rfC3DBuildProjection(&proj, su->projection);
                rfC3DVsUnifWrite(prog->locProjection, proj.r, 4);
            }
            st.stateVtxOffset = cmd.stateVtxUniformOffset;
        }

        const RFGPUFragUniforms* fogFrag =
            (cmd.fragUniformOffset != 0xFFFFFFFFu)
                ? (const RFGPUFragUniforms*)(frame->uniformBuffer +
                                             cmd.fragUniformOffset)
                : nullptr;
        const u8 fogType = tevCfg ? tevCfg->fogType : (u8)GX_FOG_NONE;
        rfC3DApplyFogState(fogType, fogFrag);

        RFC3DVertexFog vf;
        rfC3DComputeVertexFog(fogType, fogFrag, tev,
                              cmd.stateVtxUniformOffset != 0xFFFFFFFFu, &vf);
        const u8 fogStage = vf.on ? tev->numStages : (u8)0xFF;
        if (tevReapplied || fogStage != st.fogStage || vf.color != st.fogColor) {
            if (!tevReapplied && st.fogStage != 0xFF && st.fogStage != fogStage) {
                rfC3DResetTexEnvStage(st.fogStage);
            }
            if (vf.on) rfC3DApplyFogTexEnv(fogStage, vf.color);
            st.fogStage = fogStage;
            st.fogColor = vf.color;
        }
        if (vf.on && st.boundUnitTex[2] != vf.ramp) {
            C3D_TexBind(2, &vf.ramp->tex);
            st.unitOff[2]      = false;
            st.boundUnitTex[2] = vf.ramp;
        }
        for (int unit = 1; unit < RF_C3D_TEV_MAX_UNITS; unit++) {
            const bool used = (tev && tev->texMapForUnit[unit] != 0xFF) ||
                              (unit == 2 && vf.on);
            if (used || st.unitOff[unit]) continue;
            C3D_TexBind(unit, nullptr);
            st.unitOff[unit]      = true;
            st.boundUnitTex[unit] = nullptr;
        }
        if (prog->locFogOn >= 0 && (programChanged || (u8)vf.on != st.fogVsOn)) {
            C3D_BoolUnifSet(GPU_VERTEX_SHADER, prog->locFogOn, vf.on);
            st.fogVsOn = (u8)vf.on;
        }

        if (cmd.drawVtxUniformOffset != st.drawVtxOffset) {
            const RFGPUDrawVtxUniforms* du =
                (const RFGPUDrawVtxUniforms*)(frame->uniformBuffer +
                                              cmd.drawVtxUniformOffset);
            if (prog->locModelView >= 0) {
                C3D_Mtx mv;
                rfC3DLoadMtx(&mv, du->modelView);
                rfC3DVsUnifWrite(prog->locModelView, mv.r, 4);
            }
            st.drawVtxOffset = cmd.drawVtxUniformOffset;
        }

        if (bones && cmd.boneVtxUniformOffset != st.boneVtxOffset) {
            rfC3DUploadBonePalette(prog, bones);
            st.boneVtxOffset = cmd.boneVtxUniformOffset;
        }

        if (cmd.stateVtxUniformOffset != 0xFFFFFFFFu) {
            const RFGPUStateVtxUniforms* suState =
                (const RFGPUStateVtxUniforms*)(frame->uniformBuffer +
                                               cmd.stateVtxUniformOffset);
            if (programChanged ||
                cmd.stateVtxUniformOffset != st.lightStateOffset ||
                lc.colorLightMask != st.lightStateMask ||
                lc.needsLights != st.lightStateNeeded) {
                rfC3DUploadLightState(prog, suState, lc.colorLightMask, lc.needsLights);
                st.lightStateOffset = cmd.stateVtxUniformOffset;
                st.lightStateMask   = lc.colorLightMask;
                st.lightStateNeeded = lc.needsLights;
            }

            const bool matCfgChanged = programChanged ||
                                       cmd.shaderHash != st.matCfgHash ||
                                       cmd.stateVtxUniformOffset != st.matCfgOffset;
            const bool fogCoefChanged = vf.k1 != st.fogK1 ||
                                        vf.k2 != st.fogK2 ||
                                        vf.c != st.fogC;
            if (matCfgChanged || fogCoefChanged) {
                rfC3DUploadLightCfg(prog, lc, vf);
                st.fogK1 = vf.k1;
                st.fogK2 = vf.k2;
                st.fogC  = vf.c;
            }
            if (matCfgChanged) {
                rfC3DUploadTexGen(tev, prog, suState, tevCfg);
                st.matCfgHash    = cmd.shaderHash;
                st.matCfgOffset  = cmd.stateVtxUniformOffset;
            }
        }

        if (prog->locUvScale >= 0) {
            float u0 = tex ? tex->uScale : 1.0f;
            float v0 = tex ? tex->vScale : 1.0f;
            float u1 = secondTex ? secondTex->uScale : u0;
            float v1 = secondTex ? secondTex->vScale : v0;
            float u2 = thirdTex ? thirdTex->uScale : u0;
            float v2 = thirdTex ? thirdTex->vScale : v0;
            if (!st.uvScaleSet || u0 != st.uvScaleU || v0 != st.uvScaleV ||
                u1 != st.uvScaleU1 || v1 != st.uvScaleV1 ||
                u2 != st.uvScaleU2 || v2 != st.uvScaleV2) {
                rfC3DVsUnifSet(prog->locUvScale, u0, v0, u1, v1);
                rfC3DVsUnifSet(prog->locUvScale1,
                               u2, v2, RF_C3D_FOG_TC_LIMIT, -RF_C3D_FOG_TC_LIMIT);
                st.uvScaleU2  = u2;
                st.uvScaleV2  = v2;
                st.uvScaleU1  = u1;
                st.uvScaleV1  = v1;
                st.uvScaleU   = u0;
                st.uvScaleV   = v0;
                st.uvScaleSet = true;
            }
        }

#ifdef RF_C3D_SCROLL_DEBUG
        if (tevCfg && tevCfg->numTexGens > 0 &&
            cmd.stateVtxUniformOffset != 0xFFFFFFFFu) {
            const RFShaderTexGenConfig& tg0 = tevCfg->texGens[0];
            if (tg0.mtx != GX_IDENTITY && tg0.mtx >= GX_TEXMTX0) {
                int sidx = (tg0.mtx - GX_TEXMTX0) / 3;
                if (sidx >= 0 && sidx < 10) {
                    const RFGPUStateVtxUniforms* suD =
                        (const RFGPUStateVtxUniforms*)(frame->uniformBuffer +
                                                       cmd.stateVtxUniformOffset);
                    const float* sm = suD->texMtx[sidx];
                    static u32 s_scrollDbgCount = 0;
                    if ((s_scrollDbgCount++ & 0x3F) == 0) {
                        printf("[SCROLL] src=%d type=%d mtx=%d idx=%d wrapS=%d wrapT=%d "
                               "uScale=%.3f vScale=%.3f trans=(%.4f,%.4f,%.4f)\n",
                               (int)tg0.src, (int)tg0.type, (int)tg0.mtx, sidx,
                               (int)st.boundUnitWrapS[0], (int)st.boundUnitWrapT[0],
                               tex ? tex->uScale : 1.0f, tex ? tex->vScale : 1.0f,
                               sm[3], sm[7], sm[11]);
                    }
                }
            }
        }
#endif

        u8* vertexBase = frame->cpuBuffer;
        if (cmd.vertexBufferHandle != 0) {
            u8* persistentBase = rfC3DResolvePersistentVertexBase(cmd.vertexBufferHandle);
            if (!persistentBase) continue;
            vertexBase = persistentBase;
        }

        const u16* indices = nullptr;
        u8* drawVertexBase = vertexBase;
        if (cmd.indexCount > 0) {
            indices = (cmd.indexBufferHandle != 0)
                ? rfC3DResolvePersistentIndices(cmd.indexBufferHandle, cmd.indexOffset,
                                                cmd.indexCount)
                : rfC3DNativeIndices(i);
            if (!indices) continue;
            drawVertexBase = vertexBase + ((cmd.indexBufferHandle != 0)
                ? cmd.vertexOffset
                : rfC3DNativeIndexVertexOffset(i, cmd.vertexOffset));
        } else if (st.vertexBase >= vertexBase &&
                   st.vertexBase <= vertexBase + cmd.vertexOffset &&
                   ((u32)(st.vertexBase - vertexBase) % RF_GPU_FIXED_VERTEX_STRIDE) == 0) {
            drawVertexBase = st.vertexBase;
        }

        if (drawVertexBase != st.vertexBase) {
            C3D_BufInfo* bufInfo = C3D_GetBufInfo();
            BufInfo_Init(bufInfo);
            static_assert(RF_GPU_FIXED_VERTEX_STRIDE == 52 + 8, "vertex loader padding must match stride");
            BufInfo_Add(bufInfo, drawVertexBase, RF_GPU_FIXED_VERTEX_STRIDE, 8, 0xD6543210);
            st.vertexBase = drawVertexBase;
        }

        if (cmd.indexCount > 0) {
            C3D_DrawElements(GPU_TRIANGLES, static_cast<int>(cmd.indexCount),
                             C3D_UNSIGNED_SHORT, indices);
        } else {
            const int firstVertex =
                (int)((u32)(vertexBase + cmd.vertexOffset - drawVertexBase) /
                      RF_GPU_FIXED_VERTEX_STRIDE);
            const GPU_Primitive_t prim =
                (cmd.primitiveType == RF_PRIM_TRIANGLESTRIP) ? GPU_TRIANGLE_STRIP
                                                             : GPU_TRIANGLES;

            C3D_DrawArrays(prim, firstVertex, (int)cmd.vertexCount);
        }
        rfC3DMaybeKickGPU();
    }
}

void RFBackendC3D::flushDrawCommands(RFGPUFrameData* frame) {
    if (!frame) return;
    rfC3DFlushDrawCommandRangeInternal(frame, 0, frame->commandCount);
}

void RFBackendC3D::flushDrawCommandRange(RFGPUFrameData* frame,
                                         u32 startCmd, u32 endCmd) {
    rfC3DFlushDrawCommandRangeInternal(frame, startCmd, endCmd);
}

#endif
