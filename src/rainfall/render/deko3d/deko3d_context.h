#pragma once

#include "dolphin/types.h"
#include <deko3d.h>

struct NWindow;

enum RFDeko3dUniformStream {
    RF_DEKO3D_UNIFORM_STREAM_DRAW = 0,
    RF_DEKO3D_UNIFORM_STREAM_STATE,
    RF_DEKO3D_UNIFORM_STREAM_BONE,
    RF_DEKO3D_UNIFORM_STREAM_FRAG,
    RF_DEKO3D_UNIFORM_STREAM_FRAG_PALETTE,
    RF_DEKO3D_UNIFORM_STREAM_COUNT,
};

#define RF_DEKO3D_MAX_IMAGE_DESCRIPTORS 4096u
#define RF_DEKO3D_MAX_SAMPLER_DESCRIPTORS 4096u

void deko3dContextInit(void);
void deko3dContextShutdown(void);
bool deko3dContextIsReady(void);

/* Round up to DK_MEMBLOCK_ALIGNMENT (0x1000); required for every dkMemBlockCreate size. */
u32 deko3dAlignMemBlockSize(u32 size);

/*
 * Create/destroy a memory block with host storage owned by us rather than by
 * deko3d. deko3d's internal allocation failure path aborts the process, so all
 * memory blocks must go through these helpers to get a recoverable nullptr on
 * out-of-memory instead.
 */
DkMemBlock deko3dCreateMemBlock(u32 size, u32 flags, const char* label);
void deko3dDestroyMemBlock(DkMemBlock block);

/*
 * GPU memory suballocator.
 *
 * Every dkMemBlockCreate costs one host allocation, one kernel nvmap object and
 * one to three GPU address space mappings (three when DkMemBlockFlags_Image is
 * set). Handing one memory block to each texture exhausts those kernel
 * resources long before it exhausts RAM, so all fine-grained GPU allocations
 * are suballocated out of large slabs instead.
 */
namespace rainfall::deko {
struct GpuMem {
    DkMemBlock block;
    u32        offset;
    u32        size;
    s32        slab; /* >= 0: slab-suballocated. < 0: dedicated block. */
};
} // namespace rainfall::deko

#define RF_DEKO3D_GPU_MEM_EMPTY {nullptr, 0u, 0u, -1}

bool deko3dGpuMemAlloc(rainfall::deko::GpuMem* out, u32 size, u32 alignment, u32 flags);
void deko3dGpuMemFree(rainfall::deko::GpuMem* mem);
void deko3dGpuMemFreeAll(void);
void deko3dGpuMemLogStats(const char* tag);

static inline bool deko3dGpuMemValid(const rainfall::deko::GpuMem* mem) {
    return mem && mem->block != nullptr;
}

static inline void* deko3dGpuMemCpuAddr(const rainfall::deko::GpuMem* mem) {
    if (!mem || !mem->block) {
        return nullptr;
    }
    void* base = dkMemBlockGetCpuAddr(mem->block);
    return base ? static_cast<u8*>(base) + mem->offset : nullptr;
}

static inline DkGpuAddr deko3dGpuMemGpuAddr(const rainfall::deko::GpuMem* mem) {
    if (!mem || !mem->block) {
        return DK_GPU_ADDR_INVALID;
    }
    return dkMemBlockGetGpuAddr(mem->block) + mem->offset;
}

static inline void deko3dGpuMemFlush(const rainfall::deko::GpuMem* mem, u32 relOffset, u32 size) {
    if (!mem || !mem->block || !size) {
        return;
    }
    dkMemBlockFlushCpuCache(mem->block, mem->offset + relOffset, size);
}

DkDevice deko3dGetDevice(void);
DkQueue deko3dGetQueue(void);
DkCmdBuf deko3dGetCmdBuf(void);

/* Call once submitted command lists have finished (after fence wait / idle). */
void deko3dResetCmdBuf(void);

DkMemBlock deko3dGetCodeMemBlock(void);
uint32_t* deko3dGetCodeMemOffsetPtr(void);

DkMemBlock deko3dGetUniformMemBlock(RFDeko3dUniformStream stream);
DkMemBlock deko3dGetVertexMemBlock(void);
DkMemBlock deko3dGetIndexMemBlock(void);
DkMemBlock deko3dGetDescriptorMemBlock(void);

DkGpuAddr deko3dGetImageDescriptorSetAddr(void);
DkGpuAddr deko3dGetSamplerDescriptorSetAddr(void);
uint32_t deko3dGetImageDescriptorCount(void);
uint32_t deko3dGetSamplerDescriptorCount(void);
