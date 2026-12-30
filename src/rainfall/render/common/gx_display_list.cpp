
#define TP_NO_MATH_OVERRIDE
#include "rainfall/render/gx_internal/internal.h"
#include "rainfall/render/gx_internal/device.hpp"
#include "dolphin/gx/GXStruct.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/rf_host_alloc.h"
#include "rainfall/heap_diag.h"
#include "rainfall/phase.h"
#include "cpu_track.h"
#include "wide_prim.h"
#include "rainfall/render/common/vtx_decode.h"

#include <mutex>
#include <vector>

namespace rainfall::dl {
using namespace rainfall::gx::state;
using namespace rainfall::frame;
} // namespace rainfall::dl

namespace vtx = rainfall::render::vtx;

namespace rainfall::dl {
static rainfall::gx::DisplayListTextureResolver s_dlTextureResolver = nullptr;
static void* s_dlTextureResolverUserData = nullptr;
static GXBool s_skipDisplayListTevColorReg1 = GX_FALSE;
} // namespace rainfall::dl


namespace rainfall::gx {
void setDisplayListTextureResolver(
    DisplayListTextureResolver resolver, void* userData) {
    rainfall::dl::s_dlTextureResolver = resolver;
    rainfall::dl::s_dlTextureResolverUserData = userData;
}

void setSkipDisplayListTevColorReg1(GXBool skip) {
    rainfall::dl::s_skipDisplayListTevColorReg1 = skip ? GX_TRUE : GX_FALSE;
}
} // namespace rainfall::gx


namespace rainfall::dl {
static std::vector<const void*> s_dlTextureTable;
static const u32 kDlTextureTag = 0x800000u;
} // namespace rainfall::dl


namespace rainfall::gx {
u32 registerDisplayListTexture(const void* data) {
    for (size_t i = 0; i < rainfall::dl::s_dlTextureTable.size(); i++) {
        if (rainfall::dl::s_dlTextureTable[i] == data) return rainfall::dl::kDlTextureTag | (u32)i;
    }
    rainfall::dl::s_dlTextureTable.push_back(data);
    return rainfall::dl::kDlTextureTag | (u32)(rainfall::dl::s_dlTextureTable.size() - 1);
}

static void resolveDisplayListTexture(State* state, u32 texIdx,
                                        u32 encodedAddress) {
    if (!state || texIdx >= GX_MAX_TEXMAP) return;

    const u32 raw = encodedAddress >> 5;
    if (raw & rainfall::dl::kDlTextureTag) {
        const u32 idx = raw & ~rainfall::dl::kDlTextureTag;
        if (idx < rainfall::dl::s_dlTextureTable.size()) {
            state->textures[texIdx].data = rainfall::dl::s_dlTextureTable[idx];
            state->textures[texIdx].gpuTexture = nullptr;
            state->textures[texIdx].useIndexedSampling = 0;
            state->textures[texIdx].efbLumaMode = 0;
            state->textures[texIdx].valid =
                state->textures[texIdx].width > 0 && state->textures[texIdx].height > 0
                    ? GX_TRUE
                    : GX_FALSE;
        }
        return;
    }

    if (!rainfall::dl::s_dlTextureResolver) return;

    DisplayListTextureBinding binding = {};
    const bool resolved = rainfall::dl::s_dlTextureResolver &&
        rainfall::dl::s_dlTextureResolver(encodedAddress, rainfall::dl::s_dlTextureResolverUserData,
                            &binding) != 0 &&
        binding.data;
    if (!resolved) {
        state->textures[texIdx].data = nullptr;
        state->textures[texIdx].gpuTexture = nullptr;
        state->textures[texIdx].valid = GX_FALSE;
        return;
    }

    state->textures[texIdx].data = binding.data;
    state->textures[texIdx].tlutName = binding.tlutName;
    state->textures[texIdx].gpuTexture = nullptr;
    state->textures[texIdx].useIndexedSampling = 0;
    state->textures[texIdx].efbLumaMode = 0;
    state->textures[texIdx].valid =
        state->textures[texIdx].width > 0 && state->textures[texIdx].height > 0
            ? GX_TRUE
            : GX_FALSE;
}

static void* resolveDisplayListPointer(u32 bpData) {
    if (bpData & rainfall::dl::kDlTextureTag) {
        const u32 idx = bpData & ~rainfall::dl::kDlTextureTag;
        if (idx < rainfall::dl::s_dlTextureTable.size()) {
            return const_cast<void*>(rainfall::dl::s_dlTextureTable[idx]);
        }
        return nullptr;
    }
    if (rainfall::dl::s_dlTextureResolver) {
        DisplayListTextureBinding binding = {};
        if (rainfall::dl::s_dlTextureResolver(bpData << 5, rainfall::dl::s_dlTextureResolverUserData,
                                              &binding) != 0) {
            return const_cast<void*>(binding.data);
        }
    }
    return nullptr;
}

static bool decodeCopyTexIsCtf(u8 peTexFmt, u8 intensity, bool isDepth) {
    if (isDepth) {
        return peTexFmt == 0x0 || peTexFmt == 0x9 || peTexFmt == 0xA || peTexFmt == 0xC;
    }
    if (peTexFmt >= 7) {
        return true;
    }
    if ((peTexFmt == 0 || peTexFmt == 2 || peTexFmt == 3) && (intensity & 1u) == 0) {
        return true;
    }
    return peTexFmt == 6 && (intensity & 1u) != 0;
}
} // namespace rainfall::gx


namespace rainfall::dl {
static rainfall::gx::State* s_dlReplayStateOverride = nullptr;
static GXBool s_dlReplayNativeEndianOverrideValid = GX_FALSE;
static GXBool s_dlReplayNativeEndianOverride = GX_FALSE;
} // namespace rainfall::dl


namespace rainfall::dl {
struct CachedDraw {
    s8      uniformMtx          = -1;
    u32     drawCommandIndex    = 0;
    u32     vertCount           = 0;
    u8      sdlPrim             = 0;
    u8      preTransformed      = 0;
    u32     vertexDataOffset    = 0;
    u32     vertexDataSize      = 0;
    u32     indexDataOffset     = 0;
    u32     indexCount          = 0;
};
} // namespace rainfall::dl

namespace rainfall::dl {
struct CmdInfo {
    u32 skipBytes     = 0;
    u32 outVertCount  = 0;
    u8  sdlPrim       = 0;
    u8  preTransformed = 0;
    u8  valid         = 0;
};
} // namespace rainfall::dl

namespace rainfall::dl {
struct CachedList {
    std::vector<rainfall::dl::CachedDraw, rainfall::HostAllocator<rainfall::dl::CachedDraw> > draws = {};
    std::vector<rainfall::dl::CmdInfo, rainfall::HostAllocator<rainfall::dl::CmdInfo> >       cmds = {};
    std::vector<u32, rainfall::HostAllocator<u32> >                       indexData = {};
    u8*                         vertexData              = nullptr;
    u32                         vertexDataSize          = 0;
    u64                         persistentVertexHandle  = 0;
    u32                         persistentVertexOffset  = 0;
    u32                         uploadGeneration        = 0;
    u64                         keyDecodeStateHash      = 0;
    u64                         arrayStamp              = 0;
    bool                        interDrawState          = false;
};
} // namespace rainfall::dl

namespace rainfall::dl {
struct CacheKey {
    const void* list            = nullptr;
    u32         nbytes          = 0;
    u64         decodeStateHash = 0;
};
} // namespace rainfall::dl

namespace rainfall::dl {
static inline u64 hashValue(u64 seed, u64 value) {
    u64 h = (seed ^ value) * 0x9E3779B97F4A7C15ull;
    return h ^ (h >> 32);
}

static inline u64 packAttrFmts(const rainfall::gx::State* state, int attr, int first) {
    u64 packed = 0;
    for (int i = 0; i < 4; i++) {
        const rainfall::VtxAttrFmt& fmt = state->vtxFmts[first + i].attrs[attr];
        const u64 bits = ((u64)fmt.cnt & 0xF) | (((u64)fmt.type & 0xF) << 4) | (((u64)fmt.frac & 0xFF) << 8);
        packed |= bits << (i * 16);
    }
    return packed;
}

static u64 hashDefaultVertexColor(u64 h, const rainfall::gx::State* state) {
    if (state->vtxDesc[GX_VA_CLR0] != GX_NONE) {
        return h;
    }
    const GXColorSrc matSrc = state->channelConfig[0].matSrc;
    h = hashValue(h, (u64)matSrc);
    if (matSrc == GX_SRC_REG) {
        const GXColor& color = state->chanMatColor[0];
        h = hashValue(h, (u64)color.r | ((u64)color.g << 8) | ((u64)color.b << 16) | ((u64)color.a << 24));
    }
    return h;
}

static inline u64 computeVertexDecodeHash(const rainfall::gx::State* state) {
    static_assert(GX_VA_TEX7 < 32 && GX_MAX_VTXFMT == 8);
    u64 descs = 0;
    for (int attr = GX_VA_PNMTXIDX; attr <= GX_VA_TEX7; attr++)
        descs |= ((u64)state->vtxDesc[attr] & 3) << (attr * 2);
    u64 h = hashValue(0, descs);
    for (int attr = GX_VA_POS; attr <= GX_VA_TEX7; attr++) {
        const GXAttrType desc = state->vtxDesc[attr];
        if (desc == GX_NONE)
            continue;
        h = hashValue(h, packAttrFmts(state, attr, 0));
        h = hashValue(h, packAttrFmts(state, attr, 4));
        if (desc == GX_INDEX8 || desc == GX_INDEX16) {
            const rainfall::VtxArray& array = state->vtxArrays[attr];
            h = hashValue(h, (u64)reinterpret_cast<uintptr_t>(array.data));
            h = hashValue(h, (u64)array.stride | ((u64)array.nativeEndian << 8));
        }
    }
    return hashDefaultVertexColor(h, state);
}

static u64 hashVertexDecodeState(const rainfall::gx::State* state) {
    return computeVertexDecodeHash(state);
}
} // namespace rainfall::dl


namespace rainfall::dl {
struct CacheKeyHash {
    size_t operator()(const rainfall::dl::CacheKey& key) const noexcept {
        u64 h = reinterpret_cast<uintptr_t>(key.list);
        h ^= static_cast<u64>(key.nbytes) << 32 ^ (static_cast<u64>(key.nbytes) * 0x9E3779B185EBCA87ull);
        h ^= key.decodeStateHash;
        h ^= h >> 33;
        h *= 0xFF51AFD7ED558CCDull;
        h ^= h >> 33;
        return h;
    }
};
} // namespace rainfall::dl

namespace rainfall::dl {
struct CacheKeyEq {
    bool operator()(const rainfall::dl::CacheKey& a, const rainfall::dl::CacheKey& b) const noexcept {
        return a.list == b.list && a.nbytes == b.nbytes && a.decodeStateHash == b.decodeStateHash;
    }
};
} // namespace rainfall::dl

namespace rainfall::dl {
struct Cache {
    std::unordered_map<rainfall::dl::CacheKey, rainfall::dl::CachedList, rainfall::dl::CacheKeyHash, rainfall::dl::CacheKeyEq,
                       rainfall::HostAllocator<std::pair<const rainfall::dl::CacheKey, rainfall::dl::CachedList> > >
        entries;

    Cache() {
        entries.reserve(4096);
    }

    void clear() {
        for (auto& [key, entry] : entries) {
            free(entry.vertexData);
            entry.vertexData = nullptr;
        }
        entries.clear();
    }

    u32 invalidateRange(uintptr_t start, uintptr_t end) {
        u32 removed = 0;
        for (auto it = entries.begin(); it != entries.end();) {
            uintptr_t p = (uintptr_t)it->first.list;
            if (p >= start && p < end) {
                free(it->second.vertexData);
                it = entries.erase(it);
                removed++;
            } else {
                ++it;
            }
        }
        return removed;
    }
};
} // namespace rainfall::dl

namespace rainfall::dl {
struct CaptureState {
    bool            capturing           = false;
    rainfall::dl::CachedList* target              = nullptr;
    u32             vertexBaseOffset    = 0;
};
} // namespace rainfall::dl

namespace rainfall::dl {
static rainfall::dl::Cache s_dlCache;
static rainfall::dl::CaptureState s_dlCapture = {};
static bool s_dlCaptureSawDraw = false;
static bool s_dlCaptureInvalid = false;

static std::unordered_map<rainfall::dl::CacheKey, u32, rainfall::dl::CacheKeyHash, rainfall::dl::CacheKeyEq,
                          rainfall::HostAllocator<std::pair<const rainfall::dl::CacheKey, u32> > >
    s_dlCaptureFailures;

static inline bool captureBlockedThisFrame(const rainfall::dl::CacheKey& key) {
    if (s_dlCaptureFailures.empty()) return false;
    auto it = s_dlCaptureFailures.find(key);
    return it != s_dlCaptureFailures.end() && it->second == rainfall::gx::getDevice().FrameEpoch();
}

static inline void noteCaptureFailed(const rainfall::dl::CacheKey& key) {
    s_dlCaptureFailures[key] = rainfall::gx::getDevice().FrameEpoch();
}

static inline void noteCaptureSettled(const rainfall::dl::CacheKey& key) {
    if (s_dlCaptureFailures.empty()) return;
    s_dlCaptureFailures.erase(key);
}
} // namespace rainfall::dl


#include <atomic>

namespace rainfall::dl {
static constexpr u32 kDLCpuWritePageShift = 12;
static constexpr u32 kDLCpuWriteMaxBytes = 0x40000;
static constexpr size_t kDLCpuWriteTableSize = 2048;
static constexpr size_t kDLCpuWriteTableMask = kDLCpuWriteTableSize - 1;

struct DLCpuWriteSlot {
    std::atomic<uintptr_t> page{0};
    std::atomic<u32>       epoch{0};
    std::atomic<u32>       stamp{0};
};

static DLCpuWriteSlot s_dlCpuWriteSlots[kDLCpuWriteTableSize];
static std::atomic<u32> s_dlCpuWriteCounter{0};
} // namespace rainfall::dl


namespace rainfall::dl {
void cacheNoteCpuWrite(const void* addr, u32 nBytes) {
    if (!addr || nBytes == 0 || nBytes > kDLCpuWriteMaxBytes) return;
    const u32 epoch = rainfall::gx::getDevice().FrameEpoch();
    const uintptr_t first = (uintptr_t)addr >> kDLCpuWritePageShift;
    const uintptr_t last = ((uintptr_t)addr + nBytes - 1) >> kDLCpuWritePageShift;

    for (uintptr_t page = first; page <= last; page++) {
        const size_t slotIdx = (page ^ (page >> 11)) & kDLCpuWriteTableMask;
        DLCpuWriteSlot& slot = s_dlCpuWriteSlots[slotIdx];
        slot.page.store(page, std::memory_order_relaxed);
        slot.stamp.store(s_dlCpuWriteCounter.fetch_add(1, std::memory_order_relaxed) + 1, std::memory_order_relaxed);
        slot.epoch.store(epoch, std::memory_order_release);
    }
}
} // namespace rainfall::dl


namespace rainfall::dl {
static inline bool hasDynamicVertexArrays(const rainfall::gx::State* state) {
    if (!state) return false;
    const u32 epoch = rainfall::gx::getDevice().FrameEpoch();

    for (int attr = GX_VA_POS; attr <= GX_VA_TEX7; ++attr) {
        const u8 desc = state->vtxDesc[attr];
        const rainfall::VtxArray& arr = state->vtxArrays[attr];
        if ((desc == GX_INDEX8 || desc == GX_INDEX16) && !arr.immutable && arr.data != nullptr) {
            const uintptr_t page = (uintptr_t)arr.data >> kDLCpuWritePageShift;
            const size_t slotIdx = (page ^ (page >> 11)) & kDLCpuWriteTableMask;
            const DLCpuWriteSlot& slot = s_dlCpuWriteSlots[slotIdx];
            if (slot.page.load(std::memory_order_relaxed) == page &&
                epoch - slot.epoch.load(std::memory_order_acquire) <= 1) {
                return true;
            }
        }
    }
    return false;
}

static u64 arrayWriteStamp(const rainfall::gx::State* state) {
    u64 h = 0;
    if (!state) return h;
    for (int attr = GX_VA_POS; attr <= GX_VA_TEX7; ++attr) {
        const u8 desc = state->vtxDesc[attr];
        const rainfall::VtxArray& arr = state->vtxArrays[attr];
        if ((desc == GX_INDEX8 || desc == GX_INDEX16) && !arr.immutable && arr.data != nullptr) {
            const uintptr_t page = (uintptr_t)arr.data >> kDLCpuWritePageShift;
            const size_t slotIdx = (page ^ (page >> 11)) & kDLCpuWriteTableMask;
            const DLCpuWriteSlot& slot = s_dlCpuWriteSlots[slotIdx];
            const u64 v = slot.page.load(std::memory_order_relaxed) == page ? slot.stamp.load(std::memory_order_relaxed) : 0;
            h = h * 0x9E3779B185EBCA87ull + v + 1;
        }
    }
    return h;
}

u32 g_rfDLCacheGeneration = 1;

const u8* g_rfDLReplayCpuBase = nullptr;
u64 g_rfDLReplayCpuHandle = 0;
u32 g_rfDLReplayCpuBaseOffset = 0;
} // namespace rainfall::dl


namespace rainfall::dl {
void cacheClear() {
    s_dlCaptureFailures.clear();
    s_dlCache.clear();
    if (g_rfBackend) g_rfBackend->resetPersistentVertices();
    g_rfDLCacheGeneration++;
}

void cacheInvalidateRange(const void* start, const void* end) {
    if (!start || end <= start) return;
    if (s_dlCache.invalidateRange((uintptr_t)start, (uintptr_t)end) != 0) {
        g_rfDLCacheGeneration++;
    }
    for (auto it = s_dlCaptureFailures.begin(); it != s_dlCaptureFailures.end();) {
        uintptr_t p = (uintptr_t)it->first.list;
        it = (p >= (uintptr_t)start && p < (uintptr_t)end) ? s_dlCaptureFailures.erase(it)
                                                           : std::next(it);
    }
}
} // namespace rainfall::dl


namespace rainfall::dl {
static bool ensurePersistentVertices(rainfall::dl::CachedList& entry) {
    if (!entry.vertexData || entry.vertexDataSize == 0) return false;
    if (!g_rfBackend) return false;

    const u32 generation = rainfall::renderer::getResourceGeneration();
    if (generation == 0) return false;
    if (entry.uploadGeneration == generation && entry.persistentVertexHandle != 0) {
        return true;
    }

    u64 handle = 0;
    u32 offset = 0;
    if (!g_rfBackend->allocPersistentVertices(entry.vertexData,
                                              entry.vertexDataSize, &handle, &offset) ||
        handle == 0) {
        entry.persistentVertexHandle = 0;
        entry.persistentVertexOffset = 0;
        entry.uploadGeneration = 0;
        return false;
    }

    entry.persistentVertexHandle = handle;
    entry.persistentVertexOffset = offset;
    entry.uploadGeneration = generation;
    return true;
}

static inline rainfall::gx::State* getState() {
    return s_dlReplayStateOverride ? s_dlReplayStateOverride : rainfall::gx::getDevice().SubmitState();
}

static inline bool getNativeEndian(bool arrayNativeEndian) {
    return s_dlReplayNativeEndianOverrideValid ? s_dlReplayNativeEndianOverride : arrayNativeEndian;
}

static inline u16 readU16(const u8* data) {
    return (data[0] << 8) | data[1];
}

static inline u32 readU32(const u8* data) {
    return (data[0] << 24) | (data[1] << 16) | (data[2] << 8) | data[3];
}

static inline f32 readF32(const u8* data) {
    u32 val = readU32(data);
    f32 result;
    memcpy(&result, &val, sizeof(f32));
    return result;
}
} // namespace rainfall::dl


namespace rainfall::uniforms {
static inline u32 clampPnMtxIndex(u32 idx) {
    return (idx < gx::kPnmtx) ? idx : (gx::kPnmtx - 1);
}
} // namespace rainfall::uniforms


namespace rainfall::dl {
static void applyXFWord(rainfall::gx::State* state, u32 addr, u32 val, u32* xfDirty) {
    if (addr >= 0x0078 && addr < 0x00F0) {
        u32 mtxWord = addr - 0x0078;
        u32 mtxSlot = mtxWord / 12;
        u32 mtxElement = mtxWord % 12;
        if (mtxSlot < rainfall::gx::kTexmtx) {
            u32 row = mtxElement / 4;
            u32 col = mtxElement % 4;
            f32 fval;
            memcpy(&fval, &val, sizeof(f32));
            state->texMtx[mtxSlot][row][col] = fval;
            state->texMtxValid[mtxSlot] = GX_TRUE;
            *xfDirty |= rainfall::gx::dirty::Matrix;
        }
    }

    if (addr >= 0x0500 && addr < 0x0500 + rainfall::gx::kPttexmtx * 12) {
        u32 ptWord = addr - 0x0500;
        u32 ptSlot = ptWord / 12;
        u32 ptElement = ptWord % 12;
        if (ptSlot < rainfall::gx::kPttexmtx) {
            u32 row = ptElement / 4;
            u32 col = ptElement % 4;
            f32 fval;
            memcpy(&fval, &val, sizeof(f32));
            state->ptTexMtx[ptSlot][row][col] = fval;
            state->ptTexMtxValid[ptSlot] = GX_TRUE;
            *xfDirty |= rainfall::gx::dirty::Matrix;
        }
    }

    if (addr < (u32)(rainfall::gx::kPnmtx * 12)) {
        u32 mtxSlot = addr / 12;
        u32 mtxElement = addr % 12;
        if (mtxSlot < rainfall::gx::kPnmtx) {
            u32 row = mtxElement / 4;
            u32 col = mtxElement % 4;
            f32 fval;
            memcpy(&fval, &val, sizeof(f32));
            state->pnMtx[mtxSlot].pos[row][col] = fval;
            *xfDirty |= rainfall::gx::dirty::Posmtx;
        }
    }

    if (addr >= 0x0400 && addr < (u32)(0x0400 + rainfall::gx::kPnmtx * 9)) {
        u32 nrmWord = addr - 0x0400;
        u32 nrmSlot = nrmWord / 9;
        u32 nrmElement = nrmWord % 9;
        if (nrmSlot < rainfall::gx::kPnmtx) {
            u32 row = nrmElement / 3;
            u32 col = nrmElement % 3;
            f32 fval;
            memcpy(&fval, &val, sizeof(f32));
            state->pnMtx[nrmSlot].nrm[row][col] = fval;
            *xfDirty |= rainfall::gx::dirty::Posmtx;
        }
    }
}

static void applyIndexedXFLoad(rainfall::gx::State* state, GXAttr arrayAttr, u32 reg) {
    if (arrayAttr >= GX_VA_MAX_ATTR)
        return;
    const u8* base = (const u8*)state->vtxArrays[arrayAttr].data;
    u8 stride = state->vtxArrays[arrayAttr].stride;
    if (!base || stride == 0)
        return;

    u32 dstAddr = reg & 0x0FFFu;
    u32 count = ((reg >> 12) & 0x0Fu) + 1u;
    u16 index = (u16)(reg >> 16);
    const u32 arrayBytes = state->vtxArrays[arrayAttr].size;
    const u32 readEnd = (u32)index * (u32)stride + count * 4u;
    if (arrayBytes != 0 && readEnd > arrayBytes)
        return;
    const u8* src = base + (u32)index * (u32)stride;

    bool isNativeEndian = getNativeEndian(state->vtxArrays[arrayAttr].nativeEndian != 0);

    u32 xfDirty = 0;
    for (u32 i = 0; i < count; i++) {
        f32 fval = rainfall::endian::readF32(src + i * 4u, isNativeEndian);
        u32 raw;
        memcpy(&raw, &fval, sizeof(raw));
        applyXFWord(state, dstAddr + i, raw, &xfDirty);
    }
    if (xfDirty)
        setDirty(state, xfDirty);
}

static inline f32 readPosFloat(const u8* array, u32 index, u32 stride, int component, bool isNativeEndian) {
    if (!array || stride == 0)
        return 0.0f;
    const u8* p = array + index * stride + component * 4;
    return rainfall::endian::readF32(p, isNativeEndian);
}

static inline f32 readPosS16(const u8* array, u32 index, u32 stride, int component, u8 frac, bool isNativeEndian) {
    const u8* p = array + index * stride + component * 2;
    return vtx::compToFloat(rainfall::endian::readS16(p, isNativeEndian), frac);
}

static inline f32 readPosS8(const u8* array, u32 index, u32 stride, int component, u8 frac) {
    const u8* p = array + index * stride + component;
    return vtx::compToFloat((s8)p[0], frac);
}

static inline f32 readPosU8(const u8* array, u32 index, u32 stride, int component, u8 frac) {
    const u8* p = array + index * stride + component;
    return vtx::compToFloat(p[0], frac);
}

static inline void readColor(const u8* array, u32 index, u32 stride, GXCompType type, bool isNativeEndian, u8* outR, u8* outG, u8* outB, u8* outA) {
    const u8* p = array + index * stride;
    switch (type) {
    case GX_RGB565: {
        u16 val = isNativeEndian ? rainfall::endian::readNativeU16(p) : (u16)((p[0] << 8) | p[1]);
        *outR = vtx::expand5to8((val >> 11) & 0x1F);
        *outG = vtx::expand6to8((val >> 5) & 0x3F);
        *outB = vtx::expand5to8(val & 0x1F);
        *outA = 255;
        break;
    }
    case GX_RGB8: {
        *outR = p[0];
        *outG = p[1];
        *outB = p[2];
        *outA = 255;
        break;
    }
    case GX_RGBX8: {
        *outR = p[0];
        *outG = p[1];
        *outB = p[2];
        *outA = 255;
        break;
    }
    case GX_RGBA4: {
        u16 val = isNativeEndian ? rainfall::endian::readNativeU16(p) : (u16)((p[0] << 8) | p[1]);
        *outR = vtx::expand4to8((val >> 12) & 0xF);
        *outG = vtx::expand4to8((val >> 8) & 0xF);
        *outB = vtx::expand4to8((val >> 4) & 0xF);
        *outA = vtx::expand4to8(val & 0xF);
        break;
    }
    case GX_RGBA6: {
        u32 val = (p[0] << 16) | (p[1] << 8) | p[2];
        *outR = vtx::expand6to8((val >> 18) & 0x3F);
        *outG = vtx::expand6to8((val >> 12) & 0x3F);
        *outB = vtx::expand6to8((val >> 6) & 0x3F);
        *outA = vtx::expand6to8(val & 0x3F);
        break;
    }
    case GX_RGBA8:
    default: {
        *outR = p[0];
        *outG = p[1];
        *outB = p[2];
        *outA = p[3];
        break;
    }
    }
}

static inline void readNormalFromPtr(const u8* p, GXCompType type, u8 frac, bool isNativeEndian, f32* outX, f32* outY, f32* outZ) {
    switch (type) {
    case GX_S8: {
        *outX = (f32)(s8)p[0] / 64.0f;
        *outY = (f32)(s8)p[1] / 64.0f;
        *outZ = (f32)(s8)p[2] / 64.0f;
        break;
    }
    case GX_S16: {
        s16 x = rainfall::endian::readS16(p, isNativeEndian);
        s16 y = rainfall::endian::readS16(p + 2, isNativeEndian);
        s16 z = rainfall::endian::readS16(p + 4, isNativeEndian);
        f32 scale = (frac > 0) ? (f32)(1 << frac) : 16384.0f;
        *outX = (f32)x / scale;
        *outY = (f32)y / scale;
        *outZ = (f32)z / scale;
        break;
    }
    case GX_F32:
    default: {
        *outX = rainfall::endian::readF32(p, isNativeEndian);
        *outY = rainfall::endian::readF32(p + 4, isNativeEndian);
        *outZ = rainfall::endian::readF32(p + 8, isNativeEndian);
        break;
    }
    }
}

static inline void readNormal(const u8* array, u32 index, u32 stride, GXCompType type, u8 frac, bool isNativeEndian, f32* outX, f32* outY, f32* outZ) {
    const u8* p = array + index * stride;
    readNormalFromPtr(p, type, frac, isNativeEndian, outX, outY, outZ);
}

static u32 normalComponentBytes(GXCompType type) {
    switch (type) {
    case GX_S8:
        return 3;
    case GX_S16:
        return 6;
    case GX_F32:
    default:
        return 12;
    }
}

static void readNormalDirectBE(const u8* p, GXCompType type, u8 frac, f32* outX, f32* outY,
                                  f32* outZ) {
    switch (type) {
    case GX_S8: {
        *outX = (f32)(s8)p[0] / 64.0f;
        *outY = (f32)(s8)p[1] / 64.0f;
        *outZ = (f32)(s8)p[2] / 64.0f;
        break;
    }
    case GX_S16: {
        s16 x = (s16)((p[0] << 8) | p[1]);
        s16 y = (s16)((p[2] << 8) | p[3]);
        s16 z = (s16)((p[4] << 8) | p[5]);
        f32 scale = (frac > 0) ? (f32)(1 << frac) : 16384.0f;
        *outX = (f32)x / scale;
        *outY = (f32)y / scale;
        *outZ = (f32)z / scale;
        break;
    }
    case GX_F32:
    default: {
        *outX = readF32(p);
        *outY = readF32(p + 4);
        *outZ = readF32(p + 8);
        break;
    }
    }
}

static inline void readTexCoord(const u8* array, u32 index, u32 stride, GXCompType type, u8 frac, GXCompCnt cnt, bool isNativeEndian, f32* outU, f32* outV) {
    const u8* p = array + index * stride;
    f32 scale = (frac > 0) ? (f32)(1 << frac) : 1.0f;
    switch (type) {
    case GX_U8: {
        *outU = (f32)p[0] / scale;
        *outV = (cnt == GX_TEX_ST) ? ((f32)p[1] / scale) : 0.0f;
        break;
    }
    case GX_S8: {
        *outU = (f32)(s8)p[0] / scale;
        *outV = (cnt == GX_TEX_ST) ? ((f32)(s8)p[1] / scale) : 0.0f;
        break;
    }
    case GX_U16: {
        u16 u = isNativeEndian ? rainfall::endian::readNativeU16(p) : (u16)((p[0] << 8) | p[1]);
        *outU = (f32)u / scale;
        if (cnt == GX_TEX_ST) {
            u16 v = isNativeEndian ? rainfall::endian::readNativeU16(p + 2) : (u16)((p[2] << 8) | p[3]);
            *outV = (f32)v / scale;
        } else
            *outV = 0.0f;
        break;
    }
    case GX_S16: {
        s16 u = rainfall::endian::readS16(p, isNativeEndian);
        *outU = (f32)u / scale;
        if (cnt == GX_TEX_ST) {
            s16 v = rainfall::endian::readS16(p + 2, isNativeEndian);
            *outV = (f32)v / scale;
        } else
            *outV = 0.0f;
        break;
    }
    case GX_F32:
    default: {
        *outU = rainfall::endian::readF32(p, isNativeEndian);
        if (cnt == GX_TEX_ST)
            *outV = rainfall::endian::readF32(p + 4, isNativeEndian);
        else
            *outV = 0.0f;
        break;
    }
    }
}

static u32 calcVertexSize(const rainfall::gx::State* state, GXVtxFmt vtxfmt) {
    u32 size = 0;

    if (state->vtxDesc[GX_VA_PNMTXIDX] == GX_DIRECT)
        size += 1;
    for (int i = 0; i < 8; i++) {
        if (state->vtxDesc[GX_VA_TEX0MTXIDX + i] == GX_DIRECT)
            size += 1;
    }

    switch (state->vtxDesc[GX_VA_POS]) {
    case GX_INDEX8:
        size += 1;
        break;
    case GX_INDEX16:
        size += 2;
        break;
    case GX_DIRECT: {
        GXCompType posType = state->vtxFmts[vtxfmt].attrs[GX_VA_POS].type;
        GXCompCnt posCnt = state->vtxFmts[vtxfmt].attrs[GX_VA_POS].cnt;
        int comps = (posCnt == GX_POS_XYZ) ? 3 : 2;
        if (posType == GX_S16 || posType == GX_U16)
            size += comps * 2;
        else if (posType == GX_S8 || posType == GX_U8)
            size += comps * 1;
        else
            size += comps * 4;
        break;
    }
    default:
        break;
    }

    switch (state->vtxDesc[GX_VA_NRM]) {
    case GX_INDEX8: {
        GXCompCnt nrmCnt = state->vtxFmts[vtxfmt].attrs[GX_VA_NRM].cnt;
        size += (nrmCnt == GX_NRM_NBT3) ? 3 : 1;
        break;
    }
    case GX_INDEX16: {
        GXCompCnt nrmCnt = state->vtxFmts[vtxfmt].attrs[GX_VA_NRM].cnt;
        size += (nrmCnt == GX_NRM_NBT3) ? 6 : 2;
        break;
    }
    case GX_DIRECT: {
        GXCompType nrmType = state->vtxFmts[vtxfmt].attrs[GX_VA_NRM].type;
        GXCompCnt nrmCnt = state->vtxFmts[vtxfmt].attrs[GX_VA_NRM].cnt;
        int nrmBytes = 12;
        if (nrmType == GX_S16 || nrmType == GX_U16)
            nrmBytes = 6;
        else if (nrmType == GX_S8 || nrmType == GX_U8)
            nrmBytes = 3;
        if (nrmCnt == GX_NRM_NBT || nrmCnt == GX_NRM_NBT3)
            nrmBytes *= 3;
        size += nrmBytes;
        break;
    }
    default:
        break;
    }

    for (int i = 0; i < 2; i++) {
        GXAttrType clrAttr = state->vtxDesc[GX_VA_CLR0 + i];
        GXCompType clrType = state->vtxFmts[vtxfmt].attrs[GX_VA_CLR0 + i].type;
        switch (clrAttr) {
        case GX_INDEX8:
            size += 1;
            break;
        case GX_INDEX16:
            size += 2;
            break;
        case GX_DIRECT:
            if (clrType == GX_RGBA8 || clrType == GX_RGBX8)
                size += 4;
            else if (clrType == GX_RGB8 || clrType == GX_RGBA6)
                size += 3;
            else
                size += 2;
            break;
        default:
            break;
        }
    }

    for (int i = 0; i < 8; i++) {
        GXAttrType texAttr = state->vtxDesc[GX_VA_TEX0 + i];
        GXCompType texType = state->vtxFmts[vtxfmt].attrs[GX_VA_TEX0 + i].type;
        GXCompCnt texCnt = state->vtxFmts[vtxfmt].attrs[GX_VA_TEX0 + i].cnt;
        int comps = (texCnt == GX_TEX_ST) ? 2 : 1;
        switch (texAttr) {
        case GX_INDEX8:
            size += 1;
            break;
        case GX_INDEX16:
            size += 2;
            break;
        case GX_DIRECT:
            if (texType == GX_S16 || texType == GX_U16)
                size += comps * 2;
            else if (texType == GX_S8 || texType == GX_U8)
                size += comps * 1;
            else
                size += comps * 4;
            break;
        default:
            break;
        }
    }

    size = size > 0 ? size : 1;
    return size;
}

static inline f32 wordToFloat(u32 w) {
    f32 f;
    memcpy(&f, &w, sizeof(f32));
    return f;
}

static void applyViewportWords(rainfall::gx::State* state, const u32 words[6]) {
    rainfall::gx::Device& device = rainfall::gx::getDevice();
    if (state != device.SubmitState())
        return;
    const f32 sx = wordToFloat(words[0]);
    const f32 sy = wordToFloat(words[1]);
    const f32 sz = wordToFloat(words[2]);
    const f32 ox = wordToFloat(words[3]);
    const f32 oy = wordToFloat(words[4]);
    const f32 oz = wordToFloat(words[5]);
    const f32 zScale = 16777215.0f;
    const f32 farZ = oz / zScale;
    device.GXSetViewport(ox - 342.0f - sx, oy - 342.0f + sy, sx * 2.0f, -sy * 2.0f, farZ - sz / zScale, farZ);
}

static void applyProjectionWords(rainfall::gx::State* state, const u32 words[7]) {
    rainfall::gx::Device& device = rainfall::gx::getDevice();
    if (state != device.SubmitState())
        return;
    const GXProjectionType type = words[6] ? GX_ORTHOGRAPHIC : GX_PERSPECTIVE;
    f32 mtx[4][4] = {};
    mtx[0][0] = wordToFloat(words[0]);
    mtx[1][1] = wordToFloat(words[2]);
    mtx[2][2] = wordToFloat(words[4]);
    mtx[2][3] = wordToFloat(words[5]);
    if (type == GX_ORTHOGRAPHIC) {
        mtx[0][3] = wordToFloat(words[1]);
        mtx[1][3] = wordToFloat(words[3]);
        mtx[3][3] = 1.0f;
    } else {
        mtx[0][2] = wordToFloat(words[1]);
        mtx[1][2] = wordToFloat(words[3]);
        mtx[3][2] = -1.0f;
    }
    device.GXSetProjection(mtx, type);
}

static void applyScissorReg(rainfall::gx::State* state, u8 bpReg, u32 bpData) {
    rainfall::gx::Device& device = rainfall::gx::getDevice();
    if (state != device.SubmitState())
        return;
    u32 left, top, width, height;
    device.GXGetScissor(&left, &top, &width, &height);
    const s32 x = (s32)((bpData >> 12) & 0x7FF) - 342;
    const s32 y = (s32)(bpData & 0x7FF) - 342;
    if (bpReg == 0x20) {
        const s32 right = (s32)(left + width);
        const s32 bottom = (s32)(top + height);
        left = (u32)(x < 0 ? 0 : x);
        top = (u32)(y < 0 ? 0 : y);
        width = (right > (s32)left) ? (u32)(right - (s32)left) : 0;
        height = (bottom > (s32)top) ? (u32)(bottom - (s32)top) : 0;
    } else {
        width = (x + 1 > (s32)left) ? (u32)(x + 1 - (s32)left) : 0;
        height = (y + 1 > (s32)top) ? (u32)(y + 1 - (s32)top) : 0;
    }
    device.GXSetScissor(left, top, width, height);
}

static void processCPCommand(rainfall::gx::State* state, u8 cpAddr, u32 cpVal) {
    if (cpAddr == 0x30) {
        state->texCoordGens[0].mtx = (GXTexMtx)(((cpVal >> 6) & 0x3F));
        state->texCoordGens[1].mtx = (GXTexMtx)(((cpVal >> 12) & 0x3F));
        state->texCoordGens[2].mtx = (GXTexMtx)(((cpVal >> 18) & 0x3F));
        state->texCoordGens[3].mtx = (GXTexMtx)(((cpVal >> 24) & 0x3F));
        state->currentPnMtx = rainfall::uniforms::clampPnMtxIndex((cpVal & 0x3F) / 3);
        setDirty(state, rainfall::gx::dirty::Texgen | rainfall::gx::dirty::Posmtx);
    } else if (cpAddr == 0x40) {
        state->texCoordGens[4].mtx = (GXTexMtx)((cpVal & 0x3F));
        state->texCoordGens[5].mtx = (GXTexMtx)(((cpVal >> 6) & 0x3F));
        state->texCoordGens[6].mtx = (GXTexMtx)(((cpVal >> 12) & 0x3F));
        state->texCoordGens[7].mtx = (GXTexMtx)(((cpVal >> 18) & 0x3F));
        setDirty(state, rainfall::gx::dirty::Texgen);
    } else if (cpAddr >= 0xA0 && cpAddr <= 0xAB) {
    } else if (cpAddr >= 0xB0 && cpAddr <= 0xBB) {
        u32 idx = cpAddr - 0xB0;
        GXAttr attr;
        switch (idx) {
        case 0:
            attr = GX_VA_POS;
            break;
        case 1:
            attr = GX_VA_NRM;
            break;
        case 2:
            attr = GX_VA_CLR0;
            break;
        case 3:
            attr = GX_VA_CLR1;
            break;
        case 4:
            attr = GX_VA_TEX0;
            break;
        case 5:
            attr = GX_VA_TEX1;
            break;
        case 6:
            attr = GX_VA_TEX2;
            break;
        case 7:
            attr = GX_VA_TEX3;
            break;
        case 8:
            attr = GX_VA_TEX4;
            break;
        case 9:
            attr = GX_VA_TEX5;
            break;
        case 10:
            attr = GX_VA_TEX6;
            break;
        case 11:
            attr = GX_VA_TEX7;
            break;
        default:
            return;
        }
        u8 stride = (u8)(cpVal & 0xFF);
        if (attr < GX_VA_MAX_ATTR) {
            state->vtxArrays[attr].stride = stride;
        }
    }
}

int g_rfDLUniformMtx = -1;

static u32  s_dlBatchRingOffset   = 0;
static u32  s_dlBatchRingReserved = 0;
static u32  s_dlBatchVertCount    = 0;
static u8   s_dlBatchSdlPrim      = 0;
static u32  s_dlBatchIndexOffset   = 0;
static u32  s_dlBatchIndexReserved = 0;
static u32  s_dlBatchIndexCount    = 0;
static int  s_dlBatchMtx           = -1;
static bool s_dlBatchMtxMixed      = false;

static const u32 k_dlBatchReserveVerts = 65536;
static const u32 k_dlBatchReserveIndices = 196608;
} // namespace rainfall::dl


namespace rainfall::gx {
static u32 dlIndexCountFor(u8 primType, u32 vertexCount) {
    switch (primType) {
    case GX_TRIANGLESTRIP: return (vertexCount >= 3) ? (vertexCount - 2) * 3 : 0;
    case GX_TRIANGLEFAN:   return (vertexCount >= 3) ? (vertexCount - 2) * 3 : 0;
    case GX_QUADS:         return (vertexCount / 4) * 6;
    default:               return vertexCount;
    }
}

static void dlEmitIndices(u32* dst, u8 primType, u32 vertexCount, u32 baseAbs) {
    switch (primType) {
    case GX_TRIANGLESTRIP: {
        u32 d = 0;
        for (u32 si = 0; si + 2 < vertexCount; si++) {
            if (si & 1) {
                dst[d++] = baseAbs + si + 1;
                dst[d++] = baseAbs + si;
            } else {
                dst[d++] = baseAbs + si;
                dst[d++] = baseAbs + si + 1;
            }
            dst[d++] = baseAbs + si + 2;
        }
        break;
    }
    case GX_TRIANGLEFAN: {
        u32 d = 0;
        for (u32 fi = 2; fi < vertexCount; fi++) {
            dst[d++] = baseAbs;
            dst[d++] = baseAbs + fi - 1;
            dst[d++] = baseAbs + fi;
        }
        break;
    }
    case GX_QUADS: {
        u32 d = 0;
        for (u32 q = 0; q < vertexCount / 4; q++) {
            u32 v = baseAbs + q * 4;
            dst[d++] = v;
            dst[d++] = v + 1;
            dst[d++] = v + 2;
            dst[d++] = v;
            dst[d++] = v + 2;
            dst[d++] = v + 3;
        }
        break;
    }
    default:
        for (u32 i = 0; i < vertexCount; i++) dst[i] = baseAbs + i;
        break;
    }
}
} // namespace rainfall::gx


namespace rainfall::dl {
u32 g_dlStatDrawsBatched    = 0;
u32 g_dlStatDrawsHasPnMtx   = 0;
u32 g_dlStatDrawsStateChange = 0;
u32 g_dlStatDrawsNonTri      = 0;
} // namespace rainfall::dl


namespace rainfall::gx {
void dlResetStats() {
    rainfall::dl::g_dlStatDrawsBatched = rainfall::dl::g_dlStatDrawsHasPnMtx = rainfall::dl::g_dlStatDrawsStateChange = rainfall::dl::g_dlStatDrawsNonTri = 0;
}

static void dlFlushBatch(dl::CachedList* captureTarget, u32 thisDrawCommandIndex) {
    if (rainfall::dl::s_dlBatchVertCount == 0 || !rainfall::gx::getDevice().GPUFrameData()) {
        if (rainfall::dl::s_dlBatchRingReserved > 0) {
            rainfall::dl::trimVertices(rainfall::gx::getDevice().GPUFrameData(), rainfall::dl::s_dlBatchRingReserved, rainfall::dl::s_dlBatchVertCount);
            rainfall::dl::s_dlBatchRingReserved = 0;
        }
        if (rainfall::dl::s_dlBatchIndexReserved > 0) {
            rainfall::dl::trimIndices(rainfall::gx::getDevice().GPUFrameData(), rainfall::dl::s_dlBatchIndexReserved, rainfall::dl::s_dlBatchIndexCount);
            rainfall::dl::s_dlBatchIndexReserved = 0;
        }
        rainfall::dl::s_dlBatchVertCount = 0;
        rainfall::dl::s_dlBatchIndexCount = 0;
        rainfall::dl::s_dlBatchMtx = -1;
        rainfall::dl::s_dlBatchMtxMixed = false;
        return;
    }

    rainfall::dl::trimVertices(rainfall::gx::getDevice().GPUFrameData(), rainfall::dl::s_dlBatchRingReserved, rainfall::dl::s_dlBatchVertCount);
    rainfall::dl::s_dlBatchRingReserved = 0;
    rainfall::dl::trimIndices(rainfall::gx::getDevice().GPUFrameData(), rainfall::dl::s_dlBatchIndexReserved, rainfall::dl::s_dlBatchIndexCount);
    rainfall::dl::s_dlBatchIndexReserved = 0;

    int batchMtx = (!rainfall::dl::s_dlBatchMtxMixed && rainfall::dl::s_dlBatchMtx >= 0) ? rainfall::dl::s_dlBatchMtx : -1;
    rainfall::dl::g_rfDLUniformMtx = batchMtx;
    if (rainfall::dl::s_dlBatchIndexCount > 0) {
        rainfall::draw::submitDrawIndexed(0, rainfall::dl::s_dlBatchRingOffset, rainfall::dl::s_dlBatchVertCount,
                            rainfall::dl::s_dlBatchIndexOffset, rainfall::dl::s_dlBatchIndexCount);
    } else {
        rainfall::draw::submitDraw(rainfall::dl::s_dlBatchRingOffset, rainfall::dl::s_dlBatchVertCount, rainfall::dl::s_dlBatchSdlPrim);
    }
    rainfall::dl::g_rfDLUniformMtx = -1;

    if (captureTarget) {
        if (rainfall::dl::s_dlBatchRingOffset < rainfall::dl::s_dlCapture.vertexBaseOffset) {
            rainfall::dl::s_dlCaptureInvalid = true;
        } else {
            u32 outSize = rainfall::dl::s_dlBatchVertCount * gpu::kFixedVertexStride;

            dl::CachedDraw& draw = captureTarget->draws.emplace_back();
            draw.uniformMtx = (s8)batchMtx;
            draw.drawCommandIndex = thisDrawCommandIndex;
            draw.vertCount = rainfall::dl::s_dlBatchVertCount;
            draw.sdlPrim = rainfall::dl::s_dlBatchSdlPrim;
            draw.vertexDataOffset = rainfall::dl::s_dlBatchRingOffset - rainfall::dl::s_dlCapture.vertexBaseOffset;
            draw.vertexDataSize = outSize;
            draw.indexCount = rainfall::dl::s_dlBatchIndexCount;
            if (rainfall::dl::s_dlBatchIndexCount > 0) {
                draw.indexDataOffset = (u32)captureTarget->indexData.size();
                u32 baseAbs = rainfall::dl::s_dlBatchRingOffset / gpu::kFixedVertexStride;
                const u32* src = (const u32*)(rainfall::gx::getDevice().GPUFrameData()->cpuIndexBuffer + rainfall::dl::s_dlBatchIndexOffset);
                for (u32 k = 0; k < rainfall::dl::s_dlBatchIndexCount; k++) {
                    captureTarget->indexData.push_back(src[k] - baseAbs);
                }
            }

            captureTarget->vertexDataSize = draw.vertexDataOffset + outSize;
        }
    }

    rainfall::dl::s_dlBatchVertCount = 0;
    rainfall::dl::s_dlBatchIndexCount = 0;
    rainfall::dl::s_dlBatchMtx = -1;
    rainfall::dl::s_dlBatchMtxMixed = false;
}

static void dlReplayCachedDraw(const dl::CachedList* replayList, const dl::CachedDraw& d,
                                   u64 replayBaseHandle, u32 replayBaseOffset, bool usePersistent) {
    u32 vtxByteOff = replayBaseOffset + d.vertexDataOffset;
    u64 handle = usePersistent ? replayBaseHandle : 0;
    rainfall::dl::g_rfDLUniformMtx = d.uniformMtx;

    State* state = rainfall::dl::getState();
    const u8 savedPre = state->usePreTransformedPos;
    if (d.preTransformed) {
        state->usePreTransformedPos = 1;
        rainfall::dl::setDirty(state, gx::dirty::Tev);
    }

    if (d.indexCount > 0 && rainfall::gx::getDevice().GPUFrameData()) {
        u32 idxOff = 0;
        u32* dst = rainfall::dl::allocIndices(rainfall::gx::getDevice().GPUFrameData(), d.indexCount, &idxOff);
        if (!dst) {
            if (d.preTransformed) {
                state->usePreTransformedPos = savedPre;
                rainfall::dl::setDirty(state, gx::dirty::Tev);
            }
            rainfall::dl::g_rfDLUniformMtx = -1;
            return;
        }
        u32 baseAbs = vtxByteOff / gpu::kFixedVertexStride;
        const u32* rel = replayList->indexData.data() + d.indexDataOffset;
        for (u32 k = 0; k < d.indexCount; k++) {
            dst[k] = baseAbs + rel[k];
        }
        rainfall::draw::submitDrawIndexed(handle, vtxByteOff, d.vertCount, idxOff, d.indexCount);
    } else if (usePersistent) {
        rainfall::draw::submitDrawWithVertexBuffer(replayBaseHandle, vtxByteOff, d.vertCount, d.sdlPrim);
    } else {
        rainfall::draw::submitDraw(vtxByteOff, d.vertCount, d.sdlPrim);
    }

    if (d.preTransformed) {
        state->usePreTransformedPos = savedPre;
        rainfall::dl::setDirty(state, gx::dirty::Tev);
    }
    rainfall::dl::g_rfDLUniformMtx = -1;
}
} // namespace rainfall::gx


namespace rainfall::gx {
#ifdef __GNUC__
__attribute__((hot))
#endif
static void parseDisplayListInternal(const void* list, u32 nbytes, bool emitDraws, rainfall::dl::CachedList* replayList = nullptr, u64 replayBaseHandle = 0, u32 replayBaseOffset = 0, bool usePersistent = false, bool executeCopyOps = true) {
    if (!list || nbytes == 0)
        return;

    rainfall::gx::State* state = rainfall::dl::getState();
    const u8* data = (const u8*)list;
    u32 pos = 0;
    bool stateChanged = false;

    u32 drawCommandIndex = 0;
    rainfall::dl::CachedList* captureTarget = rainfall::dl::s_dlCapture.capturing ? rainfall::dl::s_dlCapture.target : nullptr;
    u32 captureBaseOffset = rainfall::dl::s_dlCapture.vertexBaseOffset;
    u32 replayDrawIdx = 0;
    u8 suWrittenMask = 0;

    while (pos < nbytes) {
        u8 cmd = data[pos++];

        if (cmd == GX_NOP) {
            while (pos + 8 <= nbytes) {
                u64 word;
                memcpy(&word, data + pos, sizeof(word));
                if (word != 0)
                    break;
                pos += 8;
            }
            continue;
        }

        if (cmd >= 0x80 && cmd < 0xC0) {
            if (pos + 2 > nbytes)
                break;

            u32 thisDrawCommandIndex = drawCommandIndex++;
            if (suWrittenMask) {
                for (u32 c = 0; c < 8; c++) {
                    if ((suWrittenMask >> c) & 1u) {
                        TexCoordScale& scDraw = state->texCoordScales[c];
                        if (scDraw.hwActive == 1)
                            scDraw.hwActive = 2;
                    }
                }
                suWrittenMask = 0;
            }
            u16 vertexCount = rainfall::dl::readU16(data + pos);
            pos += 2;

            if (replayList && thisDrawCommandIndex < replayList->cmds.size() &&
                replayList->cmds[thisDrawCommandIndex].valid) {
                const rainfall::dl::CmdInfo& ci = replayList->cmds[thisDrawCommandIndex];
                pos += ci.skipBytes;
                if (ci.outVertCount > 0) {
                    const bool directCanBatch =
                        (ci.sdlPrim == 0) && !ci.preTransformed && !stateChanged;
                    if (!directCanBatch || (rainfall::dl::s_dlBatchVertCount > 0 && rainfall::dl::s_dlBatchSdlPrim != ci.sdlPrim)) {
                        if (rainfall::dl::s_dlBatchVertCount > 0 && replayDrawIdx < replayList->draws.size()) {
                            const rainfall::dl::CachedDraw& d = replayList->draws[replayDrawIdx++];
                            rainfall::gx::dlReplayCachedDraw(replayList, d, replayBaseHandle, replayBaseOffset, usePersistent);
                        }
                        rainfall::dl::s_dlBatchVertCount = 0;
                    }
                    if (directCanBatch) {
                        rainfall::dl::s_dlBatchVertCount += ci.outVertCount;
                        rainfall::dl::s_dlBatchSdlPrim = ci.sdlPrim;
                    } else if (replayDrawIdx < replayList->draws.size()) {
                        const rainfall::dl::CachedDraw& d = replayList->draws[replayDrawIdx++];
                        rainfall::gx::dlReplayCachedDraw(replayList, d, replayBaseHandle, replayBaseOffset, usePersistent);
                    }
                    stateChanged = false;
                }
                continue;
            }

            GXVtxFmt vtxfmt = (GXVtxFmt)(cmd & 0x07);
            GXPrimitive primType;
            switch (cmd & 0xF8) {
            case GX_DRAW_QUADS_CMD:
                primType = GX_QUADS;
                break;
            case GX_DRAW_TRIANGLES_CMD:
                primType = GX_TRIANGLES;
                break;
            case GX_DRAW_TRISTRIP_CMD:
                primType = GX_TRIANGLESTRIP;
                break;
            case GX_DRAW_TRIFAN_CMD:
                primType = GX_TRIANGLEFAN;
                break;
            case GX_DRAW_LINES_CMD:
                primType = GX_LINES;
                break;
            case GX_DRAW_LINESTRIP_CMD:
                primType = GX_LINESTRIP;
                break;
            case GX_DRAW_POINTS_CMD:
                primType = GX_POINTS;
                break;
            default:
                primType = GX_TRIANGLES;
                break;
            }

            u32 vtxSize = rainfall::dl::calcVertexSize(state, vtxfmt);

            if (captureTarget) {
                if (captureTarget->cmds.size() <= thisDrawCommandIndex)
                    captureTarget->cmds.resize(thisDrawCommandIndex + 1);
                captureTarget->cmds[thisDrawCommandIndex].skipBytes = (u32)vertexCount * vtxSize;
            }

            if (!emitDraws && !replayList) {
                pos += (u32)vertexCount * vtxSize;
                continue;
            }

            const u8* posArray = (const u8*)state->vtxArrays[GX_VA_POS].data;
            u8 posStride = state->vtxArrays[GX_VA_POS].stride;

            const GXAttrType posAttrType = state->vtxDesc[GX_VA_POS];
            if ((posAttrType == GX_INDEX8 || posAttrType == GX_INDEX16) && (!posArray || posStride == 0)) {
                if (captureTarget) {
                    rainfall::dl::s_dlCaptureInvalid = true;
                }
                pos += vertexCount * vtxSize;
                continue;
            }

            const u8* nrmArray = (const u8*)state->vtxArrays[GX_VA_NRM].data;
            u8 nrmStride = state->vtxArrays[GX_VA_NRM].stride;
            const u8* clr0Array = (const u8*)state->vtxArrays[GX_VA_CLR0].data;
            u8 clr0Stride = state->vtxArrays[GX_VA_CLR0].stride;
            const u8* clr1Array = (const u8*)state->vtxArrays[GX_VA_CLR1].data;
            u8 clr1Stride = state->vtxArrays[GX_VA_CLR1].stride;

            const bool _posNativeEndian = state->vtxArrays[GX_VA_POS].nativeEndian != 0;
            const bool _nrmNativeEndian = state->vtxArrays[GX_VA_NRM].nativeEndian != 0;
            const bool _clr0NativeEndian = state->vtxArrays[GX_VA_CLR0].nativeEndian != 0;
            const bool _clr1NativeEndian = state->vtxArrays[GX_VA_CLR1].nativeEndian != 0;
            bool _texNativeEndian[8];
            for (int _t = 0; _t < 8; _t++) {
                _texNativeEndian[_t] = state->vtxArrays[GX_VA_TEX0 + _t].nativeEndian != 0;
            }
            bool hasPnMtx = (state->vtxDesc[GX_VA_PNMTXIDX] == GX_DIRECT);
            u32 curMtxIdx = state->currentPnMtx;
            if (curMtxIdx >= rainfall::gx::kPnmtx)
                curMtxIdx = 0;

            u8 sdlPrim = 0;
            u32 outVertCount = vertexCount;
            bool needsQuadConvert = false;
            bool needsFanConvert = false;
            bool needWiden = false;
            bool widenLineList = false;
            switch (primType) {
            case GX_TRIANGLES:
                sdlPrim = 0;
                break;
            case GX_TRIANGLESTRIP:
                sdlPrim = 0;
                outVertCount = (vertexCount >= 3) ? (vertexCount - 2) * 3 : 0;
                break;
            case GX_LINES:
                sdlPrim = 2;
                break;
            case GX_LINESTRIP:
                sdlPrim = 3;
                break;
            case GX_POINTS:
                sdlPrim = 4;
                break;
            case GX_QUADS:
                sdlPrim = 0;
                needsQuadConvert = true;
                outVertCount = (vertexCount / 4) * 6;
                break;
            case GX_TRIANGLEFAN:
                sdlPrim = 0;
                needsFanConvert = true;
                outVertCount = (vertexCount >= 3) ? (vertexCount - 2) * 3 : 0;
                break;
            default:
                break;
            }

            if ((primType == GX_LINES || primType == GX_LINESTRIP) &&
                (state->lineWidth6 >= 6 || (state->lineTexOffsetEnable & 1))) {
                needWiden = true;
                widenLineList = (primType == GX_LINES);
                outVertCount = rainfall::widenLineOutCount(vertexCount, widenLineList);
                sdlPrim = 0;
            } else if (primType == GX_POINTS &&
                       (state->pointSize6 >= 6 || (state->pointTexOffsetEnable & 1))) {
                needWiden = true;
                outVertCount = rainfall::widenPointOutCount(vertexCount);
                sdlPrim = 0;
            }

            if (captureTarget && outVertCount > 0)
                rainfall::dl::s_dlCaptureSawDraw = true;

            if (captureTarget) {
                rainfall::dl::CmdInfo& ci = captureTarget->cmds[thisDrawCommandIndex];
                ci.outVertCount = outVertCount;
                ci.sdlPrim = sdlPrim;
                ci.preTransformed = needWiden ? 1 : 0;
                ci.valid = 1;
            }

            if (replayList) {
                pos += (u32)vertexCount * vtxSize;

                if (outVertCount > 0) {
                    bool directCanBatch = (sdlPrim == 0) && !needWiden && !stateChanged;

                    if (!directCanBatch || (rainfall::dl::s_dlBatchVertCount > 0 && rainfall::dl::s_dlBatchSdlPrim != sdlPrim)) {
                        if (rainfall::dl::s_dlBatchVertCount > 0 && replayDrawIdx < replayList->draws.size()) {
                            const rainfall::dl::CachedDraw& d = replayList->draws[replayDrawIdx++];
                            rainfall::gx::dlReplayCachedDraw(replayList, d, replayBaseHandle, replayBaseOffset, usePersistent);
                        }
                        rainfall::dl::s_dlBatchVertCount = 0;
                    }

                    if (directCanBatch) {
                        rainfall::dl::s_dlBatchVertCount += outVertCount;
                        rainfall::dl::s_dlBatchSdlPrim = sdlPrim;
                    } else {
                        if (replayDrawIdx < replayList->draws.size()) {
                            const rainfall::dl::CachedDraw& d = replayList->draws[replayDrawIdx++];
                            rainfall::gx::dlReplayCachedDraw(replayList, d, replayBaseHandle, replayBaseOffset, usePersistent);
                        }
                    }

                    stateChanged = false;
                }
                continue;
            }

            u8 matSrc0 = state->channelConfig[0].matSrc;
            u8 defClr0[4];
            if (matSrc0 == GX_SRC_REG) {
                defClr0[0] = state->chanMatColor[0].r;
                defClr0[1] = state->chanMatColor[0].g;
                defClr0[2] = state->chanMatColor[0].b;
                defClr0[3] = state->chanMatColor[0].a;
            } else {
                defClr0[0] = defClr0[1] = defClr0[2] = defClr0[3] = 255;
            }

            const GXAttrType posType = state->vtxDesc[GX_VA_POS];
            const GXCompType posCompType = state->vtxFmts[vtxfmt].attrs[GX_VA_POS].type;
            const GXCompCnt posCnt = state->vtxFmts[vtxfmt].attrs[GX_VA_POS].cnt;
            const u8 posFrac = state->vtxFmts[vtxfmt].attrs[GX_VA_POS].frac;
            const bool isXYZ = (posCnt == GX_POS_XYZ);

            const GXAttrType nrmType = state->vtxDesc[GX_VA_NRM];
            const GXCompCnt nrmCntVal = state->vtxFmts[vtxfmt].attrs[GX_VA_NRM].cnt;
            const GXCompType nrmCompType = state->vtxFmts[vtxfmt].attrs[GX_VA_NRM].type;
            const u8 nrmFrac = state->vtxFmts[vtxfmt].attrs[GX_VA_NRM].frac;

            GXAttrType clrType[2] = {state->vtxDesc[GX_VA_CLR0], state->vtxDesc[GX_VA_CLR1]};
            GXCompType clrCompType[2] = {state->vtxFmts[vtxfmt].attrs[GX_VA_CLR0].type,
                                         state->vtxFmts[vtxfmt].attrs[GX_VA_CLR1].type};
            GXCompCnt clrCompCnt[2] = {state->vtxFmts[vtxfmt].attrs[GX_VA_CLR0].cnt,
                                       state->vtxFmts[vtxfmt].attrs[GX_VA_CLR1].cnt};

            u8 numTexMtxSkip = 0;
            u8 texMtxIdxTexgen[8];
            for (int t = 0; t < 8; t++) {
                if (state->vtxDesc[GX_VA_TEX0MTXIDX + t] == GX_DIRECT)
                    texMtxIdxTexgen[numTexMtxSkip++] = (u8)t;
            }

            struct {
                GXAttrType type;
                GXCompType compType;
                u8 frac;
                GXCompCnt cnt;
            } texInfo[8];
            for (int t = 0; t < 8; t++) {
                texInfo[t].type = state->vtxDesc[GX_VA_TEX0 + t];
                texInfo[t].compType = state->vtxFmts[vtxfmt].attrs[GX_VA_TEX0 + t].type;
                texInfo[t].frac = state->vtxFmts[vtxfmt].attrs[GX_VA_TEX0 + t].frac;
                texInfo[t].cnt = state->vtxFmts[vtxfmt].attrs[GX_VA_TEX0 + t].cnt;
            }

            const u32 idxCount = (sdlPrim == 0 && !needWiden) ? outVertCount : 0;
            const u32 vertsToWrite = needWiden ? vertexCount : ((sdlPrim == 0) ? vertexCount : outVertCount);

            u8* directWriteBuf = nullptr;
            u32 directRingOffset = 0;
            bool directIsDirect = false;
            bool directCanBatch = false;
            u32 widenReserve = 0;
            u8* widenOutBuf = nullptr;
            if (emitDraws && rainfall::gx::getDevice().GPUFrameData() && outVertCount > 0) {
                directCanBatch = (sdlPrim == 0) && !needWiden && !stateChanged;

                if (!directCanBatch || (rainfall::dl::s_dlBatchVertCount > 0 && rainfall::dl::s_dlBatchSdlPrim != sdlPrim))
                    rainfall::gx::dlFlushBatch(captureTarget, thisDrawCommandIndex);

                if (needWiden) {
                    widenReserve = outVertCount + vertexCount;
                    widenOutBuf = rainfall::dl::allocVertices(rainfall::gx::getDevice().GPUFrameData(), widenReserve,
                                                &directRingOffset);
                    if (widenOutBuf) {
                        directWriteBuf = widenOutBuf + outVertCount * rainfall::gpu::kFixedVertexStride;
                        directIsDirect = true;
                    }
                    rainfall::dl::g_dlStatDrawsNonTri++;
                } else if (directCanBatch) {
                    if (rainfall::dl::s_dlBatchVertCount + vertsToWrite > rainfall::dl::s_dlBatchRingReserved ||
                        rainfall::dl::s_dlBatchIndexCount + idxCount > rainfall::dl::s_dlBatchIndexReserved) {
                        rainfall::gx::dlFlushBatch(captureTarget, thisDrawCommandIndex);
                        u32 reserve = rainfall::dl::k_dlBatchReserveVerts > vertsToWrite ? rainfall::dl::k_dlBatchReserveVerts : vertsToWrite;
                        directWriteBuf = rainfall::dl::allocVertices(rainfall::gx::getDevice().GPUFrameData(), reserve, &rainfall::dl::s_dlBatchRingOffset);
                        u32 idxReserve = rainfall::dl::k_dlBatchReserveIndices > idxCount ? rainfall::dl::k_dlBatchReserveIndices : idxCount;
                        u32* idxBuf = directWriteBuf
                            ? rainfall::dl::allocIndices(rainfall::gx::getDevice().GPUFrameData(), idxReserve, &rainfall::dl::s_dlBatchIndexOffset)
                            : nullptr;
                        if (directWriteBuf && idxBuf) {
                            rainfall::dl::s_dlBatchRingReserved = reserve;
                            rainfall::dl::s_dlBatchIndexReserved = idxReserve;
                            directRingOffset = rainfall::dl::s_dlBatchRingOffset;
                        } else {
                            if (directWriteBuf)
                                rainfall::dl::trimVertices(rainfall::gx::getDevice().GPUFrameData(), reserve, 0);
                            directWriteBuf = nullptr;
                            directCanBatch = false;
                        }
                    } else {
                        directWriteBuf = rainfall::gx::getDevice().GPUFrameData()->cpuBuffer + rainfall::dl::s_dlBatchRingOffset +
                                         rainfall::dl::s_dlBatchVertCount * rainfall::gpu::kFixedVertexStride;
                        directRingOffset = rainfall::dl::s_dlBatchRingOffset;
                    }
                    if (directWriteBuf) {
                        rainfall::dl::s_dlBatchSdlPrim = sdlPrim;
                    }
                }
                if (!needWiden && !directCanBatch) {
                    directWriteBuf = rainfall::dl::allocVertices(rainfall::gx::getDevice().GPUFrameData(), vertsToWrite, &directRingOffset);
                    directIsDirect = true;
                }

                if (!needWiden) {
                    if (directCanBatch)     rainfall::dl::g_dlStatDrawsBatched++;
                    else if (stateChanged)  rainfall::dl::g_dlStatDrawsStateChange++;
                    else                    rainfall::dl::g_dlStatDrawsNonTri++;
                }
            }

            for (u16 vi = 0; vi < vertexCount && pos < nbytes; vi++) {
                u8* out = (directWriteBuf && vi < vertsToWrite)
                    ? directWriteBuf + vi * rainfall::gpu::kFixedVertexStride : nullptr;

                u8 vtxMtxIdx = (u8)curMtxIdx;
                if (hasPnMtx && pos < nbytes) {
                    u8 raw = data[pos++];
                    vtxMtxIdx = raw / 3;
                    if (raw % 3 != 0 || vtxMtxIdx >= rainfall::gx::kPnmtx)
                        vtxMtxIdx = 0;
                }
                u32 texMtxSlots = 0;
                for (u8 t = 0; t < rainfall::gpu::kTexmtxSlots; t++)
                    texMtxSlots |= (u32)rainfall::gpu::kTexmtxIdentity << (rainfall::gpu::kTexmtxShift + 4 * t);
                for (u8 k = 0; k < numTexMtxSkip && pos < nbytes; k++) {
                    u8 raw = data[pos++];
                    u8 texgen = texMtxIdxTexgen[k];
                    if (texgen >= rainfall::gpu::kTexmtxSlots)
                        continue;
                    u32 slot = rainfall::gpu::kTexmtxIdentity;
                    if (raw >= GX_TEXMTX0 && (raw - GX_TEXMTX0) % 3 == 0 &&
                        (u32)(raw - GX_TEXMTX0) / 3 < rainfall::gpu::kMaxTexmtxSlots)
                        slot = (raw - GX_TEXMTX0) / 3;
                    texMtxSlots &= ~(0xFu << (rainfall::gpu::kTexmtxShift + 4 * texgen));
                    texMtxSlots |= slot << (rainfall::gpu::kTexmtxShift + 4 * texgen);
                }
                f32 px = 0, py = 0, pz = 0;

                if ((posType == GX_INDEX8 && pos < nbytes) ||
                    (posType == GX_INDEX16 && pos + 2 <= nbytes)) {
                    u16 idx;
                    if (posType == GX_INDEX8) { idx = data[pos++]; }
                    else                      { idx = rainfall::dl::readU16(data + pos); pos += 2; }
                    const u8* pb = posArray + (u32)idx * posStride;
                    if (posCompType == GX_S8) {
                        f32 s = (posFrac > 0) ? (f32)(1 << posFrac) : 1.0f;
                        px = (f32)(s8)pb[0] / s;
                        py = (f32)(s8)pb[1] / s;
                        pz = isXYZ ? (f32)(s8)pb[2] / s : 0.0f;
                    } else if (posCompType == GX_U8) {
                        f32 s = (posFrac > 0) ? (f32)(1 << posFrac) : 1.0f;
                        px = (f32)pb[0] / s;
                        py = (f32)pb[1] / s;
                        pz = isXYZ ? (f32)pb[2] / s : 0.0f;
                    } else if (posCompType == GX_S16 || posCompType == GX_U16) {
                        f32 s = (f32)(1 << posFrac);
                        const bool isU16 = (posCompType == GX_U16);
                        const s16 rx = rainfall::endian::readS16(pb, _posNativeEndian);
                        const s16 ry = rainfall::endian::readS16(pb + 2, _posNativeEndian);
                        const s16 rz = isXYZ ? rainfall::endian::readS16(pb + 4, _posNativeEndian) : 0;
                        px = (isU16 ? (f32)(u16)rx : (f32)rx) / s;
                        py = (isU16 ? (f32)(u16)ry : (f32)ry) / s;
                        pz = isXYZ ? (isU16 ? (f32)(u16)rz : (f32)rz) / s : 0.0f;
                    } else {
                        px = rainfall::endian::readF32(pb,     _posNativeEndian);
                        py = rainfall::endian::readF32(pb + 4, _posNativeEndian);
                        pz = isXYZ ? rainfall::endian::readF32(pb + 8, _posNativeEndian) : 0.0f;
                    }
                } else if (posType == GX_DIRECT) {
                    if (posCompType == GX_S8 || posCompType == GX_U8) {
                        int nc = isXYZ ? 3 : 2;
                        if (pos + nc <= nbytes) {
                            f32 scale = (posFrac > 0) ? (f32)(1 << posFrac) : 1.0f;
                            if (posCompType == GX_S8) {
                                px = (f32)(s8)data[pos++] / scale;
                                py = (f32)(s8)data[pos++] / scale;
                                if (isXYZ)
                                    pz = (f32)(s8)data[pos++] / scale;
                            } else {
                                px = (f32)data[pos++] / scale;
                                py = (f32)data[pos++] / scale;
                                if (isXYZ)
                                    pz = (f32)data[pos++] / scale;
                            }
                        }
                    } else if (posCompType == GX_S16 || posCompType == GX_U16) {
                        int nc = isXYZ ? 3 : 2;
                        if (pos + nc * 2 <= nbytes) {
                            const bool isU16 = (posCompType == GX_U16);
                            const f32 scale = (f32)(1 << posFrac);
                            u16 raw = rainfall::dl::readU16(data + pos);
                            px = (isU16 ? (f32)raw : (f32)(s16)raw) / scale;
                            pos += 2;
                            raw = rainfall::dl::readU16(data + pos);
                            py = (isU16 ? (f32)raw : (f32)(s16)raw) / scale;
                            pos += 2;
                            if (isXYZ) {
                                raw = rainfall::dl::readU16(data + pos);
                                pz = (isU16 ? (f32)raw : (f32)(s16)raw) / scale;
                                pos += 2;
                            }
                        }
                    } else {
                        int nc = isXYZ ? 3 : 2;
                        if (pos + nc * 4 <= nbytes) {
                            px = rainfall::dl::readF32(data + pos);
                            pos += 4;
                            py = rainfall::dl::readF32(data + pos);
                            pos += 4;
                            if (isXYZ) {
                                pz = rainfall::dl::readF32(data + pos);
                                pos += 4;
                            }
                        }
                    }
                }

                if (out) {
                    float* fp = (float*)out;
                    fp[0] = px;
                    fp[1] = py;
                    fp[2] = pz;
                    u32 boneIdxU32 = (hasPnMtx ? (u32)vtxMtxIdx : 0u) | texMtxSlots;
                    if (hasPnMtx) {
                        if (rainfall::dl::s_dlBatchMtx < 0) rainfall::dl::s_dlBatchMtx = (int)vtxMtxIdx;
                        else if (rainfall::dl::s_dlBatchMtx != (int)vtxMtxIdx) rainfall::dl::s_dlBatchMtxMixed = true;
                    }
                    memcpy(out + 48, &boneIdxU32, 4);
                }

                f32 rnx = 0, rny = 0, rnz = 0;
                f32 rbx = 0, rby = 0, rbz = 0;
                f32 rtx = 0, rty = 0, rtz = 0;
                bool hasNBT = (nrmCntVal == GX_NRM_NBT || nrmCntVal == GX_NRM_NBT3);
                if (nrmType == GX_INDEX8 && pos < nbytes) {
                    u16 nIdx = data[pos++];
                    u16 bIdx = nIdx, tIdx = nIdx;
                    if (nrmCntVal == GX_NRM_NBT3 && pos + 2 <= nbytes) {
                        bIdx = data[pos++];
                        tIdx = data[pos++];
                    }
                    if (nrmArray && nrmStride > 0) {
                        rainfall::dl::readNormal(nrmArray, nIdx, nrmStride, nrmCompType, nrmFrac, _nrmNativeEndian, &rnx, &rny,
                                      &rnz);
                        if (hasNBT) {
                            u32 nCompBytes = rainfall::dl::normalComponentBytes(nrmCompType);
                            if (nrmCntVal == GX_NRM_NBT3) {
                                rainfall::dl::readNormal(nrmArray, bIdx, nrmStride, nrmCompType, nrmFrac, _nrmNativeEndian, &rbx,
                                              &rby, &rbz);
                                rainfall::dl::readNormal(nrmArray, tIdx, nrmStride, nrmCompType, nrmFrac, _nrmNativeEndian, &rtx,
                                              &rty, &rtz);
                            } else {
                                const u8* base = nrmArray + nIdx * nrmStride;
                                rainfall::dl::readNormalFromPtr(base + nCompBytes, nrmCompType, nrmFrac, _nrmNativeEndian, &rbx,
                                                     &rby, &rbz);
                                rainfall::dl::readNormalFromPtr(base + nCompBytes * 2, nrmCompType, nrmFrac, _nrmNativeEndian,
                                                     &rtx, &rty, &rtz);
                            }
                        }
                    }
                } else if (nrmType == GX_INDEX16 && pos + 2 <= nbytes) {
                    u16 nIdx = rainfall::dl::readU16(data + pos);
                    pos += 2;
                    u16 bIdx = nIdx, tIdx = nIdx;
                    if (nrmCntVal == GX_NRM_NBT3 && pos + 4 <= nbytes) {
                        bIdx = rainfall::dl::readU16(data + pos);
                        pos += 2;
                        tIdx = rainfall::dl::readU16(data + pos);
                        pos += 2;
                    }
                    if (nrmArray && nrmStride > 0) {
                        rainfall::dl::readNormal(nrmArray, nIdx, nrmStride, nrmCompType, nrmFrac, _nrmNativeEndian, &rnx, &rny,
                                      &rnz);
                        if (hasNBT) {
                            u32 nCompBytes = rainfall::dl::normalComponentBytes(nrmCompType);
                            if (nrmCntVal == GX_NRM_NBT3) {
                                rainfall::dl::readNormal(nrmArray, bIdx, nrmStride, nrmCompType, nrmFrac, _nrmNativeEndian, &rbx,
                                              &rby, &rbz);
                                rainfall::dl::readNormal(nrmArray, tIdx, nrmStride, nrmCompType, nrmFrac, _nrmNativeEndian, &rtx,
                                              &rty, &rtz);
                            } else {
                                const u8* base = nrmArray + nIdx * nrmStride;
                                rainfall::dl::readNormalFromPtr(base + nCompBytes, nrmCompType, nrmFrac, _nrmNativeEndian, &rbx,
                                                     &rby, &rbz);
                                rainfall::dl::readNormalFromPtr(base + nCompBytes * 2, nrmCompType, nrmFrac, _nrmNativeEndian,
                                                     &rtx, &rty, &rtz);
                            }
                        }
                    }
                } else if (nrmType == GX_DIRECT) {
                    u32 nCompBytes = rainfall::dl::normalComponentBytes(nrmCompType);
                    if (hasNBT) {
                        if (pos + nCompBytes * 3 <= nbytes) {
                            rainfall::dl::readNormalDirectBE(data + pos, nrmCompType, nrmFrac, &rnx, &rny,
                                                  &rnz);
                            pos += nCompBytes;
                            rainfall::dl::readNormalDirectBE(data + pos, nrmCompType, nrmFrac, &rbx, &rby,
                                                  &rbz);
                            pos += nCompBytes;
                            rainfall::dl::readNormalDirectBE(data + pos, nrmCompType, nrmFrac, &rtx, &rty,
                                                  &rtz);
                            pos += nCompBytes;
                        } else {
                            pos += nCompBytes * 3;
                        }
                    } else {
                        if (pos + nCompBytes <= nbytes) {
                            rainfall::dl::readNormalDirectBE(data + pos, nrmCompType, nrmFrac, &rnx, &rny,
                                                  &rnz);
                        }
                        pos += nCompBytes;
                    }
                }
                if (out) {
                    float* nfp = (float*)(out + 12);
                    nfp[0] = rnx;
                    nfp[1] = rny;
                    nfp[2] = rnz;
                }

                for (int c = 0; c < 2; c++) {
                    const u8* clrArr = (c == 0) ? clr0Array : clr1Array;
                    u8 clrStride = (c == 0) ? clr0Stride : clr1Stride;
                    bool _clrNativeEndian = (c == 0) ? _clr0NativeEndian : _clr1NativeEndian;
                    u8 cr = 255, cg = 255, cb = 255, ca = 255;
                    bool gotColor = false;

                    if (clrType[c] == GX_INDEX8 && pos < nbytes) {
                        u16 idx = data[pos++];
                        if (clrArr && clrStride > 0 && idx < 65535) {
                            rainfall::dl::readColor(clrArr, idx, clrStride, clrCompType[c], _clrNativeEndian, &cr, &cg, &cb,
                                         &ca);
                            gotColor = true;
                        }
                    } else if (clrType[c] == GX_INDEX16 && pos + 2 <= nbytes) {
                        u16 idx = rainfall::dl::readU16(data + pos);
                        pos += 2;
                        if (clrArr && clrStride > 0 && idx < 65535) {
                            rainfall::dl::readColor(clrArr, idx, clrStride, clrCompType[c], _clrNativeEndian, &cr, &cg, &cb,
                                         &ca);
                            gotColor = true;
                        }
                    } else if (clrType[c] == GX_DIRECT) {
                        GXCompType ct = clrCompType[c];
                        if (ct == GX_RGBA8 || ct == GX_RGBX8) {
                            if (pos + 4 <= nbytes) {
                                cr = data[pos++];
                                cg = data[pos++];
                                cb = data[pos++];
                                ca = data[pos++];
                                gotColor = true;
                            }
                        } else if (ct == GX_RGB8) {
                            if (pos + 3 <= nbytes) {
                                cr = data[pos++];
                                cg = data[pos++];
                                cb = data[pos++];
                                gotColor = true;
                            }
                        } else if (ct == GX_RGB565) {
                            if (pos + 2 <= nbytes) {
                                u16 v16 = rainfall::dl::readU16(data + pos);
                                pos += 2;
                                const u8 r5 = (v16 >> 11) & 0x1F, g6 = (v16 >> 5) & 0x3F, b5 = v16 & 0x1F;
                                cr = vtx::expand5to8(r5);
                                cg = vtx::expand6to8(g6);
                                cb = vtx::expand5to8(b5);
                                gotColor = true;
                            }
                        } else if (ct == GX_RGBA4) {
                            if (pos + 2 <= nbytes) {
                                u16 v16 = rainfall::dl::readU16(data + pos);
                                pos += 2;
                                cr = (u8)(((v16 >> 12) & 0xF) * 17);
                                cg = (u8)(((v16 >> 8) & 0xF) * 17);
                                cb = (u8)(((v16 >> 4) & 0xF) * 17);
                                ca = (u8)((v16 & 0xF) * 17);
                                gotColor = true;
                            }
                        } else if (ct == GX_RGBA6) {
                            if (pos + 3 <= nbytes) {
                                u32 v24 = ((u32)data[pos] << 16) | ((u32)data[pos + 1] << 8) | data[pos + 2];
                                pos += 3;
                                const u8 r6 = (v24 >> 18) & 0x3F, g6 = (v24 >> 12) & 0x3F, b6 = (v24 >> 6) & 0x3F,
                                         a6 = v24 & 0x3F;
                                cr = (u8)((r6 << 2) | (r6 >> 4));
                                cg = (u8)((g6 << 2) | (g6 >> 4));
                                cb = (u8)((b6 << 2) | (b6 >> 4));
                                ca = (u8)((a6 << 2) | (a6 >> 4));
                                gotColor = true;
                            }
                        }
                    }
                    if (gotColor && (clrCompCnt[c] == GX_CLR_RGB || clrCompType[c] == GX_RGBX8))
                        ca = 255;
                    if (out) {
                        u32 coff = (c == 0) ? 24 : 28;
                        if (gotColor) {
                            out[coff] = cr;
                            out[coff + 1] = cg;
                            out[coff + 2] = cb;
                            out[coff + 3] = ca;
                        } else if (c == 0) {
                            out[24] = defClr0[0];
                            out[25] = defClr0[1];
                            out[26] = defClr0[2];
                            out[27] = defClr0[3];
                        } else {
                            out[28] = out[29] = out[30] = out[31] = 255;
                        }
                    }
                }

                for (int t = 0; t < 8; t++) {
                    if (texInfo[t].type == GX_NONE)
                        continue;

                    bool _texNativeEndianLocal = _texNativeEndian[t];
                    f32 tu = 0.0f, tv = 0.0f;
                    if (texInfo[t].type == GX_INDEX8 && pos < nbytes) {
                        u16 idx = data[pos++];
                        const u8* texArr = (const u8*)state->vtxArrays[GX_VA_TEX0 + t].data;
                        u8 texStride = state->vtxArrays[GX_VA_TEX0 + t].stride;
                        if (texArr && texStride > 0 && idx < 65535) {
                            rainfall::dl::readTexCoord(texArr, idx, texStride, texInfo[t].compType,
                                            texInfo[t].frac, texInfo[t].cnt, _texNativeEndianLocal, &tu, &tv);
                        }
                    } else if (texInfo[t].type == GX_INDEX16 && pos + 2 <= nbytes) {
                        u16 idx = rainfall::dl::readU16(data + pos);
                        pos += 2;
                        const u8* texArr = (const u8*)state->vtxArrays[GX_VA_TEX0 + t].data;
                        u8 texStride = state->vtxArrays[GX_VA_TEX0 + t].stride;
                        if (texArr && texStride > 0 && idx < 65535) {
                            rainfall::dl::readTexCoord(texArr, idx, texStride, texInfo[t].compType,
                                            texInfo[t].frac, texInfo[t].cnt, _texNativeEndianLocal, &tu, &tv);
                        }
                    } else if (texInfo[t].type == GX_DIRECT) {
                        GXCompType ct = texInfo[t].compType;
                        GXCompCnt tc = texInfo[t].cnt;
                        u8 tf = texInfo[t].frac;
                        int nc = (tc == GX_TEX_ST) ? 2 : 1;
                        const f32 tscale = (f32)(1 << tf);
                        if (ct == GX_S16 || ct == GX_U16) {
                            if (pos + nc * 2 <= nbytes) {
                                const bool isU16 = (ct == GX_U16);
                                u16 raw = rainfall::dl::readU16(data + pos);
                                tu = (isU16 ? (f32)raw : (f32)(s16)raw) / tscale;
                                pos += 2;
                                if (nc == 2) {
                                    raw = rainfall::dl::readU16(data + pos);
                                    tv = (isU16 ? (f32)raw : (f32)(s16)raw) / tscale;
                                    pos += 2;
                                }
                            }
                        } else if (ct == GX_S8 || ct == GX_U8) {
                            if (pos + nc <= nbytes) {
                                const bool isU8 = (ct == GX_U8);
                                tu = (isU8 ? (f32)data[pos] : (f32)(s8)data[pos]) / tscale;
                                pos++;
                                if (nc == 2) {
                                    tv = (isU8 ? (f32)data[pos] : (f32)(s8)data[pos]) / tscale;
                                    pos++;
                                }
                            }
                        } else {
                            if (pos + nc * 4 <= nbytes) {
                                tu = rainfall::dl::readF32(data + pos);
                                pos += 4;
                                if (nc == 2) {
                                    tv = rainfall::dl::readF32(data + pos);
                                    pos += 4;
                                }
                            }
                        }
                    }
                    if (out && t < 3) {
                        u32 texByteOff = (t < 2) ? (32 + t * 8) : 52;
                        float* tfp = (float*)(out + texByteOff);
                        tfp[0] = tu;
                        tfp[1] = tv;
                    }
                }
            }

            if (emitDraws && rainfall::gx::getDevice().GPUFrameData() && outVertCount > 0 && directWriteBuf) {
                if (needWiden && widenOutBuf) {
                    const u8* srcVerts = widenOutBuf + outVertCount * rainfall::gpu::kFixedVertexStride;
                    u32 emitted = 0;
                    if (primType == GX_POINTS) {
                        emitted = rainfall::widenPoints(*state, srcVerts, vertexCount,
                                                          state->pointSize6 / 6.0f, widenOutBuf);
                    } else {
                        emitted = rainfall::widenLines(*state, srcVerts, vertexCount, widenLineList,
                                                         state->lineWidth6 / 6.0f, widenOutBuf);
                    }
                    rainfall::dl::trimVertices(rainfall::gx::getDevice().GPUFrameData(), widenReserve, emitted);

                    if (emitted >= 3) {
                        const u8 savedPre = state->usePreTransformedPos;
                        state->usePreTransformedPos = 1;
                        rainfall::dl::setDirty(state, rainfall::gx::dirty::Tev);

                        const u32 outSize = emitted * rainfall::gpu::kFixedVertexStride;
                        if (captureTarget) {
                            if (directRingOffset < captureBaseOffset) {
                                rainfall::dl::s_dlCaptureInvalid = true;
                            } else {
                                rainfall::dl::CachedDraw& draw = captureTarget->draws.emplace_back();
                                draw.drawCommandIndex = thisDrawCommandIndex;
                                draw.vertCount = emitted;
                                draw.sdlPrim = 0;
                                draw.preTransformed = 1;
                                draw.vertexDataOffset = directRingOffset - captureBaseOffset;
                                draw.vertexDataSize = outSize;
                                captureTarget->vertexDataSize = draw.vertexDataOffset + outSize;
                            }
                        }
                        rainfall::draw::submitDraw(directRingOffset, emitted, 0);

                        state->usePreTransformedPos = savedPre;
                        rainfall::dl::setDirty(state, rainfall::gx::dirty::Tev);
                    }
                } else if (directCanBatch) {
                    u32* idst = (u32*)(rainfall::gx::getDevice().GPUFrameData()->cpuIndexBuffer + rainfall::dl::s_dlBatchIndexOffset) +
                                rainfall::dl::s_dlBatchIndexCount;
                    rainfall::gx::dlEmitIndices(idst, primType, vertexCount,
                                      rainfall::dl::s_dlBatchRingOffset / rainfall::gpu::kFixedVertexStride +
                                      rainfall::dl::s_dlBatchVertCount);
                    rainfall::dl::s_dlBatchVertCount += vertsToWrite;
                    rainfall::dl::s_dlBatchIndexCount += idxCount;
                } else if (directIsDirect) {
                    u32 outSize = vertsToWrite * rainfall::gpu::kFixedVertexStride;
                    if (sdlPrim == 0) {
                        u32 idxOff = 0;
                        u32* idst = rainfall::dl::allocIndices(rainfall::gx::getDevice().GPUFrameData(), idxCount, &idxOff);
                        if (idst) {
                            u32 baseAbs = directRingOffset / rainfall::gpu::kFixedVertexStride;
                            rainfall::gx::dlEmitIndices(idst, primType, vertexCount, baseAbs);
                            if (captureTarget) {
                                if (directRingOffset < captureBaseOffset) {
                                    rainfall::dl::s_dlCaptureInvalid = true;
                                } else {
                                    rainfall::dl::CachedDraw& draw = captureTarget->draws.emplace_back();
                                    draw.drawCommandIndex = thisDrawCommandIndex;
                                    draw.vertCount = vertsToWrite;
                                    draw.sdlPrim = sdlPrim;
                                    draw.vertexDataOffset = directRingOffset - captureBaseOffset;
                                    draw.vertexDataSize = outSize;
                                    draw.indexDataOffset = (u32)captureTarget->indexData.size();
                                    draw.indexCount = idxCount;
                                    const u32* isrc = (const u32*)(rainfall::gx::getDevice().GPUFrameData()->cpuIndexBuffer + idxOff);
                                    for (u32 k = 0; k < idxCount; k++) {
                                        captureTarget->indexData.push_back(isrc[k] - baseAbs);
                                    }
                                    captureTarget->vertexDataSize = draw.vertexDataOffset + outSize;
                                }
                            }
                            rainfall::draw::submitDrawIndexed(0, directRingOffset, vertsToWrite, idxOff, idxCount);
                        }
                    } else {
                        if (captureTarget) {
                            if (directRingOffset < captureBaseOffset) {
                                rainfall::dl::s_dlCaptureInvalid = true;
                            } else {
                                rainfall::dl::CachedDraw& draw = captureTarget->draws.emplace_back();
                                draw.drawCommandIndex = thisDrawCommandIndex;
                                draw.vertCount = vertsToWrite;
                                draw.sdlPrim = sdlPrim;
                                draw.vertexDataOffset = directRingOffset - captureBaseOffset;
                                draw.vertexDataSize = outSize;
                                captureTarget->vertexDataSize = draw.vertexDataOffset + outSize;
                            }
                        }
                        rainfall::draw::submitDraw(directRingOffset, vertsToWrite, sdlPrim);
                    }
                }
                stateChanged = false;
            }

            continue;
        }

        if (cmd != GX_NOP && rainfall::dl::s_dlBatchVertCount > 0) {
            if (emitDraws) rainfall::gx::dlFlushBatch(captureTarget, drawCommandIndex - 1);
            if (replayList && replayDrawIdx < replayList->draws.size()) {
                const rainfall::dl::CachedDraw& d = replayList->draws[replayDrawIdx++];
                rainfall::gx::dlReplayCachedDraw(replayList, d, replayBaseHandle, replayBaseOffset, usePersistent);
            }
            rainfall::dl::s_dlBatchVertCount = 0;
        }

        switch (cmd) {
        case GX_LOAD_CP_REG: {
            if (pos + 5 > nbytes)
                goto done;
            u8 cpAddr = data[pos];
            u32 cpVal = rainfall::dl::readU32(data + pos + 1);
            pos += 5;

            if (cpAddr == 0x50) {
                state->vtxDesc[GX_VA_PNMTXIDX] = (GXAttrType)((cpVal >> 0) & 0x1);
                state->vtxDesc[GX_VA_TEX0MTXIDX] = (GXAttrType)((cpVal >> 1) & 0x1);
                state->vtxDesc[GX_VA_TEX1MTXIDX] = (GXAttrType)((cpVal >> 2) & 0x1);
                state->vtxDesc[GX_VA_TEX2MTXIDX] = (GXAttrType)((cpVal >> 3) & 0x1);
                state->vtxDesc[GX_VA_TEX3MTXIDX] = (GXAttrType)((cpVal >> 4) & 0x1);
                state->vtxDesc[GX_VA_TEX4MTXIDX] = (GXAttrType)((cpVal >> 5) & 0x1);
                state->vtxDesc[GX_VA_TEX5MTXIDX] = (GXAttrType)((cpVal >> 6) & 0x1);
                state->vtxDesc[GX_VA_TEX6MTXIDX] = (GXAttrType)((cpVal >> 7) & 0x1);
                state->vtxDesc[GX_VA_TEX7MTXIDX] = (GXAttrType)((cpVal >> 8) & 0x1);
                state->vtxDesc[GX_VA_POS] = (GXAttrType)((cpVal >> 9) & 0x3);
                state->vtxDesc[GX_VA_NRM] = (GXAttrType)((cpVal >> 11) & 0x3);
                state->vtxDesc[GX_VA_CLR0] = (GXAttrType)((cpVal >> 13) & 0x3);
                state->vtxDesc[GX_VA_CLR1] = (GXAttrType)((cpVal >> 15) & 0x3);
            } else if (cpAddr == 0x60) {
                state->vtxDesc[GX_VA_TEX0] = (GXAttrType)((cpVal >> 0) & 0x3);
                state->vtxDesc[GX_VA_TEX1] = (GXAttrType)((cpVal >> 2) & 0x3);
                state->vtxDesc[GX_VA_TEX2] = (GXAttrType)((cpVal >> 4) & 0x3);
                state->vtxDesc[GX_VA_TEX3] = (GXAttrType)((cpVal >> 6) & 0x3);
                state->vtxDesc[GX_VA_TEX4] = (GXAttrType)((cpVal >> 8) & 0x3);
                state->vtxDesc[GX_VA_TEX5] = (GXAttrType)((cpVal >> 10) & 0x3);
                state->vtxDesc[GX_VA_TEX6] = (GXAttrType)((cpVal >> 12) & 0x3);
                state->vtxDesc[GX_VA_TEX7] = (GXAttrType)((cpVal >> 14) & 0x3);
            } else if (cpAddr >= 0x70 && cpAddr <= 0x77) {
                u8 vf = cpAddr - 0x70;
                state->vtxFmts[vf].attrs[GX_VA_POS].cnt = (GXCompCnt)((cpVal >> 0) & 0x1);
                state->vtxFmts[vf].attrs[GX_VA_POS].type = (GXCompType)((cpVal >> 1) & 0x7);
                state->vtxFmts[vf].attrs[GX_VA_POS].frac = (cpVal >> 4) & 0x1F;
                {
                    u32 nrmCntBit = (cpVal >> 9) & 0x1;
                    u32 nrmIdx3 = (cpVal >> 31) & 0x1;
                    if (nrmCntBit == 1 && nrmIdx3 == 1)
                        state->vtxFmts[vf].attrs[GX_VA_NRM].cnt = GX_NRM_NBT3;
                    else
                        state->vtxFmts[vf].attrs[GX_VA_NRM].cnt = (GXCompCnt)nrmCntBit;
                }
                state->vtxFmts[vf].attrs[GX_VA_NRM].type = (GXCompType)((cpVal >> 10) & 0x7);
                state->vtxFmts[vf].attrs[GX_VA_CLR0].cnt = (GXCompCnt)((cpVal >> 13) & 0x1);
                state->vtxFmts[vf].attrs[GX_VA_CLR0].type = (GXCompType)((cpVal >> 14) & 0x7);
                state->vtxFmts[vf].attrs[GX_VA_CLR1].cnt = (GXCompCnt)((cpVal >> 17) & 0x1);
                state->vtxFmts[vf].attrs[GX_VA_CLR1].type = (GXCompType)((cpVal >> 18) & 0x7);
                state->vtxFmts[vf].attrs[GX_VA_TEX0].cnt = (GXCompCnt)((cpVal >> 21) & 0x1);
                state->vtxFmts[vf].attrs[GX_VA_TEX0].type = (GXCompType)((cpVal >> 22) & 0x7);
                state->vtxFmts[vf].attrs[GX_VA_TEX0].frac = (cpVal >> 25) & 0x1F;
            } else if (cpAddr >= 0x80 && cpAddr <= 0x87) {
                u8 vf = cpAddr - 0x80;
                state->vtxFmts[vf].attrs[GX_VA_TEX1].cnt = (GXCompCnt)((cpVal >> 0) & 0x1);
                state->vtxFmts[vf].attrs[GX_VA_TEX1].type = (GXCompType)((cpVal >> 1) & 0x7);
                state->vtxFmts[vf].attrs[GX_VA_TEX1].frac = (cpVal >> 4) & 0x1F;
                state->vtxFmts[vf].attrs[GX_VA_TEX2].cnt = (GXCompCnt)((cpVal >> 9) & 0x1);
                state->vtxFmts[vf].attrs[GX_VA_TEX2].type = (GXCompType)((cpVal >> 10) & 0x7);
                state->vtxFmts[vf].attrs[GX_VA_TEX2].frac = (cpVal >> 13) & 0x1F;
                state->vtxFmts[vf].attrs[GX_VA_TEX3].cnt = (GXCompCnt)((cpVal >> 18) & 0x1);
                state->vtxFmts[vf].attrs[GX_VA_TEX3].type = (GXCompType)((cpVal >> 19) & 0x7);
                state->vtxFmts[vf].attrs[GX_VA_TEX3].frac = (cpVal >> 22) & 0x1F;
                state->vtxFmts[vf].attrs[GX_VA_TEX4].cnt = (GXCompCnt)((cpVal >> 27) & 0x1);
                state->vtxFmts[vf].attrs[GX_VA_TEX4].type = (GXCompType)((cpVal >> 28) & 0x7);
            } else if (cpAddr >= 0x90 && cpAddr <= 0x97) {
                u8 vf = cpAddr - 0x90;
                state->vtxFmts[vf].attrs[GX_VA_TEX4].frac = (cpVal >> 0) & 0x1F;
                state->vtxFmts[vf].attrs[GX_VA_TEX5].cnt = (GXCompCnt)((cpVal >> 5) & 0x1);
                state->vtxFmts[vf].attrs[GX_VA_TEX5].type = (GXCompType)((cpVal >> 6) & 0x7);
                state->vtxFmts[vf].attrs[GX_VA_TEX5].frac = (cpVal >> 9) & 0x1F;
                state->vtxFmts[vf].attrs[GX_VA_TEX6].cnt = (GXCompCnt)((cpVal >> 14) & 0x1);
                state->vtxFmts[vf].attrs[GX_VA_TEX6].type = (GXCompType)((cpVal >> 15) & 0x7);
                state->vtxFmts[vf].attrs[GX_VA_TEX6].frac = (cpVal >> 18) & 0x1F;
                state->vtxFmts[vf].attrs[GX_VA_TEX7].cnt = (GXCompCnt)((cpVal >> 23) & 0x1);
                state->vtxFmts[vf].attrs[GX_VA_TEX7].type = (GXCompType)((cpVal >> 24) & 0x7);
                state->vtxFmts[vf].attrs[GX_VA_TEX7].frac = (cpVal >> 27) & 0x1F;
            } else if (cpAddr == 0x30 || cpAddr == 0x40) {
                rainfall::dl::processCPCommand(state, cpAddr, cpVal);
            } else if (cpAddr >= 0xA0 && cpAddr <= 0xAB) {
                rainfall::dl::processCPCommand(state, cpAddr, cpVal);
            } else if (cpAddr >= 0xB0 && cpAddr <= 0xBB) {
                rainfall::dl::processCPCommand(state, cpAddr, cpVal);
            }
            break;
        }

        case GX_LOAD_XF_REG: {
            if (pos + 4 > nbytes)
                goto done;
            u32 header = rainfall::dl::readU32(data + pos);
            pos += 4;
            u32 count = ((header >> 16) & 0xFFFF) + 1;
            u32 xfAddr = header & 0xFFFF;
            if (pos + count * 4 > nbytes)
                goto done;
            const u8* xfData = data + pos;

            u32 xfDirty = 0;
            if (xfAddr <= 0x101A && xfAddr + count > 0x101F) {
                u32 words[6];
                for (u32 i = 0; i < 6; i++)
                    words[i] = rainfall::dl::readU32(xfData + (0x101A + i - xfAddr) * 4);
                rainfall::dl::applyViewportWords(state, words);
            }
            if (xfAddr <= 0x1020 && xfAddr + count > 0x1026) {
                u32 words[7];
                for (u32 i = 0; i < 7; i++)
                    words[i] = rainfall::dl::readU32(xfData + (0x1020 + i - xfAddr) * 4);
                rainfall::dl::applyProjectionWords(state, words);
            }
            for (u32 i = 0; i < count; i++) {
                u32 addr = xfAddr + i;
                u32 val = rainfall::dl::readU32(xfData + i * 4);

                if (addr == 0x1009) {
                    state->numChans = val & 0x3;
                    xfDirty |= rainfall::gx::dirty::Lighting;
                } else if (addr == 0x103F) {
                    state->numTexGens = val & 0xF;
                    xfDirty |= rainfall::gx::dirty::Texgen;
                } else if (addr >= 0x1040 && addr <= 0x1047) {
                    u32 idx = addr - 0x1040;
                    u32 projection = (val >> 1) & 0x1;
                    u32 texgentype = (val >> 4) & 0x7;
                    u32 sourcerow = (val >> 7) & 0x1F;

                    if (texgentype == 0) {
                        state->texCoordGens[idx].type = projection ? GX_TG_MTX3x4 : GX_TG_MTX2x4;
                    } else if (texgentype == 2 || texgentype == 3) {
                        state->texCoordGens[idx].type = GX_TG_SRTG;
                    }

                    GXTexGenSrc gxSrc;
                    switch (sourcerow) {
                    case 0:
                        gxSrc = GX_TG_POS;
                        break;
                    case 1:
                        gxSrc = GX_TG_NRM;
                        break;
                    case 2:
                        gxSrc = GX_TG_COLOR0;
                        break;
                    case 3:
                        gxSrc = GX_TG_BINRM;
                        break;
                    case 4:
                        gxSrc = GX_TG_TANGENT;
                        break;
                    default:
                        if (sourcerow >= 5 && sourcerow <= 12)
                            gxSrc = (GXTexGenSrc)(GX_TG_TEX0 + (sourcerow - 5));
                        else
                            gxSrc = GX_TG_TEX0;
                        break;
                    }
                    state->texCoordGens[idx].src = gxSrc;
                    xfDirty |= rainfall::gx::dirty::Texgen;
                } else if (addr >= 0x1050 && addr <= 0x1057) {
                    u32 idx = addr - 0x1050;
                    u32 ptIndex = val & 0x3F;
                    bool normalize = (val >> 8) & 1;
                    state->texCoordGens[idx].normalize = normalize ? GX_TRUE : GX_FALSE;
                    state->texCoordGens[idx].postMtx = (GXPTTexMtx)(GX_PTTEXMTX0 + ptIndex);
                    xfDirty |= rainfall::gx::dirty::Texgen;
                } else if (addr == 0x100A || addr == 0x100B) {
                    u32 idx = addr - 0x100A;
                    GXColor c;
                    c.r = (val >> 24) & 0xFF;
                    c.g = (val >> 16) & 0xFF;
                    c.b = (val >> 8) & 0xFF;
                    c.a = val & 0xFF;
                    state->chanAmbColor[idx * 2] = c;
                    state->chanAmbColor[idx * 2 + 1] = c;
                    xfDirty |= rainfall::gx::dirty::Lighting;
                } else if (addr == 0x100C || addr == 0x100D) {
                    u32 idx = addr - 0x100C;
                    GXColor c;
                    c.r = (val >> 24) & 0xFF;
                    c.g = (val >> 16) & 0xFF;
                    c.b = (val >> 8) & 0xFF;
                    c.a = val & 0xFF;
                    state->chanMatColor[idx * 2] = c;
                    state->chanMatColor[idx * 2 + 1] = c;
                    xfDirty |= rainfall::gx::dirty::Lighting;
                } else if (addr >= 0x0600 && addr <= 0x067F) {
                    u32 lightIdx = (addr - 0x0600) / 16;
                    u32 field = (addr - 0x0600) % 16;
                    if (lightIdx < 8) {
                        rainfall::LightState* ls = &state->lights[lightIdx];
                        f32 fval;
                        memcpy(&fval, &val, sizeof(f32));
                        switch (field) {
                        case 0x03: {
                            u8 cr = (val >> 24) & 0xFF;
                            u8 cg = (val >> 16) & 0xFF;
                            u8 cb = (val >> 8) & 0xFF;
                            u8 ca = val & 0xFF;
                            ls->color.r = cr / 255.0f;
                            ls->color.g = cg / 255.0f;
                            ls->color.b = cb / 255.0f;
                            ls->color.a = ca / 255.0f;
                            break;
                        }
                        case 0x04:
                            ls->a0 = fval;
                            break;
                        case 0x05:
                            ls->a1 = fval;
                            break;
                        case 0x06:
                            ls->a2 = fval;
                            break;
                        case 0x07:
                            ls->k0 = fval;
                            break;
                        case 0x08:
                            ls->k1 = fval;
                            break;
                        case 0x09:
                            ls->k2 = fval;
                            break;
                        case 0x0A:
                            ls->posX = fval;
                            break;
                        case 0x0B:
                            ls->posY = fval;
                            break;
                        case 0x0C:
                            ls->posZ = fval;
                            break;
                        case 0x0D:
                            ls->dirX = fval;
                            break;
                        case 0x0E:
                            ls->dirY = fval;
                            break;
                        case 0x0F:
                            ls->dirZ = fval;
                            break;
                        }
                        xfDirty |= rainfall::gx::dirty::Lighting;
                    }
                } else if (addr >= 0x100E && addr <= 0x1011) {
                    static const u32 xfToChanCtrl[] = {0, 2, 1, 3};
                    u32 ch = xfToChanCtrl[addr - 0x100E];
                    u8 matSrc = val & 0x1;
                    u8 enable = (val >> 1) & 0x1;
                    u8 lightMask0 = (val >> 2) & 0xF;
                    u8 ambSrc = (val >> 6) & 0x1;
                    u8 diffFn = (val >> 7) & 0x3;
                    u8 attnEnable = (val >> 9) & 0x1;
                    u8 attnSelect = (val >> 10) & 0x1;
                    u8 lightMask4 = (val >> 11) & 0xF;
                    state->channelConfig[ch].matSrc = (GXColorSrc)matSrc;
                    state->channelConfig[ch].ambSrc = (GXColorSrc)ambSrc;
                    state->channelConfig[ch].lightingEnabled = enable ? GX_TRUE : GX_FALSE;
                    state->channelConfig[ch].lightMask = lightMask0 | (lightMask4 << 4);
                    state->channelConfig[ch].diffFn = (GXDiffuseFn)diffFn;
                    if (!attnEnable) {
                        state->channelConfig[ch].attnFn = GX_AF_NONE;
                    } else if (attnSelect) {
                        state->channelConfig[ch].attnFn = GX_AF_SPOT;
                    } else {
                        state->channelConfig[ch].attnFn = GX_AF_SPEC;
                    }
                    xfDirty |= rainfall::gx::dirty::Lighting;
                } else if (addr == 0x1018) {
                    state->currentPnMtx = rainfall::uniforms::clampPnMtxIndex((val & 0x3F) / 3);
                    state->texCoordGens[0].mtx = (GXTexMtx)((val >> 6) & 0x3F);
                    state->texCoordGens[1].mtx = (GXTexMtx)((val >> 12) & 0x3F);
                    state->texCoordGens[2].mtx = (GXTexMtx)((val >> 18) & 0x3F);
                    state->texCoordGens[3].mtx = (GXTexMtx)((val >> 24) & 0x3F);
                    xfDirty |= rainfall::gx::dirty::Texgen;
                } else if (addr == 0x1019) {
                    state->texCoordGens[4].mtx = (GXTexMtx)(val & 0x3F);
                    state->texCoordGens[5].mtx = (GXTexMtx)((val >> 6) & 0x3F);
                    state->texCoordGens[6].mtx = (GXTexMtx)((val >> 12) & 0x3F);
                    state->texCoordGens[7].mtx = (GXTexMtx)((val >> 18) & 0x3F);
                    xfDirty |= rainfall::gx::dirty::Texgen;
                }

                rainfall::dl::applyXFWord(state, addr, val, &xfDirty);
            }
            if (xfDirty)
                rainfall::dl::setDirty(state, xfDirty);

            pos += count * 4;
            break;
        }

        case GX_LOAD_INDX_A:
        case GX_LOAD_INDX_B:
        case GX_LOAD_INDX_C:
        case GX_LOAD_INDX_D: {
            if (pos + 4 > nbytes)
                goto done;
            u32 reg = rainfall::dl::readU32(data + pos);
            pos += 4;
            GXAttr sourceArray = GX_POS_MTX_ARRAY;
            if (cmd == GX_LOAD_INDX_B)
                sourceArray = GX_NRM_MTX_ARRAY;
            else if (cmd == GX_LOAD_INDX_C)
                sourceArray = GX_TEX_MTX_ARRAY;
            else if (cmd == GX_LOAD_INDX_D)
                sourceArray = GX_LIGHT_ARRAY;
            if (!replayList) {
                rainfall::dl::applyIndexedXFLoad(state, sourceArray, reg);
            }
            break;
        }

        case GX_LOAD_BP_REG: {
            if (pos + 4 > nbytes)
                goto done;
            u32 bpVal = rainfall::dl::readU32(data + pos);
            pos += 4;
            u8 bpReg = bpVal >> 24;
            u32 bpData = bpVal & 0x00FFFFFF;

            static u32 s_bpMask = 0x00FFFFFF;
            if (bpReg == 0xFE) {
                s_bpMask = bpData;
                break;
            }
            u32 activeMask = s_bpMask;
            s_bpMask = 0x00FFFFFF;
            static u32 s_bpRegFile[256] = {0};
            static bool s_bpRegFileInit = false;
            if (!s_bpRegFileInit) {
                s_bpRegFile[0x41] = 0x18;
                s_bpRegFile[0x01] = 0x666666u;
                s_bpRegFile[0x02] = 0x666666u;
                s_bpRegFile[0x03] = 0x666666u;
                s_bpRegFile[0x04] = 0x666666u;
                s_bpRegFile[0x53] = 0x595000u;
                s_bpRegFile[0x54] = 0x000015u;
                s_bpRegFileInit = true;
            }
            u32 mergeBase = s_bpRegFile[bpReg];
            if (bpReg == 0x41) {
                mergeBase &= ~0x18u;
                if (state->colorUpdate) mergeBase |= 0x8u;
                if (state->alphaUpdate) mergeBase |= 0x10u;
            } else if (bpReg == 0x43) {
                mergeBase = (mergeBase & ~0x7Fu) |
                            ((u32)(state->pixel.fmt & 0x7u)) |
                            (((u32)(state->pixel.zFmt & 0x7u)) << 3) |
                            ((state->zCompLoc ? 1u : 0u) << 6);
            } else if (bpReg == 0x4F) {
                mergeBase = ((u32)state->clearColor.a << 8) | (u32)state->clearColor.r;
            } else if (bpReg == 0x50) {
                mergeBase = ((u32)state->clearColor.g << 8) | (u32)state->clearColor.b;
            } else if (bpReg == 0x51) {
                mergeBase = state->clearZ & 0x00FFFFFFu;
            }
            bpData = (mergeBase & ~activeMask) | (bpData & activeMask);
            s_bpRegFile[bpReg] = bpData;

            if (bpReg == 0x41) {
                bool blendEnable = (bpData >> 0) & 0x1;
                bool logicEnable = (bpData >> 1) & 0x1;
                bool colorUpdateEnable = (bpData >> 3) & 0x1;
                bool alphaUpdateEnable = (bpData >> 4) & 0x1;
                u8 dstFactor = (bpData >> 5) & 0x7;
                u8 srcFactor = (bpData >> 8) & 0x7;
                bool subtractMode = (bpData >> 11) & 0x1;
                u8 logicOp = (bpData >> 12) & 0xF;
                state->colorUpdate = colorUpdateEnable ? GX_TRUE : GX_FALSE;
                state->alphaUpdate = alphaUpdateEnable ? GX_TRUE : GX_FALSE;
                if (blendEnable) {
                    if (subtractMode) {
                        state->blend.mode = GX_BM_SUBTRACT;
                    } else {
                        state->blend.mode = GX_BM_BLEND;
                    }
                    state->blend.srcFactor = (GXBlendFactor)srcFactor;
                    state->blend.dstFactor = (GXBlendFactor)dstFactor;
                } else if (logicEnable) {
                    state->blend.mode = GX_BM_LOGIC;
                    state->blend.logicOp = (GXLogicOp)logicOp;
                } else {
                    state->blend.mode = GX_BM_NONE;
                }
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Blend);
            } else if (bpReg == 0x20 || bpReg == 0x21) {
                rainfall::dl::applyScissorReg(state, bpReg, bpData);
            } else if (bpReg == 0x59) {
                if (state == rainfall::gx::getDevice().SubmitState()) {
                    rainfall::gx::getDevice().GXSetScissorBoxOffset((s32)((bpData & 0x3FF) << 1) - 342,
                                                                    (s32)(((bpData >> 10) & 0x3FF) << 1) - 342);
                }
            } else if (bpReg == 0x22) {
                state->lineWidth6 = bpData & 0xFF;
                state->pointSize6 = (bpData >> 8) & 0xFF;
                state->lineTexOffset = (bpData >> 16) & 0x7;
                state->pointTexOffset = (bpData >> 19) & 0x7;
            } else if (bpReg == 0xF3) {
                state->alphaCompare.ref0 = bpData & 0xFF;
                state->alphaCompare.ref1 = (bpData >> 8) & 0xFF;
                state->alphaCompare.comp0 = (GXCompare)((bpData >> 16) & 0x7);
                state->alphaCompare.comp1 = (GXCompare)((bpData >> 19) & 0x7);
                state->alphaCompare.op = (GXAlphaOp)((bpData >> 22) & 0x3);
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Alpha);
            } else if (bpReg == 0x42) {
                state->dstAlphaEnabled = ((bpData >> 8) & 0x1) ? GX_TRUE : GX_FALSE;
                state->dstAlpha = bpData & 0xFF;
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Tev | rainfall::gx::dirty::Blend);
            } else if (bpReg == 0x40) {
                bool compareEnable = (bpData >> 0) & 0x1;
                u8 func = (bpData >> 1) & 0x7;
                bool writeEnable = (bpData >> 4) & 0x1;
                state->zMode.enable = compareEnable ? GX_TRUE : GX_FALSE;
                state->zMode.func = (GXCompare)func;
                state->zMode.updateEnable = writeEnable ? GX_TRUE : GX_FALSE;
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Zmode);
            } else if (bpReg == 0x43) {
                state->pixel.fmt = (u8)(bpData & 0x7u);
                state->pixel.zFmt = (u8)((bpData >> 3) & 0x7u);
                state->zCompLoc = ((bpData >> 6) & 0x1u) ? GX_TRUE : GX_FALSE;
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Ztex | rainfall::gx::dirty::Pixelfmt);
            } else if ((bpReg >= 0x01 && bpReg <= 0x04) || bpReg == 0x53 || bpReg == 0x54) {
                if (executeCopyOps && state == rainfall::gx::getDevice().SubmitState() && !GXIsDLRecording()) {
                    const bool aaOn = s_bpRegFile[0x01] != 0x666666u || s_bpRegFile[0x02] != 0x666666u ||
                                      s_bpRegFile[0x03] != 0x666666u || s_bpRegFile[0x04] != 0x666666u;
                    const bool vfOn = s_bpRegFile[0x53] != 0x595000u || s_bpRegFile[0x54] != 0x000015u;
                    rainfall::gx::getDevice().GXSetCopyFilter(aaOn ? GX_TRUE : GX_FALSE, nullptr,
                                                              vfOn ? GX_TRUE : GX_FALSE, nullptr);
                }
            } else if (bpReg == 0x4F) {
                state->clearColor.r = (u8)(bpData & 0xFFu);
                state->clearColor.a = (u8)((bpData >> 8) & 0xFFu);
                if (executeCopyOps && state == rainfall::gx::getDevice().SubmitState() && !GXIsDLRecording()) {
                    rainfall::gx::getDevice().GXSetCopyClear(state->clearColor, state->clearZ);
                }
            } else if (bpReg == 0x50) {
                state->clearColor.b = (u8)(bpData & 0xFFu);
                state->clearColor.g = (u8)((bpData >> 8) & 0xFFu);
                if (executeCopyOps && state == rainfall::gx::getDevice().SubmitState() && !GXIsDLRecording()) {
                    rainfall::gx::getDevice().GXSetCopyClear(state->clearColor, state->clearZ);
                }
            } else if (bpReg == 0x51) {
                state->clearZ = bpData & 0x00FFFFFFu;
                if (executeCopyOps && state == rainfall::gx::getDevice().SubmitState() && !GXIsDLRecording()) {
                    rainfall::gx::getDevice().GXSetCopyClear(state->clearColor, state->clearZ);
                }
            } else if (bpReg == 0x52) {
                if (executeCopyOps && ((bpData >> 14) & 1u) == 0 &&
                    state == rainfall::gx::getDevice().SubmitState() && !GXIsDLRecording()) {
                    void* dest = rainfall::gx::resolveDisplayListPointer(s_bpRegFile[0x4B]);
                    if (dest) {
                        const u16 srcX = (u16)(s_bpRegFile[0x49] & 0x3FFu);
                        const u16 srcY = (u16)((s_bpRegFile[0x49] >> 10) & 0x3FFu);
                        const u16 srcW = (u16)((s_bpRegFile[0x4A] & 0x3FFu) + 1u);
                        const u16 srcH = (u16)(((s_bpRegFile[0x4A] >> 10) & 0x3FFu) + 1u);
                        const u8 halfScale = (u8)((bpData >> 9) & 1u);
                        const u16 dstW = halfScale ? (u16)((srcW + 1u) >> 1) : srcW;
                        const u16 dstH = halfScale ? (u16)((srcH + 1u) >> 1) : srcH;
                        const GXBool clear = ((bpData >> 11) & 1u) ? GX_TRUE : GX_FALSE;
                        const u8 peTexFmt = (u8)(((bpData >> 4) & 7u) | (((bpData >> 3) & 1u) << 3));
                        const u8 intensity = (u8)((bpData >> 15) & 3u);
                        const bool isDepth = (state->pixel.fmt & 7u) == 3u;
                        const bool isCtf = rainfall::gx::decodeCopyTexIsCtf(peTexFmt, intensity, isDepth);
                        rainfall::gx::getDevice().ExecuteDisplayListEfbCopy(
                            dest, srcX, srcY, srcW, srcH, dstW, dstH,
                            isDepth ? 1 : 0, isCtf ? 1 : 0, clear);
                    }
                }
            } else if (bpReg == 0xF4) {
                state->zTexture.bias = bpData & 0xFFFFFF;
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Ztex);
            } else if (bpReg == 0xF5) {
                static const GXTexFmt zTexFmts[] = {
                    GX_TF_Z8, GX_TF_Z16, GX_TF_Z24X8, GX_TF_Z24X8,
                };
                u8 type = bpData & 0x3;
                state->zTexture.fmt = zTexFmts[type];
                state->zTexture.op = (GXZTexOp)((bpData >> 2) & 0x3);
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Ztex);
            } else if ((bpReg >= 0x80 && bpReg <= 0x83) || (bpReg >= 0xA0 && bpReg <= 0xA3)) {
                u32 texIdx = (bpReg >= 0xA0) ? (bpReg - 0xA0) + 4 : (bpReg - 0x80);
                static const u8 hw2gxFilter[] = {0, 2, 4, 0, 1, 3, 5, 0};
                u8 ws = (u8)(bpData & 0x3);
                u8 wt = (u8)((bpData >> 2) & 0x3);
                u8 mag = (u8)((bpData >> 4) & 0x1 ? GX_LINEAR : GX_NEAR);
                u8 min = hw2gxFilter[(bpData >> 5) & 0x7];
                s8 lodBiasFixed = (s8)((bpData >> 9) & 0xFF);
                f32 lodBias = (f32)lodBiasFixed / 32.0f;
                if (texIdx < GX_MAX_TEXMAP) {
                    state->textures[texIdx].wrapS = (GXTexWrapMode)ws;
                    state->textures[texIdx].wrapT = (GXTexWrapMode)wt;
                    state->textures[texIdx].magFilter = (GXTexFilter)mag;
                    state->textures[texIdx].minFilter = (GXTexFilter)min;
                    state->textures[texIdx].lodBias = lodBias;
                }
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Texture);
            } else if ((bpReg >= 0x84 && bpReg <= 0x87) || (bpReg >= 0xA4 && bpReg <= 0xA7)) {
                u32 texIdx = (bpReg >= 0xA4) ? (bpReg - 0xA4) + 4 : (bpReg - 0x84);
                u8 minLodFixed = (u8)(bpData & 0xFF);
                u8 maxLodFixed = (u8)((bpData >> 8) & 0xFF);
                if (texIdx < GX_MAX_TEXMAP) {
                    state->textures[texIdx].minLOD = (f32)minLodFixed / 16.0f;
                    state->textures[texIdx].maxLOD = (f32)maxLodFixed / 16.0f;
                }
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Texture);
            } else if (bpReg >= 0x94 && bpReg <= 0x97) {
                rainfall::gx::resolveDisplayListTexture(state, bpReg - 0x94, bpData << 5);
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Texture);
            } else if (bpReg >= 0xB4 && bpReg <= 0xB7) {
                rainfall::gx::resolveDisplayListTexture(state, (bpReg - 0xB4) + 4,
                                            bpData << 5);
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Texture);
            } else if (bpReg >= 0x88 && bpReg <= 0x8B) {
                u32 texIdx = bpReg - 0x88;
                u16 width = (bpData & 0x3FF) + 1;
                u16 height = ((bpData >> 10) & 0x3FF) + 1;
                u8 format = (bpData >> 20) & 0x0F;
                if (texIdx < GX_MAX_TEXMAP) {
                    state->textures[texIdx].width = width;
                    state->textures[texIdx].height = height;
                    state->textures[texIdx].format = (GXTexFmt)format;
                    if (state->textures[texIdx].data)
                        state->textures[texIdx].valid = GX_TRUE;
                }
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Texture);
            } else if (bpReg >= 0xA8 && bpReg <= 0xAB) {
                u32 texIdx = (bpReg - 0xA8) + 4;
                u16 width = (bpData & 0x3FF) + 1;
                u16 height = ((bpData >> 10) & 0x3FF) + 1;
                u8 format = (bpData >> 20) & 0x0F;
                if (texIdx < GX_MAX_TEXMAP) {
                    state->textures[texIdx].width = width;
                    state->textures[texIdx].height = height;
                    state->textures[texIdx].format = (GXTexFmt)format;
                    if (state->textures[texIdx].data)
                        state->textures[texIdx].valid = GX_TRUE;
                }
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Texture);
            } else if (bpReg == 0x00) {
                u8 numTexGens = bpData & 0xF;
                u8 numChans = (bpData >> 4) & 0x7;
                u8 numTevStages = ((bpData >> 10) & 0xF) + 1;
                u8 hwCullMode = (bpData >> 14) & 0x3;
                u8 numIndStages = (bpData >> 16) & 0x7;
                GXCullMode cullMode;
                switch (hwCullMode) {
                case 0:
                    cullMode = GX_CULL_NONE;
                    break;
                case 1:
                    cullMode = GX_CULL_BACK;
                    break;
                case 2:
                    cullMode = GX_CULL_FRONT;
                    break;
                case 3:
                    cullMode = GX_CULL_ALL;
                    break;
                default:
                    cullMode = GX_CULL_NONE;
                    break;
                }
                state->numTexGens = numTexGens;
                state->numChans = numChans;
                state->numTevStages = numTevStages;
                state->cullMode = cullMode;
                state->numIndStages = numIndStages;
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Tev | rainfall::gx::dirty::Texgen | rainfall::gx::dirty::Lighting |
                                        rainfall::gx::dirty::Cull | rainfall::gx::dirty::Indirect);
            } else if (bpReg >= 0x30 && bpReg <= 0x3F) {
                const u32 coord = (bpReg - 0x30) >> 1;
                rainfall::TexCoordScale& sc = state->texCoordScales[coord];
                const u16 size = (u16)((bpData & 0xFFFF) + 1);
                if (bpReg & 1)
                    sc.scaleT = size;
                else
                    sc.scaleS = size;
                if (drawCommandIndex > 0) {
                    sc.hwActive = 2;
                } else {
                    if (sc.hwActive == 0)
                        sc.hwActive = 1;
                    suWrittenMask |= (u8)(1u << (coord & 7));
                }
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Indirect | rainfall::gx::dirty::Texgen);
            } else if (bpReg >= 0x28 && bpReg <= 0x2F) {
                u32 trefIdx = bpReg - 0x28;
                u32 evenStage = trefIdx * 2;
                u32 oddStage = evenStage + 1;

                if (evenStage < GX_MAX_TEVSTAGE) {
                    u8 texMap = bpData & 0x7;
                    u8 texCoord = (bpData >> 3) & 0x7;
                    bool texEnable = (bpData >> 6) & 0x1;
                    u8 colorChan = (bpData >> 7) & 0x7;
                    state->tevStages[evenStage].texMapId =
                        texEnable ? (GXTexMapID)texMap : GX_TEXMAP_NULL;
                    state->tevStages[evenStage].texCoordId = (GXTexCoordID)texCoord;
                    GXChannelID chanId;
                    if (colorChan == 0)
                        chanId = GX_COLOR0A0;
                    else if (colorChan == 1)
                        chanId = GX_COLOR1A1;
                    else
                        chanId = GX_COLOR_NULL;
                    state->tevStages[evenStage].channelId = chanId;
                }
                if (oddStage < GX_MAX_TEVSTAGE) {
                    u8 texMap = (bpData >> 12) & 0x7;
                    u8 texCoord = (bpData >> 15) & 0x7;
                    bool texEnable = (bpData >> 18) & 0x1;
                    u8 colorChan = (bpData >> 19) & 0x7;
                    state->tevStages[oddStage].texMapId =
                        texEnable ? (GXTexMapID)texMap : GX_TEXMAP_NULL;
                    state->tevStages[oddStage].texCoordId = (GXTexCoordID)texCoord;
                    GXChannelID chanId;
                    if (colorChan == 0)
                        chanId = GX_COLOR0A0;
                    else if (colorChan == 1)
                        chanId = GX_COLOR1A1;
                    else
                        chanId = GX_COLOR_NULL;
                    state->tevStages[oddStage].channelId = chanId;
                }
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Tev);
            } else if (bpReg >= 0xC0 && bpReg <= 0xDF) {
                bool isAlpha = (bpReg & 1);
                u32 stage = (bpReg - 0xC0) / 2;
                if (stage < GX_MAX_TEVSTAGE) {
                    if (!isAlpha) {
                        state->tevStages[stage].colorIn.d = (GXTevColorArg)(bpData & 0xF);
                        state->tevStages[stage].colorIn.c = (GXTevColorArg)((bpData >> 4) & 0xF);
                        state->tevStages[stage].colorIn.b = (GXTevColorArg)((bpData >> 8) & 0xF);
                        state->tevStages[stage].colorIn.a = (GXTevColorArg)((bpData >> 12) & 0xF);
                        u8 bias = (bpData >> 16) & 0x3;
                        u8 op = (bpData >> 18) & 0x1;
                        u8 clamp = (bpData >> 19) & 0x1;
                        u8 scale = (bpData >> 20) & 0x3;
                        u8 dest = (bpData >> 22) & 0x3;
                        if (bias == 3) {
                            state->tevStages[stage].colorOp.op =
                                (GXTevOp)(GX_TEV_COMP_R8_GT + scale * 2 + op);
                            state->tevStages[stage].colorOp.bias = GX_TB_ZERO;
                            state->tevStages[stage].colorOp.scale = GX_CS_SCALE_1;
                        } else {
                            state->tevStages[stage].colorOp.op = (GXTevOp)op;
                            state->tevStages[stage].colorOp.bias = (GXTevBias)bias;
                            state->tevStages[stage].colorOp.scale = (GXTevScale)scale;
                        }
                        state->tevStages[stage].colorOp.clamp = (GXBool)clamp;
                        state->tevStages[stage].colorOp.outReg = (GXTevRegID)dest;
                    } else {
                        state->tevStages[stage].rasSwap = (GXTevSwapSel)(bpData & 0x3);
                        state->tevStages[stage].texSwap = (GXTevSwapSel)((bpData >> 2) & 0x3);
                        state->tevStages[stage].alphaIn.d = (GXTevAlphaArg)((bpData >> 4) & 0x7);
                        state->tevStages[stage].alphaIn.c = (GXTevAlphaArg)((bpData >> 7) & 0x7);
                        state->tevStages[stage].alphaIn.b = (GXTevAlphaArg)((bpData >> 10) & 0x7);
                        state->tevStages[stage].alphaIn.a = (GXTevAlphaArg)((bpData >> 13) & 0x7);
                        u8 bias = (bpData >> 16) & 0x3;
                        u8 op = (bpData >> 18) & 0x1;
                        u8 clamp = (bpData >> 19) & 0x1;
                        u8 scale = (bpData >> 20) & 0x3;
                        u8 dest = (bpData >> 22) & 0x3;
                        if (bias == 3) {
                            state->tevStages[stage].alphaOp.op =
                                (GXTevOp)(GX_TEV_COMP_R8_GT + scale * 2 + op);
                            state->tevStages[stage].alphaOp.bias = GX_TB_ZERO;
                            state->tevStages[stage].alphaOp.scale = GX_CS_SCALE_1;
                        } else {
                            state->tevStages[stage].alphaOp.op = (GXTevOp)op;
                            state->tevStages[stage].alphaOp.bias = (GXTevBias)bias;
                            state->tevStages[stage].alphaOp.scale = (GXTevScale)scale;
                        }
                        state->tevStages[stage].alphaOp.clamp = (GXBool)clamp;
                        state->tevStages[stage].alphaOp.outReg = (GXTevRegID)dest;
                    }
                }
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Tev);
            } else if (bpReg >= 0xE0 && bpReg <= 0xE7) {
                bool isHigh = (bpReg & 1);
                u32 regIdx = (bpReg - 0xE0) / 2;
                u8 type = (bpData >> 23) & 0x1;
                u16 lo = bpData & 0x7FF;
                u16 hi = (bpData >> 12) & 0x7FF;
                if (type == 0) {
                    s16 loS16 = (s16)((lo & 0x400) ? (lo | 0xF800) : lo);
                    s16 hiS16 = (s16)((hi & 0x400) ? (hi | 0xF800) : hi);
                    if (regIdx < GX_MAX_TEVREG &&
                        !(regIdx == 2 && rainfall::dl::s_skipDisplayListTevColorReg1)) {
                        if (!isHigh) {
                            state->tevRegs[regIdx].r = loS16;
                            state->tevRegs[regIdx].a = hiS16;
                        } else {
                            state->tevRegs[regIdx].b = loS16;
                            state->tevRegs[regIdx].g = hiS16;
                        }
                    }
                } else {
                    u8 loVal = (u8)(lo > 255 ? 255 : lo);
                    u8 hiVal = (u8)(hi > 255 ? 255 : hi);
                    if (regIdx < GX_MAX_KCOLOR) {
                        if (!isHigh) {
                            state->tevKColors[regIdx].r = loVal;
                            state->tevKColors[regIdx].a = hiVal;
                        } else {
                            state->tevKColors[regIdx].b = loVal;
                            state->tevKColors[regIdx].g = hiVal;
                        }
                    }
                }
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Tev);
            } else if (bpReg >= 0xE8 && bpReg <= 0xED) {
                if (bpReg == 0xE8) {
                    const u16 hwCenter = (u16)(bpData & 0x3FF);
                    state->fog.rangeAdjCenter = hwCenter >= 342 ? (u16)(hwCenter - 342) : 0;
                    state->fog.rangeAdjEnable = ((bpData >> 10) & 1) ? GX_TRUE : GX_FALSE;
                } else {
                    const u32 pairIdx = bpReg - 0xE9;
                    state->fog.rangeAdjTable[pairIdx * 2] = (u16)(bpData & 0xFFF);
                    state->fog.rangeAdjTable[pairIdx * 2 + 1] = (u16)((bpData >> 12) & 0xFFF);
                }
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Fog);
            } else if (bpReg >= 0xEE && bpReg <= 0xF2) {
                static u32 fogHW_a = 0, fogHW_bm = 0, fogHW_bexp = 0;
                switch (bpReg) {
                case 0xEE:
                    fogHW_a = bpData & 0xFFFFF;
                    break;
                case 0xEF:
                    fogHW_bm = bpData & 0x7FFFFF;
                    break;
                case 0xF0:
                    fogHW_bexp = bpData & 0xFF;
                    break;
                case 0xF1: {
                    u32 fogHW_c = bpData & 0xFFFFF;
                    u8 fsel = (bpData >> 21) & 0x7;
                    const bool fogOrtho = ((bpData >> 20) & 1) != 0;
                    state->fog.type = (GXFogType)(fsel != 0 && fogOrtho ? (fsel | 8) : fsel);
                    u32 a_hex = (fogHW_a & 0xFFFFF) << 12;
                    u32 c_hex = (fogHW_c & 0xFFFFF) << 12;
                    f32 A_f, C_f;
                    memcpy(&A_f, &a_hex, sizeof(f32));
                    memcpy(&C_f, &c_hex, sizeof(f32));
                    f32 B_mant = (f32)fogHW_bm / 8388638.0f;
                    f32 scaleA = (f32)(1u << (fogHW_bexp & 0x1F));
                    f32 scaleB = (fogHW_bexp > 0) ? (f32)(1u << ((fogHW_bexp - 1) & 0x1F)) : 0.5f;
                    if (fogOrtho)
                        rainfall::dl::setFogCoefs(A_f, 0.0f, C_f);
                    else
                        rainfall::dl::setFogCoefs(A_f * scaleA, B_mant * scaleB, C_f);
                    rainfall::dl::setDirty(state, rainfall::gx::dirty::Fog);
                    break;
                }
                case 0xF2:
                    state->fog.color.r = ((bpData >> 16) & 0xFF) / 255.0f;
                    state->fog.color.g = ((bpData >> 8) & 0xFF) / 255.0f;
                    state->fog.color.b = (bpData & 0xFF) / 255.0f;
                    rainfall::dl::setDirty(state, rainfall::gx::dirty::Fog);
                    break;
                }
            } else if (bpReg >= 0xF6 && bpReg <= 0xFD) {
                u32 kselIdx = bpReg - 0xF6;
                u32 evenStage = kselIdx * 2;
                u32 oddStage = evenStage + 1;
                u8 kcSel0 = (bpData >> 4) & 0x1F;
                u8 kaSel0 = (bpData >> 9) & 0x1F;
                u8 kcSel1 = (bpData >> 14) & 0x1F;
                u8 kaSel1 = (bpData >> 19) & 0x1F;
                if (evenStage < GX_MAX_TEVSTAGE) {
                    state->tevStages[evenStage].kcSel = (GXTevKColorSel)kcSel0;
                    state->tevStages[evenStage].kaSel = (GXTevKAlphaSel)kaSel0;
                }
                if (oddStage < GX_MAX_TEVSTAGE) {
                    state->tevStages[oddStage].kcSel = (GXTevKColorSel)kcSel1;
                    state->tevStages[oddStage].kaSel = (GXTevKAlphaSel)kaSel1;
                }
                u32 tableIdx = kselIdx / 2;
                if (tableIdx < GX_MAX_TEVSWAP) {
                    u8 swapA = bpData & 0x3;
                    u8 swapB = (bpData >> 2) & 0x3;
                    if ((kselIdx & 1) == 0) {
                        state->tevSwapTable[tableIdx].red = (GXTevColorChan)swapA;
                        state->tevSwapTable[tableIdx].green = (GXTevColorChan)swapB;
                    } else {
                        state->tevSwapTable[tableIdx].blue = (GXTevColorChan)swapA;
                        state->tevSwapTable[tableIdx].alpha = (GXTevColorChan)swapB;
                    }
                }
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Tev);
            } else if (bpReg >= 0x10 && bpReg <= 0x1F) {
                u32 stageIdx = bpReg - 0x10;
                if (stageIdx < GX_MAX_TEVSTAGE) {
                    u8 indStage = bpData & 0x3;
                    u8 fmt = (bpData >> 2) & 0x3;
                    u8 bias = (bpData >> 4) & 0x7;
                    u8 alphaSelect = (bpData >> 7) & 0x3;
                    u8 mtxId = (bpData >> 9) & 0xF;
                    u8 wrapS = (bpData >> 13) & 0x7;
                    u8 wrapT = (bpData >> 16) & 0x7;
                    u8 utcLod = (bpData >> 19) & 0x1;
                    u8 addPrev = (bpData >> 20) & 0x1;
                    state->tevStages[stageIdx].indTexStage = (GXIndTexStageID)indStage;
                    state->tevStages[stageIdx].indTexFormat = (GXIndTexFormat)fmt;
                    state->tevStages[stageIdx].indTexBiasSel = (GXIndTexBiasSel)bias;
                    state->tevStages[stageIdx].indTexAlphaSel = (GXIndTexAlphaSel)alphaSelect;
                    state->tevStages[stageIdx].indTexMtxId = (GXIndTexMtxID)mtxId;
                    state->tevStages[stageIdx].indTexWrapS = (GXIndTexWrap)wrapS;
                    state->tevStages[stageIdx].indTexWrapT = (GXIndTexWrap)wrapT;
                    state->tevStages[stageIdx].indTexUseOrigLOD = utcLod ? GX_TRUE : GX_FALSE;
                    state->tevStages[stageIdx].indTexAddPrev = addPrev ? GX_TRUE : GX_FALSE;
                }
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Indirect);
            } else if (bpReg == 0x27) {
                if (0 < GX_MAX_INDTEXSTAGE) {
                    state->indStages[0].texMapId = (GXTexMapID)(bpData & 0x7);
                    state->indStages[0].texCoordId = (GXTexCoordID)((bpData >> 3) & 0x7);
                }
                if (1 < GX_MAX_INDTEXSTAGE) {
                    state->indStages[1].texMapId = (GXTexMapID)((bpData >> 6) & 0x7);
                    state->indStages[1].texCoordId = (GXTexCoordID)((bpData >> 9) & 0x7);
                }
                if (2 < GX_MAX_INDTEXSTAGE) {
                    state->indStages[2].texMapId = (GXTexMapID)((bpData >> 12) & 0x7);
                    state->indStages[2].texCoordId = (GXTexCoordID)((bpData >> 15) & 0x7);
                }
                if (3 < GX_MAX_INDTEXSTAGE) {
                    state->indStages[3].texMapId = (GXTexMapID)((bpData >> 18) & 0x7);
                    state->indStages[3].texCoordId = (GXTexCoordID)((bpData >> 21) & 0x7);
                }
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Indirect);
            } else if (bpReg == 0x25 || bpReg == 0x26) {
                u32 baseStage = (bpReg - 0x25) * 2;
                if (baseStage < GX_MAX_INDTEXSTAGE) {
                    state->indStages[baseStage].scaleS = (GXIndTexScale)(bpData & 0xF);
                    state->indStages[baseStage].scaleT = (GXIndTexScale)((bpData >> 4) & 0xF);
                }
                if (baseStage + 1 < GX_MAX_INDTEXSTAGE) {
                    state->indStages[baseStage + 1].scaleS = (GXIndTexScale)((bpData >> 8) & 0xF);
                    state->indStages[baseStage + 1].scaleT = (GXIndTexScale)((bpData >> 12) & 0xF);
                }
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Indirect);
            } else if (bpReg >= 0x06 && bpReg <= 0x0E) {
                u32 mtxIdx = (bpReg - 0x06) / 3;
                u32 colIdx = (bpReg - 0x06) % 3;
                s32 row0val = bpData & 0x7FF;
                s32 row1val = (bpData >> 11) & 0x7FF;
                u8 scaleBits = (bpData >> 22) & 0x3;
                if (row0val & 0x400)
                    row0val |= 0xFFFFF800;
                if (row1val & 0x400)
                    row1val |= 0xFFFFF800;
                if (mtxIdx < 3) {
                    state->indTexMtx[mtxIdx].mtx[0][colIdx] = row0val / 1024.0f;
                    state->indTexMtx[mtxIdx].mtx[1][colIdx] = row1val / 1024.0f;
                    u32 shift = colIdx * 2;
                    u8 raw = state->indTexMtx[mtxIdx].adjScaleRaw;
                    raw = (raw & ~(3u << shift)) | (scaleBits << shift);
                    state->indTexMtx[mtxIdx].adjScaleRaw = raw;
                    state->indTexMtx[mtxIdx].scaleExp = (s8)((raw & 0x1F) - 17);
                }
                rainfall::dl::setDirty(state, rainfall::gx::dirty::Indirect);
            }
            break;
        }

        default:
            goto done;
        }
        stateChanged = true;
        if (captureTarget && (drawCommandIndex > 0 || cmd == GX_LOAD_BP_REG || cmd == GX_LOAD_XF_REG))
            captureTarget->interDrawState = true;
    }

done:
    if (emitDraws) rainfall::gx::dlFlushBatch(captureTarget, drawCommandIndex - 1);
    if (replayList && rainfall::dl::s_dlBatchVertCount > 0 && replayDrawIdx < replayList->draws.size()) {
        const rainfall::dl::CachedDraw& d = replayList->draws[replayDrawIdx++];
        rainfall::gx::dlReplayCachedDraw(replayList, d, replayBaseHandle, replayBaseOffset, usePersistent);
        rainfall::dl::s_dlBatchVertCount = 0;
    }
    return;
}

void replayDisplayListStateOnly(const void* list, u32 nbytes) {
    rainfall::gx::parseDisplayListInternal(list, nbytes, false, nullptr, 0, 0, false, false);
}

void replayDisplayListStateOnlyEx(rainfall::gx::State* state, GXBool nativeEndian, const void* list,
                                      u32 nbytes) {
    rainfall::gx::State* prevState = rainfall::dl::s_dlReplayStateOverride;
    GXBool prevNativeEndianValid = rainfall::dl::s_dlReplayNativeEndianOverrideValid;
    GXBool prevNativeEndian = rainfall::dl::s_dlReplayNativeEndianOverride;

    rainfall::dl::s_dlReplayStateOverride = state;
    rainfall::dl::s_dlReplayNativeEndianOverrideValid = GX_TRUE;
    rainfall::dl::s_dlReplayNativeEndianOverride = nativeEndian;
    rainfall::gx::parseDisplayListInternal(list, nbytes, false, nullptr, 0, 0, false, false);
    rainfall::dl::s_dlReplayStateOverride = prevState;
    rainfall::dl::s_dlReplayNativeEndianOverrideValid = prevNativeEndianValid;
    rainfall::dl::s_dlReplayNativeEndianOverride = prevNativeEndian;
}
} // namespace rainfall::gx


namespace rainfall::dl {
static constexpr size_t RF_DL_CACHE_MAX_ENTRIES = 4000;

} // namespace rainfall::dl

#ifdef __GNUC__
__attribute__((hot))
#endif
void GXCallDisplayList(const void* list, u32 nbytes) {
    if (!list || nbytes == 0) return;

    rainfall::gx::dlFlushBatch(nullptr, 0);

    if (rainfall::dl::s_dlCache.entries.size() >= rainfall::dl::RF_DL_CACHE_MAX_ENTRIES) {
        rainfall::dl::cacheClear();
    }

    rainfall::gx::State* state = rainfall::dl::getState();

    if (rainfall::dl::hasDynamicVertexArrays(state)) {
        rainfall::gx::parseDisplayListInternal(list, nbytes, true);
        return;
    }

    rainfall::dl::CacheKey key = { list, nbytes, rainfall::dl::hashVertexDecodeState(state) };
    const u64 arrayStamp = rainfall::dl::arrayWriteStamp(state);

    auto it = rainfall::dl::s_dlCache.entries.find(key);
    if (it != rainfall::dl::s_dlCache.entries.end() && it->second.arrayStamp != arrayStamp) {
        free(it->second.vertexData);
        rainfall::dl::s_dlCache.entries.erase(it);
        rainfall::dl::g_rfDLCacheGeneration++;
        it = rainfall::dl::s_dlCache.entries.end();
    }
    if (it != rainfall::dl::s_dlCache.entries.end()) {
        rainfall::dl::CachedList& entry = it->second;
        if (entry.draws.empty()) {
            rainfall::gx::parseDisplayListInternal(list, nbytes, false);
            return;
        }

        u64 baseHandle = 0;
        u32 baseOffset = 0;
        const bool usePersistent = ensurePersistentVertices(entry);

        if (usePersistent) {
            baseHandle = entry.persistentVertexHandle;
            baseOffset = entry.persistentVertexOffset;
        } else {
            if (!entry.vertexData || entry.vertexDataSize == 0) {
                rainfall::gx::parseDisplayListInternal(list, nbytes, false);
                return;
            }
            u32 totalVerts = entry.vertexDataSize / rainfall::gpu::kFixedVertexStride;
            u8* dst = rainfall::dl::allocVertices(rainfall::gx::getDevice().GPUFrameData(), totalVerts, &baseOffset);
            if (!dst) {
                rainfall::gx::parseDisplayListInternal(list, nbytes, false);
                return;
            }
            memcpy(dst, entry.vertexData, entry.vertexDataSize);
        }

        rainfall::dl::g_rfDLReplayCpuBase = entry.vertexData;
        rainfall::dl::g_rfDLReplayCpuHandle = baseHandle;
        rainfall::dl::g_rfDLReplayCpuBaseOffset = baseOffset;
        if (nbytes < 1024 || entry.interDrawState) {
            rainfall::gx::parseDisplayListInternal(list, nbytes, false, &entry,
                                         baseHandle, baseOffset, usePersistent);
        } else {
            for (const rainfall::dl::CachedDraw& d : entry.draws) {
                rainfall::gx::dlReplayCachedDraw(&entry, d, baseHandle, baseOffset, usePersistent);
            }
        }
        rainfall::dl::g_rfDLReplayCpuBase = nullptr;
        rainfall::dl::g_rfDLReplayCpuHandle = 0;
        rainfall::dl::g_rfDLReplayCpuBaseOffset = 0;
        return;
    }

    if (captureBlockedThisFrame(key)) {
        rainfall::gx::parseDisplayListInternal(list, nbytes, false);
        return;
    }

    rainfall::dl::CachedList entry = {};
    u32 reserveDraws = nbytes / 96u;
    if (reserveDraws < 8) reserveDraws = 8;
    entry.draws.reserve(reserveDraws);

    rainfall::dl::s_dlCapture.capturing = true;
    rainfall::dl::s_dlCapture.target = &entry;
    rainfall::dl::s_dlCapture.vertexBaseOffset = rainfall::gx::getDevice().GPUFrameData() ? rainfall::gx::getDevice().GPUFrameData()->cpuWriteOffset : 0;
    rainfall::dl::s_dlCaptureSawDraw = false;
    rainfall::dl::s_dlCaptureInvalid = false;
    {
        rainfall::PhaseScope phaseScope(RF_PHASE_DL_CAPTURE, "displist-capture");
        rainfall::gx::parseDisplayListInternal(list, nbytes, true);
    }
    u32 capturedVertexBaseOffset = rainfall::dl::s_dlCapture.vertexBaseOffset;

    rainfall::dl::s_dlCapture.capturing = false;

    if (rainfall::dl::s_dlCaptureInvalid || (entry.draws.empty() && rainfall::dl::s_dlCaptureSawDraw)) {
        noteCaptureFailed(key);
        return;
    }

    if (!entry.draws.empty()) {
        if (entry.vertexDataSize == 0 || !rainfall::gx::getDevice().GPUFrameData() ||
            capturedVertexBaseOffset + entry.vertexDataSize > rainfall::gx::getDevice().GPUFrameData()->cpuWriteOffset) {
            noteCaptureFailed(key);
            return;
        }
        entry.vertexData = static_cast<u8 *>(malloc(entry.vertexDataSize));
        if (!entry.vertexData) {
            noteCaptureFailed(key);
            return;
        }
        memcpy(entry.vertexData,
               rainfall::gx::getDevice().GPUFrameData()->cpuBuffer + capturedVertexBaseOffset,
               entry.vertexDataSize);
        ensurePersistentVertices(entry);
    }

    if (!entry.draws.empty() && entry.vertexDataSize > 0 && !entry.vertexData)
        return;

    noteCaptureSettled(key);
    entry.keyDecodeStateHash = key.decodeStateHash;
    entry.arrayStamp = arrayStamp;
    rainfall::dl::s_dlCache.entries[key] = entry;
}

#ifdef __GNUC__
__attribute__((hot))
#endif
void GXCallDisplayListFast(const void* list, u32 nbytes, void** cachePtr, u32* cacheGen) {
    if (!list || nbytes == 0) return;

    rainfall::gx::dlFlushBatch(nullptr, 0);

    if (rainfall::dl::s_dlCache.entries.size() >= rainfall::dl::RF_DL_CACHE_MAX_ENTRIES) {
        rainfall::dl::cacheClear();
    }

    if (rainfall::dl::hasDynamicVertexArrays(rainfall::dl::getState())) {
        rainfall::gx::parseDisplayListInternal(list, nbytes, true);
        return;
    }

    if (rainfall::dl::s_dlCache.entries.size() >= rainfall::dl::RF_DL_CACHE_MAX_ENTRIES) {
        rainfall::dl::cacheClear();
    }

    rainfall::dl::CachedList* cachedList = nullptr;

    rainfall::gx::State* fastState = rainfall::dl::getState();
    const u64 fastDecodeStateHash = rainfall::dl::hashVertexDecodeState(fastState);
    const u64 fastArrayStamp = rainfall::dl::arrayWriteStamp(fastState);
    if (cachePtr && cacheGen && *cachePtr && *cacheGen == rainfall::dl::g_rfDLCacheGeneration &&
        static_cast<rainfall::dl::CachedList*>(*cachePtr)->keyDecodeStateHash == fastDecodeStateHash &&
        static_cast<rainfall::dl::CachedList*>(*cachePtr)->arrayStamp == fastArrayStamp) {
        cachedList = static_cast<rainfall::dl::CachedList*>(*cachePtr);
    } else {
        rainfall::dl::CacheKey key = { list, nbytes, fastDecodeStateHash };

        auto it = rainfall::dl::s_dlCache.entries.find(key);
        if (it != rainfall::dl::s_dlCache.entries.end() && it->second.arrayStamp != fastArrayStamp) {
            free(it->second.vertexData);
            rainfall::dl::s_dlCache.entries.erase(it);
            rainfall::dl::g_rfDLCacheGeneration++;
            if (cachePtr) *cachePtr = nullptr;
            it = rainfall::dl::s_dlCache.entries.end();
        }
        if (it != rainfall::dl::s_dlCache.entries.end()) {
            cachedList = &it->second;
            if (cachePtr) *cachePtr = cachedList;
            if (cacheGen) *cacheGen = rainfall::dl::g_rfDLCacheGeneration;
        } else if (captureBlockedThisFrame(key)) {
            rainfall::gx::parseDisplayListInternal(list, nbytes, false);
            return;
        } else {
            rainfall::dl::CachedList entry = {};
            u32 reserveDraws = nbytes / 96u;
            if (reserveDraws < 8) reserveDraws = 8;
            entry.draws.reserve(reserveDraws);

            rainfall::dl::s_dlCapture.capturing = true;
            rainfall::dl::s_dlCapture.target = &entry;
            rainfall::dl::s_dlCapture.vertexBaseOffset = rainfall::gx::getDevice().GPUFrameData() ? rainfall::gx::getDevice().GPUFrameData()->cpuWriteOffset : 0;
            rainfall::dl::s_dlCaptureSawDraw = false;
            rainfall::dl::s_dlCaptureInvalid = false;
            {
                rainfall::PhaseScope phaseScope(RF_PHASE_DL_CAPTURE, "displist-capture");
                rainfall::gx::parseDisplayListInternal(list, nbytes, true);
            }
            u32 capturedVertexBaseOffset = rainfall::dl::s_dlCapture.vertexBaseOffset;

            rainfall::dl::s_dlCapture.capturing = false;

            if (rainfall::dl::s_dlCaptureInvalid || (entry.draws.empty() && rainfall::dl::s_dlCaptureSawDraw)) {
                noteCaptureFailed(key);
                return;
            }

            if (!entry.draws.empty()) {
                if (entry.vertexDataSize == 0 || !rainfall::gx::getDevice().GPUFrameData() ||
                    capturedVertexBaseOffset + entry.vertexDataSize > rainfall::gx::getDevice().GPUFrameData()->cpuWriteOffset) {
                    noteCaptureFailed(key);
                    return;
                }
                entry.vertexData = static_cast<u8 *>(malloc(entry.vertexDataSize));
                if (!entry.vertexData) {
                    noteCaptureFailed(key);
                    return;
                }
                memcpy(entry.vertexData,
                       rainfall::gx::getDevice().GPUFrameData()->cpuBuffer + capturedVertexBaseOffset,
                       entry.vertexDataSize);
                ensurePersistentVertices(entry);
            }

            if (!entry.draws.empty() && entry.vertexDataSize > 0 && !entry.vertexData)
                return;

            noteCaptureSettled(key);
            entry.keyDecodeStateHash = key.decodeStateHash;
            entry.arrayStamp = fastArrayStamp;
            auto res = rainfall::dl::s_dlCache.entries.emplace(key, entry);
            if (cachePtr) *cachePtr = &res.first->second;
            if (cacheGen) *cacheGen = rainfall::dl::g_rfDLCacheGeneration;
            return;
        }
    }

    if (cachedList) {
        if (cachedList->draws.empty()) {
            rainfall::gx::parseDisplayListInternal(list, nbytes, false);
            return;
        }

        u64 baseHandle = 0;
        u32 baseOffset = 0;
        const bool usePersistent = ensurePersistentVertices(*cachedList);

        if (usePersistent) {
            baseHandle = cachedList->persistentVertexHandle;
            baseOffset = cachedList->persistentVertexOffset;
        } else {
            if (!cachedList->vertexData || cachedList->vertexDataSize == 0) {
                rainfall::gx::parseDisplayListInternal(list, nbytes, false);
                return;
            }
            u32 totalVerts = cachedList->vertexDataSize / rainfall::gpu::kFixedVertexStride;
            u8* dst = rainfall::dl::allocVertices(rainfall::gx::getDevice().GPUFrameData(), totalVerts, &baseOffset);
            if (!dst) {
                rainfall::gx::parseDisplayListInternal(list, nbytes, false);
                return;
            }
            memcpy(dst, cachedList->vertexData, cachedList->vertexDataSize);
        }

        rainfall::dl::g_rfDLReplayCpuBase = cachedList->vertexData;
        rainfall::dl::g_rfDLReplayCpuHandle = baseHandle;
        rainfall::dl::g_rfDLReplayCpuBaseOffset = baseOffset;
        if (nbytes < 1024 || cachedList->interDrawState) {
            rainfall::gx::parseDisplayListInternal(list, nbytes, false, cachedList,
                                         baseHandle, baseOffset, usePersistent);
        } else {
            for (const rainfall::dl::CachedDraw& d : cachedList->draws) {
                rainfall::gx::dlReplayCachedDraw(cachedList, d, baseHandle, baseOffset, usePersistent);
            }
        }
        rainfall::dl::g_rfDLReplayCpuBase = nullptr;
        rainfall::dl::g_rfDLReplayCpuHandle = 0;
        rainfall::dl::g_rfDLReplayCpuBaseOffset = 0;
    }
}
