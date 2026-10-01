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

#ifdef __cplusplus
extern "C" {
#endif

#define RF_MAX_PALETTE_ENTRIES 16384
#define RF_MAX_PALETTES 32

typedef struct RFTexture {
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
} RFTexture;

typedef struct RFPaletteEntry {
    bool valid;
    u32 format;
    u16 numEntries;
    u8 rgba[RF_MAX_PALETTE_ENTRIES][4];
    u32 version;
    u64 contentHash;
} RFPaletteEntry;

typedef struct RFTextureCacheCallbacks {
    SDL_GPUTexture* (*efbLookup)(const void* destPtr, u16 w, u16 h);
    int (*efbIsKnownDest)(const void* destPtr);
    void (*efbInvalidateRange)(uintptr_t start, uintptr_t end);
    SDL_GPUTexture* (*textureCreate)(u16 width, u16 height, const u8* rgbaData, int numLevels);
    SDL_GPUTexture* (*textureCreateExplicit)(u16 width, u16 height, int numLevels,
                                             const u8* const* mipData);
    SDL_GPUTexture* (*textureCreateFmt)(u16 width, u16 height, const u8* rgbaData,
                                        int numLevels, u8 gxFormat, u8 dynamic);
    void (*textureDestroy)(SDL_GPUTexture* tex);
    SDL_GPUTexture* (*textureOverride)(const void* imagePtr, u16 w, u16 h,
                                        u8 format, u16* outW, u16* outH, u32* outMipLevels);
    int (*textureCreateDeferralExpected)(void);
} RFTextureCacheCallbacks;

void rfTextureCacheTrackValid(void* tex);
void rfTextureCacheUntrackValid(void* tex);
u32 rfTextureCacheGetSize(void);
void rfTextureCacheFlushDeferred(void);

#ifdef __cplusplus
}

using RFTextureMapAlloc = RFHostAllocator<std::pair<const uintptr_t, RFTexture> >;
using RFTextureMap      = std::unordered_multimap<uintptr_t, RFTexture, std::hash<uintptr_t>, std::equal_to<uintptr_t>, RFTextureMapAlloc>;
using RFVoidPtrSet      = std::unordered_set<void*, std::hash<void*>, std::equal_to<void*>, RFHostAllocator<void*> >;
using RFUintPtrSet      = std::unordered_set<uintptr_t, std::hash<uintptr_t>, std::equal_to<uintptr_t>, RFHostAllocator<uintptr_t> >;
using RFGPUTextureVec   = std::vector<SDL_GPUTexture*, RFHostAllocator<SDL_GPUTexture*> >;

class RFTextureCache {
public:
    RFTextureCache();
    ~RFTextureCache();

    void init(RFTextureCacheCallbacks callbacks, RFPaletteEntry* palettes);
    void setOverride(SDL_GPUTexture* (*fn)(const void*, u16, u16, u8, u16*, u16*, u32*));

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
                                 u32* outDataHash = nullptr);

    void* lookupCached(const void* imagePtr) const;

    void invalidate(const void* imagePtr);
    void invalidateRange(uintptr_t start, uintptr_t end);
    void invalidateDecodedAll();
    void invalidateAll();
    void destroyAll();
    bool evictGpuTexture(void* tex);
    u32 evictGpuTextures(void** textures, u32 count);
    void flushDeferred();

    int isPendingDestroy(void* tex) const;
    void trackValid(void* tex);
    void untrackValid(void* tex);
    bool isValid(void* tex) const;

    u32 getGeneration() const { return m_generation.load(std::memory_order_relaxed); }
    void incrementGeneration() { m_generation.fetch_add(1, std::memory_order_relaxed); }

    static u32 computeDataHash(const void* data, u16 width, u16 height, u8 format);

    static int computeMipLevelCount(u16 width, u16 height, u8 minFilter, u8 maxLOD);

    size_t size() const;

private:
    mutable std::shared_mutex m_mutex;
    RFTextureMap m_cache;
    RFGPUTextureVec m_deferredDestroy;
    RFVoidPtrSet m_deferredDestroySet;
    RFVoidPtrSet m_validTextures;
    RFUintPtrSet m_pendingErase;
    std::atomic<u32> m_generation;

    RFTextureCacheCallbacks m_callbacks;
    RFPaletteEntry* m_palettes;

    void* getOrDecodeImpl(const void* imagePtr, u16 width, u16 height,
                          u8 format, u8 wrapS, u8 wrapT,
                          u8 minFilter, u8 magFilter,
                          const u8* paletteRGBA, u8 paletteFormat,
                          u16 paletteEntries, u64 paletteHash, u32 tlutIdx,
                          u8 maxLOD, bool* outIsEFB, u32* outDataHash);

    RFTexture decodeEntryOutsideLock(const void* imagePtr, u16 width, u16 height,
                                      u8 format, u8 wrapS, u8 wrapT,
                                      u8 minFilter, u8 magFilter,
                                      const u8* paletteRGBA, u8 paletteFormat,
                                      u16 paletteEntries, u64 paletteHash, u32 tlutIdx,
                                      u8 maxLOD,
                                      const RFTextureCacheCallbacks& callbacks) const;

    void deferDestroyImpl(SDL_GPUTexture* tex);
    void invalidateEntryLocked(RFTextureMap::iterator it);

    static u32 gcnEncodedBytesPerBlock(u8 format);
};

extern RFTextureCache g_rfTextureCache;

#endif

#endif
