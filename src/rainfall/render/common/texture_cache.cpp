#include "rainfall/log.h"
#include <rainfall/render/texture/texture_cache.h>
#include <rainfall/render/texture/texture_pack.h>
#include <rainfall/render/gx_internal/texture.h>
#include <dolphin/gx/GXEnum.h>
#include <rainfall/render/gpu/gpu.h>
#include <rainfall/render/gpu/rf_overflow_log.h>

#ifdef __cplusplus
extern "C" {
#endif
uint32_t pcEmbeddedBlobByteSize(const void* ptr);
void pcEmbeddedTexClampDims(const void* ptr, uint8_t format, uint16_t* width, uint16_t* height);
#ifdef __cplusplus
}
#endif
#include <rainfall/heap_diag.h>
#include <rainfall/phase.h>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <shared_mutex>
#include <string.h>
#include <vector>
#include <unordered_map>
#ifdef __APPLE__
#include <mach/mach.h>
#elif defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#elif !defined(__SWITCH__)
#include <unistd.h>
#include <fcntl.h>
#endif

#if RAINFALL_DEV_MODE
#include <rainfall/dev/tweaker.h>
#endif
#include "cpu_track.h"

RFTextureCache g_rfTextureCache;

extern "C" bool rfMemoryIsReadable(const void* ptr, size_t len) {
    if (!ptr || len == 0) return false;
#if defined(__APPLE__)
    static thread_local vm_address_t s_macOkBase = 0;
    static thread_local vm_address_t s_macOkEnd = 0;

    vm_address_t curPtr = (vm_address_t)ptr;
    vm_address_t endPtr = curPtr + len;
    if (s_macOkBase && curPtr >= s_macOkBase && endPtr <= s_macOkEnd) {
        return true;
    }

    vm_address_t addr = curPtr;
    vm_size_t region = (vm_size_t)len;
    vm_region_basic_info_data_64_t info;
    mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
    memory_object_name_t obj;
    kern_return_t kr = vm_region_64(mach_task_self(), &addr, &region,
                                     VM_REGION_BASIC_INFO_64,
                                     (vm_region_info_t)&info, &count, &obj);
    if (kr != KERN_SUCCESS) return false;
    if ((addr <= curPtr) && (info.protection & VM_PROT_READ)) {
        s_macOkBase = addr;
        s_macOkEnd = addr + region;
        return true;
    }
    return false;
#elif defined(_WIN32)
    static thread_local const uint8_t* s_okBase = nullptr;
    static thread_local const uint8_t* s_okEnd = nullptr;

    const uint8_t* p = (const uint8_t*)ptr;
    const uint8_t* end = p + len;
    if (end < p) return false;
    if (s_okBase && p >= s_okBase && end <= s_okEnd) return true;

    const uint8_t* cur = p;
    while (cur < end) {
        MEMORY_BASIC_INFORMATION mbi;
        if (VirtualQuery(cur, &mbi, sizeof(mbi)) == 0) return false;
        if (mbi.State != MEM_COMMIT) return false;
        if (mbi.Protect & PAGE_GUARD) return false;
        const DWORD prot = mbi.Protect & 0xFF;
        if (prot == PAGE_NOACCESS || prot == 0) return false;
        const uint8_t* regionEnd = (const uint8_t*)mbi.BaseAddress + mbi.RegionSize;
        if (regionEnd <= cur) return false;
        if (cur == p) {
            s_okBase = (const uint8_t*)mbi.BaseAddress;
            s_okEnd = regionEnd;
        } else if (regionEnd > s_okEnd) {
            s_okEnd = regionEnd;
        }
        cur = regionEnd;
    }
    return true;
#elif !defined(__SWITCH__)
    int fds[2];
    if (pipe(fds) < 0) return true;
    bool ok = (write(fds[1], ptr, 1) >= 0);
    close(fds[0]);
    close(fds[1]);
    return ok;
#else
    (void)ptr; (void)len;
    return true;
#endif
}

namespace {

std::unordered_map<uintptr_t, uint32_t, std::hash<uintptr_t>, std::equal_to<uintptr_t>,
                   RFHostAllocator<std::pair<const uintptr_t, uint32_t> > >
    s_blobSizes;
std::shared_mutex s_blobMutex;

void (*s_hostInvalidateRange)(uintptr_t, uintptr_t) = nullptr;

inline bool mipFits(uint8_t format, u16 width, u16 height, uint32_t cap) {
    return Rainfall::getMipByteSize(format, width, height) <= cap;
}

// Reference: Aurora (lib/gfx/texture_convert.cpp)
inline void downscaleRGBA8(const u8* src, u32 srcWidth, u32 srcHeight,
                           u8* dst, u32 dstWidth, u32 dstHeight) {
    const u32* src32 = reinterpret_cast<const u32*>(src);
    u32* dst32 = reinterpret_cast<u32*>(dst);

    for (u32 y = 0; y < dstHeight; ++y) {
        const u32 y0 = std::min(y * 2, srcHeight - 1);
        const u32 y1 = std::min(y0 + 1, srcHeight - 1);
        const u32* r0 = src32 + y0 * srcWidth;
        const u32* r1 = src32 + y1 * srcWidth;
        u32* out = dst32 + y * dstWidth;

        for (u32 x = 0; x < dstWidth; ++x) {
            const u32 x0 = std::min(x * 2, srcWidth - 1);
            const u32 x1 = std::min(x0 + 1, srcWidth - 1);

            const u32 a = r0[x0], b = r0[x1];
            const u32 c = r1[x0], d = r1[x1];
            const u32 ab = (a & b) + (((a ^ b) & 0xFEFEFEFEu) >> 1);
            const u32 cd = (c & d) + (((c ^ d) & 0xFEFEFEFEu) >> 1);
            out[x] = (ab & cd) + (((ab ^ cd) & 0xFEFEFEFEu) >> 1);
        }
    }
}

inline float computeMipAvgDiff(const u8* lhs, const u8* rhs, u32 width, u32 height) {
    u64 diffSum = 0;
    const size_t byteCount = static_cast<size_t>(width) * height * 4;
    for (size_t i = 0; i < byteCount; ++i) {
        const int diff = static_cast<int>(lhs[i]) - static_cast<int>(rhs[i]);
        diffSum += static_cast<u64>(diff * diff);
    }
    const double sampleCount = static_cast<double>(width) * height * 4.0;
    return static_cast<float>(std::sqrt(static_cast<double>(diffSum) / sampleCount) / 2.56);
}

template <typename MipBuffers>
bool hasArbitraryMips(u32 width, u32 height, int authoredLevels, const MipBuffers& mipBuffers) {
    if (authoredLevels < 2) {
        return false;
    }

    float totalDiff = 0.0f;
    thread_local std::vector<u8, RFHostAllocator<u8>> s_tempDownscale;
    const u8* prevSrc = mipBuffers[0].data();
    u32 curW = width;
    u32 curH = height;

    for (int m = 1; m < authoredLevels; m++) {
        u32 nextW = (width >> m) > 0 ? (width >> m) : 1;
        u32 nextH = (height >> m) > 0 ? (height >> m) : 1;
        s_tempDownscale.resize(nextW * nextH * 4);
        u8* dstDown = s_tempDownscale.data();

        downscaleRGBA8(prevSrc, curW, curH, dstDown, nextW, nextH);
        totalDiff += computeMipAvgDiff(mipBuffers[m].data(), dstDown, nextW, nextH);

        prevSrc = dstDown;
        curW = nextW;
        curH = nextH;
    }

    const float avgDiff = totalDiff / static_cast<float>(authoredLevels - 1);
    return avgDiff > 10.0f;
}

}

extern "C" void pcEmbeddedBlobRegister(const void* ptr, uint32_t byteSize) {
    if (!ptr || byteSize == 0) {
        return;
    }
    std::unique_lock<std::shared_mutex> lock(s_blobMutex);
    s_blobSizes[reinterpret_cast<uintptr_t>(ptr)] = byteSize;
}

extern "C" uint32_t pcEmbeddedBlobByteSize(const void* ptr) {
    if (!ptr) {
        return 0;
    }
    struct BlobCacheEntry {
        const void* ptr;
        uint32_t size;
        bool valid;
    };
    static constexpr size_t BLOB_CACHE_SIZE = 4;
    static thread_local BlobCacheEntry s_blobCache[BLOB_CACHE_SIZE] = {};

    for (size_t i = 0; i < BLOB_CACHE_SIZE; i++) {
        if (s_blobCache[i].valid && s_blobCache[i].ptr == ptr) {
            return s_blobCache[i].size;
        }
    }

    std::shared_lock<std::shared_mutex> lock(s_blobMutex);
    auto it = s_blobSizes.find(reinterpret_cast<uintptr_t>(ptr));
    uint32_t sz = (it != s_blobSizes.end()) ? it->second : 0;

    for (size_t j = BLOB_CACHE_SIZE - 1; j > 0; j--) {
        s_blobCache[j] = s_blobCache[j - 1];
    }
    s_blobCache[0].ptr = ptr;
    s_blobCache[0].size = sz;
    s_blobCache[0].valid = true;

    return sz;
}

namespace {

void clampTexDimsToCap(uint32_t cap, uint8_t format, uint16_t* width, uint16_t* height) {
    if (cap == 0 || !width || !height || *width == 0 || *height == 0) {
        return;
    }

    u16 w = *width;
    u16 h = *height;
    if (mipFits(format, w, h, cap)) {
        return;
    }

    const u16 origW = w;
    const u16 origH = h;

    if (origW == origH) {
        for (u16 d = origW; d >= 1; --d) {
            if (mipFits(format, d, d, cap)) {
                *width = d;
                *height = d;
                return;
            }
        }
        *width = 1;
        *height = 1;
        return;
    }

    w = origW;
    h = origH;
    while (w > 0) {
        while (h > 0 && !mipFits(format, w, h, cap)) {
            --h;
        }
        if (h > 0) {
            *width = w;
            *height = h;
            return;
        }
        --w;
        h = origH;
    }

    *width = 1;
    *height = 1;
}

u32 textureDataHashCapped(const void* data, u16 width, u16 height, u8 format, u32 blobCap) {
    if (!data || width == 0 || height == 0) return 0;

    struct TexHashEntry {
        const void* ptr;
        u16 w;
        u16 h;
        u8 fmt;
        u32 cap;
        u32 hash;
        bool valid;
    };
    static constexpr size_t TEX_CACHE_SIZE = 8;
    static thread_local TexHashEntry s_texHashCache[TEX_CACHE_SIZE] = {};

    for (size_t i = 0; i < TEX_CACHE_SIZE; i++) {
        if (s_texHashCache[i].valid &&
            s_texHashCache[i].ptr == data &&
            s_texHashCache[i].w == width &&
            s_texHashCache[i].h == height &&
            s_texHashCache[i].fmt == format &&
            s_texHashCache[i].cap == blobCap) {
            if (i > 0) {
                TexHashEntry hit = s_texHashCache[i];
                for (size_t j = i; j > 0; j--) {
                    s_texHashCache[j] = s_texHashCache[j - 1];
                }
                s_texHashCache[0] = hit;
            }
            return s_texHashCache[0].hash;
        }
    }

    const u8* p = (const u8*)data;
    u32 dataSize = Rainfall::getMipByteSize(format, width, height);
    if (dataSize == 0) return 0;

    if (blobCap > 0 && blobCap < dataSize) {
        dataSize = blobCap;
    }

    u32 hashBytes = 64;
    if (hashBytes > dataSize) hashBytes = dataSize;
    u32 h = 0x811c9dc5;
    for (u32 i = 0; i < hashBytes; i++) {
        h ^= p[i];
        h *= 0x01000193;
    }
    if (dataSize > 128) {
        u32 mid = dataSize / 2;
        u32 endStart = dataSize - 64;
        u32 sampleLen = 32;
        if (sampleLen > (dataSize - mid)) sampleLen = dataSize - mid;
        for (u32 i = 0; i < sampleLen; i++) {
            h ^= p[mid + i];
            h *= 0x01000193;
        }
        sampleLen = 32;
        if (endStart + sampleLen > dataSize) sampleLen = dataSize - endStart;
        for (u32 i = 0; i < sampleLen; i++) {
            h ^= p[endStart + i];
            h *= 0x01000193;
        }
    }
    h ^= dataSize;
    h *= 0x01000193;

    for (size_t j = TEX_CACHE_SIZE - 1; j > 0; j--) {
        s_texHashCache[j] = s_texHashCache[j - 1];
    }
    s_texHashCache[0].ptr = data;
    s_texHashCache[0].w = width;
    s_texHashCache[0].h = height;
    s_texHashCache[0].fmt = format;
    s_texHashCache[0].cap = blobCap;
    s_texHashCache[0].hash = h;
    s_texHashCache[0].valid = true;

    return h;
}

}

extern "C" void pcEmbeddedTexClampDims(const void* ptr, uint8_t format, uint16_t* width,
                                       uint16_t* height) {
    if (!ptr || !width || !height || *width == 0 || *height == 0) {
        return;
    }
    clampTexDimsToCap(pcEmbeddedBlobByteSize(ptr), format, width, height);
}

u32 RFTextureCache::gcnEncodedBytesPerBlock(u8 format) {
    switch (format) {
        case GX_TF_RGBA8: return 64;
        default: return 32;
    }
}

u32 RFTextureCache::computeDataHash(const void* data, u16 width, u16 height, u8 format) {
    if (!data || width == 0 || height == 0) return 0;
    return textureDataHashCapped(data, width, height, format, pcEmbeddedBlobByteSize(data));
}

void RFTextureCache::deferDestroyImpl(SDL_GPUTexture* tex) {
    if (!tex) return;
    void* p = (void*)tex;
    if (m_validTextures.erase(p))
        incrementGeneration();
    if (m_deferredDestroySet.count(p)) {
        return;
    }
    m_deferredDestroy.push_back(tex);
    m_deferredDestroySet.insert(p);
}

void RFTextureCache::invalidateEntryLocked(
    RFTextureMap::iterator it) {
    if (it->second.gpuTexture && (it->second.isEFB || it->second.isOverride))
        m_validTextures.erase(it->second.gpuTexture);
    if (it->second.gpuTexture && !it->second.isEFB && !it->second.isOverride)
        deferDestroyImpl((SDL_GPUTexture*)it->second.gpuTexture);
    it->second.gpuTexture = nullptr;
    m_pendingErase.insert(it->first);
}

RFTextureCache::RFTextureCache()
    : m_callbacks{}, m_palettes(nullptr), m_generation(1) {
}

RFTextureCache::~RFTextureCache() {
    destroyAll();
}

size_t RFTextureCache::size() const {
    std::shared_lock<std::shared_mutex> lock(m_mutex);
    return m_cache.size();
}

void RFTextureCache::init(RFTextureCacheCallbacks callbacks, RFPaletteEntry* palettes) {
    std::unique_lock<std::shared_mutex> lock(m_mutex);
    m_callbacks = callbacks;
    m_palettes = palettes;
}

namespace {

inline void* snapshotGpuTexture(const RFTexture& tex, bool* outIsEFB, u32* outDataHash) {
    void* gpu = tex.gpuTexture;
    if (!gpu) return nullptr;
    if (outIsEFB) *outIsEFB = tex.isEFB != 0;
    if (outDataHash) *outDataHash = tex.dataHash;
    return gpu;
}

inline bool textureEntryMatches(const RFTexture& tex, u16 width, u16 height, u8 format,
                                u32 currentHash, u64 paletteHash) {
    return tex.width == width && tex.height == height && tex.format == format &&
           tex.dataHash == currentHash &&
           (!tex.isPaletted || tex.paletteHash == paletteHash);
}

inline bool textureVariantIdentity(const RFTexture& tex, u16 width, u16 height, u8 format,
                                   u8 minFilter) {
    (void)minFilter;
    return tex.width == width && tex.height == height && tex.format == format;
}

inline uintptr_t entryImageAddr(uintptr_t key, const RFTexture& tex) {
    if (tex.isPaletted && tex.paletteHash != 0)
        return key ^ (uintptr_t)(tex.paletteHash ^ (tex.paletteHash >> 32));
    return key;
}

}

int RFTextureCache::computeMipLevelCount(u16 width, u16 height, u8 minFilter, u8 maxLOD) {
    if (width == 0 || height == 0)
        return 1;
    if (minFilter < 2 || width <= 1 || height <= 1)
        return 1;

    int maxLevelsForDims = 1;
    {
        u16 w = width, h = height;
        while (w > 1 || h > 1) {
            w = (w > 1) ? w / 2 : 1;
            h = (h > 1) ? h / 2 : 1;
            maxLevelsForDims++;
        }
    }

    int authoredLevels = (int)maxLOD + 1;
    if (authoredLevels > maxLevelsForDims)
        authoredLevels = maxLevelsForDims;

    return (authoredLevels > 1) ? authoredLevels : maxLevelsForDims;
}

static const u8* getPaletteRGBA(RFPaletteEntry* palettes, u32 tlutIdx, u8* format, u16* numEntries);

static u64 hashPaletteContent(const u8* rgba, u16 numEntries) {
    if (!rgba || numEntries == 0)
        return 0;
    const u32 bytes = (u32)numEntries * 4u;
    return rainfall::gpu::hashBytes64(rgba, bytes, 0x9e3779b97f4a7c15ULL ^ numEntries);
}

void* RFTextureCache::getOrDecode(const void* imagePtr, u16 width, u16 height,
                                   u8 format, u8 wrapS, u8 wrapT,
                                   u8 minFilter, u8 magFilter, u32 tlutIdx,
                                   u8 maxLOD, bool* outIsEFB, u32* outDataHash) {
    const u8* paletteRGBA = nullptr;
    u8 palFmt = 0;
    u16 palEntries = 0;
    u64 paletteHash = 0;
    if (Rainfall::isTexFormatPaletted(format)) {
        paletteRGBA = getPaletteRGBA(m_palettes, tlutIdx, &palFmt, &palEntries);
        paletteHash = hashPaletteContent(paletteRGBA, palEntries);
    }
    return getOrDecodeImpl(imagePtr, width, height, format, wrapS, wrapT, minFilter, magFilter,
                           paletteRGBA, palFmt, palEntries, paletteHash, tlutIdx,
                           maxLOD, outIsEFB, outDataHash);
}

void* RFTextureCache::getOrDecodeWithPalette(const void* imagePtr, u16 width, u16 height,
                                             u8 format, u8 wrapS, u8 wrapT,
                                             u8 minFilter, u8 magFilter,
                                             const u8* paletteRGBA, u8 paletteFormat,
                                             u16 paletteEntries, u64 paletteHash,
                                             u8 maxLOD, bool* outIsEFB, u32* outDataHash) {
    return getOrDecodeImpl(imagePtr, width, height, format, wrapS, wrapT, minFilter, magFilter,
                           paletteRGBA, paletteFormat, paletteEntries, paletteHash, 0,
                           maxLOD, outIsEFB, outDataHash);
}

void* RFTextureCache::getOrDecodeImpl(const void* imagePtr, u16 width, u16 height,
                                       u8 format, u8 wrapS, u8 wrapT,
                                       u8 minFilter, u8 magFilter,
                                       const u8* paletteRGBA, u8 paletteFormat,
                                       u16 paletteEntries, u64 paletteHash, u32 tlutIdx,
                                       u8 maxLOD, bool* outIsEFB, u32* outDataHash) {
    const u32 blobCap = pcEmbeddedBlobByteSize(imagePtr);

    u16 clampW = width;
    u16 clampH = height;
    if (imagePtr) {
        clampTexDimsToCap(blobCap, format, &clampW, &clampH);
    }

    if (!imagePtr || clampW == 0 || clampH == 0 || clampW > 4096 || clampH > 4096) {
        static std::atomic<u32> s_invalidParamLogs{0};
        if (s_invalidParamLogs.fetch_add(1, std::memory_order_relaxed) < 16) {
            RF_ERROR("texture", "getOrDecode: invalid params ptr=%p w=%u h=%u fmt=%u",
                     imagePtr, clampW, clampH, format);
        }
        return nullptr;
    }

    u32 probeBytes = Rainfall::getMipByteSize(format, clampW, clampH);
    if (blobCap > 0 && blobCap < probeBytes) probeBytes = blobCap;
    if (probeBytes == 0 || !rfMemoryIsReadable(imagePtr, probeBytes)) {
        static std::atomic<u32> s_unreadableLogs{0};
        if (s_unreadableLogs.fetch_add(1, std::memory_order_relaxed) < 32) {
            RF_ERROR("texture",
                     "getOrDecode: UNREADABLE texture data ptr=%p w=%u h=%u fmt=%u need=%u",
                     imagePtr, clampW, clampH, format, probeBytes);
        }
        return nullptr;
    }

    uintptr_t key = reinterpret_cast<uintptr_t>(imagePtr);
    const bool isPaletted = Rainfall::isTexFormatPaletted(format);
    if (isPaletted && paletteHash != 0) {
        key ^= (uintptr_t)(paletteHash ^ (paletteHash >> 32));
    }

    const u32 currentHash = textureDataHashCapped(imagePtr, clampW, clampH, format, blobCap);

    bool isEFBDest = false;
    {
        std::shared_lock<std::shared_mutex> rlock(m_mutex);
        if (m_callbacks.efbIsKnownDest)
            isEFBDest = m_callbacks.efbIsKnownDest(imagePtr) != 0;
        if (!isEFBDest) {
            auto range = m_cache.equal_range(key);
            for (auto it = range.first; it != range.second; ++it) {
                const RFTexture& tex = it->second;
                if (!tex.isEFB && tex.gpuTexture &&
                    textureVariantIdentity(tex, clampW, clampH, format, minFilter) &&
                    textureEntryMatches(tex, clampW, clampH, format, currentHash, paletteHash)) {
                    return snapshotGpuTexture(tex, outIsEFB, outDataHash);
                }
            }
        }
    }

    RFTextureCacheCallbacks callbacks;
    {
        std::unique_lock<std::shared_mutex> lock(m_mutex);

        if (m_callbacks.efbLookup) {
            SDL_GPUTexture* efbTex = m_callbacks.efbLookup(imagePtr, width, height);
            if (efbTex) {
                auto efbRange = m_cache.equal_range(key);
                for (auto efbIt = efbRange.first; efbIt != efbRange.second; ++efbIt) {
                    if (!textureVariantIdentity(efbIt->second, clampW, clampH, format, minFilter))
                        continue;
                    RFTexture& prev = efbIt->second;
                    if (prev.gpuTexture && prev.gpuTexture != efbTex) {
                        if (prev.isOverride) {
                            m_validTextures.erase(prev.gpuTexture);
                            incrementGeneration();
                        } else if (!prev.isEFB) {
                            deferDestroyImpl((SDL_GPUTexture*)prev.gpuTexture);
                        }
                    }
                    prev.isOverride = false;
                    efbIt->second.gpuTexture = efbTex;
                    efbIt->second.isEFB = true;
                    m_validTextures.insert(efbTex);
                    return snapshotGpuTexture(efbIt->second, outIsEFB, outDataHash);
                }
                RFTexture entry = {};
                entry.width = width; entry.height = height; entry.format = format;
                entry.wrapS = wrapS; entry.wrapT = wrapT;
                entry.minFilter = minFilter; entry.magFilter = magFilter;
                entry.gpuTexture = efbTex; entry.isEFB = true;
                auto inserted = m_cache.emplace(key, entry);
                m_validTextures.insert(efbTex);
                return snapshotGpuTexture(inserted->second, outIsEFB, outDataHash);
            }
        }

        if (isEFBDest) {
            auto staleRange = m_cache.equal_range(key);
            for (auto staleIt = staleRange.first; staleIt != staleRange.second;) {
                RFTexture& stale = staleIt->second;
                if (stale.gpuTexture && stale.isOverride) {
                    m_validTextures.erase(stale.gpuTexture);
                    incrementGeneration();
                }
                if (stale.gpuTexture && !stale.isEFB && !stale.isOverride)
                    deferDestroyImpl((SDL_GPUTexture*)stale.gpuTexture);
                staleIt = m_cache.erase(staleIt);
            }
            m_pendingErase.erase(key);
            return nullptr;
        }

        {
            auto stale = m_cache.equal_range(key);
            for (auto cand = stale.first; cand != stale.second;) {
                RFTexture& old = cand->second;
                if (old.isEFB ||
                    (old.width == clampW && old.height == clampH && old.format == format)) {
                    ++cand;
                    continue;
                }
                if (old.gpuTexture && old.isOverride) {
                    m_validTextures.erase(old.gpuTexture);
                    incrementGeneration();
                }
                if (old.gpuTexture && !old.isOverride)
                    deferDestroyImpl((SDL_GPUTexture*)old.gpuTexture);
                cand = m_cache.erase(cand);
            }
        }

        auto range = m_cache.equal_range(key);
        auto it = range.second;
        for (auto cand = range.first; cand != range.second; ++cand) {
            if (textureVariantIdentity(cand->second, clampW, clampH, format, minFilter)) {
                it = cand;
                break;
            }
        }
        if (it != range.second) {
            RFTexture& tex = it->second;

            if (tex.isEFB) {
                m_cache.erase(it);
            } else {
                bool needsRedecode = !tex.gpuTexture ||
                    !textureEntryMatches(tex, clampW, clampH, format, currentHash, paletteHash);

                if (!needsRedecode) {
                    if (tex.wrapS != wrapS || tex.wrapT != wrapT ||
                        tex.minFilter != minFilter || tex.magFilter != magFilter) {
                        tex.wrapS = wrapS; tex.wrapT = wrapT;
                        tex.minFilter = minFilter; tex.magFilter = magFilter;
                    }
                    return snapshotGpuTexture(tex, outIsEFB, outDataHash);
                }

                if (tex.gpuTexture && tex.isOverride) {
                    m_validTextures.erase(tex.gpuTexture);
                    incrementGeneration();
                }
                if (tex.gpuTexture && !tex.isEFB && !tex.isOverride)
                    deferDestroyImpl((SDL_GPUTexture*)tex.gpuTexture);
                m_cache.erase(it);
            }
        }

        callbacks = m_callbacks;
    }

    RFTexture entry = decodeEntryOutsideLock(imagePtr, clampW, clampH, format,
                                              wrapS, wrapT, minFilter, magFilter,
                                              paletteRGBA, paletteFormat, paletteEntries,
                                              paletteHash, tlutIdx, maxLOD, callbacks);
    if (!entry.gpuTexture) {
        const bool deferralExpected = callbacks.textureCreateDeferralExpected &&
                                      callbacks.textureCreateDeferralExpected();
        if (!deferralExpected) {
            g_rfOverflowStats.textureDecodeOrCreateFail++;
            RF_OVERFLOW_WARN("texture decode/create failed ptr=%p w=%u h=%u fmt=%u "
                             "(object renders white)", imagePtr, clampW, clampH, format);
        }
        return nullptr;
    }

    {
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        auto range = m_cache.equal_range(key);
        for (auto cand = range.first; cand != range.second; ++cand) {
            if (cand->second.gpuTexture &&
                textureVariantIdentity(cand->second, clampW, clampH, format, minFilter)) {
                if (entry.gpuTexture && !entry.isOverride && callbacks.textureDestroy)
                    callbacks.textureDestroy((SDL_GPUTexture*)entry.gpuTexture);
                return snapshotGpuTexture(cand->second, outIsEFB, outDataHash);
            }
        }
        auto it = m_cache.emplace(key, entry);
        if (entry.gpuTexture)
            m_validTextures.insert(entry.gpuTexture);
        return snapshotGpuTexture(it->second, outIsEFB, outDataHash);
    }
}

void* RFTextureCache::lookupCached(const void* imagePtr) const {
    if (!imagePtr) return nullptr;
    uintptr_t addr = reinterpret_cast<uintptr_t>(imagePtr);
    std::shared_lock<std::shared_mutex> lock(m_mutex);
    auto range = m_cache.equal_range(addr);
    for (auto it = range.first; it != range.second; ++it) {
        if (it->second.gpuTexture) return it->second.gpuTexture;
    }
    for (auto it = m_cache.begin(); it != m_cache.end(); ++it) {
        if (it->second.isPaletted && it->second.gpuTexture &&
            entryImageAddr(it->first, it->second) == addr)
            return it->second.gpuTexture;
    }
    return nullptr;
}

void RFTextureCache::invalidate(const void* imagePtr) {
    uintptr_t key = reinterpret_cast<uintptr_t>(imagePtr);
    rfTexPackInvalidateRange(key, key + 1);
    std::unique_lock<std::shared_mutex> lock(m_mutex);
    bool invalidated = false;
    for (auto it = m_cache.begin(); it != m_cache.end(); ++it) {
        if (entryImageAddr(it->first, it->second) == key) {
            invalidateEntryLocked(it);
            invalidated = true;
        }
    }
    if (invalidated)
        incrementGeneration();
}

void RFTextureCache::invalidateRange(uintptr_t start, uintptr_t end) {
    rfTexPackInvalidateRange(start, end);
    if (s_hostInvalidateRange)
        s_hostInvalidateRange(start, end);
    void (*efbInvalidate)(uintptr_t, uintptr_t) = nullptr;
    {
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        bool invalidated = false;
        for (auto it = m_cache.begin(); it != m_cache.end(); ++it) {
            uintptr_t addr = entryImageAddr(it->first, it->second);
            if (addr >= start && addr < end) {
                invalidateEntryLocked(it);
                invalidated = true;
            }
        }
        if (invalidated)
            incrementGeneration();
        efbInvalidate = m_callbacks.efbInvalidateRange;
    }
    if (efbInvalidate)
        efbInvalidate(start, end);
}

void RFTextureCache::invalidateDecodedAll() {
    rfTexPackInvalidateRange(0, ~(uintptr_t)0);
    if (s_hostInvalidateRange)
        s_hostInvalidateRange(0, ~(uintptr_t)0);
    std::unique_lock<std::shared_mutex> lock(m_mutex);
    if (m_cache.empty())
        return;
    bool any = false;
    for (auto it = m_cache.begin(); it != m_cache.end(); ++it) {
        if (it->second.isEFB)
            continue;
        invalidateEntryLocked(it);
        any = true;
    }
    if (!any)
        return;
    incrementGeneration();
}

void RFTextureCache::invalidateAll() {
}

void RFTextureCache::destroyAll() {
    std::unique_lock<std::shared_mutex> lock(m_mutex);
    if (!m_cache.empty()) {
        for (auto& pair : m_cache) {
            if (pair.second.gpuTexture && (pair.second.isEFB || pair.second.isOverride))
                m_validTextures.erase(pair.second.gpuTexture);
            if (pair.second.gpuTexture && !pair.second.isEFB && !pair.second.isOverride)
                deferDestroyImpl((SDL_GPUTexture*)pair.second.gpuTexture);
        }
        m_cache.clear();
        m_pendingErase.clear();
        incrementGeneration();
    }
}

void RFTextureCache::flushDeferred() {
    std::vector<SDL_GPUTexture*> toDestroy;
    RFTextureCacheCallbacks callbacks;
    {
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        for (uintptr_t key : m_pendingErase) {
            auto range = m_cache.equal_range(key);
            for (auto it = range.first; it != range.second;) {
                it = it->second.gpuTexture ? std::next(it) : m_cache.erase(it);
            }
        }
        m_pendingErase.clear();

        callbacks = m_callbacks;
        if (callbacks.textureDestroy) {
            toDestroy.reserve(m_deferredDestroy.size());
            for (SDL_GPUTexture* tex : m_deferredDestroy) {
                if (!tex) continue;
                if (!m_deferredDestroySet.count((void*)tex)) continue;
                toDestroy.push_back(tex);
            }
        }
        bool erasedAny = false;
        for (SDL_GPUTexture* tex : toDestroy) {
            if (m_validTextures.erase((void*)tex))
                erasedAny = true;
        }
        if (erasedAny || !m_deferredDestroy.empty())
            incrementGeneration();
        m_deferredDestroy.clear();
        m_deferredDestroySet.clear();
    }
    if (callbacks.textureDestroy) {
        for (SDL_GPUTexture* tex : toDestroy) {
            callbacks.textureDestroy(tex);
        }
    }
}

int RFTextureCache::isPendingDestroy(void* tex) const {
    std::shared_lock<std::shared_mutex> lock(m_mutex);
    return m_deferredDestroySet.count(tex) ? 1 : 0;
}

void RFTextureCache::trackValid(void* tex) {
    std::unique_lock<std::shared_mutex> lock(m_mutex);
    if (tex) m_validTextures.insert(tex);
}

void RFTextureCache::untrackValid(void* tex) {
    std::unique_lock<std::shared_mutex> lock(m_mutex);
    if (tex) {
        m_validTextures.erase(tex);
        incrementGeneration();
    }
}

bool RFTextureCache::isValid(void* tex) const {
    if (!tex) return false;

    struct ValidCache {
        u32 generation = 0;
        void* textures[256] = {nullptr};
    };
    thread_local ValidCache tl_validCache;

    u32 curGen = getGeneration();
    if (tl_validCache.generation != curGen) {
        for (int i = 0; i < 256; ++i) {
            tl_validCache.textures[i] = nullptr;
        }
        tl_validCache.generation = curGen;
    }

    u32 hash = (static_cast<u32>(reinterpret_cast<uintptr_t>(tex) >> 4)) & 255;
    if (tl_validCache.textures[hash] == tex) {
        return true;
    }

    std::shared_lock<std::shared_mutex> lock(m_mutex);
    if (m_validTextures.count(tex) > 0) {
        tl_validCache.textures[hash] = tex;
        return true;
    }
    return false;
}

static const u8* getPaletteRGBA(RFPaletteEntry* palettes, u32 tlutIdx, u8* format, u16* numEntries) {
    if (!palettes || tlutIdx >= RF_MAX_PALETTES || !palettes[tlutIdx].valid)
        return nullptr;
    *format = (u8)palettes[tlutIdx].format;
    *numEntries = palettes[tlutIdx].numEntries;
    return (const u8*)palettes[tlutIdx].rgba;
}

static u8* getDecodeBuf(u32 needed) {
    static thread_local u8* tl_buf = nullptr;
    static thread_local u32 tl_size = 0;
    if (needed > tl_size) {
        free(tl_buf);
        tl_size = needed > 1024 * 1024u ? needed : 1024 * 1024u;
        tl_buf = (u8*)malloc(tl_size);
    }
    return tl_buf;
}

RFTexture RFTextureCache::decodeEntryOutsideLock(const void* imagePtr, u16 width, u16 height,
                                                   u8 format, u8 wrapS, u8 wrapT,
                                                   u8 minFilter, u8 magFilter,
                                                   const u8* paletteRGBA, u8 paletteFormat,
                                                   u16 paletteEntries, u64 paletteHash, u32 tlutIdx,
                                                   u8 maxLOD,
                                                   const RFTextureCacheCallbacks& callbacks) const {
    RFTexture result = {};

    RFPhaseScope phaseScope(RF_PHASE_TEXTURE_DECODE, "texture-decode");

    if (callbacks.textureOverride) {
        u16 ovW = width, ovH = height;
        u32 ovMipLevels = 1;
        rfTexPackNoteTlutIndex(tlutIdx, format);
        rfTexPackNotePaletteHash(paletteHash);
        void* ovTex = callbacks.textureOverride(imagePtr, width, height, format, &ovW, &ovH, &ovMipLevels);
        if (ovTex) {
            result.gpuTexture = ovTex;
            result.width = width; result.height = height; result.format = format;
            result.wrapS = wrapS; result.wrapT = wrapT;
            result.minFilter = minFilter; result.magFilter = magFilter;
            result.maxLOD = (f32)(ovMipLevels - 1);
            result.hasMipmaps = (ovMipLevels > 1) ? 1 : 0;
            result.decodedLevels = (u8)((ovMipLevels > 255) ? 255 : ovMipLevels);
            result.isOverride = 1;
            result.tlutIdx = tlutIdx;
            result.paletteHash = paletteHash;
            result.dataHash = computeDataHash(imagePtr, width, height, format);
            return result;
        }
    }

    if (!callbacks.textureCreate) return result;

    u8 palFmt = paletteFormat;
    u16 palEntries = paletteEntries;

    if (rfTexPackIsDumpEnabled()) {
        rfTexPackDumpTexture(imagePtr, width, height, format, tlutIdx,
                             (minFilter >= 2 && maxLOD > 0) ? 1 : 0,
                             paletteRGBA, palFmt, palEntries);
    }

    int maxLevelsForDims = 1;
    {
        u16 w = width, h = height;
        while (w > 1 || h > 1) {
            w = (w > 1) ? w / 2 : 1;
            h = (h > 1) ? h / 2 : 1;
            maxLevelsForDims++;
        }
    }
    int authoredLevels = (int)maxLOD + 1;
    if (authoredLevels > maxLevelsForDims)
        authoredLevels = maxLevelsForDims;

    uint32_t blobBytes = pcEmbeddedBlobByteSize(imagePtr);
    if (blobBytes > 0) {
        int fitting = 0;
        for (int m = 0; m < authoredLevels; m++) {
            u16 mw = (u16)((width >> m) > 0 ? (width >> m) : 1);
            u16 mh = (u16)((height >> m) > 0 ? (height >> m) : 1);
            u32 off = Rainfall::getMipByteOffset(format, width, height, m);
            if (off >= blobBytes || !mipFits(format, mw, mh, blobBytes - off))
                break;
            fitting++;
        }
        if (fitting < 1) fitting = 1;
        if (authoredLevels > fitting)
            authoredLevels = fitting;
    }

    int numLevels = computeMipLevelCount(width, height, minFilter, maxLOD);

    SDL_GPUTexture* gpuTex = nullptr;
    u32 mip0Size = (u32)width * height * 4;
    u8* rgba = getDecodeBuf(mip0Size);

    if (numLevels > 1 && callbacks.textureCreateExplicit) {
        typedef std::vector<u8, RFHostAllocator<u8> > RFHostByteVec;
        thread_local std::vector<RFHostByteVec, RFHostAllocator<RFHostByteVec> > s_mipBuffers;
        thread_local std::vector<const u8*, RFHostAllocator<const u8*> > s_mipPtrs;
        s_mipBuffers.resize(numLevels);
        s_mipPtrs.resize(numLevels);

        bool allDecoded = true;
        for (int m = 0; m < numLevels; m++) {
            u16 mw = (u16)((width >> m) > 0 ? (width >> m) : 1);
            u16 mh = (u16)((height >> m) > 0 ? (height >> m) : 1);
            u32 mipBytes = (u32)mw * mh * 4;
            s_mipBuffers[m].resize(mipBytes);
            if (m < authoredLevels) {
                u32 srcOff = Rainfall::getMipByteOffset(format, width, height, m);
                const u8* src = static_cast<const u8*>(imagePtr) + srcOff;
                if (!Rainfall::decodeTexture(src, s_mipBuffers[m].data(), mw, mh,
                                             format, paletteRGBA, palFmt, palEntries)) {
                    allDecoded = false;
                    break;
                }
            } else {
                u32 pw = (width >> (m - 1)) > 0 ? (width >> (m - 1)) : 1;
                u32 ph = (height >> (m - 1)) > 0 ? (height >> (m - 1)) : 1;
                downscaleRGBA8(s_mipBuffers[m - 1].data(), pw, ph,
                               s_mipBuffers[m].data(), mw, mh);
            }
            s_mipPtrs[m] = s_mipBuffers[m].data();
        }

        // Corrupted mipmaps
        if (allDecoded && hasArbitraryMips(width, height, authoredLevels, s_mipBuffers)) {
            for (int m = 1; m < numLevels; m++) {
                u32 mw = (width >> m) > 0 ? (width >> m) : 1;
                u32 mh = (height >> m) > 0 ? (height >> m) : 1;
                u32 pw = (width >> (m - 1)) > 0 ? (width >> (m - 1)) : 1;
                u32 ph = (height >> (m - 1)) > 0 ? (height >> (m - 1)) : 1;
                downscaleRGBA8(s_mipBuffers[m - 1].data(), pw, ph,
                               s_mipBuffers[m].data(), mw, mh);
            }
        }

        if (allDecoded) {
            gpuTex = callbacks.textureCreateExplicit(width, height, numLevels,
                                                     s_mipPtrs.data());
        }
    }

    if (!gpuTex) {
        if (!Rainfall::decodeTexture(
                static_cast<const u8*>(imagePtr), rgba,
                width, height, format, paletteRGBA, palFmt, palEntries)) {
            return result;
        }
        gpuTex = callbacks.textureCreate(width, height, rgba, numLevels);
        if (!gpuTex) return result;
    }

    result.gpuTexture = gpuTex;
    result.width = width; result.height = height; result.format = format;
    result.wrapS = wrapS; result.wrapT = wrapT;
    result.minFilter = minFilter; result.magFilter = magFilter;
    result.minLOD = 0.0f;
    result.maxLOD = (f32)(numLevels - 1);
    result.lodBias = 0.0f;
    result.hasMipmaps = (numLevels > 1);
    result.decodedLevels = (u8)((numLevels > 255) ? 255 : numLevels);
    result.isPaletted = Rainfall::isTexFormatPaletted(format);
    result.paletteFormat = palFmt;
    result.tlutIdx = tlutIdx;
    result.paletteHash = paletteHash;
    result.dataHash = computeDataHash(imagePtr, width, height, format);
    return result;
}

void RFTextureCache::setOverride(
    void* (*fn)(const void*, u16, u16, u8, u16*, u16*, u32*)) {
    std::unique_lock<std::shared_mutex> lock(m_mutex);
    m_callbacks.textureOverride = fn;
}

extern "C" {

extern "C" void rfTextureCacheInvalidate(const void* imagePtr) {
    if (imagePtr) g_rfTextureCache.invalidate(imagePtr);
}

void rfTextureCacheInvalidateRange(uintptr_t start, uintptr_t end) {
    g_rfTextureCache.invalidateRange(start, end);
}

void rfTextureCacheFlushDeferred(void) {
#if RAINFALL_DEV_MODE
    RFDevGXOverrides* ov = rfDevTweakerGetOverrides();
    if (ov && ov->freezeFrame) return;
#endif
    g_rfTextureCache.flushDeferred();
}

void rfTextureCacheTrackValid(void* tex) {
    g_rfTextureCache.trackValid(tex);
}

void rfTextureCacheUntrackValid(void* tex) {
    g_rfTextureCache.untrackValid(tex);
}

u32 rfTextureCacheGetSize(void) {
    return (u32)g_rfTextureCache.size();
}

extern "C" size_t rfTextureCacheSize(void) {
    return g_rfTextureCache.size();
}

}
