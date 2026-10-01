
#define TP_NO_MATH_OVERRIDE
#include "rainfall/render/gx_internal/internal.h"
#include "rainfall/render/gx_internal/device.hpp"
#include "dolphin/gx/GXStruct.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/rf_host_alloc.h"
#include "rainfall/heap_diag.h"
#include "rainfall/phase.h"
#include "cpu_track.h"

using namespace rainfall::gx::state;
using namespace rainfall::frame;

static RFGXDisplayListTextureResolver s_dlTextureResolver = nullptr;
static void* s_dlTextureResolverUserData = nullptr;
static GXBool s_skipDisplayListTevColorReg1 = GX_FALSE;

void rfGXSetDisplayListTextureResolver(
    RFGXDisplayListTextureResolver resolver, void* userData) {
    s_dlTextureResolver = resolver;
    s_dlTextureResolverUserData = userData;
}

void rfGXSetSkipDisplayListTevColorReg1(GXBool skip) {
    s_skipDisplayListTevColorReg1 = skip ? GX_TRUE : GX_FALSE;
}

static void rfResolveDisplayListTexture(RFGXState* state, u32 texIdx,
                                        u32 encodedAddress) {
    if (!state || texIdx >= GX_MAX_TEXMAP) return;
    if (!s_dlTextureResolver) return;

    RFGXDisplayListTextureBinding binding = {};
    const bool resolved = s_dlTextureResolver &&
        s_dlTextureResolver(encodedAddress, s_dlTextureResolverUserData,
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
    state->textures[texIdx].valid =
        state->textures[texIdx].width > 0 && state->textures[texIdx].height > 0
            ? GX_TRUE
            : GX_FALSE;
}

static RFGXState* s_dlReplayStateOverride = nullptr;
static GXBool s_dlReplayNativeEndianOverrideValid = GX_FALSE;
static GXBool s_dlReplayNativeEndianOverride = GX_FALSE;

struct RFDLCachedDraw {
    s8      uniformMtx          = -1;
    u32     drawCommandIndex    = 0;
    u32     vertCount           = 0;
    u8      sdlPrim             = 0;
    u32     vertexDataOffset    = 0;
    u32     vertexDataSize      = 0;
    u32     indexDataOffset     = 0;
    u32     indexCount          = 0;
};

struct RFDLCachedList {
    std::vector<RFDLCachedDraw, RFHostAllocator<RFDLCachedDraw> > draws = {};
    std::vector<u32, RFHostAllocator<u32> >                       indexData = {};
    u8*                         vertexData              = nullptr;
    u32                         vertexDataSize          = 0;
    u64                         persistentVertexHandle  = 0;
    u32                         persistentVertexOffset  = 0;
    u32                         persistentIndexHandle   = 0;
    u32                         persistentIndexOffset   = 0;
    u32                         uploadGeneration        = 0;
    u64                         keyDecodeStateHash      = 0;
    u32                         lastUsedEpoch           = 0;
    bool                        stateFree               = false;
};

#ifdef __3DS__
#include "rainfall/render/c3d_diag.h"
void rfC3DRequestPersistentVertexReset(void);
bool rfC3DAllocPersistentIndices(const u32* relativeIndices, u32 count,
                                 u32* outBufferHandle, u32* outOffset);
void rfC3DReleasePersistentVertices(u64 vertexBufferHandle, u32 size);
void rfC3DReleasePersistentIndices(u32 indexBufferHandle, u32 count);

static inline void DL_ReleasePersistent(RFDLCachedList& entry) {
    const bool current = rfC3DDiagPageReclaim() != 0 &&
                         entry.uploadGeneration != 0 &&
                         entry.uploadGeneration == rfRendererGetResourceGeneration();
    if (current && entry.persistentVertexHandle != 0) {
        rfC3DReleasePersistentVertices(entry.persistentVertexHandle, entry.vertexDataSize);
    }
    if (current && entry.persistentIndexHandle != 0) {
        rfC3DReleasePersistentIndices(entry.persistentIndexHandle, (u32)entry.indexData.size());
    }
    entry.persistentVertexHandle = 0;
    entry.persistentIndexHandle = 0;
}
#else
static inline void DL_ReleasePersistent(RFDLCachedList& entry) {
    entry.persistentVertexHandle = 0;
    entry.persistentIndexHandle = 0;
}
#endif

static u32 s_dlReplayPersistentCount = 0;
static u32 s_dlReplayFallbackCount = 0;
static u32 s_dlPersistentUploadFailures = 0;
static u32 s_dlCaptureCount = 0;
static u32 s_dlCaptureFailCount = 0;
static u32 s_dlUncachedDecodeCount = 0;

struct RFDLCacheKey {
    const void* list            = nullptr;
    u32         nbytes          = 0;
    u64         decodeStateHash = 0;
};

static inline u64 DL_HashValue(u64 seed, u64 value) {
    return rainfall::gpu::hashBytes64(&value, sizeof(value), seed);
}

static u32 DL_PackVertexAttribute(u32* words, const RFGXState* state, int attr) {
    const GXAttrType desc = state->vtxDesc[attr];
    u32 n = 0;
    words[n++] = ((u32)attr << 24) | (u32)desc;
    if (desc == GX_NONE || attr < GX_VA_POS) {
        return n;
    }
    for (int fmt = 0; fmt < GX_MAX_VTXFMT; fmt++) {
        const RFVtxAttrFmt& attrFmt = state->vtxFmts[fmt].attrs[attr];
        words[n++] = ((u32)attrFmt.cnt & 0xFFu) | (((u32)attrFmt.type & 0xFFu) << 8) |
                     ((u32)attrFmt.frac << 16);
    }
    if (desc == GX_INDEX8 || desc == GX_INDEX16) {
        const RFVtxArray& array = state->vtxArrays[attr];
        const u64 data = (u64)reinterpret_cast<uintptr_t>(array.data);
        words[n++] = (u32)data;
        words[n++] = (u32)(data >> 32);
        words[n++] = (u32)array.stride | ((u32)array.nativeEndian << 8);
    }
    return n;
}

static u64 DL_HashDefaultVertexColor(u64 h, const RFGXState* state) {
    if (state->vtxDesc[GX_VA_CLR0] != GX_NONE) {
        return h;
    }
    const RFChannelConfig& colorChan = state->channelConfig[0];
    const RFChannelConfig& alphaChan = state->channelConfig[1];
    const bool readsVertexColor =
        colorChan.matSrc == GX_SRC_VTX || colorChan.ambSrc == GX_SRC_VTX ||
        alphaChan.matSrc == GX_SRC_VTX || alphaChan.ambSrc == GX_SRC_VTX;
    if (!readsVertexColor) {
        return DL_HashValue(h, 0x10000u);
    }
    const GXColorSrc matSrc = colorChan.matSrc;
    h = DL_HashValue(h, (u64)matSrc);
    if (matSrc == GX_SRC_REG) {
        const GXColor& color = state->chanMatColor[0];
        h = DL_HashValue(h, (u64)color.r | ((u64)color.g << 8) | ((u64)color.b << 16) | ((u64)color.a << 24));
    }
    return h;
}

static u64 DL_HashVertexLayout(const RFGXState* state) {
    static const RFGXState* cachedState = nullptr;
    static u32 cachedGen = 0xFFFFFFFFu;
    static u64 cachedHash = 0;
    if (state == cachedState && state->vtxLayoutGen == cachedGen) {
        return cachedHash;
    }
    alignas(8) u32 words[(GX_VA_TEX7 + 1) * (GX_MAX_VTXFMT + 4)];
    u32 n = 0;
    for (int attr = GX_VA_PNMTXIDX; attr <= GX_VA_TEX7; attr++) {
        n += DL_PackVertexAttribute(words + n, state, attr);
    }
    cachedState = state;
    cachedGen = state->vtxLayoutGen;
    cachedHash = rainfall::gpu::hashBytes64(words, n * (u32)sizeof(u32), 0);
    return cachedHash;
}

static u64 DL_HashVertexDecodeState(const RFGXState* state) {
    return DL_HashDefaultVertexColor(DL_HashVertexLayout(state), state);
}

struct RFDLCacheKeyHash {
    size_t operator()(const RFDLCacheKey& key) const noexcept {
        u64 h = reinterpret_cast<uintptr_t>(key.list);
        h ^= static_cast<u64>(key.nbytes) << 32 ^ (static_cast<u64>(key.nbytes) * 0x9E3779B185EBCA87ull);
        h ^= key.decodeStateHash;
        h ^= h >> 33;
        h *= 0xFF51AFD7ED558CCDull;
        h ^= h >> 33;
        return h;
    }
};

struct RFDLCacheKeyEq {
    bool operator()(const RFDLCacheKey& a, const RFDLCacheKey& b) const noexcept {
        return a.list == b.list && a.nbytes == b.nbytes && a.decodeStateHash == b.decodeStateHash;
    }
};

struct RFDLCache {
    std::unordered_map<RFDLCacheKey, RFDLCachedList, RFDLCacheKeyHash, RFDLCacheKeyEq,
                       RFHostAllocator<std::pair<const RFDLCacheKey, RFDLCachedList> > >
        entries;

    RFDLCache() {
        entries.reserve(4096);
    }

    void clear() {
        for (auto& [key, entry] : entries) {
            DL_ReleasePersistent(entry);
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
                DL_ReleasePersistent(it->second);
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

struct RFDLCaptureState {
    bool            capturing           = false;
    RFDLCachedList* target              = nullptr;
    u32             vertexBaseOffset    = 0;
};

static RFDLCache s_dlCache;
static RFDLCaptureState s_dlCapture = {};
static bool s_dlCaptureSawDraw = false;
static bool s_dlCaptureSawState = false;
static bool s_dlCaptureInvalid = false;

static std::unordered_map<RFDLCacheKey, u32, RFDLCacheKeyHash, RFDLCacheKeyEq,
                          RFHostAllocator<std::pair<const RFDLCacheKey, u32> > >
    s_dlCaptureFailures;

static inline bool DL_CaptureBlockedThisFrame(const RFDLCacheKey& key) {
    if (s_dlCaptureFailures.empty()) return false;
    auto it = s_dlCaptureFailures.find(key);
    return it != s_dlCaptureFailures.end() && it->second == rainfall::gx::GetDevice().FrameEpoch();
}

static inline void DL_NoteCaptureFailed(const RFDLCacheKey& key) {
    s_dlCaptureFailCount++;
    s_dlCaptureFailures[key] = rainfall::gx::GetDevice().FrameEpoch();
}

static inline void DL_NoteCaptureSettled(const RFDLCacheKey& key) {
    if (s_dlCaptureFailures.empty()) return;
    s_dlCaptureFailures.erase(key);
}

struct RFDLMruEntry {
    const void*     list            = nullptr;
    u32             nbytes          = 0;
    u64             decodeStateHash = 0;
    RFDLCachedList* entry           = nullptr;
};

static RFDLMruEntry s_dlMru[4] = {};

static inline void DL_MruInvalidate(void) {
    memset(s_dlMru, 0, sizeof(s_dlMru));
}

u32 g_rfDLCacheGeneration = 1;

const u8* g_rfDLReplayCpuBase = nullptr;
u64 g_rfDLReplayCpuHandle = 0;
u32 g_rfDLReplayCpuBaseOffset = 0;

extern "C" void rfDLCacheGetStats(u32* entries, u32* replayPersistent, u32* replayFallback,
                                  u32* uploadFailures) {
    if (entries) *entries = (u32)s_dlCache.entries.size();
    if (replayPersistent) *replayPersistent = s_dlReplayPersistentCount;
    if (replayFallback) *replayFallback = s_dlReplayFallbackCount;
    if (uploadFailures) *uploadFailures = s_dlPersistentUploadFailures;
}

extern "C" void rfDLCacheGetCaptureStats(u32* captures, u32* captureFailures,
                                         u32* uncachedDecodes) {
    if (captures) *captures = s_dlCaptureCount;
    if (captureFailures) *captureFailures = s_dlCaptureFailCount;
    if (uncachedDecodes) *uncachedDecodes = s_dlUncachedDecodeCount;
}

extern "C" void rfDLCacheClear(void) {
    DL_MruInvalidate();
    s_dlCaptureFailures.clear();
    s_dlCache.clear();
    if (g_rfBackend) g_rfBackend->resetPersistentVertices();
    g_rfDLCacheGeneration++;
#ifdef __3DS__
    rfC3DRequestPersistentVertexReset();
#endif
}

extern "C" void rfDLCacheInvalidateRange(const void* start, const void* end) {
    if (!start || end <= start) return;
    DL_MruInvalidate();
    if (s_dlCache.invalidateRange((uintptr_t)start, (uintptr_t)end) != 0) {
        g_rfDLCacheGeneration++;
    }
    for (auto it = s_dlCaptureFailures.begin(); it != s_dlCaptureFailures.end();) {
        uintptr_t p = (uintptr_t)it->first.list;
        it = (p >= (uintptr_t)start && p < (uintptr_t)end) ? s_dlCaptureFailures.erase(it)
                                                           : std::next(it);
    }
}

#ifdef __3DS__
static bool rfGXDLPersistentIndicesFit(const RFDLCachedList& entry) {
    const size_t total = entry.indexData.size();
    for (const RFDLCachedDraw& d : entry.draws) {
        if (d.indexCount == 0) continue;
        if (d.vertCount > 65535u) return false;
        if (d.indexDataOffset > total || d.indexCount > total - d.indexDataOffset) return false;
        const u32* rel = entry.indexData.data() + d.indexDataOffset;
        for (u32 k = 0; k < d.indexCount; k++) {
            if (rel[k] >= d.vertCount) return false;
        }
    }
    return true;
}

static void rfGXDLEnsurePersistentIndices(RFDLCachedList& entry) {
    entry.persistentIndexHandle = 0;
    entry.persistentIndexOffset = 0;
    if (entry.indexData.empty()) return;
    if (!rfGXDLPersistentIndicesFit(entry)) return;

    u32 handle = 0;
    u32 offset = 0;
    if (!rfC3DAllocPersistentIndices(entry.indexData.data(), (u32)entry.indexData.size(),
                                     &handle, &offset) ||
        handle == 0) {
        return;
    }
    entry.persistentIndexHandle = handle;
    entry.persistentIndexOffset = offset;
}
#else
static inline void rfGXDLEnsurePersistentIndices(RFDLCachedList& entry) {
    entry.persistentIndexHandle = 0;
    entry.persistentIndexOffset = 0;
}
#endif

static bool DL_EnsurePersistentVertices(RFDLCachedList& entry) {
    if (!entry.vertexData || entry.vertexDataSize == 0) return false;
    if (!g_rfBackend) return false;

    const u32 generation = rfRendererGetResourceGeneration();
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
        entry.persistentIndexHandle = 0;
        entry.persistentIndexOffset = 0;
        entry.uploadGeneration = 0;
        s_dlPersistentUploadFailures++;
        return false;
    }

    entry.persistentVertexHandle = handle;
    entry.persistentVertexOffset = offset;
    entry.uploadGeneration = generation;
    rfGXDLEnsurePersistentIndices(entry);
    return true;
}

static inline u32 DL_HashVertexBytes(const u8* vertex) {
    u32 h = 0x811C9DC5u;
    for (u32 i = 0; i < RF_GPU_FIXED_VERTEX_STRIDE; i += 4) {
        u32 word;
        memcpy(&word, vertex + i, sizeof(word));
        h = (h ^ word) * 0x01000193u;
    }
    h ^= h >> 16;
    h *= 0x7FEB352Du;
    h ^= h >> 15;
    return h;
}

static bool DL_CanCompactCapturedVertices(const RFDLCachedList& entry) {
    const u32 stride = RF_GPU_FIXED_VERTEX_STRIDE;
    const size_t indexTotal = entry.indexData.size();
    for (const RFDLCachedDraw& d : entry.draws) {
        if (d.vertexDataOffset > entry.vertexDataSize) return false;
        if (d.vertCount > (entry.vertexDataSize - d.vertexDataOffset) / stride) return false;
        if (d.indexCount == 0) continue;
        if (d.indexDataOffset > indexTotal || d.indexCount > indexTotal - d.indexDataOffset) {
            return false;
        }
        const u32* rel = entry.indexData.data() + d.indexDataOffset;
        for (u32 k = 0; k < d.indexCount; k++) {
            if (rel[k] >= d.vertCount) return false;
        }
    }
    return true;
}

static void DL_CompactCapturedVertices(RFDLCachedList& entry) {
    if (!entry.vertexData || entry.vertexDataSize == 0 || entry.indexData.empty()) return;
    if (!DL_CanCompactCapturedVertices(entry)) return;

    const u32 stride = RF_GPU_FIXED_VERTEX_STRIDE;
    u32 tableCapacity = 16;
    u32 maxVerts = 0;
    for (const RFDLCachedDraw& d : entry.draws) {
        if (d.indexCount > 0 && d.vertCount > maxVerts) maxVerts = d.vertCount;
    }
    while (tableCapacity < maxVerts + maxVerts / 2u) tableCapacity <<= 1;

    u8* compact = static_cast<u8*>(malloc(entry.vertexDataSize));
    u32* table = static_cast<u32*>(malloc((size_t)tableCapacity * sizeof(u32)));
    u32* remap = static_cast<u32*>(malloc((size_t)(maxVerts ? maxVerts : 1u) * sizeof(u32)));
    if (!compact || !table || !remap) {
        free(compact);
        free(table);
        free(remap);
        return;
    }

    u32 outBytes = 0;
    for (RFDLCachedDraw& d : entry.draws) {
        const u8* src = entry.vertexData + d.vertexDataOffset;
        u8* dst = compact + outBytes;
        if (d.indexCount == 0) {
            memcpy(dst, src, (size_t)d.vertCount * stride);
        } else {
            u32 mask = 16;
            while (mask < d.vertCount + d.vertCount / 2u) mask <<= 1;
            mask -= 1;
            memset(table, 0xFF, (size_t)(mask + 1u) * sizeof(u32));
            u32 unique = 0;
            for (u32 v = 0; v < d.vertCount; v++) {
                const u8* vertex = src + v * stride;
                u32 slot = DL_HashVertexBytes(vertex) & mask;
                for (;;) {
                    const u32 found = table[slot];
                    if (found == 0xFFFFFFFFu) {
                        memcpy(dst + unique * stride, vertex, stride);
                        table[slot] = unique;
                        remap[v] = unique++;
                        break;
                    }
                    if (memcmp(dst + found * stride, vertex, stride) == 0) {
                        remap[v] = found;
                        break;
                    }
                    slot = (slot + 1u) & mask;
                }
            }
            u32* rel = entry.indexData.data() + d.indexDataOffset;
            for (u32 k = 0; k < d.indexCount; k++) {
                rel[k] = remap[rel[k]];
            }
            d.vertCount = unique;
        }
        d.vertexDataOffset = outBytes;
        d.vertexDataSize = d.vertCount * stride;
        outBytes += d.vertexDataSize;
    }

    free(table);
    free(remap);

    if (outBytes > 0 && outBytes < entry.vertexDataSize) {
        u8* shrunk = static_cast<u8*>(realloc(compact, outBytes));
        if (shrunk) compact = shrunk;
    }
    free(entry.vertexData);
    entry.vertexData = compact;
    entry.vertexDataSize = outBytes;
}

static inline RFGXState* DL_GetState(void) {
    return s_dlReplayStateOverride ? s_dlReplayStateOverride : rainfall::gx::GetDevice().SubmitState();
}

static inline bool DL_GetNativeEndian(bool arrayNativeEndian) {
    return s_dlReplayNativeEndianOverrideValid ? s_dlReplayNativeEndianOverride : arrayNativeEndian;
}

static inline u16 DL_ReadU16(const u8* data) {
#if defined(__GNUC__) || defined(__clang__)
    u16 raw;
    memcpy(&raw, data, 2);
    return __builtin_bswap16(raw);
#elif defined(_MSC_VER)
    u16 raw;
    memcpy(&raw, data, 2);
    return _byteswap_ushort(raw);
#else
    return (data[0] << 8) | data[1];
#endif
}

static inline u32 DL_ReadU32(const u8* data) {
#if defined(__GNUC__) || defined(__clang__)
    u32 raw;
    memcpy(&raw, data, 4);
    return __builtin_bswap32(raw);
#elif defined(_MSC_VER)
    u32 raw;
    memcpy(&raw, data, 4);
    return _byteswap_ulong(raw);
#else
    return ((u32)data[0] << 24) | ((u32)data[1] << 16) | ((u32)data[2] << 8) | (u32)data[3];
#endif
}

static inline f32 DL_ReadF32(const u8* data) {
    u32 val = DL_ReadU32(data);
    f32 result;
    memcpy(&result, &val, sizeof(f32));
    return result;
}

static inline u32 rfClampPnMtxIndex(u32 idx) {
    return (idx < RF_MAX_PNMTX) ? idx : (RF_MAX_PNMTX - 1);
}

static inline bool DL_StoreF32Bits(f32* dst, u32 bits) {
    u32 cur;
    memcpy(&cur, dst, sizeof(u32));
    if (cur == bits)
        return false;
    memcpy(dst, &bits, sizeof(u32));
    return true;
}

static inline bool DL_StoreF32(f32* dst, f32 value) {
    u32 bits;
    memcpy(&bits, &value, sizeof(u32));
    return DL_StoreF32Bits(dst, bits);
}

static inline bool DL_ColorEqual(const GXColor& a, const GXColor& b) {
    return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static inline bool DL_SetTevOrder(RFTevStage* stage, GXTexMapID texMap, GXTexCoordID texCoord,
                                  GXChannelID channel) {
    if (stage->texMapId == texMap && stage->texCoordId == texCoord && stage->channelId == channel)
        return false;
    stage->texMapId = texMap;
    stage->texCoordId = texCoord;
    stage->channelId = channel;
    return true;
}

static inline bool DL_SetTevKSel(RFTevStage* stage, GXTevKColorSel kcSel, GXTevKAlphaSel kaSel) {
    if (stage->kcSel == kcSel && stage->kaSel == kaSel)
        return false;
    stage->kcSel = kcSel;
    stage->kaSel = kaSel;
    return true;
}

static void DL_ApplyXFWord(RFGXState* state, u32 addr, u32 val, u32* xfDirty) {
    if (addr >= 0x0078 && addr < 0x00F0) {
        u32 mtxWord = addr - 0x0078;
        u32 mtxSlot = mtxWord / 12;
        u32 mtxElement = mtxWord % 12;
        if (mtxSlot < RF_MAX_TEXMTX) {
            u32 row = mtxElement / 4;
            u32 col = mtxElement % 4;
            const bool changed = DL_StoreF32Bits(&state->texMtx[mtxSlot][row][col], val);
            if (changed || state->texMtxValid[mtxSlot] != GX_TRUE) {
                state->texMtxValid[mtxSlot] = GX_TRUE;
                *xfDirty |= RF_DIRTY_MATRIX;
            }
        }
    }

    if (addr >= 0x0500 && addr < 0x0500 + RF_MAX_PTTEXMTX * 12) {
        u32 ptWord = addr - 0x0500;
        u32 ptSlot = ptWord / 12;
        u32 ptElement = ptWord % 12;
        if (ptSlot < RF_MAX_PTTEXMTX) {
            u32 row = ptElement / 4;
            u32 col = ptElement % 4;
            const bool changed = DL_StoreF32Bits(&state->ptTexMtx[ptSlot][row][col], val);
            if (changed || state->ptTexMtxValid[ptSlot] != GX_TRUE) {
                state->ptTexMtxValid[ptSlot] = GX_TRUE;
                *xfDirty |= RF_DIRTY_MATRIX;
            }
        }
    }

    if (addr < (u32)(RF_MAX_PNMTX * 12)) {
        u32 mtxSlot = addr / 12;
        u32 mtxElement = addr % 12;
        if (mtxSlot < RF_MAX_PNMTX) {
            u32 row = mtxElement / 4;
            u32 col = mtxElement % 4;
            if (DL_StoreF32Bits(&state->pnMtx[mtxSlot].pos[row][col], val))
                *xfDirty |= RF_DIRTY_POSMTX;
        }
    }

    if (addr >= 0x0400 && addr < (u32)(0x0400 + RF_MAX_PNMTX * 9)) {
        u32 nrmWord = addr - 0x0400;
        u32 nrmSlot = nrmWord / 9;
        u32 nrmElement = nrmWord % 9;
        if (nrmSlot < RF_MAX_PNMTX) {
            u32 row = nrmElement / 3;
            u32 col = nrmElement % 3;
            if (DL_StoreF32Bits(&state->pnMtx[nrmSlot].nrm[row][col], val))
                *xfDirty |= RF_DIRTY_POSMTX;
        }
    }
}

static void DL_ApplyIndexedXFLoad(RFGXState* state, GXAttr arrayAttr, u32 reg) {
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

    bool isNativeEndian = DL_GetNativeEndian(state->vtxArrays[arrayAttr].nativeEndian != 0);

    u32 xfDirty = 0;
    for (u32 i = 0; i < count; i++) {
        f32 fval = rfReadF32(src + i * 4u, isNativeEndian);
        u32 raw;
        memcpy(&raw, &fval, sizeof(raw));
        DL_ApplyXFWord(state, dstAddr + i, raw, &xfDirty);
    }
    if (xfDirty)
        setDirty(state, xfDirty);
}

static inline f32 DL_ReadPosFloat(const u8* array, u32 index, u32 stride, int component, bool isNativeEndian) {
    if (!array || stride == 0)
        return 0.0f;
    const u8* p = array + index * stride + component * 4;
    return rfReadF32(p, isNativeEndian);
}

static inline f32 DL_ReadPosS16(const u8* array, u32 index, u32 stride, int component, u8 frac, bool isNativeEndian) {
    const u8* p = array + index * stride + component * 2;
    s16 val = rfReadS16(p, isNativeEndian);
    return (f32)val / (f32)(1 << frac);
}

static inline f32 DL_ReadPosS8(const u8* array, u32 index, u32 stride, int component, u8 frac) {
    const u8* p = array + index * stride + component;
    s8 val = (s8)p[0];
    return (f32)val / (frac > 0 ? (f32)(1 << frac) : 1.0f);
}

static inline f32 DL_ReadPosU8(const u8* array, u32 index, u32 stride, int component, u8 frac) {
    const u8* p = array + index * stride + component;
    u8 val = p[0];
    return (f32)val / (frac > 0 ? (f32)(1 << frac) : 1.0f);
}

static inline void DL_ReadColor(const u8* array, u32 index, u32 stride, GXCompType type, bool isNativeEndian, u8* outR, u8* outG, u8* outB, u8* outA) {
    const u8* p = array + index * stride;
    switch (type) {
    case GX_RGB565: {
        u16 val = isNativeEndian ? rfReadNativeU16(p) : (u16)((p[0] << 8) | p[1]);
        *outR = ((val >> 11) & 0x1F) * 255 / 31;
        *outG = ((val >> 5) & 0x3F) * 255 / 63;
        *outB = (val & 0x1F) * 255 / 31;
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
        u16 val = isNativeEndian ? rfReadNativeU16(p) : (u16)((p[0] << 8) | p[1]);
        *outR = ((val >> 12) & 0xF) * 255 / 15;
        *outG = ((val >> 8) & 0xF) * 255 / 15;
        *outB = ((val >> 4) & 0xF) * 255 / 15;
        *outA = (val & 0xF) * 255 / 15;
        break;
    }
    case GX_RGBA6: {
        u32 val = (p[0] << 16) | (p[1] << 8) | p[2];
        *outR = ((val >> 18) & 0x3F) * 255 / 63;
        *outG = ((val >> 12) & 0x3F) * 255 / 63;
        *outB = ((val >> 6) & 0x3F) * 255 / 63;
        *outA = (val & 0x3F) * 255 / 63;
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

static inline void DL_ReadNormalFromPtr(const u8* p, GXCompType type, u8 frac, bool isNativeEndian, f32* outX, f32* outY, f32* outZ) {
    switch (type) {
    case GX_S8: {
        *outX = (f32)(s8)p[0] / 64.0f;
        *outY = (f32)(s8)p[1] / 64.0f;
        *outZ = (f32)(s8)p[2] / 64.0f;
        break;
    }
    case GX_S16: {
        s16 x = rfReadS16(p, isNativeEndian);
        s16 y = rfReadS16(p + 2, isNativeEndian);
        s16 z = rfReadS16(p + 4, isNativeEndian);
        f32 scale = (frac > 0) ? (f32)(1 << frac) : 16384.0f;
        *outX = (f32)x / scale;
        *outY = (f32)y / scale;
        *outZ = (f32)z / scale;
        break;
    }
    case GX_F32:
    default: {
        *outX = rfReadF32(p, isNativeEndian);
        *outY = rfReadF32(p + 4, isNativeEndian);
        *outZ = rfReadF32(p + 8, isNativeEndian);
        break;
    }
    }
}

static inline void DL_ReadNormal(const u8* array, u32 index, u32 stride, GXCompType type, u8 frac, bool isNativeEndian, f32* outX, f32* outY, f32* outZ) {
    const u8* p = array + index * stride;
    DL_ReadNormalFromPtr(p, type, frac, isNativeEndian, outX, outY, outZ);
}

static u32 DL_NormalComponentBytes(GXCompType type) {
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

static void DL_ReadNormalDirectBE(const u8* p, GXCompType type, u8 frac, f32* outX, f32* outY,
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
        *outX = DL_ReadF32(p);
        *outY = DL_ReadF32(p + 4);
        *outZ = DL_ReadF32(p + 8);
        break;
    }
    }
}

static inline void DL_ReadTexCoord(const u8* array, u32 index, u32 stride, GXCompType type, u8 frac, GXCompCnt cnt, bool isNativeEndian, f32* outU, f32* outV) {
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
        u16 u = isNativeEndian ? rfReadNativeU16(p) : (u16)((p[0] << 8) | p[1]);
        *outU = (f32)u / scale;
        if (cnt == GX_TEX_ST) {
            u16 v = isNativeEndian ? rfReadNativeU16(p + 2) : (u16)((p[2] << 8) | p[3]);
            *outV = (f32)v / scale;
        } else
            *outV = 0.0f;
        break;
    }
    case GX_S16: {
        s16 u = rfReadS16(p, isNativeEndian);
        *outU = (f32)u / scale;
        if (cnt == GX_TEX_ST) {
            s16 v = rfReadS16(p + 2, isNativeEndian);
            *outV = (f32)v / scale;
        } else
            *outV = 0.0f;
        break;
    }
    case GX_F32:
    default: {
        *outU = rfReadF32(p, isNativeEndian);
        if (cnt == GX_TEX_ST)
            *outV = rfReadF32(p + 4, isNativeEndian);
        else
            *outV = 0.0f;
        break;
    }
    }
}

static u32 DL_CalcVertexSizeUncached(const RFGXState* state, GXVtxFmt vtxfmt) {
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
            else if (clrType == GX_RGB8)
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

static u32 DL_CalcVertexSize(const RFGXState* state, GXVtxFmt vtxfmt) {
    static const RFGXState* cachedState = nullptr;
    static u32 cachedGen = 0xFFFFFFFFu;
    static u32 cachedSize[GX_MAX_VTXFMT];
    static u32 cachedValid = 0;
    if (state != cachedState || state->vtxLayoutGen != cachedGen) {
        cachedState = state;
        cachedGen = state->vtxLayoutGen;
        cachedValid = 0;
    }
    if ((u32)vtxfmt >= GX_MAX_VTXFMT) return DL_CalcVertexSizeUncached(state, vtxfmt);
    if (cachedValid & (1u << vtxfmt)) return cachedSize[vtxfmt];
    const u32 size = DL_CalcVertexSizeUncached(state, vtxfmt);
    cachedSize[vtxfmt] = size;
    cachedValid |= (1u << vtxfmt);
    return size;
}

static bool DL_SetTexGenMtx(RFGXState* state, u32 first, const GXTexMtx* mtx) {
    bool changed = false;
    for (u32 i = 0; i < 4; i++) {
        if (state->texCoordGens[first + i].mtx != mtx[i]) {
            state->texCoordGens[first + i].mtx = mtx[i];
            changed = true;
        }
    }
    return changed;
}

static u32 DL_SetCurrentPnMtx(RFGXState* state, u32 value) {
    const u32 pnMtx = rfClampPnMtxIndex((value & 0x3F) / 3);
    if (state->currentPnMtx == pnMtx)
        return 0;
    state->currentPnMtx = pnMtx;
    return RF_DIRTY_TEXGEN | RF_DIRTY_POSMTX;
}

static inline bool DL_SetVtxDesc(RFGXState* state, int attr, u32 type) {
    if (state->vtxDesc[attr] == (GXAttrType)type)
        return false;
    state->vtxDesc[attr] = (GXAttrType)type;
    return true;
}

static inline bool DL_SetAttrCntType(RFVtxAttrFmt* fmt, u32 cnt, u32 type) {
    if (fmt->cnt == (GXCompCnt)cnt && fmt->type == (GXCompType)type)
        return false;
    fmt->cnt = (GXCompCnt)cnt;
    fmt->type = (GXCompType)type;
    return true;
}

static inline bool DL_SetAttrFrac(RFVtxAttrFmt* fmt, u32 frac) {
    if (fmt->frac == (u8)frac)
        return false;
    fmt->frac = (u8)frac;
    return true;
}

static bool DL_ProcessCPCommand(RFGXState* state, u8 cpAddr, u32 cpVal) {
    if (cpAddr == 0x30) {
        const GXTexMtx mtx[4] = {
            (GXTexMtx)(((cpVal >> 6) & 0x3F)),
            (GXTexMtx)(((cpVal >> 12) & 0x3F)),
            (GXTexMtx)(((cpVal >> 18) & 0x3F)),
            (GXTexMtx)(((cpVal >> 24) & 0x3F)),
        };
        u32 dirty = DL_SetTexGenMtx(state, 0, mtx) ? (u32)RF_DIRTY_TEXGEN : 0u;
        dirty |= DL_SetCurrentPnMtx(state, cpVal);
        if (dirty)
            setDirty(state, dirty);
    } else if (cpAddr == 0x40) {
        const GXTexMtx mtx[4] = {
            (GXTexMtx)((cpVal & 0x3F)),
            (GXTexMtx)(((cpVal >> 6) & 0x3F)),
            (GXTexMtx)(((cpVal >> 12) & 0x3F)),
            (GXTexMtx)(((cpVal >> 18) & 0x3F)),
        };
        if (DL_SetTexGenMtx(state, 4, mtx))
            setDirty(state, RF_DIRTY_TEXGEN);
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
            return false;
        }
        u8 stride = (u8)(cpVal & 0xFF);
        if (attr < GX_VA_MAX_ATTR && state->vtxArrays[attr].stride != stride) {
            state->vtxArrays[attr].stride = stride;
            return true;
        }
    }
    return false;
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

#ifdef __3DS__
static const u32 k_dlBatchReserveVerts = 16384;
#else
static const u32 k_dlBatchReserveVerts = 65536;
#endif
static const u32 k_dlBatchReserveIndices = 196608;

static u32 rfGXDLIndexCountFor(u8 primType, u32 vertexCount) {
    switch (primType) {
    case GX_TRIANGLESTRIP: return (vertexCount >= 3) ? (vertexCount - 2) * 3 : 0;
    case GX_TRIANGLEFAN:   return (vertexCount >= 3) ? (vertexCount - 2) * 3 : 0;
    case GX_QUADS:         return (vertexCount / 4) * 6;
    default:               return vertexCount;
    }
}

static void rfGXDLEmitIndices(u32* dst, u8 primType, u32 vertexCount, u32 baseAbs) {
    switch (primType) {
    case GX_TRIANGLESTRIP: {
        u32 d = 0;
        for (u32 si = 0; si + 2 < vertexCount; si++) {
            if (!(si & 1)) {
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

u32 g_dlStatDrawsBatched    = 0;
u32 g_dlStatDrawsHasPnMtx   = 0;
u32 g_dlStatDrawsStateChange = 0;
u32 g_dlStatDrawsNonTri      = 0;

extern "C" void rfGXDLResetStats(void) {
    g_dlStatDrawsBatched = g_dlStatDrawsHasPnMtx = g_dlStatDrawsStateChange = g_dlStatDrawsNonTri = 0;
}

static void rfGXDLFlushBatch(RFDLCachedList* captureTarget, u32 thisDrawCommandIndex) {
    auto& dev = rainfall::gx::GetDevice();
    if (s_dlBatchVertCount == 0 || !dev.GPUFrameData()) {
        if (s_dlBatchRingReserved > 0) {
            trimVertices(dev.GPUFrameData(), s_dlBatchRingReserved, s_dlBatchVertCount);
            s_dlBatchRingReserved = 0;
        }
        if (s_dlBatchIndexReserved > 0) {
            trimIndices(dev.GPUFrameData(), s_dlBatchIndexReserved, s_dlBatchIndexCount);
            s_dlBatchIndexReserved = 0;
        }
        s_dlBatchVertCount = 0;
        s_dlBatchIndexCount = 0;
        s_dlBatchMtx = -1;
        s_dlBatchMtxMixed = false;
        return;
    }

    trimVertices(dev.GPUFrameData(), s_dlBatchRingReserved, s_dlBatchVertCount);
    s_dlBatchRingReserved = 0;
    trimIndices(dev.GPUFrameData(), s_dlBatchIndexReserved, s_dlBatchIndexCount);
    s_dlBatchIndexReserved = 0;

    int batchMtx = (!s_dlBatchMtxMixed && s_dlBatchMtx >= 0) ? s_dlBatchMtx : -1;
    g_rfDLUniformMtx = batchMtx;
    if (s_dlBatchIndexCount > 0) {
        rfSubmitDrawIndexed(0, s_dlBatchRingOffset, s_dlBatchVertCount,
                            s_dlBatchIndexOffset, s_dlBatchIndexCount);
    } else {
        rfSubmitDraw(s_dlBatchRingOffset, s_dlBatchVertCount, s_dlBatchSdlPrim);
    }
    g_rfDLUniformMtx = -1;

    if (captureTarget) {
        if (s_dlBatchRingOffset < s_dlCapture.vertexBaseOffset) {
            s_dlCaptureInvalid = true;
        } else {
            u32 outSize = s_dlBatchVertCount * RF_GPU_FIXED_VERTEX_STRIDE;

            RFDLCachedDraw& draw = captureTarget->draws.emplace_back();
            draw.uniformMtx = (s8)batchMtx;
            draw.drawCommandIndex = thisDrawCommandIndex;
            draw.vertCount = s_dlBatchVertCount;
            draw.sdlPrim = s_dlBatchSdlPrim;
            draw.vertexDataOffset = s_dlBatchRingOffset - s_dlCapture.vertexBaseOffset;
            draw.vertexDataSize = outSize;
            draw.indexCount = s_dlBatchIndexCount;
            if (s_dlBatchIndexCount > 0) {
                draw.indexDataOffset = (u32)captureTarget->indexData.size();
                u32 baseAbs = s_dlBatchRingOffset / RF_GPU_FIXED_VERTEX_STRIDE;
                const u32* src = (const u32*)(dev.GPUFrameData()->cpuIndexBuffer + s_dlBatchIndexOffset);
                for (u32 k = 0; k < s_dlBatchIndexCount; k++) {
                    captureTarget->indexData.push_back(src[k] - baseAbs);
                }
            }

            captureTarget->vertexDataSize = draw.vertexDataOffset + outSize;
        }
    }

    s_dlBatchVertCount = 0;
    s_dlBatchIndexCount = 0;
    s_dlBatchMtx = -1;
    s_dlBatchMtxMixed = false;
}

static void rfGXDLReplayCachedDraw(const RFDLCachedList* replayList, const RFDLCachedDraw& d,
                                   u64 replayBaseHandle, u32 replayBaseOffset, bool usePersistent) {
    u32 vtxByteOff = replayBaseOffset + d.vertexDataOffset;
    u64 handle = usePersistent ? replayBaseHandle : 0;
    RFGPUFrameData* frame = rainfall::gx::GetDevice().GPUFrameData();
    g_rfDLUniformMtx = d.uniformMtx;
    if (d.indexCount > 0 && frame && usePersistent && replayList->persistentIndexHandle != 0) {
        const u32 cmdBefore = frame->commandCount;
        rfSubmitDrawWithVertexBuffer(handle, vtxByteOff, d.vertCount, 0);
        if (frame->commandCount > cmdBefore) {
            setLastDrawIndexedPersistent(
                frame, replayList->persistentIndexHandle,
                replayList->persistentIndexOffset + d.indexDataOffset * (u32)sizeof(u16),
                d.indexCount);
        }
    } else if (d.indexCount > 0 && frame) {
        u32 idxOff = 0;
        u32* dst = allocIndices(frame, d.indexCount, &idxOff);
        if (!dst) {
            g_rfDLUniformMtx = -1;
            return;
        }
        u32 baseAbs = vtxByteOff / RF_GPU_FIXED_VERTEX_STRIDE;
        const u32* rel = replayList->indexData.data() + d.indexDataOffset;
        for (u32 k = 0; k < d.indexCount; k++) {
            dst[k] = baseAbs + rel[k];
        }
        rfSubmitDrawIndexed(handle, vtxByteOff, d.vertCount, idxOff, d.indexCount);
    } else if (usePersistent) {
        rfSubmitDrawWithVertexBuffer(replayBaseHandle, vtxByteOff, d.vertCount, d.sdlPrim);
    } else {
        rfSubmitDraw(vtxByteOff, d.vertCount, d.sdlPrim);
    }
    g_rfDLUniformMtx = -1;
}

#ifdef __GNUC__
__attribute__((hot))
#endif
static void rfGXParseDisplayListInternal(const void* list, u32 nbytes, bool emitDraws, RFDLCachedList* replayList = nullptr, u64 replayBaseHandle = 0, u32 replayBaseOffset = 0, bool usePersistent = false) {
    if (!list || nbytes == 0)
        return;

    auto& dev = rainfall::gx::GetDevice();
    RFGXState* state = DL_GetState();
    const u8* data = (const u8*)list;
    u32 pos = 0;
    bool stateChanged = false;

    u32 drawCommandIndex = 0;
    RFDLCachedList* captureTarget = s_dlCapture.capturing ? s_dlCapture.target : nullptr;
    u32 captureBaseOffset = s_dlCapture.vertexBaseOffset;
    u32 replayDrawIdx = 0;

    while (pos < nbytes) {
        u8 cmd = data[pos++];

        if (cmd == GX_NOP)
            continue;

        if (cmd >= 0x80 && cmd < 0xC0) {
            if (pos + 2 > nbytes)
                break;

            u32 thisDrawCommandIndex = drawCommandIndex++;
            u16 vertexCount = DL_ReadU16(data + pos);
            pos += 2;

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

            u32 vtxSize = DL_CalcVertexSize(state, vtxfmt);

            if (!emitDraws && !replayList) {
                pos += (u32)vertexCount * vtxSize;
                continue;
            }

            const u8* posArray = (const u8*)state->vtxArrays[GX_VA_POS].data;
            u8 posStride = state->vtxArrays[GX_VA_POS].stride;

            if (!posArray || posStride == 0) {
                if (captureTarget) {
                    s_dlCaptureInvalid = true;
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
            if (curMtxIdx >= RF_MAX_PNMTX)
                curMtxIdx = 0;

            u8 sdlPrim = 0;
            u32 outVertCount = vertexCount;
            bool needsQuadConvert = false;
            bool needsFanConvert = false;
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

            if (captureTarget && outVertCount > 0)
                s_dlCaptureSawDraw = true;

            if (replayList) {
                pos += (u32)vertexCount * vtxSize;

                if (outVertCount > 0) {
                    bool directCanBatch = (sdlPrim == 0) && !stateChanged;

                    if (!directCanBatch || (s_dlBatchVertCount > 0 && s_dlBatchSdlPrim != sdlPrim)) {
                        if (s_dlBatchVertCount > 0 && replayDrawIdx < replayList->draws.size()) {
                            const RFDLCachedDraw& d = replayList->draws[replayDrawIdx++];
                            rfGXDLReplayCachedDraw(replayList, d, replayBaseHandle, replayBaseOffset, usePersistent);
                        }
                        s_dlBatchVertCount = 0;
                    }

                    if (directCanBatch) {
                        s_dlBatchVertCount += outVertCount;
                        s_dlBatchSdlPrim = sdlPrim;
                    } else {
                        if (replayDrawIdx < replayList->draws.size()) {
                            const RFDLCachedDraw& d = replayList->draws[replayDrawIdx++];
                            rfGXDLReplayCachedDraw(replayList, d, replayBaseHandle, replayBaseOffset, usePersistent);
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

            u8 numTexMtxSkip = 0;
            for (int t = 0; t < 8; t++) {
                if (state->vtxDesc[GX_VA_TEX0MTXIDX + t] == GX_DIRECT)
                    numTexMtxSkip++;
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

            const u32 idxCount = (sdlPrim == 0) ? outVertCount : 0;
            const u32 vertsToWrite = (sdlPrim == 0) ? vertexCount : outVertCount;

            u8* directWriteBuf = nullptr;
            u32 directRingOffset = 0;
            bool directIsDirect = false;
            bool directCanBatch = false;
            if (emitDraws && dev.GPUFrameData() && outVertCount > 0) {
                directCanBatch = (sdlPrim == 0) && !stateChanged;

                if (!directCanBatch || (s_dlBatchVertCount > 0 && s_dlBatchSdlPrim != sdlPrim))
                    rfGXDLFlushBatch(captureTarget, thisDrawCommandIndex);

                if (directCanBatch) {
                    if (s_dlBatchVertCount + vertsToWrite > s_dlBatchRingReserved ||
                        s_dlBatchIndexCount + idxCount > s_dlBatchIndexReserved) {
                        rfGXDLFlushBatch(captureTarget, thisDrawCommandIndex);
                        u32 reserve = k_dlBatchReserveVerts > vertsToWrite ? k_dlBatchReserveVerts : vertsToWrite;
                        directWriteBuf = allocVertices(dev.GPUFrameData(), reserve, &s_dlBatchRingOffset);
                        u32 idxReserve = k_dlBatchReserveIndices > idxCount ? k_dlBatchReserveIndices : idxCount;
                        u32* idxBuf = directWriteBuf
                            ? allocIndices(dev.GPUFrameData(), idxReserve, &s_dlBatchIndexOffset)
                            : nullptr;
                        if (directWriteBuf && idxBuf) {
                            s_dlBatchRingReserved = reserve;
                            s_dlBatchIndexReserved = idxReserve;
                            directRingOffset = s_dlBatchRingOffset;
                        } else {
                            if (directWriteBuf)
                                trimVertices(dev.GPUFrameData(), reserve, 0);
                            directWriteBuf = nullptr;
                            directCanBatch = false;
                        }
                    } else {
                        directWriteBuf = dev.GPUFrameData()->cpuBuffer + s_dlBatchRingOffset +
                                         s_dlBatchVertCount * RF_GPU_FIXED_VERTEX_STRIDE;
                        directRingOffset = s_dlBatchRingOffset;
                    }
                    if (directWriteBuf) {
                        s_dlBatchSdlPrim = sdlPrim;
                    }
                }
                if (!directCanBatch) {
                    directWriteBuf = allocVertices(dev.GPUFrameData(), vertsToWrite, &directRingOffset);
                    directIsDirect = true;
                }

                if (directCanBatch)     g_dlStatDrawsBatched++;
                else if (stateChanged)  g_dlStatDrawsStateChange++;
                else                    g_dlStatDrawsNonTri++;
            }

            for (u16 vi = 0; vi < vertexCount && pos < nbytes; vi++) {
                u8* out = (directWriteBuf && vi < vertsToWrite)
                    ? directWriteBuf + vi * RF_GPU_FIXED_VERTEX_STRIDE : NULL;

                u8 vtxMtxIdx = (u8)curMtxIdx;
                if (hasPnMtx && pos < nbytes) {
                    u8 raw = data[pos++];
                    vtxMtxIdx = raw / 3;
                    if (raw % 3 != 0 || vtxMtxIdx >= RF_MAX_PNMTX)
                        vtxMtxIdx = 0;
                }
                pos += numTexMtxSkip;
                f32 px = 0, py = 0, pz = 0;

                if ((posType == GX_INDEX8 && pos < nbytes) ||
                    (posType == GX_INDEX16 && pos + 2 <= nbytes)) {
                    u16 idx;
                    if (posType == GX_INDEX8) { idx = data[pos++]; }
                    else                      { idx = DL_ReadU16(data + pos); pos += 2; }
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
                    } else if (posCompType == GX_S16) {
                        f32 s = (f32)(1 << posFrac);
                        px = (f32)rfReadS16(pb,     _posNativeEndian) / s;
                        py = (f32)rfReadS16(pb + 2, _posNativeEndian) / s;
                        pz = isXYZ ? (f32)rfReadS16(pb + 4, _posNativeEndian) / s : 0.0f;
                    } else {
                        px = rfReadF32(pb,     _posNativeEndian);
                        py = rfReadF32(pb + 4, _posNativeEndian);
                        pz = isXYZ ? rfReadF32(pb + 8, _posNativeEndian) : 0.0f;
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
                    } else if (posCompType == GX_S16) {
                        int nc = isXYZ ? 3 : 2;
                        if (pos + nc * 2 <= nbytes) {
                            px = (f32)(s16)DL_ReadU16(data + pos) / (f32)(1 << posFrac);
                            pos += 2;
                            py = (f32)(s16)DL_ReadU16(data + pos) / (f32)(1 << posFrac);
                            pos += 2;
                            if (isXYZ) {
                                pz = (f32)(s16)DL_ReadU16(data + pos) / (f32)(1 << posFrac);
                                pos += 2;
                            }
                        }
                    } else {
                        int nc = isXYZ ? 3 : 2;
                        if (pos + nc * 4 <= nbytes) {
                            px = DL_ReadF32(data + pos);
                            pos += 4;
                            py = DL_ReadF32(data + pos);
                            pos += 4;
                            if (isXYZ) {
                                pz = DL_ReadF32(data + pos);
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
                    u32 boneIdxU32 = hasPnMtx ? (u32)vtxMtxIdx : 0u;
                    if (hasPnMtx) {
                        if (s_dlBatchMtx < 0) s_dlBatchMtx = (int)vtxMtxIdx;
                        else if (s_dlBatchMtx != (int)vtxMtxIdx) s_dlBatchMtxMixed = true;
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
                        DL_ReadNormal(nrmArray, nIdx, nrmStride, nrmCompType, nrmFrac, _nrmNativeEndian, &rnx, &rny,
                                      &rnz);
                        if (hasNBT) {
                            u32 nCompBytes = DL_NormalComponentBytes(nrmCompType);
                            if (nrmCntVal == GX_NRM_NBT3) {
                                DL_ReadNormal(nrmArray, bIdx, nrmStride, nrmCompType, nrmFrac, _nrmNativeEndian, &rbx,
                                              &rby, &rbz);
                                DL_ReadNormal(nrmArray, tIdx, nrmStride, nrmCompType, nrmFrac, _nrmNativeEndian, &rtx,
                                              &rty, &rtz);
                            } else {
                                const u8* base = nrmArray + nIdx * nrmStride;
                                DL_ReadNormalFromPtr(base + nCompBytes, nrmCompType, nrmFrac, _nrmNativeEndian, &rbx,
                                                     &rby, &rbz);
                                DL_ReadNormalFromPtr(base + nCompBytes * 2, nrmCompType, nrmFrac, _nrmNativeEndian,
                                                     &rtx, &rty, &rtz);
                            }
                        }
                    }
                } else if (nrmType == GX_INDEX16 && pos + 2 <= nbytes) {
                    u16 nIdx = DL_ReadU16(data + pos);
                    pos += 2;
                    u16 bIdx = nIdx, tIdx = nIdx;
                    if (nrmCntVal == GX_NRM_NBT3 && pos + 4 <= nbytes) {
                        bIdx = DL_ReadU16(data + pos);
                        pos += 2;
                        tIdx = DL_ReadU16(data + pos);
                        pos += 2;
                    }
                    if (nrmArray && nrmStride > 0) {
                        DL_ReadNormal(nrmArray, nIdx, nrmStride, nrmCompType, nrmFrac, _nrmNativeEndian, &rnx, &rny,
                                      &rnz);
                        if (hasNBT) {
                            u32 nCompBytes = DL_NormalComponentBytes(nrmCompType);
                            if (nrmCntVal == GX_NRM_NBT3) {
                                DL_ReadNormal(nrmArray, bIdx, nrmStride, nrmCompType, nrmFrac, _nrmNativeEndian, &rbx,
                                              &rby, &rbz);
                                DL_ReadNormal(nrmArray, tIdx, nrmStride, nrmCompType, nrmFrac, _nrmNativeEndian, &rtx,
                                              &rty, &rtz);
                            } else {
                                const u8* base = nrmArray + nIdx * nrmStride;
                                DL_ReadNormalFromPtr(base + nCompBytes, nrmCompType, nrmFrac, _nrmNativeEndian, &rbx,
                                                     &rby, &rbz);
                                DL_ReadNormalFromPtr(base + nCompBytes * 2, nrmCompType, nrmFrac, _nrmNativeEndian,
                                                     &rtx, &rty, &rtz);
                            }
                        }
                    }
                } else if (nrmType == GX_DIRECT) {
                    u32 nCompBytes = DL_NormalComponentBytes(nrmCompType);
                    if (hasNBT) {
                        if (pos + nCompBytes * 3 <= nbytes) {
                            DL_ReadNormalDirectBE(data + pos, nrmCompType, nrmFrac, &rnx, &rny,
                                                  &rnz);
                            pos += nCompBytes;
                            DL_ReadNormalDirectBE(data + pos, nrmCompType, nrmFrac, &rbx, &rby,
                                                  &rbz);
                            pos += nCompBytes;
                            DL_ReadNormalDirectBE(data + pos, nrmCompType, nrmFrac, &rtx, &rty,
                                                  &rtz);
                            pos += nCompBytes;
                        } else {
                            pos += nCompBytes * 3;
                        }
                    } else {
                        if (pos + nCompBytes <= nbytes) {
                            DL_ReadNormalDirectBE(data + pos, nrmCompType, nrmFrac, &rnx, &rny,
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
                            DL_ReadColor(clrArr, idx, clrStride, clrCompType[c], _clrNativeEndian, &cr, &cg, &cb,
                                         &ca);
                            gotColor = true;
                        }
                    } else if (clrType[c] == GX_INDEX16 && pos + 2 <= nbytes) {
                        u16 idx = DL_ReadU16(data + pos);
                        pos += 2;
                        if (clrArr && clrStride > 0 && idx < 65535) {
                            DL_ReadColor(clrArr, idx, clrStride, clrCompType[c], _clrNativeEndian, &cr, &cg, &cb,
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
                        } else if (ct == GX_RGB565 || ct == GX_RGBA4 || ct == GX_RGBA6) {
                            if (pos + 2 <= nbytes) {
                                u16 v16 = DL_ReadU16(data + pos);
                                pos += 2;
                                cr = ((v16 >> 11) & 0x1F) << 3;
                                cg = ((v16 >> 5) & 0x3F) << 2;
                                cb = (v16 & 0x1F) << 3;
                                gotColor = true;
                            }
                        }
                    }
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

                if (out) {
                    memset(out + 32, 0, 16);
                    memset(out + 52, 0, RF_GPU_FIXED_VERTEX_STRIDE - 52);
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
                            DL_ReadTexCoord(texArr, idx, texStride, texInfo[t].compType,
                                            texInfo[t].frac, texInfo[t].cnt, _texNativeEndianLocal, &tu, &tv);
                        }
                    } else if (texInfo[t].type == GX_INDEX16 && pos + 2 <= nbytes) {
                        u16 idx = DL_ReadU16(data + pos);
                        pos += 2;
                        const u8* texArr = (const u8*)state->vtxArrays[GX_VA_TEX0 + t].data;
                        u8 texStride = state->vtxArrays[GX_VA_TEX0 + t].stride;
                        if (texArr && texStride > 0 && idx < 65535) {
                            DL_ReadTexCoord(texArr, idx, texStride, texInfo[t].compType,
                                            texInfo[t].frac, texInfo[t].cnt, _texNativeEndianLocal, &tu, &tv);
                        }
                    } else if (texInfo[t].type == GX_DIRECT) {
                        GXCompType ct = texInfo[t].compType;
                        GXCompCnt tc = texInfo[t].cnt;
                        u8 tf = texInfo[t].frac;
                        int nc = (tc == GX_TEX_ST) ? 2 : 1;
                        if (ct == GX_S16 || ct == GX_U16) {
                            if (pos + nc * 2 <= nbytes) {
                                tu = (f32)(s16)DL_ReadU16(data + pos) / (f32)(1 << tf);
                                pos += 2;
                                if (nc == 2) {
                                    tv = (f32)(s16)DL_ReadU16(data + pos) / (f32)(1 << tf);
                                    pos += 2;
                                }
                            }
                        } else if (ct == GX_S8 || ct == GX_U8) {
                            if (pos + nc <= nbytes) {
                                tu = (f32)(s8)data[pos++] / (f32)(1 << tf);
                                if (nc == 2) {
                                    tv = (f32)(s8)data[pos++] / (f32)(1 << tf);
                                }
                            }
                        } else {
                            if (pos + nc * 4 <= nbytes) {
                                tu = DL_ReadF32(data + pos);
                                pos += 4;
                                if (nc == 2) {
                                    tv = DL_ReadF32(data + pos);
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

            if (emitDraws && dev.GPUFrameData() && outVertCount > 0 && directWriteBuf) {
                if (directCanBatch) {
                    u32* idst = (u32*)(dev.GPUFrameData()->cpuIndexBuffer + s_dlBatchIndexOffset) +
                                s_dlBatchIndexCount;
                    rfGXDLEmitIndices(idst, primType, vertexCount,
                                      s_dlBatchRingOffset / RF_GPU_FIXED_VERTEX_STRIDE +
                                      s_dlBatchVertCount);
                    s_dlBatchVertCount += vertsToWrite;
                    s_dlBatchIndexCount += idxCount;
                } else if (directIsDirect) {
                    u32 outSize = vertsToWrite * RF_GPU_FIXED_VERTEX_STRIDE;
                    if (sdlPrim == 0) {
                        u32 idxOff = 0;
                        u32* idst = allocIndices(dev.GPUFrameData(), idxCount, &idxOff);
                        if (idst) {
                            u32 baseAbs = directRingOffset / RF_GPU_FIXED_VERTEX_STRIDE;
                            rfGXDLEmitIndices(idst, primType, vertexCount, baseAbs);
                            if (captureTarget) {
                                if (directRingOffset < captureBaseOffset) {
                                    s_dlCaptureInvalid = true;
                                } else {
                                    RFDLCachedDraw& draw = captureTarget->draws.emplace_back();
                                    draw.drawCommandIndex = thisDrawCommandIndex;
                                    draw.vertCount = vertsToWrite;
                                    draw.sdlPrim = sdlPrim;
                                    draw.vertexDataOffset = directRingOffset - captureBaseOffset;
                                    draw.vertexDataSize = outSize;
                                    draw.indexDataOffset = (u32)captureTarget->indexData.size();
                                    draw.indexCount = idxCount;
                                    const u32* isrc = (const u32*)(dev.GPUFrameData()->cpuIndexBuffer + idxOff);
                                    for (u32 k = 0; k < idxCount; k++) {
                                        captureTarget->indexData.push_back(isrc[k] - baseAbs);
                                    }
                                    captureTarget->vertexDataSize = draw.vertexDataOffset + outSize;
                                }
                            }
                            rfSubmitDrawIndexed(0, directRingOffset, vertsToWrite, idxOff, idxCount);
                        }
                    } else {
                        if (captureTarget) {
                            if (directRingOffset < captureBaseOffset) {
                                s_dlCaptureInvalid = true;
                            } else {
                                RFDLCachedDraw& draw = captureTarget->draws.emplace_back();
                                draw.drawCommandIndex = thisDrawCommandIndex;
                                draw.vertCount = vertsToWrite;
                                draw.sdlPrim = sdlPrim;
                                draw.vertexDataOffset = directRingOffset - captureBaseOffset;
                                draw.vertexDataSize = outSize;
                                captureTarget->vertexDataSize = draw.vertexDataOffset + outSize;
                            }
                        }
                        rfSubmitDraw(directRingOffset, vertsToWrite, sdlPrim);
                    }
                }
                stateChanged = false;
            }

            continue;
        }

        if (cmd != GX_NOP && s_dlBatchVertCount > 0) {
            if (emitDraws) rfGXDLFlushBatch(captureTarget, drawCommandIndex - 1);
            if (replayList && replayDrawIdx < replayList->draws.size()) {
                const RFDLCachedDraw& d = replayList->draws[replayDrawIdx++];
                rfGXDLReplayCachedDraw(replayList, d, replayBaseHandle, replayBaseOffset, usePersistent);
            }
            s_dlBatchVertCount = 0;
        }

        if (captureTarget)
            s_dlCaptureSawState = true;

        switch (cmd) {
        case GX_LOAD_CP_REG: {
            if (pos + 5 > nbytes)
                goto done;
            u8 cpAddr = data[pos];
            u32 cpVal = DL_ReadU32(data + pos + 1);
            pos += 5;

            bool layoutChanged = false;
            if (cpAddr == 0x50) {
                layoutChanged |= DL_SetVtxDesc(state, GX_VA_PNMTXIDX, (cpVal >> 0) & 0x1);
                layoutChanged |= DL_SetVtxDesc(state, GX_VA_TEX0MTXIDX, (cpVal >> 1) & 0x1);
                layoutChanged |= DL_SetVtxDesc(state, GX_VA_TEX1MTXIDX, (cpVal >> 2) & 0x1);
                layoutChanged |= DL_SetVtxDesc(state, GX_VA_TEX2MTXIDX, (cpVal >> 3) & 0x1);
                layoutChanged |= DL_SetVtxDesc(state, GX_VA_TEX3MTXIDX, (cpVal >> 4) & 0x1);
                layoutChanged |= DL_SetVtxDesc(state, GX_VA_TEX4MTXIDX, (cpVal >> 5) & 0x1);
                layoutChanged |= DL_SetVtxDesc(state, GX_VA_TEX5MTXIDX, (cpVal >> 6) & 0x1);
                layoutChanged |= DL_SetVtxDesc(state, GX_VA_TEX6MTXIDX, (cpVal >> 7) & 0x1);
                layoutChanged |= DL_SetVtxDesc(state, GX_VA_TEX7MTXIDX, (cpVal >> 8) & 0x1);
                layoutChanged |= DL_SetVtxDesc(state, GX_VA_POS, (cpVal >> 9) & 0x3);
                layoutChanged |= DL_SetVtxDesc(state, GX_VA_NRM, (cpVal >> 11) & 0x3);
                layoutChanged |= DL_SetVtxDesc(state, GX_VA_CLR0, (cpVal >> 13) & 0x3);
                layoutChanged |= DL_SetVtxDesc(state, GX_VA_CLR1, (cpVal >> 15) & 0x3);
            } else if (cpAddr == 0x60) {
                layoutChanged |= DL_SetVtxDesc(state, GX_VA_TEX0, (cpVal >> 0) & 0x3);
                layoutChanged |= DL_SetVtxDesc(state, GX_VA_TEX1, (cpVal >> 2) & 0x3);
                layoutChanged |= DL_SetVtxDesc(state, GX_VA_TEX2, (cpVal >> 4) & 0x3);
                layoutChanged |= DL_SetVtxDesc(state, GX_VA_TEX3, (cpVal >> 6) & 0x3);
                layoutChanged |= DL_SetVtxDesc(state, GX_VA_TEX4, (cpVal >> 8) & 0x3);
                layoutChanged |= DL_SetVtxDesc(state, GX_VA_TEX5, (cpVal >> 10) & 0x3);
                layoutChanged |= DL_SetVtxDesc(state, GX_VA_TEX6, (cpVal >> 12) & 0x3);
                layoutChanged |= DL_SetVtxDesc(state, GX_VA_TEX7, (cpVal >> 14) & 0x3);
            } else if (cpAddr >= 0x70 && cpAddr <= 0x77) {
                RFVtxAttrFmt* attrs = state->vtxFmts[cpAddr - 0x70].attrs;
                layoutChanged |= DL_SetAttrCntType(&attrs[GX_VA_POS], (cpVal >> 0) & 0x1, (cpVal >> 1) & 0x7);
                layoutChanged |= DL_SetAttrFrac(&attrs[GX_VA_POS], (cpVal >> 4) & 0x1F);
                {
                    u32 nrmCntBit = (cpVal >> 9) & 0x1;
                    u32 nrmIdx3 = (cpVal >> 31) & 0x1;
                    const u32 nrmCnt = (nrmCntBit == 1 && nrmIdx3 == 1) ? (u32)GX_NRM_NBT3 : nrmCntBit;
                    layoutChanged |= DL_SetAttrCntType(&attrs[GX_VA_NRM], nrmCnt, (cpVal >> 10) & 0x7);
                }
                layoutChanged |= DL_SetAttrCntType(&attrs[GX_VA_CLR0], (cpVal >> 13) & 0x1, (cpVal >> 14) & 0x7);
                layoutChanged |= DL_SetAttrCntType(&attrs[GX_VA_CLR1], (cpVal >> 17) & 0x1, (cpVal >> 18) & 0x7);
                layoutChanged |= DL_SetAttrCntType(&attrs[GX_VA_TEX0], (cpVal >> 21) & 0x1, (cpVal >> 22) & 0x7);
                layoutChanged |= DL_SetAttrFrac(&attrs[GX_VA_TEX0], (cpVal >> 25) & 0x1F);
            } else if (cpAddr >= 0x80 && cpAddr <= 0x87) {
                RFVtxAttrFmt* attrs = state->vtxFmts[cpAddr - 0x80].attrs;
                layoutChanged |= DL_SetAttrCntType(&attrs[GX_VA_TEX1], (cpVal >> 0) & 0x1, (cpVal >> 1) & 0x7);
                layoutChanged |= DL_SetAttrFrac(&attrs[GX_VA_TEX1], (cpVal >> 4) & 0x1F);
                layoutChanged |= DL_SetAttrCntType(&attrs[GX_VA_TEX2], (cpVal >> 9) & 0x1, (cpVal >> 10) & 0x7);
                layoutChanged |= DL_SetAttrFrac(&attrs[GX_VA_TEX2], (cpVal >> 13) & 0x1F);
                layoutChanged |= DL_SetAttrCntType(&attrs[GX_VA_TEX3], (cpVal >> 18) & 0x1, (cpVal >> 19) & 0x7);
                layoutChanged |= DL_SetAttrFrac(&attrs[GX_VA_TEX3], (cpVal >> 22) & 0x1F);
                layoutChanged |= DL_SetAttrCntType(&attrs[GX_VA_TEX4], (cpVal >> 27) & 0x1, (cpVal >> 28) & 0x7);
            } else if (cpAddr >= 0x90 && cpAddr <= 0x97) {
                RFVtxAttrFmt* attrs = state->vtxFmts[cpAddr - 0x90].attrs;
                layoutChanged |= DL_SetAttrFrac(&attrs[GX_VA_TEX4], (cpVal >> 0) & 0x1F);
                layoutChanged |= DL_SetAttrCntType(&attrs[GX_VA_TEX5], (cpVal >> 5) & 0x1, (cpVal >> 6) & 0x7);
                layoutChanged |= DL_SetAttrFrac(&attrs[GX_VA_TEX5], (cpVal >> 9) & 0x1F);
                layoutChanged |= DL_SetAttrCntType(&attrs[GX_VA_TEX6], (cpVal >> 14) & 0x1, (cpVal >> 15) & 0x7);
                layoutChanged |= DL_SetAttrFrac(&attrs[GX_VA_TEX6], (cpVal >> 18) & 0x1F);
                layoutChanged |= DL_SetAttrCntType(&attrs[GX_VA_TEX7], (cpVal >> 23) & 0x1, (cpVal >> 24) & 0x7);
                layoutChanged |= DL_SetAttrFrac(&attrs[GX_VA_TEX7], (cpVal >> 27) & 0x1F);
            } else if (cpAddr == 0x30 || cpAddr == 0x40) {
                DL_ProcessCPCommand(state, cpAddr, cpVal);
            } else if (cpAddr >= 0xA0 && cpAddr <= 0xAB) {
                DL_ProcessCPCommand(state, cpAddr, cpVal);
            } else if (cpAddr >= 0xB0 && cpAddr <= 0xBB) {
                layoutChanged |= DL_ProcessCPCommand(state, cpAddr, cpVal);
            }
            if (layoutChanged)
                state->vtxLayoutGen++;
            break;
        }

        case GX_LOAD_XF_REG: {
            if (pos + 4 > nbytes)
                goto done;
            u32 header = DL_ReadU32(data + pos);
            pos += 4;
            u32 count = ((header >> 16) & 0xFFFF) + 1;
            u32 xfAddr = header & 0xFFFF;
            if (pos + count * 4 > nbytes)
                goto done;
            const u8* xfData = data + pos;

            u32 xfDirty = 0;
            for (u32 i = 0; i < count; i++) {
                u32 addr = xfAddr + i;
                u32 val = DL_ReadU32(xfData + i * 4);

                if (addr == 0x1009) {
                    const u8 numChans = val & 0x3;
                    if (state->numChans != numChans) {
                        state->numChans = numChans;
                        xfDirty |= RF_DIRTY_LIGHTING;
                    }
                } else if (addr == 0x103F) {
                    const u8 numTexGens = val & 0xF;
                    if (state->numTexGens != numTexGens) {
                        state->numTexGens = numTexGens;
                        xfDirty |= RF_DIRTY_TEXGEN;
                    }
                } else if (addr >= 0x1040 && addr <= 0x1047) {
                    u32 idx = addr - 0x1040;
                    u32 projection = (val >> 1) & 0x1;
                    u32 texgentype = (val >> 4) & 0x7;
                    u32 sourcerow = (val >> 7) & 0x1F;
                    RFTexCoordGen& gen = state->texCoordGens[idx];
                    const GXTexGenType prevType = gen.type;
                    const GXTexGenSrc prevSrc = gen.src;

                    if (texgentype == 0) {
                        gen.type = projection ? GX_TG_MTX3x4 : GX_TG_MTX2x4;
                    } else if (texgentype == 2 || texgentype == 3) {
                        gen.type = GX_TG_SRTG;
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
                    gen.src = gxSrc;
                    if (gen.type != prevType || gen.src != prevSrc)
                        xfDirty |= RF_DIRTY_TEXGEN;
                } else if (addr >= 0x1050 && addr <= 0x1057) {
                    u32 idx = addr - 0x1050;
                    u32 ptIndex = val & 0x3F;
                    bool normalize = (val >> 8) & 1;
                    const GXBool nextNormalize = normalize ? GX_TRUE : GX_FALSE;
                    const GXPTTexMtx nextPostMtx = (GXPTTexMtx)(GX_PTTEXMTX0 + ptIndex);
                    RFTexCoordGen& gen = state->texCoordGens[idx];
                    if (gen.normalize != nextNormalize || gen.postMtx != nextPostMtx) {
                        gen.normalize = nextNormalize;
                        gen.postMtx = nextPostMtx;
                        xfDirty |= RF_DIRTY_TEXGEN;
                    }
                } else if (addr == 0x100A || addr == 0x100B) {
                    u32 idx = addr - 0x100A;
                    GXColor c;
                    c.a = (val >> 24) & 0xFF;
                    c.b = (val >> 16) & 0xFF;
                    c.g = (val >> 8) & 0xFF;
                    c.r = val & 0xFF;
                    if (!DL_ColorEqual(state->chanAmbColor[idx * 2], c) ||
                        !DL_ColorEqual(state->chanAmbColor[idx * 2 + 1], c)) {
                        state->chanAmbColor[idx * 2] = c;
                        state->chanAmbColor[idx * 2 + 1] = c;
                        xfDirty |= RF_DIRTY_LIGHTDATA;
                    }
                } else if (addr == 0x100C || addr == 0x100D) {
                    u32 idx = addr - 0x100C;
                    GXColor c;
                    c.a = (val >> 24) & 0xFF;
                    c.b = (val >> 16) & 0xFF;
                    c.g = (val >> 8) & 0xFF;
                    c.r = val & 0xFF;
                    if (!DL_ColorEqual(state->chanMatColor[idx * 2], c) ||
                        !DL_ColorEqual(state->chanMatColor[idx * 2 + 1], c)) {
                        state->chanMatColor[idx * 2] = c;
                        state->chanMatColor[idx * 2 + 1] = c;
                        xfDirty |= RF_DIRTY_LIGHTDATA;
                    }
                } else if (addr >= 0x0600 && addr <= 0x067F) {
                    u32 lightIdx = (addr - 0x0600) / 16;
                    u32 field = (addr - 0x0600) % 16;
                    if (lightIdx < 8) {
                        RFLightState* ls = &state->lights[lightIdx];
                        bool changed = false;
                        switch (field) {
                        case 0x03: {
                            u8 cr = (val >> 24) & 0xFF;
                            u8 cg = (val >> 16) & 0xFF;
                            u8 cb = (val >> 8) & 0xFF;
                            u8 ca = val & 0xFF;
                            changed |= DL_StoreF32(&ls->color.r, cr / 255.0f);
                            changed |= DL_StoreF32(&ls->color.g, cg / 255.0f);
                            changed |= DL_StoreF32(&ls->color.b, cb / 255.0f);
                            changed |= DL_StoreF32(&ls->color.a, ca / 255.0f);
                            break;
                        }
                        case 0x04:
                            changed = DL_StoreF32Bits(&ls->a0, val);
                            break;
                        case 0x05:
                            changed = DL_StoreF32Bits(&ls->a1, val);
                            break;
                        case 0x06:
                            changed = DL_StoreF32Bits(&ls->a2, val);
                            break;
                        case 0x07:
                            changed = DL_StoreF32Bits(&ls->k0, val);
                            break;
                        case 0x08:
                            changed = DL_StoreF32Bits(&ls->k1, val);
                            break;
                        case 0x09:
                            changed = DL_StoreF32Bits(&ls->k2, val);
                            break;
                        case 0x0A:
                            changed = DL_StoreF32Bits(&ls->posX, val);
                            break;
                        case 0x0B:
                            changed = DL_StoreF32Bits(&ls->posY, val);
                            break;
                        case 0x0C:
                            changed = DL_StoreF32Bits(&ls->posZ, val);
                            break;
                        case 0x0D:
                            changed = DL_StoreF32Bits(&ls->dirX, val);
                            break;
                        case 0x0E:
                            changed = DL_StoreF32Bits(&ls->dirY, val);
                            break;
                        case 0x0F:
                            changed = DL_StoreF32Bits(&ls->dirZ, val);
                            break;
                        }
                        if (changed)
                            xfDirty |= RF_DIRTY_LIGHTDATA;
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
                    RFChannelConfig& cfg = state->channelConfig[ch];
                    RFChannelConfig prev;
                    memcpy(&prev, &cfg, sizeof(prev));
                    cfg.matSrc = (GXColorSrc)matSrc;
                    cfg.ambSrc = (GXColorSrc)ambSrc;
                    cfg.lightingEnabled = enable ? GX_TRUE : GX_FALSE;
                    cfg.lightMask = lightMask0 | (lightMask4 << 4);
                    cfg.diffFn = (GXDiffuseFn)diffFn;
                    if (!attnEnable) {
                        cfg.attnFn = GX_AF_NONE;
                    } else if (attnSelect) {
                        cfg.attnFn = GX_AF_SPOT;
                    } else {
                        cfg.attnFn = GX_AF_SPEC;
                    }
                    if (memcmp(&prev, &cfg, sizeof(prev)) != 0)
                        xfDirty |= RF_DIRTY_LIGHTING;
                } else if (addr == 0x1018) {
                    const GXTexMtx mtx[4] = {
                        (GXTexMtx)((val >> 6) & 0x3F),
                        (GXTexMtx)((val >> 12) & 0x3F),
                        (GXTexMtx)((val >> 18) & 0x3F),
                        (GXTexMtx)((val >> 24) & 0x3F),
                    };
                    if (DL_SetTexGenMtx(state, 0, mtx))
                        xfDirty |= RF_DIRTY_TEXGEN;
                    xfDirty |= DL_SetCurrentPnMtx(state, val);
                } else if (addr == 0x1019) {
                    const GXTexMtx mtx[4] = {
                        (GXTexMtx)(val & 0x3F),
                        (GXTexMtx)((val >> 6) & 0x3F),
                        (GXTexMtx)((val >> 12) & 0x3F),
                        (GXTexMtx)((val >> 18) & 0x3F),
                    };
                    if (DL_SetTexGenMtx(state, 4, mtx))
                        xfDirty |= RF_DIRTY_TEXGEN;
                }

                DL_ApplyXFWord(state, addr, val, &xfDirty);
            }
            if (xfDirty)
                setDirty(state, xfDirty);

            pos += count * 4;
            break;
        }

        case GX_LOAD_INDX_A:
        case GX_LOAD_INDX_B:
        case GX_LOAD_INDX_C:
        case GX_LOAD_INDX_D: {
            if (pos + 4 > nbytes)
                goto done;
            u32 reg = DL_ReadU32(data + pos);
            pos += 4;
            GXAttr sourceArray = GX_POS_MTX_ARRAY;
            if (cmd == GX_LOAD_INDX_B)
                sourceArray = GX_NRM_MTX_ARRAY;
            else if (cmd == GX_LOAD_INDX_C)
                sourceArray = GX_TEX_MTX_ARRAY;
            else if (cmd == GX_LOAD_INDX_D)
                sourceArray = GX_LIGHT_ARRAY;
            if (!replayList) {
                DL_ApplyIndexedXFLoad(state, sourceArray, reg);
            }
            break;
        }

        case GX_LOAD_BP_REG: {
            if (pos + 4 > nbytes)
                goto done;
            u32 bpVal = DL_ReadU32(data + pos);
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
                s_bpRegFileInit = true;
            }
            u32 mergeBase = s_bpRegFile[bpReg];
            if (bpReg == 0x41) {
                mergeBase &= ~0x18u;
                if (state->colorUpdate) mergeBase |= 0x8u;
                if (state->alphaUpdate) mergeBase |= 0x10u;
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
                RFBlendState prevBlend;
                memcpy(&prevBlend, &state->blend, sizeof(prevBlend));
                const GXBool prevColorUpdate = state->colorUpdate;
                const GXBool prevAlphaUpdate = state->alphaUpdate;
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
                if (prevColorUpdate != state->colorUpdate || prevAlphaUpdate != state->alphaUpdate ||
                    memcmp(&prevBlend, &state->blend, sizeof(prevBlend)) != 0)
                    setDirty(state, RF_DIRTY_BLEND);
            } else if (bpReg == 0xF3) {
                RFAlphaCompareState prev;
                memcpy(&prev, &state->alphaCompare, sizeof(prev));
                state->alphaCompare.ref0 = bpData & 0xFF;
                state->alphaCompare.ref1 = (bpData >> 8) & 0xFF;
                state->alphaCompare.comp0 = (GXCompare)((bpData >> 16) & 0x7);
                state->alphaCompare.comp1 = (GXCompare)((bpData >> 19) & 0x7);
                state->alphaCompare.op = (GXAlphaOp)((bpData >> 22) & 0x3);
                if (memcmp(&prev, &state->alphaCompare, sizeof(prev)) != 0)
                    setDirty(state, RF_DIRTY_ALPHA);
            } else if (bpReg == 0x40) {
                bool compareEnable = (bpData >> 0) & 0x1;
                u8 func = (bpData >> 1) & 0x7;
                bool writeEnable = (bpData >> 4) & 0x1;
                RFZModeState prev;
                memcpy(&prev, &state->zMode, sizeof(prev));
                state->zMode.enable = compareEnable ? GX_TRUE : GX_FALSE;
                state->zMode.func = (GXCompare)func;
                state->zMode.updateEnable = writeEnable ? GX_TRUE : GX_FALSE;
                if (memcmp(&prev, &state->zMode, sizeof(prev)) != 0)
                    setDirty(state, RF_DIRTY_ZMODE);
            } else if (bpReg == 0x43) {
                const GXBool zCompLoc = ((bpData >> 6) & 0x1) ? GX_TRUE : GX_FALSE;
                if (state->zCompLoc != zCompLoc) {
                    state->zCompLoc = zCompLoc;
                    setDirty(state, RF_DIRTY_ZTEX);
                }
            } else if (bpReg == 0xF4) {
                const u32 bias = bpData & 0xFFFFFF;
                if (state->zTexture.bias != bias) {
                    state->zTexture.bias = bias;
                    setDirty(state, RF_DIRTY_ZTEX);
                }
            } else if (bpReg == 0xF5) {
                static const GXTexFmt zTexFmts[] = {
                    GX_TF_Z8, GX_TF_Z16, GX_TF_Z24X8, GX_TF_Z24X8,
                };
                u8 type = bpData & 0x3;
                const GXTexFmt fmt = zTexFmts[type];
                const GXZTexOp op = (GXZTexOp)((bpData >> 2) & 0x3);
                if (state->zTexture.fmt != fmt || state->zTexture.op != op) {
                    state->zTexture.fmt = fmt;
                    state->zTexture.op = op;
                    setDirty(state, RF_DIRTY_ZTEX);
                }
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
                    RFTexObjState& tex = state->textures[texIdx];
                    bool changed = tex.wrapS != (GXTexWrapMode)ws || tex.wrapT != (GXTexWrapMode)wt ||
                                   tex.magFilter != (GXTexFilter)mag ||
                                   tex.minFilter != (GXTexFilter)min;
                    tex.wrapS = (GXTexWrapMode)ws;
                    tex.wrapT = (GXTexWrapMode)wt;
                    tex.magFilter = (GXTexFilter)mag;
                    tex.minFilter = (GXTexFilter)min;
                    changed |= DL_StoreF32(&tex.lodBias, lodBias);
                    if (changed)
                        setDirty(state, RF_DIRTY_TEXTURE);
                }
            } else if ((bpReg >= 0x84 && bpReg <= 0x87) || (bpReg >= 0xA4 && bpReg <= 0xA7)) {
                u32 texIdx = (bpReg >= 0xA4) ? (bpReg - 0xA4) + 4 : (bpReg - 0x84);
                u8 minLodFixed = (u8)(bpData & 0xFF);
                u8 maxLodFixed = (u8)((bpData >> 8) & 0xFF);
                if (texIdx < GX_MAX_TEXMAP) {
                    bool changed = DL_StoreF32(&state->textures[texIdx].minLOD, (f32)minLodFixed / 16.0f);
                    changed |= DL_StoreF32(&state->textures[texIdx].maxLOD, (f32)maxLodFixed / 16.0f);
                    if (changed)
                        setDirty(state, RF_DIRTY_TEXTURE);
                }
            } else if (bpReg >= 0x94 && bpReg <= 0x97) {
                rfResolveDisplayListTexture(state, bpReg - 0x94, bpData << 5);
                setDirty(state, RF_DIRTY_TEXTURE);
            } else if (bpReg >= 0xB4 && bpReg <= 0xB7) {
                rfResolveDisplayListTexture(state, (bpReg - 0xB4) + 4,
                                            bpData << 5);
                setDirty(state, RF_DIRTY_TEXTURE);
            } else if ((bpReg >= 0x88 && bpReg <= 0x8B) || (bpReg >= 0xA8 && bpReg <= 0xAB)) {
                u32 texIdx = (bpReg >= 0xA8) ? (bpReg - 0xA8) + 4 : (bpReg - 0x88);
                u16 width = (bpData & 0x3FF) + 1;
                u16 height = ((bpData >> 10) & 0x3FF) + 1;
                u8 format = (bpData >> 20) & 0x0F;
                if (texIdx < GX_MAX_TEXMAP) {
                    RFTexObjState& tex = state->textures[texIdx];
                    const GXBool prevValid = tex.valid;
                    bool changed = tex.width != width || tex.height != height ||
                                   tex.format != (GXTexFmt)format;
                    tex.width = width;
                    tex.height = height;
                    tex.format = (GXTexFmt)format;
                    if (tex.data)
                        tex.valid = GX_TRUE;
                    if (changed || tex.valid != prevValid)
                        setDirty(state, RF_DIRTY_TEXTURE);
                }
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
                u32 dirty = 0;
                if (state->numTexGens != numTexGens) {
                    state->numTexGens = numTexGens;
                    dirty |= RF_DIRTY_TEXGEN;
                }
                if (state->numChans != numChans) {
                    state->numChans = numChans;
                    dirty |= RF_DIRTY_LIGHTING;
                }
                if (state->numTevStages != numTevStages) {
                    state->numTevStages = numTevStages;
                    dirty |= RF_DIRTY_TEV;
                }
                if (state->cullMode != cullMode) {
                    state->cullMode = cullMode;
                    dirty |= RF_DIRTY_CULL;
                }
                if (state->numIndStages != numIndStages) {
                    state->numIndStages = numIndStages;
                    dirty |= RF_DIRTY_INDIRECT;
                }
                if (dirty)
                    setDirty(state, dirty);
            } else if (bpReg >= 0x28 && bpReg <= 0x2F) {
                u32 trefIdx = bpReg - 0x28;
                u32 evenStage = trefIdx * 2;
                u32 oddStage = evenStage + 1;
                bool changed = false;

                if (evenStage < GX_MAX_TEVSTAGE) {
                    u8 texMap = bpData & 0x7;
                    u8 texCoord = (bpData >> 3) & 0x7;
                    bool texEnable = (bpData >> 6) & 0x1;
                    u8 colorChan = (bpData >> 7) & 0x7;
                    GXChannelID chanId;
                    if (colorChan == 0)
                        chanId = GX_COLOR0A0;
                    else if (colorChan == 1)
                        chanId = GX_COLOR1A1;
                    else
                        chanId = GX_COLOR_NULL;
                    changed |= DL_SetTevOrder(&state->tevStages[evenStage],
                                              texEnable ? (GXTexMapID)texMap : GX_TEXMAP_NULL,
                                              (GXTexCoordID)texCoord, chanId);
                }
                if (oddStage < GX_MAX_TEVSTAGE) {
                    u8 texMap = (bpData >> 12) & 0x7;
                    u8 texCoord = (bpData >> 15) & 0x7;
                    bool texEnable = (bpData >> 18) & 0x1;
                    u8 colorChan = (bpData >> 19) & 0x7;
                    GXChannelID chanId;
                    if (colorChan == 0)
                        chanId = GX_COLOR0A0;
                    else if (colorChan == 1)
                        chanId = GX_COLOR1A1;
                    else
                        chanId = GX_COLOR_NULL;
                    changed |= DL_SetTevOrder(&state->tevStages[oddStage],
                                              texEnable ? (GXTexMapID)texMap : GX_TEXMAP_NULL,
                                              (GXTexCoordID)texCoord, chanId);
                }
                if (changed)
                    setDirty(state, RF_DIRTY_TEV);
            } else if (bpReg >= 0xC0 && bpReg <= 0xDF) {
                bool isAlpha = (bpReg & 1);
                u32 stage = (bpReg - 0xC0) / 2;
                if (stage < GX_MAX_TEVSTAGE) {
                    RFTevStage& tev = state->tevStages[stage];
                    RFTevColorPass prevColorIn;
                    RFTevAlphaPass prevAlphaIn;
                    RFTevOpConfig prevColorOp;
                    RFTevOpConfig prevAlphaOp;
                    const GXTevSwapSel prevRasSwap = tev.rasSwap;
                    const GXTevSwapSel prevTexSwap = tev.texSwap;
                    memcpy(&prevColorIn, &tev.colorIn, sizeof(prevColorIn));
                    memcpy(&prevAlphaIn, &tev.alphaIn, sizeof(prevAlphaIn));
                    memcpy(&prevColorOp, &tev.colorOp, sizeof(prevColorOp));
                    memcpy(&prevAlphaOp, &tev.alphaOp, sizeof(prevAlphaOp));
                    if (!isAlpha) {
                        tev.colorIn.d = (GXTevColorArg)(bpData & 0xF);
                        tev.colorIn.c = (GXTevColorArg)((bpData >> 4) & 0xF);
                        tev.colorIn.b = (GXTevColorArg)((bpData >> 8) & 0xF);
                        tev.colorIn.a = (GXTevColorArg)((bpData >> 12) & 0xF);
                        u8 bias = (bpData >> 16) & 0x3;
                        u8 op = (bpData >> 18) & 0x1;
                        u8 clamp = (bpData >> 19) & 0x1;
                        u8 scale = (bpData >> 20) & 0x3;
                        u8 dest = (bpData >> 22) & 0x3;
                        if (bias == 3) {
                            tev.colorOp.op = (GXTevOp)(GX_TEV_COMP_R8_GT + scale * 2 + op);
                            tev.colorOp.bias = GX_TB_ZERO;
                            tev.colorOp.scale = GX_CS_SCALE_1;
                        } else {
                            tev.colorOp.op = (GXTevOp)op;
                            tev.colorOp.bias = (GXTevBias)bias;
                            tev.colorOp.scale = (GXTevScale)scale;
                        }
                        tev.colorOp.clamp = (GXBool)clamp;
                        tev.colorOp.outReg = (GXTevRegID)dest;
                    } else {
                        tev.rasSwap = (GXTevSwapSel)(bpData & 0x3);
                        tev.texSwap = (GXTevSwapSel)((bpData >> 2) & 0x3);
                        tev.alphaIn.d = (GXTevAlphaArg)((bpData >> 4) & 0x7);
                        tev.alphaIn.c = (GXTevAlphaArg)((bpData >> 7) & 0x7);
                        tev.alphaIn.b = (GXTevAlphaArg)((bpData >> 10) & 0x7);
                        tev.alphaIn.a = (GXTevAlphaArg)((bpData >> 13) & 0x7);
                        u8 bias = (bpData >> 16) & 0x3;
                        u8 op = (bpData >> 18) & 0x1;
                        u8 clamp = (bpData >> 19) & 0x1;
                        u8 scale = (bpData >> 20) & 0x3;
                        u8 dest = (bpData >> 22) & 0x3;
                        if (bias == 3) {
                            tev.alphaOp.op = (GXTevOp)(GX_TEV_COMP_R8_GT + scale * 2 + op);
                            tev.alphaOp.bias = GX_TB_ZERO;
                            tev.alphaOp.scale = GX_CS_SCALE_1;
                        } else {
                            tev.alphaOp.op = (GXTevOp)op;
                            tev.alphaOp.bias = (GXTevBias)bias;
                            tev.alphaOp.scale = (GXTevScale)scale;
                        }
                        tev.alphaOp.clamp = (GXBool)clamp;
                        tev.alphaOp.outReg = (GXTevRegID)dest;
                    }
                    if (memcmp(&prevColorIn, &tev.colorIn, sizeof(prevColorIn)) != 0 ||
                        memcmp(&prevColorOp, &tev.colorOp, sizeof(prevColorOp)) != 0 ||
                        memcmp(&prevAlphaIn, &tev.alphaIn, sizeof(prevAlphaIn)) != 0 ||
                        memcmp(&prevAlphaOp, &tev.alphaOp, sizeof(prevAlphaOp)) != 0 ||
                        prevRasSwap != tev.rasSwap || prevTexSwap != tev.texSwap)
                        setDirty(state, RF_DIRTY_TEV);
                }
            } else if (bpReg >= 0xE0 && bpReg <= 0xE7) {
                bool isHigh = (bpReg & 1);
                u32 regIdx = (bpReg - 0xE0) / 2;
                u8 type = (bpData >> 23) & 0x1;
                u16 lo = bpData & 0x7FF;
                u16 hi = (bpData >> 12) & 0x7FF;
                bool changed = false;
                if (type == 0) {
                    s16 loS16 = (s16)((lo & 0x400) ? (lo | 0xF800) : lo);
                    s16 hiS16 = (s16)((hi & 0x400) ? (hi | 0xF800) : hi);
                    if (regIdx < GX_MAX_TEVREG &&
                        !(regIdx == 2 && s_skipDisplayListTevColorReg1)) {
                        GXColorS10& reg = state->tevRegs[regIdx];
                        if (!isHigh) {
                            changed = reg.r != loS16 || reg.a != hiS16;
                            reg.r = loS16;
                            reg.a = hiS16;
                        } else {
                            changed = reg.b != loS16 || reg.g != hiS16;
                            reg.b = loS16;
                            reg.g = hiS16;
                        }
                    }
                } else {
                    u8 loVal = (u8)(lo > 255 ? 255 : lo);
                    u8 hiVal = (u8)(hi > 255 ? 255 : hi);
                    if (regIdx < GX_MAX_KCOLOR) {
                        GXColor& reg = state->tevKColors[regIdx];
                        if (!isHigh) {
                            changed = reg.r != loVal || reg.a != hiVal;
                            reg.r = loVal;
                            reg.a = hiVal;
                        } else {
                            changed = reg.b != loVal || reg.g != hiVal;
                            reg.b = loVal;
                            reg.g = hiVal;
                        }
                    }
                }
                if (changed)
                    setDirty(state, RF_DIRTY_TEVREG);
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
                    const GXFogType fogType = (GXFogType)fsel;
                    u32 a_hex = (fogHW_a & 0xFFFFF) << 12;
                    u32 c_hex = (fogHW_c & 0xFFFFF) << 12;
                    f32 A_f, C_f;
                    memcpy(&A_f, &a_hex, sizeof(f32));
                    memcpy(&C_f, &c_hex, sizeof(f32));
                    f32 B_mant = (f32)fogHW_bm / 8388638.0f;
                    f32 scaleA = (f32)(1u << (fogHW_bexp & 0x1F));
                    f32 scaleB = (fogHW_bexp > 0) ? (f32)(1u << ((fogHW_bexp - 1) & 0x1F)) : 0.5f;
                    rfDLSetFogCoefs(A_f * scaleA, B_mant * scaleB, C_f);
                    if (state->fog.type != fogType) {
                        state->fog.type = fogType;
                        setDirty(state, RF_DIRTY_FOG);
                    }
                    break;
                }
                case 0xF2: {
                    bool changed = DL_StoreF32(&state->fog.color.r, ((bpData >> 16) & 0xFF) / 255.0f);
                    changed |= DL_StoreF32(&state->fog.color.g, ((bpData >> 8) & 0xFF) / 255.0f);
                    changed |= DL_StoreF32(&state->fog.color.b, (bpData & 0xFF) / 255.0f);
                    if (changed)
                        setDirty(state, RF_DIRTY_FOG);
                    break;
                }
                }
            } else if (bpReg >= 0xF6 && bpReg <= 0xFD) {
                u32 kselIdx = bpReg - 0xF6;
                u32 evenStage = kselIdx * 2;
                u32 oddStage = evenStage + 1;
                u8 kcSel0 = (bpData >> 4) & 0x1F;
                u8 kaSel0 = (bpData >> 9) & 0x1F;
                u8 kcSel1 = (bpData >> 14) & 0x1F;
                u8 kaSel1 = (bpData >> 19) & 0x1F;
                bool changed = false;
                if (evenStage < GX_MAX_TEVSTAGE) {
                    changed |= DL_SetTevKSel(&state->tevStages[evenStage], (GXTevKColorSel)kcSel0,
                                             (GXTevKAlphaSel)kaSel0);
                }
                if (oddStage < GX_MAX_TEVSTAGE) {
                    changed |= DL_SetTevKSel(&state->tevStages[oddStage], (GXTevKColorSel)kcSel1,
                                             (GXTevKAlphaSel)kaSel1);
                }
                u32 tableIdx = kselIdx / 2;
                if (tableIdx < GX_MAX_TEVSWAP) {
                    u8 swapA = bpData & 0x3;
                    u8 swapB = (bpData >> 2) & 0x3;
                    RFTevSwap& swap = state->tevSwapTable[tableIdx];
                    if ((kselIdx & 1) == 0) {
                        changed |= swap.red != (GXTevColorChan)swapA ||
                                   swap.green != (GXTevColorChan)swapB;
                        swap.red = (GXTevColorChan)swapA;
                        swap.green = (GXTevColorChan)swapB;
                    } else {
                        changed |= swap.blue != (GXTevColorChan)swapA ||
                                   swap.alpha != (GXTevColorChan)swapB;
                        swap.blue = (GXTevColorChan)swapA;
                        swap.alpha = (GXTevColorChan)swapB;
                    }
                }
                if (changed)
                    setDirty(state, RF_DIRTY_TEV);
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
                    RFTevStage& tev = state->tevStages[stageIdx];
                    const size_t indBegin = offsetof(RFTevStage, indTexStage);
                    u8 prev[sizeof(RFTevStage) - offsetof(RFTevStage, indTexStage)];
                    memcpy(prev, (const u8*)&tev + indBegin, sizeof(prev));
                    tev.indTexStage = (GXIndTexStageID)indStage;
                    tev.indTexFormat = (GXIndTexFormat)fmt;
                    tev.indTexBiasSel = (GXIndTexBiasSel)bias;
                    tev.indTexAlphaSel = (GXIndTexAlphaSel)alphaSelect;
                    tev.indTexMtxId = (GXIndTexMtxID)mtxId;
                    tev.indTexWrapS = (GXIndTexWrap)wrapS;
                    tev.indTexWrapT = (GXIndTexWrap)wrapT;
                    tev.indTexUseOrigLOD = utcLod ? GX_TRUE : GX_FALSE;
                    tev.indTexAddPrev = addPrev ? GX_TRUE : GX_FALSE;
                    if (memcmp(prev, (const u8*)&tev + indBegin, sizeof(prev)) != 0)
                        setDirty(state, RF_DIRTY_INDIRECT);
                }
            } else if (bpReg == 0x27) {
                RFIndStage prev[GX_MAX_INDTEXSTAGE];
                memcpy(prev, state->indStages, sizeof(prev));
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
                if (memcmp(prev, state->indStages, sizeof(prev)) != 0)
                    setDirty(state, RF_DIRTY_INDIRECT);
            } else if (bpReg == 0x25 || bpReg == 0x26) {
                u32 baseStage = (bpReg - 0x25) * 2;
                RFIndStage prev[GX_MAX_INDTEXSTAGE];
                memcpy(prev, state->indStages, sizeof(prev));
                if (baseStage < GX_MAX_INDTEXSTAGE) {
                    state->indStages[baseStage].scaleS = (GXIndTexScale)(bpData & 0xF);
                    state->indStages[baseStage].scaleT = (GXIndTexScale)((bpData >> 4) & 0xF);
                }
                if (baseStage + 1 < GX_MAX_INDTEXSTAGE) {
                    state->indStages[baseStage + 1].scaleS = (GXIndTexScale)((bpData >> 8) & 0xF);
                    state->indStages[baseStage + 1].scaleT = (GXIndTexScale)((bpData >> 12) & 0xF);
                }
                if (memcmp(prev, state->indStages, sizeof(prev)) != 0)
                    setDirty(state, RF_DIRTY_INDIRECT);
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
                    RFIndTexMtxInfo& info = state->indTexMtx[mtxIdx];
                    RFIndTexMtxInfo prev;
                    memcpy(&prev, &info, sizeof(prev));
                    info.mtx[0][colIdx] = row0val / 1024.0f;
                    info.mtx[1][colIdx] = row1val / 1024.0f;
                    u32 shift = colIdx * 2;
                    u8 raw = info.adjScaleRaw;
                    raw = (raw & ~(3u << shift)) | (scaleBits << shift);
                    info.adjScaleRaw = raw;
                    info.scaleExp = (s8)((raw & 0x1F) - 17);
                    if (memcmp(&prev, &info, sizeof(prev)) != 0)
                        setDirty(state, RF_DIRTY_INDIRECT);
                }
            }
            break;
        }

        default:
            goto done;
        }
        stateChanged = true;
    }

done:
    if (emitDraws) rfGXDLFlushBatch(captureTarget, drawCommandIndex - 1);
    if (replayList && s_dlBatchVertCount > 0 && replayDrawIdx < replayList->draws.size()) {
        const RFDLCachedDraw& d = replayList->draws[replayDrawIdx++];
        rfGXDLReplayCachedDraw(replayList, d, replayBaseHandle, replayBaseOffset, usePersistent);
        s_dlBatchVertCount = 0;
    }
    return;
}

void rfGXReplayDisplayListStateOnly(const void* list, u32 nbytes) {
    rfGXParseDisplayListInternal(list, nbytes, false);
}

void rfGXReplayDisplayListStateOnlyEx(RFGXState* state, GXBool nativeEndian, const void* list,
                                      u32 nbytes) {
    RFGXState* prevState = s_dlReplayStateOverride;
    GXBool prevNativeEndianValid = s_dlReplayNativeEndianOverrideValid;
    GXBool prevNativeEndian = s_dlReplayNativeEndianOverride;

    s_dlReplayStateOverride = state;
    s_dlReplayNativeEndianOverrideValid = GX_TRUE;
    s_dlReplayNativeEndianOverride = nativeEndian;
    rfGXParseDisplayListInternal(list, nbytes, false);
    s_dlReplayStateOverride = prevState;
    s_dlReplayNativeEndianOverrideValid = prevNativeEndianValid;
    s_dlReplayNativeEndianOverride = prevNativeEndian;
}

static inline bool DL_CanReplayDrawsDirect(const RFDLCachedList& entry, const RFGXState* state) {
    return entry.stateFree && state->vtxArrays[GX_VA_POS].data &&
           state->vtxArrays[GX_VA_POS].stride != 0;
}

static constexpr size_t RF_DL_CACHE_MAX_ENTRIES = 4000;
static constexpr size_t RF_DL_CACHE_TARGET_ENTRIES = 3000;
static constexpr u32 RF_DL_CACHE_AGE_BUCKETS = 256;

static u32 s_dlEvictBlockedEpoch = 0xFFFFFFFFu;

static void DL_EvictLeastRecentlyUsed(void) {
    const size_t total = s_dlCache.entries.size();
    if (total <= RF_DL_CACHE_TARGET_ENTRIES)
        return;

    const u32 curEpoch = rainfall::gx::GetDevice().FrameEpoch();
    if (s_dlEvictBlockedEpoch == curEpoch)
        return;

    size_t wanted = total - RF_DL_CACHE_TARGET_ENTRIES;

    size_t ageCounts[RF_DL_CACHE_AGE_BUCKETS] = {};
    for (const auto& kv : s_dlCache.entries) {
        u32 age = curEpoch - kv.second.lastUsedEpoch;
        if (age == 0)
            continue;
        if (age >= RF_DL_CACHE_AGE_BUCKETS)
            age = RF_DL_CACHE_AGE_BUCKETS - 1;
        ageCounts[age]++;
    }

    size_t evictable = 0;
    u32 cutoff = RF_DL_CACHE_AGE_BUCKETS - 1;
    for (u32 age = RF_DL_CACHE_AGE_BUCKETS - 1; age >= 1; age--) {
        evictable += ageCounts[age];
        cutoff = age;
        if (evictable >= wanted)
            break;
    }
    if (evictable == 0) {
        s_dlEvictBlockedEpoch = curEpoch;
        return;
    }
    if (wanted > evictable)
        wanted = evictable;

    size_t removed = 0;
    for (auto it = s_dlCache.entries.begin();
         it != s_dlCache.entries.end() && removed < wanted;) {
        u32 age = curEpoch - it->second.lastUsedEpoch;
        if (age >= RF_DL_CACHE_AGE_BUCKETS)
            age = RF_DL_CACHE_AGE_BUCKETS - 1;
        if (age >= cutoff) {
            DL_ReleasePersistent(it->second);
            free(it->second.vertexData);
            it = s_dlCache.entries.erase(it);
            removed++;
        } else {
            ++it;
        }
    }

    if (removed == 0) {
        s_dlEvictBlockedEpoch = curEpoch;
        return;
    }

    DL_MruInvalidate();

    for (auto it = s_dlCaptureFailures.begin(); it != s_dlCaptureFailures.end();) {
        it = (it->second != curEpoch) ? s_dlCaptureFailures.erase(it) : std::next(it);
    }

#ifdef __3DS__
    const bool resetPersistent = rfC3DDiagPageReclaim() == 0;
#else
    const bool resetPersistent = true;
#endif
    if (resetPersistent && g_rfBackend) {
        g_rfBackend->resetPersistentVertices();
        rfRendererBumpResourceGeneration();
    }

    g_rfDLCacheGeneration++;
}

#ifdef __GNUC__
__attribute__((hot))
#endif
void GXCallDisplayList(const void* list, u32 nbytes) {
    if (!list || nbytes == 0) return;
    RFPhaseMark phaseMark("gx-displist");

    rfGXDLFlushBatch(nullptr, 0);

    if (s_dlCache.entries.size() >= RF_DL_CACHE_MAX_ENTRIES) {
        DL_EvictLeastRecentlyUsed();
    }

    RFGXState* state = DL_GetState();

    {
        const u8 posDesc = state->vtxDesc[GX_VA_POS];
        if (state->vtxArrays[GX_VA_POS].nativeEndian &&
            !state->vtxArrays[GX_VA_POS].immutable &&
            (posDesc == GX_INDEX8 || posDesc == GX_INDEX16)) {
            s_dlUncachedDecodeCount++;
            rfGXParseDisplayListInternal(list, nbytes, true);
            return;
        }
    }

    RFDLCacheKey key = { list, nbytes, DL_HashVertexDecodeState(state) };
    RFDLCachedList* cachedEntry = nullptr;

    for (int i = 0; i < 4; i++) {
        if (s_dlMru[i].list == list && s_dlMru[i].nbytes == nbytes && s_dlMru[i].entry) {
            if (s_dlMru[i].decodeStateHash == key.decodeStateHash) {
                cachedEntry = s_dlMru[i].entry;
                if (i > 0) {
                    RFDLMruEntry temp = s_dlMru[i];
                    s_dlMru[i] = s_dlMru[0];
                    s_dlMru[0] = temp;
                }
                break;
            }
        }
    }

    if (!cachedEntry) {
        auto it = s_dlCache.entries.find(key);
        if (it != s_dlCache.entries.end()) {
            cachedEntry = &it->second;
            s_dlMru[3] = s_dlMru[2];
            s_dlMru[2] = s_dlMru[1];
            s_dlMru[1] = s_dlMru[0];
            s_dlMru[0] = { list, nbytes, key.decodeStateHash, cachedEntry };
        }
    }

    if (cachedEntry) {
        RFDLCachedList& entry = *cachedEntry;
        entry.lastUsedEpoch = rainfall::gx::GetDevice().FrameEpoch();
        if (entry.draws.empty()) {
            rfGXParseDisplayListInternal(list, nbytes, false);
            return;
        }

        u64 baseHandle = 0;
        u32 baseOffset = 0;
        const bool usePersistent = DL_EnsurePersistentVertices(entry);

        if (usePersistent) {
            s_dlReplayPersistentCount++;
            baseHandle = entry.persistentVertexHandle;
            baseOffset = entry.persistentVertexOffset;
        } else {
            s_dlReplayFallbackCount++;
            if (!entry.vertexData || entry.vertexDataSize == 0) {
                rfGXParseDisplayListInternal(list, nbytes, false);
                return;
            }
            u32 totalVerts = entry.vertexDataSize / RF_GPU_FIXED_VERTEX_STRIDE;
            u8* dst = allocVertices(rainfall::gx::GetDevice().GPUFrameData(), totalVerts, &baseOffset);
            if (!dst) {
                rfGXParseDisplayListInternal(list, nbytes, false);
                return;
            }
            memcpy(dst, entry.vertexData, entry.vertexDataSize);
        }

        g_rfDLReplayCpuBase = entry.vertexData;
        g_rfDLReplayCpuHandle = baseHandle;
        g_rfDLReplayCpuBaseOffset = baseOffset;
        if (nbytes < 1024 && !DL_CanReplayDrawsDirect(entry, state)) {
            rfGXParseDisplayListInternal(list, nbytes, false, &entry,
                                         baseHandle, baseOffset, usePersistent);
        } else {
            for (const RFDLCachedDraw& d : entry.draws) {
                rfGXDLReplayCachedDraw(&entry, d, baseHandle, baseOffset, usePersistent);
            }
        }
        g_rfDLReplayCpuBase = nullptr;
        g_rfDLReplayCpuHandle = 0;
        g_rfDLReplayCpuBaseOffset = 0;
        return;
    }

    if (DL_CaptureBlockedThisFrame(key)) {
        rfGXParseDisplayListInternal(list, nbytes, false);
        return;
    }

    RFDLCachedList entry = {};
    u32 reserveDraws = nbytes / 96u;
    if (reserveDraws < 8) reserveDraws = 8;
    entry.draws.reserve(reserveDraws);

    s_dlCaptureCount++;
    s_dlCapture.capturing = true;
    s_dlCapture.target = &entry;
    s_dlCapture.vertexBaseOffset = rainfall::gx::GetDevice().GPUFrameData() ? rainfall::gx::GetDevice().GPUFrameData()->cpuWriteOffset : 0;
    s_dlCaptureSawDraw = false;
    s_dlCaptureSawState = false;
    s_dlCaptureInvalid = false;
    {
        RFPhaseScope phaseScope(RF_PHASE_DL_CAPTURE, "displist-capture");
        rfGXParseDisplayListInternal(list, nbytes, true);
    }
    entry.stateFree = !s_dlCaptureSawState;
    u32 capturedVertexBaseOffset = s_dlCapture.vertexBaseOffset;

    s_dlCapture.capturing = false;

    if (s_dlCaptureInvalid || (entry.draws.empty() && s_dlCaptureSawDraw)) {
        DL_NoteCaptureFailed(key);
        return;
    }

    if (!entry.draws.empty()) {
        if (entry.vertexDataSize == 0 || !rainfall::gx::GetDevice().GPUFrameData() ||
            capturedVertexBaseOffset + entry.vertexDataSize > rainfall::gx::GetDevice().GPUFrameData()->cpuWriteOffset) {
            DL_NoteCaptureFailed(key);
            return;
        }
        entry.vertexData = static_cast<u8 *>(malloc(entry.vertexDataSize));
        if (!entry.vertexData) {
            DL_NoteCaptureFailed(key);
            return;
        }
        memcpy(entry.vertexData,
               rainfall::gx::GetDevice().GPUFrameData()->cpuBuffer + capturedVertexBaseOffset,
               entry.vertexDataSize);
        DL_CompactCapturedVertices(entry);
        DL_EnsurePersistentVertices(entry);
    }

    if (!entry.draws.empty() && entry.vertexDataSize > 0 && !entry.vertexData)
        return;

    DL_NoteCaptureSettled(key);
    entry.keyDecodeStateHash = key.decodeStateHash;
    entry.lastUsedEpoch = rainfall::gx::GetDevice().FrameEpoch();
    auto inserted = s_dlCache.entries.emplace(key, std::move(entry));
    if (inserted.second) {
        s_dlMru[3] = s_dlMru[2];
        s_dlMru[2] = s_dlMru[1];
        s_dlMru[1] = s_dlMru[0];
        s_dlMru[0] = { list, nbytes, key.decodeStateHash, &inserted.first->second };
    }
}

#ifdef __GNUC__
__attribute__((hot))
#endif
void GXCallDisplayListFast(const void* list, u32 nbytes, void** cachePtr, u32* cacheGen) {
    if (!list || nbytes == 0) return;
    RFPhaseMark phaseMark("gx-displist");

    rfGXDLFlushBatch(nullptr, 0);

    if (s_dlCache.entries.size() >= RF_DL_CACHE_MAX_ENTRIES) {
        DL_EvictLeastRecentlyUsed();
    }

    {
        RFGXState* state = DL_GetState();
        const u8 posDesc = state->vtxDesc[GX_VA_POS];
        if (state->vtxArrays[GX_VA_POS].nativeEndian &&
            !state->vtxArrays[GX_VA_POS].immutable &&
            (posDesc == GX_INDEX8 || posDesc == GX_INDEX16)) {
            s_dlUncachedDecodeCount++;
            rfGXParseDisplayListInternal(list, nbytes, true);
            return;
        }
    }

    if (s_dlCache.entries.size() >= RF_DL_CACHE_MAX_ENTRIES) {
        DL_EvictLeastRecentlyUsed();
    }

    RFDLCachedList* cachedList = nullptr;

    RFGXState* fastState = DL_GetState();
    const u64 fastDecodeStateHash = DL_HashVertexDecodeState(fastState);
    if (cachePtr && cacheGen && *cachePtr && *cacheGen == g_rfDLCacheGeneration &&
        static_cast<RFDLCachedList*>(*cachePtr)->keyDecodeStateHash == fastDecodeStateHash) {
        cachedList = static_cast<RFDLCachedList*>(*cachePtr);
    } else {
        RFDLCacheKey key = { list, nbytes, fastDecodeStateHash };

        for (int i = 0; i < 4; i++) {
            if (s_dlMru[i].list == list && s_dlMru[i].nbytes == nbytes && s_dlMru[i].entry) {
                if (s_dlMru[i].decodeStateHash == key.decodeStateHash) {
                    cachedList = s_dlMru[i].entry;
                    if (cachePtr) *cachePtr = cachedList;
                    if (cacheGen) *cacheGen = g_rfDLCacheGeneration;
                    if (i > 0) {
                        RFDLMruEntry temp = s_dlMru[i];
                        s_dlMru[i] = s_dlMru[0];
                        s_dlMru[0] = temp;
                    }
                    break;
                }
            }
        }

        if (!cachedList) {
            auto it = s_dlCache.entries.find(key);
            if (it != s_dlCache.entries.end()) {
                cachedList = &it->second;
                if (cachePtr) *cachePtr = cachedList;
                if (cacheGen) *cacheGen = g_rfDLCacheGeneration;
                s_dlMru[3] = s_dlMru[2];
                s_dlMru[2] = s_dlMru[1];
                s_dlMru[1] = s_dlMru[0];
                s_dlMru[0] = { list, nbytes, key.decodeStateHash, cachedList };
            } else if (DL_CaptureBlockedThisFrame(key)) {
                rfGXParseDisplayListInternal(list, nbytes, false);
                return;
            } else {
                RFDLCachedList entry = {};
                u32 reserveDraws = nbytes / 96u;
                if (reserveDraws < 8) reserveDraws = 8;
                entry.draws.reserve(reserveDraws);

            s_dlCaptureCount++;
            s_dlCapture.capturing = true;
            s_dlCapture.target = &entry;
            s_dlCapture.vertexBaseOffset = rainfall::gx::GetDevice().GPUFrameData() ? rainfall::gx::GetDevice().GPUFrameData()->cpuWriteOffset : 0;
            s_dlCaptureSawDraw = false;
            s_dlCaptureSawState = false;
            s_dlCaptureInvalid = false;
            {
                RFPhaseScope phaseScope(RF_PHASE_DL_CAPTURE, "displist-capture");
                rfGXParseDisplayListInternal(list, nbytes, true);
            }
            entry.stateFree = !s_dlCaptureSawState;
            u32 capturedVertexBaseOffset = s_dlCapture.vertexBaseOffset;

            s_dlCapture.capturing = false;

            if (s_dlCaptureInvalid || (entry.draws.empty() && s_dlCaptureSawDraw)) {
                DL_NoteCaptureFailed(key);
                return;
            }

            if (!entry.draws.empty()) {
                if (entry.vertexDataSize == 0 || !rainfall::gx::GetDevice().GPUFrameData() ||
                    capturedVertexBaseOffset + entry.vertexDataSize > rainfall::gx::GetDevice().GPUFrameData()->cpuWriteOffset) {
                    DL_NoteCaptureFailed(key);
                    return;
                }
                entry.vertexData = static_cast<u8 *>(malloc(entry.vertexDataSize));
                if (!entry.vertexData) {
                    DL_NoteCaptureFailed(key);
                    return;
                }
                memcpy(entry.vertexData,
                       rainfall::gx::GetDevice().GPUFrameData()->cpuBuffer + capturedVertexBaseOffset,
                       entry.vertexDataSize);
                DL_CompactCapturedVertices(entry);
                DL_EnsurePersistentVertices(entry);
            }

            if (!entry.draws.empty() && entry.vertexDataSize > 0 && !entry.vertexData)
                return;

            DL_NoteCaptureSettled(key);
            entry.keyDecodeStateHash = key.decodeStateHash;
            auto res = s_dlCache.entries.emplace(key, entry);
            if (cachePtr) *cachePtr = &res.first->second;
            if (cacheGen) *cacheGen = g_rfDLCacheGeneration;
            cachedList = &res.first->second;
        }
    }
}

    if (cachedList) {
        cachedList->lastUsedEpoch = rainfall::gx::GetDevice().FrameEpoch();
        if (cachedList->draws.empty()) {
            rfGXParseDisplayListInternal(list, nbytes, false);
            return;
        }

        u64 baseHandle = 0;
        u32 baseOffset = 0;
        const bool usePersistent = DL_EnsurePersistentVertices(*cachedList);

        if (usePersistent) {
            s_dlReplayPersistentCount++;
            baseHandle = cachedList->persistentVertexHandle;
            baseOffset = cachedList->persistentVertexOffset;
        } else {
            s_dlReplayFallbackCount++;
            if (!cachedList->vertexData || cachedList->vertexDataSize == 0) {
                rfGXParseDisplayListInternal(list, nbytes, false);
                return;
            }
            u32 totalVerts = cachedList->vertexDataSize / RF_GPU_FIXED_VERTEX_STRIDE;
            u8* dst = allocVertices(rainfall::gx::GetDevice().GPUFrameData(), totalVerts, &baseOffset);
            if (!dst) {
                rfGXParseDisplayListInternal(list, nbytes, false);
                return;
            }
            memcpy(dst, cachedList->vertexData, cachedList->vertexDataSize);
        }

        g_rfDLReplayCpuBase = cachedList->vertexData;
        g_rfDLReplayCpuHandle = baseHandle;
        g_rfDLReplayCpuBaseOffset = baseOffset;
        if (nbytes < 1024 && !DL_CanReplayDrawsDirect(*cachedList, fastState)) {
            rfGXParseDisplayListInternal(list, nbytes, false, cachedList,
                                         baseHandle, baseOffset, usePersistent);
        } else {
            for (const RFDLCachedDraw& d : cachedList->draws) {
                rfGXDLReplayCachedDraw(cachedList, d, baseHandle, baseOffset, usePersistent);
            }
        }
        g_rfDLReplayCpuBase = nullptr;
        g_rfDLReplayCpuHandle = 0;
        g_rfDLReplayCpuBaseOffset = 0;
    }
}
