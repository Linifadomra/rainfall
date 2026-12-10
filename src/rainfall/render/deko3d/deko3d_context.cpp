#include "deko3d_context.h"
#include "backend_deko3d_internal.h"

#include "rainfall/render/gpu/gpu.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <vector>

#if defined(__SWITCH__)
#include <switch.h>
#endif

namespace {

#if defined(__SWITCH__)
constexpr u32 kCodeMemSize = 4u * 1024u * 1024u;
constexpr u32 kCmdMemSize = 512u * 1024u;
constexpr u32 kCmdMemGrowChunk = 512u * 1024u;
constexpr u32 kMaxCmdMemBlocks = 16u;
#else
constexpr u32 kCodeMemSize = 4u * 1024u * 1024u;
constexpr u32 kCmdMemSize = 128u * 1024u;
constexpr u32 kCmdMemGrowChunk = 256u * 1024u;
constexpr u32 kMaxCmdMemBlocks = 4u;
#endif
constexpr u32 kVertexMemSize = rainfall::gpu::kRingBufferSize;
constexpr u32 kIndexMemSize = rainfall::gpu::kRingBufferSize / 4u;
constexpr u32 kDrawUniformMemSize = rainfall::deko::kDrawUniformStreamSize;
constexpr u32 kFrameUniformMemSize = rainfall::deko::kFrameUniformStreamSize;
constexpr u32 kMaxImageDescriptors = rainfall::deko::kMaxImageDescriptors;
constexpr u32 kMaxSamplerDescriptors = rainfall::deko::kMaxSamplerDescriptors;

static DkDevice g_device;
static DkQueue g_queue;
static DkCmdBuf g_cmdbuf;
static DkMemBlock g_cmdbufMemBlock;
static DkMemBlock g_cmdbufExtraMemBlocks[kMaxCmdMemBlocks];
static u32 g_cmdbufExtraMemCount = 0;

static DkMemBlock g_codeMemBlock;
static uint32_t g_codeMemOffset = 0;

constexpr u32 kUniformStreamCount = static_cast<u32>(rainfall::deko::UniformStream::Count);
static DkMemBlock g_uniformMemBlocks[kUniformStreamCount];

static DkMemBlock& uniformMemBlock(rainfall::deko::UniformStream stream) {
    return g_uniformMemBlocks[static_cast<u32>(stream)];
}
static DkMemBlock g_vertexMemBlock;
static DkMemBlock g_indexMemBlock;
static DkMemBlock g_descriptorMemBlock;

static bool g_ready = false;

/*
 * deko3d treats a failed backing allocation as a fatal error: its own allocation
 * callback aborts the process before dkMemBlockCreate can report anything. We
 * therefore allocate the backing store ourselves and hand it over via
 * DkMemBlockMaker::storage, which turns an out-of-memory condition into a plain
 * nullptr return that callers can recover from.
 */
struct OwnedMemBlock {
    DkMemBlock block;
    void* storage;
};

static std::vector<OwnedMemBlock> g_ownedBlocks;
static std::mutex g_ownedBlocksMutex;

static DkMemBlock createMemBlock(DkDevice device, u32 size, u32 flags, const char* label) {
    size = deko3dAlignMemBlockSize(size);
    if (!device || size == 0) {
        return nullptr;
    }

    void* storage = aligned_alloc(DK_MEMBLOCK_ALIGNMENT, size);
    if (!storage) {
        fprintf(stderr, "[deko3d] out of host memory for %s (%u KiB)\n",
                label ? label : "unknown", size >> 10);
        fflush(stderr);
        return nullptr;
    }
    /* Image memory can otherwise sample uninitialized tile data; CPU/GPU rings
     * are written before use and do not need a multi-megabyte memset. */
    if (flags & DkMemBlockFlags_Image) {
        memset(storage, 0, size);
    }

    DkMemBlockMaker maker;
    dkMemBlockMakerDefaults(&maker, device, size);
    maker.flags = flags;
    maker.storage = storage;
    DkMemBlock block = dkMemBlockCreate(&maker);
    if (!block) {
        fprintf(stderr, "[deko3d] dkMemBlockCreate failed for %s (%u KiB)\n",
                label ? label : "unknown", size >> 10);
        fflush(stderr);
        free(storage);
        return nullptr;
    }

    {
        std::lock_guard<std::mutex> lock(g_ownedBlocksMutex);
        g_ownedBlocks.push_back(OwnedMemBlock{block, storage});
    }
    return block;
}

static void destroyMemBlock(DkMemBlock block) {
    if (!block) {
        return;
    }
    void* storage = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_ownedBlocksMutex);
        for (size_t i = 0; i < g_ownedBlocks.size(); i++) {
            if (g_ownedBlocks[i].block == block) {
                storage = g_ownedBlocks[i].storage;
                g_ownedBlocks[i] = g_ownedBlocks.back();
                g_ownedBlocks.pop_back();
                break;
            }
        }
    }
    dkMemBlockDestroy(block);
    free(storage);
}

static void cmdBufAddMemCallback(void* /*userData*/, DkCmdBuf cmdbuf, size_t minReqSize) {
    if (!cmdbuf || !g_device) {
        return;
    }

    u32 size = deko3dAlignMemBlockSize(static_cast<u32>(minReqSize));
    if (size < kCmdMemGrowChunk) {
        size = kCmdMemGrowChunk;
    }

    if (g_cmdbufExtraMemCount >= kMaxCmdMemBlocks) {
        fprintf(stderr, "[deko3d] cmdbuf grow failed: pool exhausted (need %zu bytes)\n",
                minReqSize);
        return;
    }

    DkMemBlock mem = createMemBlock(g_device, size,
                                    DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached,
                                    "cmdbuf grow");
    if (!mem) {
        fprintf(stderr, "[deko3d-diag] ERROR: command-buffer allocation failed (%u bytes)\n", size);
        fflush(stderr);
        return;
    }

    g_cmdbufExtraMemBlocks[g_cmdbufExtraMemCount++] = mem;
    fprintf(stderr, "[deko3d-diag] command-buffer grow: block=%u/%u size=%u need=%zu\n",
            g_cmdbufExtraMemCount, kMaxCmdMemBlocks, size, minReqSize);
    fflush(stderr);
    dkCmdBufAddMemory(cmdbuf, mem, 0, size);
}

static void destroyCmdBufExtraMemBlocks() {
    for (u32 i = 0; i < g_cmdbufExtraMemCount; i++) {
        if (g_cmdbufExtraMemBlocks[i]) {
            destroyMemBlock(g_cmdbufExtraMemBlocks[i]);
            g_cmdbufExtraMemBlocks[i] = nullptr;
        }
    }
    g_cmdbufExtraMemCount = 0;
}

constexpr u32 kGpuSlabSize = 8u * 1024u * 1024u;
constexpr u32 kGpuSlabMaxCount = 96u;
constexpr u32 kGpuMemMinAlign = 512u;

struct GpuFreeRange {
    u32 offset;
    u32 size;
};

struct GpuSlab {
    DkMemBlock block = nullptr;
    u32 size = 0;
    u32 flags = 0;
    u32 used = 0;
    std::vector<GpuFreeRange> freeList;
};

static GpuSlab g_gpuSlabs[kGpuSlabMaxCount];
static u32 g_gpuSlabCount = 0;
static u32 g_gpuDedicatedCount = 0;
static u64 g_gpuDedicatedBytes = 0;
static std::mutex g_gpuMemMutex;

static inline u32 alignUp(u32 value, u32 alignment) {
    return (value + alignment - 1u) & ~(alignment - 1u);
}

/* Insert a range back into the slab's free list, merging with neighbours. */
static void gpuSlabRelease(GpuSlab& slab, u32 offset, u32 size) {
    auto& list = slab.freeList;
    size_t i = 0;
    while (i < list.size() && list[i].offset < offset) {
        i++;
    }

    const bool mergeLeft = (i > 0) && (list[i - 1].offset + list[i - 1].size == offset);
    const bool mergeRight = (i < list.size()) && (offset + size == list[i].offset);

    if (mergeLeft && mergeRight) {
        list[i - 1].size += size + list[i].size;
        list.erase(list.begin() + static_cast<long>(i));
    } else if (mergeLeft) {
        list[i - 1].size += size;
    } else if (mergeRight) {
        list[i].offset = offset;
        list[i].size += size;
    } else {
        list.insert(list.begin() + static_cast<long>(i), GpuFreeRange{offset, size});
    }

    slab.used -= (size <= slab.used) ? size : slab.used;
}

/* First-fit carve honouring `alignment`; returns false when nothing fits. */
static bool gpuSlabCarve(GpuSlab& slab, u32 slabIndex, u32 size, u32 alignment,
                         rainfall::deko::GpuMem* out) {
    for (size_t i = 0; i < slab.freeList.size(); i++) {
        const u32 rangeOffset = slab.freeList[i].offset;
        const u32 rangeSize = slab.freeList[i].size;
        const u32 alignedOffset = alignUp(rangeOffset, alignment);
        const u32 pad = alignedOffset - rangeOffset;
        if (pad > rangeSize || rangeSize - pad < size) {
            continue;
        }

        const u32 tailOffset = alignedOffset + size;
        const u32 tailSize = rangeSize - pad - size;

        if (pad == 0 && tailSize == 0) {
            slab.freeList.erase(slab.freeList.begin() + static_cast<long>(i));
        } else if (pad == 0) {
            slab.freeList[i].offset = tailOffset;
            slab.freeList[i].size = tailSize;
        } else {
            slab.freeList[i].size = pad;
            if (tailSize > 0) {
                slab.freeList.insert(slab.freeList.begin() + static_cast<long>(i) + 1,
                                     GpuFreeRange{tailOffset, tailSize});
            }
        }

        slab.used += size;
        out->block = slab.block;
        out->offset = alignedOffset;
        out->size = size;
        out->slab = static_cast<s32>(slabIndex);
        return true;
    }
    return false;
}

} // namespace

u32 deko3dAlignMemBlockSize(u32 size) {
    constexpr u32 kMemBlockAlign = 0x1000u;
    return (size + kMemBlockAlign - 1u) & ~(kMemBlockAlign - 1u);
}

DkMemBlock deko3dCreateMemBlock(u32 size, u32 flags, const char* label) {
    return createMemBlock(g_device, size, flags, label);
}

void deko3dDestroyMemBlock(DkMemBlock block) { destroyMemBlock(block); }

static void gpuMemZeroIfImage(const rainfall::deko::GpuMem* mem, u32 flags) {
    if (!(flags & DkMemBlockFlags_Image) || !mem || !mem->block) {
        return;
    }
    void* base = dkMemBlockGetCpuAddr(mem->block);
    if (!base) {
        return;
    }
    memset(static_cast<u8*>(base) + mem->offset, 0, mem->size);
}

bool deko3dGpuMemAlloc(rainfall::deko::GpuMem* out, u32 size, u32 alignment, u32 flags) {
    if (!out) {
        return false;
    }
    *out = rainfall::deko::GpuMem RF_DEKO3D_GPU_MEM_EMPTY;
    if (!g_device || size == 0) {
        return false;
    }

    if (alignment < kGpuMemMinAlign) {
        alignment = kGpuMemMinAlign;
    }
    size = alignUp(size, alignment);

    std::lock_guard<std::mutex> lock(g_gpuMemMutex);

    /* Large requests get their own block so they cannot strand slab space. */
    if (size > kGpuSlabSize / 2u) {
        DkMemBlock block = createMemBlock(g_device, size, flags, "dedicated");
        if (!block) {
            return false;
        }
        g_gpuDedicatedCount++;
        g_gpuDedicatedBytes += deko3dAlignMemBlockSize(size);
        out->block = block;
        out->offset = 0;
        out->size = size;
        out->slab = -1;
        return true;
    }

    for (u32 i = 0; i < g_gpuSlabCount; i++) {
        if (g_gpuSlabs[i].flags != flags || !g_gpuSlabs[i].block) {
            continue;
        }
        if (gpuSlabCarve(g_gpuSlabs[i], i, size, alignment, out)) {
            gpuMemZeroIfImage(out, flags);
            return true;
        }
    }

    if (g_gpuSlabCount >= kGpuSlabMaxCount) {
        fprintf(stderr, "[deko3d] GPU slab pool exhausted (%u slabs, %u MiB) for %u bytes\n",
                g_gpuSlabCount, (g_gpuSlabCount * kGpuSlabSize) >> 20, size);
        return false;
    }

    DkMemBlock block = createMemBlock(g_device, kGpuSlabSize, flags, "slab");
    if (!block) {
        return false;
    }

    const u32 slabIndex = g_gpuSlabCount++;
    GpuSlab& slab = g_gpuSlabs[slabIndex];
    slab.block = block;
    slab.size = kGpuSlabSize;
    slab.flags = flags;
    slab.used = 0;
    slab.freeList.clear();
    slab.freeList.push_back(GpuFreeRange{0u, kGpuSlabSize});

    if (!gpuSlabCarve(slab, slabIndex, size, alignment, out)) {
        return false;
    }
    gpuMemZeroIfImage(out, flags);
    return true;
}

void deko3dGpuMemFree(rainfall::deko::GpuMem* mem) {
    if (!mem || !mem->block) {
        return;
    }

    {
        std::lock_guard<std::mutex> lock(g_gpuMemMutex);
        if (mem->slab < 0) {
            destroyMemBlock(mem->block);
            if (g_gpuDedicatedCount > 0) {
                g_gpuDedicatedCount--;
            }
            const u64 blockBytes = deko3dAlignMemBlockSize(mem->size);
            g_gpuDedicatedBytes -= (blockBytes <= g_gpuDedicatedBytes) ? blockBytes
                                                                      : g_gpuDedicatedBytes;
        } else {
            const u32 slabIndex = static_cast<u32>(mem->slab);
            if (slabIndex < g_gpuSlabCount && g_gpuSlabs[slabIndex].block == mem->block) {
                gpuSlabRelease(g_gpuSlabs[slabIndex], mem->offset, mem->size);
            }
        }
    }

    *mem = rainfall::deko::GpuMem RF_DEKO3D_GPU_MEM_EMPTY;
}

void deko3dGpuMemFreeAll() {
    std::lock_guard<std::mutex> lock(g_gpuMemMutex);
    for (u32 i = 0; i < g_gpuSlabCount; i++) {
        if (g_gpuSlabs[i].block) {
            destroyMemBlock(g_gpuSlabs[i].block);
        }
        g_gpuSlabs[i].block = nullptr;
        g_gpuSlabs[i].size = 0;
        g_gpuSlabs[i].flags = 0;
        g_gpuSlabs[i].used = 0;
        g_gpuSlabs[i].freeList.clear();
        g_gpuSlabs[i].freeList.shrink_to_fit();
    }
    g_gpuSlabCount = 0;
    /* Dedicated blocks are owned by their holders and freed via deko3dGpuMemFree. */
    g_gpuDedicatedCount = 0;
    g_gpuDedicatedBytes = 0;
}

void deko3dContextInit() {
    if (g_ready) {
        return;
    }

    DkDeviceMaker deviceMaker;
    dkDeviceMakerDefaults(&deviceMaker);
    deviceMaker.flags = DkDeviceFlags_DepthMinusOneToOne | DkDeviceFlags_OriginLowerLeft;
    g_device = dkDeviceCreate(&deviceMaker);
    if (!g_device) {
        fprintf(stderr, "[deko3d] dkDeviceCreate failed\n");
        return;
    }

    g_codeMemBlock = createMemBlock(g_device, kCodeMemSize,
                                    DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached |
                                        DkMemBlockFlags_Code,
                                    "shader code");
    if (!g_codeMemBlock) {
        fprintf(stderr, "[deko3d] failed to allocate shader code memory\n");
        deko3dContextShutdown();
        return;
    }
    g_codeMemOffset = 0;

    g_vertexMemBlock = createMemBlock(g_device, kVertexMemSize,
                                      DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached,
                                      "vertex ring");
    g_indexMemBlock = createMemBlock(g_device, kIndexMemSize,
                                     DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached,
                                     "index ring");
    uniformMemBlock(rainfall::deko::UniformStream::Draw) =
        createMemBlock(g_device, kDrawUniformMemSize,
                       DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached,
                       "draw uniforms");
    uniformMemBlock(rainfall::deko::UniformStream::State) =
        createMemBlock(g_device, kFrameUniformMemSize,
                       DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached,
                       "state uniforms");
    uniformMemBlock(rainfall::deko::UniformStream::Bone) =
        createMemBlock(g_device, kFrameUniformMemSize,
                       DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached,
                       "bone uniforms");
    uniformMemBlock(rainfall::deko::UniformStream::Frag) =
        createMemBlock(g_device, kFrameUniformMemSize,
                       DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached,
                       "frag uniforms");
    uniformMemBlock(rainfall::deko::UniformStream::FragPalette) =
        createMemBlock(g_device, kFrameUniformMemSize,
                       DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached,
                       "palette uniforms");

    const u32 descriptorBytes = deko3dAlignMemBlockSize(
        kMaxImageDescriptors * static_cast<u32>(sizeof(DkImageDescriptor)) +
        kMaxSamplerDescriptors * static_cast<u32>(sizeof(DkSamplerDescriptor)));
    g_descriptorMemBlock = createMemBlock(g_device, descriptorBytes,
                                         DkMemBlockFlags_CpuUncached |
                                             DkMemBlockFlags_GpuCached,
                                         "texture descriptors");
    if (!g_vertexMemBlock || !g_indexMemBlock || !g_descriptorMemBlock) {
        fprintf(stderr, "[deko3d] failed to allocate GPU memory blocks\n");
        deko3dContextShutdown();
        return;
    }
    for (u32 i = 0; i < kUniformStreamCount; i++) {
        if (!g_uniformMemBlocks[i]) {
            fprintf(stderr, "[deko3d] failed to allocate uniform stream %u\n", i);
            deko3dContextShutdown();
            return;
        }
    }

    g_cmdbufMemBlock = createMemBlock(g_device, kCmdMemSize,
                                      DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached,
                                      "cmdbuf");
    if (!g_cmdbufMemBlock) {
        fprintf(stderr, "[deko3d] failed to allocate command buffer memory\n");
        deko3dContextShutdown();
        return;
    }

    DkCmdBufMaker cmdbufMaker;
    dkCmdBufMakerDefaults(&cmdbufMaker, g_device);
    cmdbufMaker.cbAddMem = cmdBufAddMemCallback;
    g_cmdbuf = dkCmdBufCreate(&cmdbufMaker);
    if (!g_cmdbuf) {
        fprintf(stderr, "[deko3d] dkCmdBufCreate failed\n");
        deko3dContextShutdown();
        return;
    }
    dkCmdBufAddMemory(g_cmdbuf, g_cmdbufMemBlock, 0, kCmdMemSize);

    DkQueueMaker queueMaker;
    dkQueueMakerDefaults(&queueMaker, g_device);
    queueMaker.flags = DkQueueFlags_Graphics;
    g_queue = dkQueueCreate(&queueMaker);
    if (!g_queue) {
        fprintf(stderr, "[deko3d] dkQueueCreate failed\n");
        deko3dContextShutdown();
        return;
    }

    g_ready = true;
}

void deko3dContextShutdown() {
    if (!g_ready && !g_device) {
        return;
    }

    if (g_queue) {
        dkQueueWaitIdle(g_queue);
        dkQueueDestroy(g_queue);
        g_queue = nullptr;
    }
    if (g_cmdbuf) {
        dkCmdBufClear(g_cmdbuf);
        dkCmdBufDestroy(g_cmdbuf);
        g_cmdbuf = nullptr;
    }
    destroyCmdBufExtraMemBlocks();
    deko3dGpuMemFreeAll();
    if (g_cmdbufMemBlock) {
        destroyMemBlock(g_cmdbufMemBlock);
        g_cmdbufMemBlock = nullptr;
    }
    if (g_codeMemBlock) {
        destroyMemBlock(g_codeMemBlock);
        g_codeMemBlock = nullptr;
    }
    for (u32 i = 0; i < kUniformStreamCount; i++) {
        if (g_uniformMemBlocks[i]) {
            destroyMemBlock(g_uniformMemBlocks[i]);
            g_uniformMemBlocks[i] = nullptr;
        }
    }
    if (g_vertexMemBlock) {
        destroyMemBlock(g_vertexMemBlock);
        g_vertexMemBlock = nullptr;
    }
    if (g_indexMemBlock) {
        destroyMemBlock(g_indexMemBlock);
        g_indexMemBlock = nullptr;
    }
    if (g_descriptorMemBlock) {
        destroyMemBlock(g_descriptorMemBlock);
        g_descriptorMemBlock = nullptr;
    }
    if (g_device) {
        dkDeviceDestroy(g_device);
        g_device = nullptr;
    }

    g_codeMemOffset = 0;
    g_ready = false;
}

bool deko3dContextIsReady() {
    return g_ready;
}

DkDevice deko3dGetDevice() {
    return g_device;
}

DkQueue deko3dGetQueue() {
    return g_queue;
}

DkCmdBuf deko3dGetCmdBuf() {
    return g_cmdbuf;
}

void deko3dResetCmdBuf() {
    if (!g_cmdbuf || !g_cmdbufMemBlock) {
        return;
    }
    dkCmdBufClear(g_cmdbuf);
    dkCmdBufAddMemory(g_cmdbuf, g_cmdbufMemBlock, 0, kCmdMemSize);

    for (u32 i = 0; i < g_cmdbufExtraMemCount; i++) {
        DkMemBlock mem = g_cmdbufExtraMemBlocks[i];
        if (mem) {
            dkCmdBufAddMemory(g_cmdbuf, mem, 0, dkMemBlockGetSize(mem));
        }
    }

    static u32 s_lastReportedExtraCount = ~0u;
    if (g_cmdbufExtraMemCount != s_lastReportedExtraCount) {
        s_lastReportedExtraCount = g_cmdbufExtraMemCount;
        fprintf(stderr, "[deko3d-diag] command-buffer reset: base=%u reusedExtraBlocks=%u\n",
                kCmdMemSize, g_cmdbufExtraMemCount);
        fflush(stderr);
    }
}

DkMemBlock deko3dGetCodeMemBlock() {
    return g_codeMemBlock;
}

uint32_t* deko3dGetCodeMemOffsetPtr() {
    return &g_codeMemOffset;
}

DkMemBlock deko3dGetUniformMemBlock(rainfall::deko::UniformStream stream) {
    if (stream >= rainfall::deko::UniformStream::Count) {
        return nullptr;
    }
    return uniformMemBlock(stream);
}

DkMemBlock deko3dGetVertexMemBlock() {
    return g_vertexMemBlock;
}

DkMemBlock deko3dGetIndexMemBlock() {
    return g_indexMemBlock;
}

DkMemBlock deko3dGetDescriptorMemBlock() {
    return g_descriptorMemBlock;
}

DkGpuAddr deko3dGetImageDescriptorSetAddr() {
    if (!g_descriptorMemBlock) {
        return DK_GPU_ADDR_INVALID;
    }
    return dkMemBlockGetGpuAddr(g_descriptorMemBlock);
}

DkGpuAddr deko3dGetSamplerDescriptorSetAddr() {
    if (!g_descriptorMemBlock) {
        return DK_GPU_ADDR_INVALID;
    }
    return dkMemBlockGetGpuAddr(g_descriptorMemBlock) +
           static_cast<DkGpuAddr>(kMaxImageDescriptors * sizeof(DkImageDescriptor));
}

uint32_t deko3dGetImageDescriptorCount() {
    return kMaxImageDescriptors;
}

uint32_t deko3dGetSamplerDescriptorCount() {
    return kMaxSamplerDescriptors;
}
