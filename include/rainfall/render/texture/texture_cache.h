#pragma once

#ifndef RAINFALL_TEXTURE_CACHE_H
#define RAINFALL_TEXTURE_CACHE_H

#include "dolphin/types.h"
#include "dolphin/gx/GXEnum.h"

#ifdef __cplusplus
#include <atomic>
#include <cstdlib>
#include <mutex>
#include <new>
#include <shared_mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

struct SDL_GPUTexture;

#include "rainfall/render/rf_host_alloc.h"

#endif

namespace rainfall::texturecache {
inline constexpr int kMaxPaletteEntries = 16384;
inline constexpr int kMaxPalettes = 32;
} // namespace rainfall::texturecache

namespace rainfall {
struct Texture {
    void* gpuTexture;
    u16 width;
    u16 height;
    u8 format;
    u8 wrapS;
    u8 wrapT;
    u8 minFilter;
    u8 magFilter;
    f32 minLOD;
    f32 maxLOD;
    f32 lodBias;
    u8 hasMipmaps;
    u8 isPaletted;
    u8 paletteFormat;
    u8 isEFB;
    u8 isOverride;
    u8 decodedLevels;
    u32 tlutIdx;
    u64 paletteHash;
    u32 dataHash;
    u8 gpuFormat;
    u64 gpuBytes;
    u32 sourceBytes;
    bool pageTracked;
};
} // namespace rainfall

namespace rainfall {
struct PaletteEntry {
    bool valid;
    u32 format;
    u16 numEntries;
    u8 rgba[texturecache::kMaxPaletteEntries][4];
};
} // namespace rainfall

namespace rainfall::texturecache {
enum GpuFormat : u8 {
    kFmtRgba8 = 0,
    kFmtR8 = 1,
    kFmtRg8 = 2,
};

inline constexpr u32 kStatsTopTextures = 16;

struct FormatStat {
    u32 count;
    u64 gpuBytes;
};

struct LargeTexture {
    u16 width;
    u16 height;
    u8 gxFormat;
    u8 gpuFormat;
    u8 levels;
    u8 indexed;
    u8 isOverride;
    uintptr_t sourceAddr;
    u64 gpuBytes;
};

struct CacheStats {
    u32 entries;
    u32 overrideEntries;
    u64 gpuBytes;
    FormatStat byGxFormat[16];
    FormatStat byGpuFormat[3];
    u32 topCount;
    LargeTexture top[kStatsTopTextures];
};

void collectStats(CacheStats* out);

u8 intensityFormatFor(u8 gxFormat);
bool intensityNeedsShaderSwizzle(u8 gxFormat);
void setIntensitySupported(bool supported, bool needsShaderSwizzle);
bool paletteIndexSupported();
void setPaletteIndexSupported(bool supported);
constexpr u64 kIndexModeHash = 0x1D1D1D1D2E2E2E2Eull;

struct Callbacks {
    SDL_GPUTexture* (*efbLookup)(const void* destPtr, u16 w, u16 h);
    int (*efbIsKnownDest)(const void* destPtr);
    void (*efbInvalidateRange)(uintptr_t start, uintptr_t end);
    SDL_GPUTexture* (*textureCreate)(u16 width, u16 height, const u8* rgbaData, int numLevels);
    SDL_GPUTexture* (*textureCreateExplicit)(u16 width, u16 height, int numLevels,
                                             const u8* const* mipData);
    int intensityNeedsShaderSwizzle;
    int paletteIndexSupported;
    SDL_GPUTexture* (*textureCreateFmt)(u16 width, u16 height, u8 gpuFormat, const u8* data, int numLevels);
    SDL_GPUTexture* (*textureCreateExplicitFmt)(u16 width, u16 height, u8 gpuFormat, int numLevels,
                                                const u8* const* mipData);
    void (*textureDestroy)(SDL_GPUTexture* tex);
    void* (*textureOverride)(const void* imagePtr, u16 w, u16 h,
                             u8 format, u16* outW, u16* outH, u32* outMipLevels);
    int (*textureCreateDeferralExpected)();
};
} // namespace rainfall::texturecache


namespace rainfall::texturecache {
void trackValid(void* tex);
void untrackValid(void* tex);
u32 getSize();
void flushDeferred(bool forceAll = false);
void invalidate(const void* imagePtr);
void invalidateRange(uintptr_t start, uintptr_t end);
void noteCpuWrite(const void* addr, u32 size);
} // namespace rainfall::texturecache

#ifdef __cplusplus

namespace rainfall {
using TextureMapAlloc = rainfall::HostAllocator<std::pair<const uintptr_t, rainfall::Texture> >;
using TextureMap      = std::unordered_multimap<uintptr_t, rainfall::Texture, std::hash<uintptr_t>, std::equal_to<uintptr_t>, rainfall::TextureMapAlloc>;
using VoidPtrSet      = std::unordered_set<void*, std::hash<void*>, std::equal_to<void*>, rainfall::HostAllocator<void*> >;
using UintPtrSet      = std::unordered_set<uintptr_t, std::hash<uintptr_t>, std::equal_to<uintptr_t>, rainfall::HostAllocator<uintptr_t> >;
} // namespace rainfall
namespace rainfall::gpu {
using TextureVec   = std::vector<SDL_GPUTexture*, rainfall::HostAllocator<SDL_GPUTexture*> >;
} // namespace rainfall::gpu

namespace rainfall {
class TextureCache {
public:
    TextureCache();
    ~TextureCache();

    void init(rainfall::texturecache::Callbacks callbacks, rainfall::PaletteEntry* palettes);
    void setOverride(void* (*fn)(const void*, u16, u16, u8, u16*, u16*, u32*));

    void* getOrDecode(const void* imagePtr, u16 width, u16 height,
                      u8 format, u8 wrapS, u8 wrapT,
                      u8 minFilter, u8 magFilter, u32 tlutIdx = 0,
                      u8 maxLOD = 0, bool* outIsEFB = nullptr,
                      u32* outDataHash = nullptr);

    void* getOrDecodeWithPalette(const void* imagePtr, u16 width, u16 height,
                                 u8 format, u8 wrapS, u8 wrapT,
                                 u8 minFilter, u8 magFilter,
                                 const u8* paletteRGBA, u8 paletteFormat,
                                 u16 paletteEntries, u64 paletteHash,
                                 u8 maxLOD = 0, bool* outIsEFB = nullptr,
                                 u32* outDataHash = nullptr, u32 tlutIdx = 0);

    void* getOrDecodeIndexed(const void* imagePtr, u16 width, u16 height,
                             u8 format, u8 wrapS, u8 wrapT,
                             u8 minFilter, u8 magFilter,
                             u8 maxLOD = 0, bool* outIsEFB = nullptr) {
        return getOrDecodeWithPalette(imagePtr, width, height, format, wrapS, wrapT, minFilter,
                                      magFilter, nullptr, 0, 0, rainfall::texturecache::kIndexModeHash,
                                      maxLOD, outIsEFB);
    }

    void* lookupCached(const void* imagePtr) const;

    void noteCpuWrite(const void* addr, u32 size);
    void trackExternalRange(const void* addr, u32 size);
    void untrackExternalRange(const void* addr, u32 size);
    void invalidate(const void* imagePtr);
    void invalidateRange(uintptr_t start, uintptr_t end);
    void invalidateDecodedAll();
    void invalidateAll();
    void destroyAll();
    void flushDeferred(bool forceAll = false);

    int isPendingDestroy(void* tex) const;
    void trackValid(void* tex);
    void untrackValid(void* tex);
    bool isValid(void* tex) const;

    u32 getGeneration() const { return m_generation.load(std::memory_order_relaxed); }
    void incrementGeneration() { m_generation.fetch_add(1, std::memory_order_relaxed); }

    static u32 computeDataHash(const void* data, u16 width, u16 height, u8 format);

    static int computeMipLevelCount(u16 width, u16 height, u8 minFilter, u8 maxLOD);

    size_t size() const;
    void collectStats(rainfall::texturecache::CacheStats* out) const;

private:
    static constexpr u32 kPageShift = 12;
    static constexpr size_t kPageBucketCount = 8192;
    static constexpr size_t kPageBucketMask = kPageBucketCount - 1;

    struct DeferredDestroyEntry {
        SDL_GPUTexture* texture;
        u64 deferEpoch;
    };
    using DeferredDestroyVec = std::vector<DeferredDestroyEntry, rainfall::HostAllocator<DeferredDestroyEntry> >;

    mutable std::shared_mutex m_mutex;
    rainfall::TextureMap m_cache;
    DeferredDestroyVec m_deferredDestroy;
    rainfall::VoidPtrSet m_deferredDestroySet;
    rainfall::VoidPtrSet m_validTextures;
    rainfall::UintPtrSet m_pendingErase;
    u64 m_flushEpoch;
    std::atomic<u32> m_generation;
    std::atomic<u32> m_pageRefCounts[kPageBucketCount];
    std::atomic<u32> m_trackedEntryCount;
    std::atomic<u32> m_pendingDecodeCount;
    struct PendingDecode {
        uintptr_t start;
        uintptr_t end;
        bool stale;
    };
    std::vector<PendingDecode*> m_pendingDecodes;
    void markPendingStaleLocked(uintptr_t start, uintptr_t end);
    static size_t pageBucketIndex(uintptr_t page) {
        return static_cast<size_t>((page ^ (page >> 13)) & kPageBucketMask);
    }
    void trackEntryPagesLocked(uintptr_t addr, rainfall::Texture& tex);
    void untrackEntryPagesLocked(uintptr_t addr, rainfall::Texture& tex);

    rainfall::texturecache::Callbacks m_callbacks;
    rainfall::PaletteEntry* m_palettes;

    void* getOrDecodeImpl(const void* imagePtr, u16 width, u16 height,
                          u8 format, u8 wrapS, u8 wrapT,
                          u8 minFilter, u8 magFilter,
                          const u8* paletteRGBA, u8 paletteFormat,
                          u16 paletteEntries, u64 paletteHash, u32 tlutIdx,
                          u8 maxLOD, bool* outIsEFB, u32* outDataHash);

    rainfall::Texture decodeEntryOutsideLock(const void* imagePtr, u16 width, u16 height,
                                      u8 format, u8 wrapS, u8 wrapT,
                                      u8 minFilter, u8 magFilter,
                                      const u8* paletteRGBA, u8 paletteFormat,
                                      u16 paletteEntries, u64 paletteHash, u32 tlutIdx,
                                      u8 maxLOD,
                                      const rainfall::texturecache::Callbacks& callbacks) const;

    void deferDestroyImpl(SDL_GPUTexture* tex);
    void invalidateEntryLocked(rainfall::TextureMap::iterator it);

    static u32 gcnEncodedBytesPerBlock(u8 format);
};
} // namespace rainfall

extern rainfall::TextureCache g_rfTextureCache;

#endif

#endif
