#include "rainfall/log.h"
#include <rainfall/render/texture/texture_cache.h>
#include <rainfall/render/texture/texture_pack.h>
#include <rainfall/render/texture/decode.h>
#include <dolphin/gx/GXEnum.h>
#include <rainfall/render/gpu/gpu.h>
#include <rainfall/render/gpu/rf_overflow_log.h>

uint32_t pcEmbeddedBlobByteSize(const void* ptr);
void pcEmbeddedTexClampDims(const void* ptr, uint8_t format, uint16_t* width, uint16_t* height);
#include <rainfall/heap_diag.h>
#include <rainfall/utility/memory_range.h>
#include <rainfall/phase.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <shared_mutex>
#include <cstring>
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
#define XXH_INLINE_ALL
#include "xxhash.h"

rainfall::TextureCache g_rfTextureCache;

namespace rainfall::memoryrange {
inline constexpr int kMaxReadableRanges = 8;
inline constexpr int kReadableSpanCacheSize = 8;
} // namespace rainfall::memoryrange

namespace rainfall::memoryrange {
struct ReadableRangeTable {
    std::mutex registerMutex;
    std::atomic<uintptr_t> base[kMaxReadableRanges];
    std::atomic<uintptr_t> end[kMaxReadableRanges];
    std::atomic<int> count;
};
} // namespace rainfall::memoryrange

namespace rainfall::memoryrange {
struct ReadableSpanCache {
    uintptr_t base[kReadableSpanCacheSize];
    uintptr_t end[kReadableSpanCacheSize];
    unsigned next;
};
} // namespace rainfall::memoryrange

namespace rainfall::memoryrange {
static ReadableRangeTable s_readableRanges;

void registerReadableRange(const void* base, size_t size) {
    if (!base || size == 0) return;
    std::lock_guard<std::mutex> lock(s_readableRanges.registerMutex);
    const int slot = s_readableRanges.count.load(std::memory_order_relaxed);
    if (slot >= kMaxReadableRanges) return;
    const uintptr_t begin = (uintptr_t)base;
    s_readableRanges.base[slot].store(begin, std::memory_order_relaxed);
    s_readableRanges.end[slot].store(begin + size, std::memory_order_relaxed);
    s_readableRanges.count.store(slot + 1, std::memory_order_release);
}

static bool registeredRangeContains(uintptr_t begin, uintptr_t end) {
    const int count = s_readableRanges.count.load(std::memory_order_acquire);
    for (int i = 0; i < count; i++) {
        if (begin >= s_readableRanges.base[i].load(std::memory_order_relaxed) &&
            end <= s_readableRanges.end[i].load(std::memory_order_relaxed))
            return true;
    }
    return false;
}

static bool spanCacheContains(const ReadableSpanCache& cache, uintptr_t begin, uintptr_t end) {
    for (int i = 0; i < kReadableSpanCacheSize; i++) {
        if (begin >= cache.base[i] && end <= cache.end[i])
            return true;
    }
    return false;
}

static void spanCacheInsert(ReadableSpanCache* cache, uintptr_t begin, uintptr_t end) {
    const unsigned slot = cache->next % kReadableSpanCacheSize;
    cache->base[slot] = begin;
    cache->end[slot] = end;
    cache->next = slot + 1;
}
} // namespace rainfall::memoryrange

namespace rainfall::memoryrange {
bool memoryIsReadable(const void* ptr, size_t len) {
    if (!ptr || len == 0) return false;
    {
        const uintptr_t begin = (uintptr_t)ptr;
        const uintptr_t end = begin + len;
        if (end < begin) return false;
        if (registeredRangeContains(begin, end)) return true;
    }
#if defined(__APPLE__)
    vm_address_t addr = (vm_address_t)ptr;
    vm_size_t region = (vm_size_t)len;
    vm_region_basic_info_data_64_t info;
    mach_msg_type_number_t count = VM_REGION_BASIC_INFO_COUNT_64;
    memory_object_name_t obj;
    kern_return_t kr = vm_region_64(mach_task_self(), &addr, &region,
                                     VM_REGION_BASIC_INFO_64,
                                     (vm_region_info_t)&info, &count, &obj);
    if (kr != KERN_SUCCESS) return false;
    return (addr <= (vm_address_t)ptr) && (info.protection & VM_PROT_READ);
#elif defined(_WIN32)
    static thread_local ReadableSpanCache s_spanCache = {};

    const uintptr_t begin = (uintptr_t)ptr;
    const uintptr_t end = begin + len;
    if (spanCacheContains(s_spanCache, begin, end)) return true;

    uintptr_t spanBegin = 0;
    uintptr_t cur = begin;
    while (cur < end) {
        MEMORY_BASIC_INFORMATION mbi;
        if (VirtualQuery((const void*)cur, &mbi, sizeof(mbi)) == 0) return false;
        if (mbi.State != MEM_COMMIT) return false;
        if (mbi.Protect & PAGE_GUARD) return false;
        const DWORD prot = mbi.Protect & 0xFF;
        if (prot == PAGE_NOACCESS || prot == 0) return false;
        const uintptr_t regionEnd = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
        if (regionEnd <= cur) return false;
        if (cur == begin) spanBegin = (uintptr_t)mbi.BaseAddress;
        cur = regionEnd;
    }
    spanCacheInsert(&s_spanCache, spanBegin, cur);
    return true;
#elif !defined(__SWITCH__)
    constexpr uintptr_t kPageShift = 12;
    constexpr size_t kSlots = 512;
    static thread_local uintptr_t s_okPages[kSlots] = {};

    const uintptr_t page = (uintptr_t)ptr >> kPageShift;
    uintptr_t& slot = s_okPages[(page ^ (page >> 9)) & (kSlots - 1)];
    if (slot == page + 1) return true;

    int fds[2];
    if (pipe(fds) < 0) return true;
    bool ok = (write(fds[1], ptr, 1) >= 0);
    close(fds[0]);
    close(fds[1]);
    if (ok) slot = page + 1;
    return ok;
#else
    (void)ptr; (void)len;
    return true;
#endif
}
} // namespace rainfall::memoryrange


namespace rainfall::texturecache {
namespace {

std::unordered_map<uintptr_t, uint32_t, std::hash<uintptr_t>, std::equal_to<uintptr_t>,
                   rainfall::HostAllocator<std::pair<const uintptr_t, uint32_t> > >
    s_blobSizes;
std::mutex s_blobMutex;
std::atomic<uint32_t> s_blobGeneration{1};

void (*s_hostInvalidateRange)(uintptr_t, uintptr_t) = nullptr;

inline bool mipFits(uint8_t format, u16 width, u16 height, uint32_t cap) {
    return Rainfall::getMipByteSize(format, width, height) <= cap;
}

inline uintptr_t entryImageAddr(uintptr_t key, const rainfall::Texture& tex) {
    if (tex.isPaletted && tex.paletteHash != 0)
        return key ^ (uintptr_t)(tex.paletteHash ^ (tex.paletteHash >> 32));
    return key;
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

inline void downscaleIntensity(const u8* src, u32 srcWidth, u32 srcHeight,
                            u8* dst, u32 dstWidth, u32 dstHeight, u32 channels) {
    auto avg = [](u32 a, u32 b) -> u32 { return (a & b) + (((a ^ b) & 0xFEu) >> 1); };
    for (u32 y = 0; y < dstHeight; ++y) {
        const u32 y0 = std::min(y * 2, srcHeight - 1);
        const u32 y1 = std::min(y0 + 1, srcHeight - 1);
        const u8* r0 = src + (size_t)y0 * srcWidth * channels;
        const u8* r1 = src + (size_t)y1 * srcWidth * channels;
        u8* out = dst + (size_t)y * dstWidth * channels;
        for (u32 x = 0; x < dstWidth; ++x) {
            const u32 x0 = std::min(x * 2, srcWidth - 1);
            const u32 x1 = std::min(x0 + 1, srcWidth - 1);
            for (u32 c = 0; c < channels; ++c) {
                const u32 ab = avg(r0[x0 * channels + c], r0[x1 * channels + c]);
                const u32 cd = avg(r1[x0 * channels + c], r1[x1 * channels + c]);
                out[x * channels + c] = (u8)avg(ab, cd);
            }
        }
    }
}
}
} // namespace rainfall::texturecache


void pcEmbeddedBlobRegister(const void* ptr, uint32_t byteSize) {
    if (!ptr || byteSize == 0) {
        return;
    }
    std::lock_guard<std::mutex> lock(rainfall::texturecache::s_blobMutex);
    rainfall::texturecache::s_blobSizes[reinterpret_cast<uintptr_t>(ptr)] = byteSize;
    rainfall::texturecache::s_blobGeneration.fetch_add(1, std::memory_order_release);
}

uint32_t pcEmbeddedBlobByteSize(const void* ptr) {
    if (!ptr) {
        return 0;
    }
    struct Entry {
        uintptr_t key = 0;
        uint32_t generation = 0;
        uint32_t size = 0;
    };
    static thread_local Entry s_recent[1024];
    const uintptr_t key = reinterpret_cast<uintptr_t>(ptr);
    const uint32_t generation =
        rainfall::texturecache::s_blobGeneration.load(std::memory_order_acquire);
    Entry& entry = s_recent[((key >> 5) ^ (key >> 15)) & 1023u];
    if (entry.key == key && entry.generation == generation)
        return entry.size;
    std::lock_guard<std::mutex> lock(rainfall::texturecache::s_blobMutex);
    auto it = rainfall::texturecache::s_blobSizes.find(key);
    const uint32_t size = it != rainfall::texturecache::s_blobSizes.end() ? it->second : 0;
    entry = {key, generation, size};
    return size;
}

void pcEmbeddedTexClampDims(const void* ptr, uint8_t format, uint16_t* width, uint16_t* height) {
    if (!ptr || !width || !height || *width == 0 || *height == 0) {
        return;
    }

    const uint32_t cap = pcEmbeddedBlobByteSize(ptr);
    if (cap == 0) {
        return;
    }

    u16 w = *width;
    u16 h = *height;
    if (rainfall::texturecache::mipFits(format, w, h, cap)) {
        return;
    }

    const u16 origW = w;
    const u16 origH = h;

    if (origW == origH) {
        for (u16 d = origW; d >= 1; --d) {
            if (rainfall::texturecache::mipFits(format, d, d, cap)) {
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
        while (h > 0 && !rainfall::texturecache::mipFits(format, w, h, cap)) {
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

u32 rainfall::TextureCache::gcnEncodedBytesPerBlock(u8 format) {
    switch (format) {
        case GX_TF_RGBA8: return 64;
        default: return 32;
    }
}

u32 rainfall::TextureCache::computeDataHash(const void* data, u16 width, u16 height, u8 format) {
    if (!data || width == 0 || height == 0) return 0;

    const u8* p = (const u8*)data;
    u32 dataSize = Rainfall::getMipByteSize(format, width, height);
    if (dataSize == 0) return 0;

    const u32 blobCap = pcEmbeddedBlobByteSize(data);
    if (blobCap > 0 && blobCap < dataSize) {
        dataSize = blobCap;
    }

    u64 h64;
    if (dataSize <= 128) {
        h64 = XXH3_64bits_withSeed(p, dataSize, dataSize);
    } else {
        u8 sample[128];
        memcpy(sample, p, 64);
        memcpy(sample + 64, p + dataSize / 2, 32);
        memcpy(sample + 96, p + dataSize - 32, 32);
        h64 = XXH3_64bits_withSeed(sample, sizeof(sample), dataSize);
    }
    return (u32)(h64 ^ (h64 >> 32));
}

static inline uintptr_t saturatedRangeEnd(uintptr_t start, u32 bytes) {
    return (start > ~static_cast<uintptr_t>(0) - bytes)
               ? ~static_cast<uintptr_t>(0)
               : (start + bytes);
}

static u32 computeSourceBytes(const void* imagePtr, u16 width, u16 height, u8 format, int authoredLevels) {
    if (authoredLevels < 1)
        authoredLevels = 1;
    u32 bytes = Rainfall::getMipByteOffset(format, width, height, authoredLevels);
    const u32 blobCap = pcEmbeddedBlobByteSize(imagePtr);
    if (blobCap > 0 && blobCap < bytes)
        bytes = blobCap;
    return bytes > 0 ? bytes : 1u;
}

static int computeAuthoredMipLevels(const void* imagePtr, u16 width, u16 height, u8 format, u8 minFilter, u8 maxLOD) {
    const int numLevels = rainfall::TextureCache::computeMipLevelCount(width, height, minFilter, maxLOD);
    if (numLevels <= 1)
        return 1;
    int authoredLevels = (int)maxLOD + 1;
    if (authoredLevels > numLevels)
        authoredLevels = numLevels;
    const u32 blobBytes = pcEmbeddedBlobByteSize(imagePtr);
    if (blobBytes > 0) {
        int fitting = 0;
        for (int m = 0; m < authoredLevels; m++) {
            const u16 mw = (u16)((width >> m) > 0 ? (width >> m) : 1);
            const u16 mh = (u16)((height >> m) > 0 ? (height >> m) : 1);
            const u32 off = Rainfall::getMipByteOffset(format, width, height, m);
            if (off >= blobBytes || !rainfall::texturecache::mipFits(format, mw, mh, blobBytes - off))
                break;
            fitting++;
        }
        if (fitting < 1)
            fitting = 1;
        if (authoredLevels > fitting)
            authoredLevels = fitting;
    }
    return authoredLevels;
}

void rainfall::TextureCache::trackExternalRange(const void* addr, u32 size) {
    if (!addr)
        return;
    const uintptr_t start = reinterpret_cast<uintptr_t>(addr);
    const uintptr_t end = saturatedRangeEnd(start, size > 0 ? size : 1u);
    const uintptr_t firstPage = start >> kPageShift;
    const uintptr_t lastPage = (end - 1) >> kPageShift;
    for (uintptr_t page = firstPage; page <= lastPage; ++page) {
        m_pageRefCounts[pageBucketIndex(page)].fetch_add(1, std::memory_order_acq_rel);
    }
    m_trackedEntryCount.fetch_add(1, std::memory_order_acq_rel);
}

void rainfall::TextureCache::untrackExternalRange(const void* addr, u32 size) {
    if (!addr)
        return;
    const uintptr_t start = reinterpret_cast<uintptr_t>(addr);
    const uintptr_t end = saturatedRangeEnd(start, size > 0 ? size : 1u);
    const uintptr_t firstPage = start >> kPageShift;
    const uintptr_t lastPage = (end - 1) >> kPageShift;
    for (uintptr_t page = firstPage; page <= lastPage; ++page) {
        m_pageRefCounts[pageBucketIndex(page)].fetch_sub(1, std::memory_order_acq_rel);
    }
    m_trackedEntryCount.fetch_sub(1, std::memory_order_acq_rel);
}

void rainfall::TextureCache::trackEntryPagesLocked(uintptr_t addr, rainfall::Texture& tex) {
    if (tex.pageTracked || addr == 0)
        return;
    trackExternalRange(reinterpret_cast<const void*>(addr), tex.sourceBytes);
    tex.pageTracked = true;
}

void rainfall::TextureCache::untrackEntryPagesLocked(uintptr_t addr, rainfall::Texture& tex) {
    if (!tex.pageTracked)
        return;
    tex.pageTracked = false;
    untrackExternalRange(reinterpret_cast<const void*>(addr), tex.sourceBytes);
}

void rainfall::TextureCache::deferDestroyImpl(void* tex) {
    if (!tex) return;
    void* p = (void*)tex;
    if (m_validTextures.erase(p))
        incrementGeneration();
    if (m_deferredDestroySet.count(p)) {
        return;
    }
    m_deferredDestroy.push_back({tex, m_flushEpoch});
    m_deferredDestroySet.insert(p);
}

void rainfall::TextureCache::invalidateEntryLocked(
                                                   rainfall::TextureMap::iterator it) {
    untrackEntryPagesLocked(rainfall::texturecache::entryImageAddr(it->first, it->second), it->second);
    if (it->second.gpuTexture && (it->second.isEFB || it->second.isOverride))
        m_validTextures.erase(it->second.gpuTexture);
    if (it->second.gpuTexture && !it->second.isEFB && !it->second.isOverride)
        deferDestroyImpl(it->second.gpuTexture);
    it->second.gpuTexture = nullptr;
    m_pendingErase.insert(it->first);
}

void rainfall::TextureCache::markPendingStaleLocked(uintptr_t start, uintptr_t end) {
    for (PendingDecode* pending : m_pendingDecodes) {
        if (pending->start < end && pending->end > start)
            pending->stale = true;
    }
}

rainfall::TextureCache::TextureCache()
    : m_flushEpoch(0), m_generation(1), m_trackedEntryCount(0), m_pendingDecodeCount(0),
      m_callbacks{}, m_palettes(nullptr) {
    for (auto& count : m_pageRefCounts) {
        count.store(0, std::memory_order_relaxed);
    }
}

rainfall::TextureCache::~TextureCache() {
    destroyAll();
}

size_t rainfall::TextureCache::size() const {
    std::shared_lock<std::shared_mutex> lock(m_mutex);
    return m_cache.size();
}

void rainfall::TextureCache::init(rainfall::texturecache::Callbacks callbacks, rainfall::PaletteEntry* palettes) {
    std::unique_lock<std::shared_mutex> lock(m_mutex);
    m_callbacks = callbacks;
    m_palettes = palettes;
    rainfall::texturecache::setIntensitySupported(callbacks.intensitySupported != 0 &&
                                               callbacks.textureCreateFmt != nullptr &&
                                               callbacks.textureCreateExplicitFmt != nullptr,
                                               callbacks.intensityNeedsShaderSwizzle != 0);
    rainfall::texturecache::setPaletteIndexSupported(
        callbacks.textureCreateFmt != nullptr && callbacks.textureCreateExplicitFmt != nullptr &&
        callbacks.paletteIndexSupported != 0);
}

namespace rainfall::texturecache {
static std::atomic<bool> s_intensitySupported{false};
static std::atomic<bool> s_intensityNeedsShaderSwizzle{false};
static std::atomic<bool> s_paletteIndexSupported{false};

void setPaletteIndexSupported(bool supported) {
    s_paletteIndexSupported.store(supported, std::memory_order_relaxed);
}

bool paletteIndexSupported() {
    return s_paletteIndexSupported.load(std::memory_order_relaxed);
}

void setIntensitySupported(bool supported, bool needsShaderSwizzle) {
    s_intensitySupported.store(supported, std::memory_order_relaxed);
    s_intensityNeedsShaderSwizzle.store(supported && needsShaderSwizzle, std::memory_order_relaxed);
}

u8 intensityFormatFor(u8 gxFormat) {
    if (!s_intensitySupported.load(std::memory_order_relaxed))
        return kFmtRgba8;
    switch (gxFormat) {
        case GX_TF_I4:
        case GX_TF_I8:
            return kFmtR8;
        case GX_TF_IA4:
        case GX_TF_IA8:
            return kFmtRg8;
        default:
            return kFmtRgba8;
    }
}

bool intensityNeedsShaderSwizzle(u8 gxFormat) {
    return intensityFormatFor(gxFormat) != kFmtRgba8 &&
           s_intensityNeedsShaderSwizzle.load(std::memory_order_relaxed);
}
} // namespace rainfall::texturecache

namespace rainfall::texturecache {
namespace {

inline void* snapshotGpuTexture(const rainfall::Texture& tex, bool* outIsEFB, u32* outDataHash) {
    void* gpu = tex.gpuTexture;
    if (!gpu) return nullptr;
    if (outIsEFB) *outIsEFB = tex.isEFB != 0;
    if (outDataHash) *outDataHash = tex.dataHash;
    return gpu;
}

inline bool textureEntryMatches(const rainfall::Texture& tex, u16 width, u16 height, u8 format,
                                u32 currentHash, u64 paletteHash) {
    return tex.width == width && tex.height == height && tex.format == format &&
           tex.dataHash == currentHash &&
           (!tex.isPaletted || tex.paletteHash == paletteHash);
}

inline bool textureVariantIdentity(const rainfall::Texture& tex, u16 width, u16 height, u8 format,
                                   u8 minFilter) {
    (void)minFilter;
    return tex.width == width && tex.height == height && tex.format == format;
}

}
} // namespace rainfall::texturecache


int rainfall::TextureCache::computeMipLevelCount(u16 width, u16 height, u8 minFilter, u8 maxLOD) {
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

namespace rainfall::texturecache {
static const u8* getPaletteRGBA(rainfall::PaletteEntry* palettes, u32 tlutIdx, u8* format, u16* numEntries);

static u64 hashPaletteContent(const u8* rgba, u16 numEntries) {
    if (!rgba || numEntries == 0)
        return 0;
    const u32 bytes = (u32)numEntries * 4u;
    return rainfall::gpu::hashBytes64(rgba, bytes, 0x9e3779b97f4a7c15ULL ^ numEntries);
}
} // namespace rainfall::texturecache


void* rainfall::TextureCache::getOrDecode(const void* imagePtr, u16 width, u16 height,
                                          u8 format, u8 wrapS, u8 wrapT,
                                          u8 minFilter, u8 magFilter, u32 tlutIdx,
                                          u8 maxLOD, bool* outIsEFB, u32* outDataHash) {
    const u8* paletteRGBA = nullptr;
    u8 palFmt = 0;
    u16 palEntries = 0;
    u64 paletteHash = 0;
    if (Rainfall::isTexFormatPaletted(format)) {
        paletteRGBA = rainfall::texturecache::getPaletteRGBA(m_palettes, tlutIdx, &palFmt, &palEntries);
        paletteHash = rainfall::texturecache::hashPaletteContent(paletteRGBA, palEntries);
    }
    return getOrDecodeImpl(imagePtr, width, height, format, wrapS, wrapT, minFilter, magFilter,
                           paletteRGBA, palFmt, palEntries, paletteHash, tlutIdx,
                           maxLOD, outIsEFB, outDataHash);
}

void* rainfall::TextureCache::getOrDecodeWithPalette(const void* imagePtr, u16 width, u16 height,
                                                     u8 format, u8 wrapS, u8 wrapT,
                                                     u8 minFilter, u8 magFilter,
                                                     const u8* paletteRGBA, u8 paletteFormat,
                                                     u16 paletteEntries, u64 paletteHash,
                                                     u8 maxLOD, bool* outIsEFB, u32* outDataHash,
                                                     u32 tlutIdx) {
    return getOrDecodeImpl(imagePtr, width, height, format, wrapS, wrapT, minFilter, magFilter,
                           paletteRGBA, paletteFormat, paletteEntries, paletteHash, tlutIdx,
                           maxLOD, outIsEFB, outDataHash);
}

void* rainfall::TextureCache::getOrDecodeImpl(const void* imagePtr, u16 width, u16 height,
                                              u8 format, u8 wrapS, u8 wrapT,
                                              u8 minFilter, u8 magFilter,
                                              const u8* paletteRGBA, u8 paletteFormat,
                                              u16 paletteEntries, u64 paletteHash, u32 tlutIdx,
                                              u8 maxLOD, bool* outIsEFB, u32* outDataHash) {
    u16 clampW = width;
    u16 clampH = height;
    pcEmbeddedTexClampDims(imagePtr, format, &clampW, &clampH);

    if (!imagePtr || clampW == 0 || clampH == 0 || clampW > 4096 || clampH > 4096) {
        static std::atomic<u32> s_invalidParamLogs{0};
        if (s_invalidParamLogs.fetch_add(1, std::memory_order_relaxed) < 16) {
            rainfall::logging::error("texture", "getOrDecode: invalid params ptr=%p w=%u h=%u fmt=%u",
                     imagePtr, clampW, clampH, format);
        }
        return nullptr;
    }

    u32 probeBytes = Rainfall::getMipByteSize(format, clampW, clampH);
    {
        const u32 blobCap = pcEmbeddedBlobByteSize(imagePtr);
        if (blobCap > 0 && blobCap < probeBytes) probeBytes = blobCap;
    }
    if (probeBytes == 0 || !rainfall::memoryrange::memoryIsReadable(imagePtr, probeBytes)) {
        static std::atomic<u32> s_unreadableLogs{0};
        if (s_unreadableLogs.fetch_add(1, std::memory_order_relaxed) < 32) {
            rainfall::logging::error("texture",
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

    u32 currentHash = computeDataHash(imagePtr, clampW, clampH, format);

    bool isEFBDest = false;
    {
        std::shared_lock<std::shared_mutex> rlock(m_mutex);
        if (m_callbacks.efbIsKnownDest)
            isEFBDest = m_callbacks.efbIsKnownDest(imagePtr) != 0;
        if (!isEFBDest) {
            auto range = m_cache.equal_range(key);
            for (auto it = range.first; it != range.second; ++it) {
                const rainfall::Texture& tex = it->second;
                if (!tex.isEFB && tex.gpuTexture &&
                    rainfall::texturecache::textureVariantIdentity(tex, clampW, clampH, format, minFilter) &&
                    rainfall::texturecache::textureEntryMatches(tex, clampW, clampH, format, currentHash, paletteHash)) {
                    return rainfall::texturecache::snapshotGpuTexture(tex, outIsEFB, outDataHash);
                }
            }
        }
    }

    for (int attempt = 0; attempt < 2; ++attempt) {
        if (attempt > 0) {
            currentHash = computeDataHash(imagePtr, clampW, clampH, format);
        }

        rainfall::texturecache::Callbacks callbacks;
        const uintptr_t imgAddr = reinterpret_cast<uintptr_t>(imagePtr);
        const int pendingLevels = computeAuthoredMipLevels(imagePtr, clampW, clampH, format, minFilter, maxLOD);
        const u32 pendingBytes = computeSourceBytes(imagePtr, clampW, clampH, format, pendingLevels);
        PendingDecode pending = {imgAddr, saturatedRangeEnd(imgAddr, pendingBytes), false};
        struct PendingDecodeGuard {
            TextureCache* cache = nullptr;
            PendingDecode* entry = nullptr;
            PendingDecodeGuard() = default;
            PendingDecodeGuard(const PendingDecodeGuard&) = delete;
            PendingDecodeGuard& operator=(const PendingDecodeGuard&) = delete;
            void arm(TextureCache* c, PendingDecode* e) {
                cache = c;
                entry = e;
            }
            void releaseLocked() {
                if (!cache)
                    return;
                std::erase(cache->m_pendingDecodes, entry);
                cache->m_pendingDecodeCount.fetch_sub(1, std::memory_order_acq_rel);
                cache = nullptr;
            }
            ~PendingDecodeGuard() {
                if (!cache)
                    return;
                std::unique_lock<std::shared_mutex> lock(cache->m_mutex);
                releaseLocked();
            }
        } pendingGuard;
        {
            std::unique_lock<std::shared_mutex> lock(m_mutex);

            if (m_callbacks.efbIsKnownDest)
                isEFBDest = m_callbacks.efbIsKnownDest(imagePtr) != 0;

            if (m_callbacks.efbLookup) {
                void* efbTex = m_callbacks.efbLookup(imagePtr, width, height);
                if (efbTex) {
                    const u32 efbBytes = computeSourceBytes(imagePtr, clampW, clampH, format, 1);
                    auto efbRange = m_cache.equal_range(key);
                    for (auto efbIt = efbRange.first; efbIt != efbRange.second; ++efbIt) {
                        if (!rainfall::texturecache::textureVariantIdentity(efbIt->second, clampW, clampH, format, minFilter))
                            continue;
                        rainfall::Texture& prev = efbIt->second;
                        if (prev.gpuTexture && prev.gpuTexture != efbTex) {
                            if (prev.isOverride) {
                                m_validTextures.erase(prev.gpuTexture);
                                incrementGeneration();
                            } else if (!prev.isEFB) {
                                deferDestroyImpl(prev.gpuTexture);
                            }
                        }
                        if (prev.sourceBytes != efbBytes) {
                            untrackEntryPagesLocked(rainfall::texturecache::entryImageAddr(efbIt->first, prev), prev);
                            prev.sourceBytes = efbBytes;
                        }
                        prev.isOverride = false;
                        efbIt->second.gpuTexture = efbTex;
                        efbIt->second.isEFB = true;
                        trackEntryPagesLocked(rainfall::texturecache::entryImageAddr(efbIt->first, prev), prev);
                        m_validTextures.insert(efbTex);
                        return rainfall::texturecache::snapshotGpuTexture(efbIt->second, outIsEFB, outDataHash);
                    }
                    rainfall::Texture entry = {};
                    entry.width = width; entry.height = height; entry.format = format;
                    entry.wrapS = wrapS; entry.wrapT = wrapT;
                    entry.minFilter = minFilter; entry.magFilter = magFilter;
                    entry.gpuTexture = efbTex; entry.isEFB = true;
                    entry.isPaletted = isPaletted ? 1 : 0;
                    entry.paletteHash = paletteHash;
                    entry.sourceBytes = efbBytes;
                    auto inserted = m_cache.emplace(key, entry);
                    trackEntryPagesLocked(imgAddr, inserted->second);
                    m_validTextures.insert(efbTex);
                    return rainfall::texturecache::snapshotGpuTexture(inserted->second, outIsEFB, outDataHash);
                }
            }

            if (isEFBDest) {
                auto staleRange = m_cache.equal_range(key);
                for (auto staleIt = staleRange.first; staleIt != staleRange.second;) {
                    rainfall::Texture& stale = staleIt->second;
                    untrackEntryPagesLocked(rainfall::texturecache::entryImageAddr(staleIt->first, stale), stale);
                    if (stale.gpuTexture && stale.isOverride) {
                        m_validTextures.erase(stale.gpuTexture);
                        incrementGeneration();
                    }
                    if (stale.gpuTexture && !stale.isEFB && !stale.isOverride)
                        deferDestroyImpl(stale.gpuTexture);
                    staleIt = m_cache.erase(staleIt);
                }
                m_pendingErase.erase(key);
                return nullptr;
            }

            {
                auto stale = m_cache.equal_range(key);
                for (auto cand = stale.first; cand != stale.second;) {
                    rainfall::Texture& old = cand->second;
                    if (old.isEFB ||
                        (old.width == clampW && old.height == clampH && old.format == format)) {
                        ++cand;
                        continue;
                    }
                    untrackEntryPagesLocked(rainfall::texturecache::entryImageAddr(cand->first, old), old);
                    if (old.gpuTexture && old.isOverride) {
                        m_validTextures.erase(old.gpuTexture);
                        incrementGeneration();
                    }
                    if (old.gpuTexture && !old.isOverride)
                        deferDestroyImpl(old.gpuTexture);
                    cand = m_cache.erase(cand);
                }
            }

            auto range = m_cache.equal_range(key);
            auto it = range.second;
            for (auto cand = range.first; cand != range.second; ++cand) {
                if (rainfall::texturecache::textureVariantIdentity(cand->second, clampW, clampH, format, minFilter)) {
                    it = cand;
                    break;
                }
            }
            if (it != range.second) {
                rainfall::Texture& tex = it->second;

                if (tex.isEFB) {
                    untrackEntryPagesLocked(rainfall::texturecache::entryImageAddr(it->first, tex), tex);
                    m_cache.erase(it);
                } else {
                    bool needsRedecode = !tex.gpuTexture ||
                        !rainfall::texturecache::textureEntryMatches(tex, clampW, clampH, format, currentHash, paletteHash);

                    if (!needsRedecode) {
                        if (tex.wrapS != wrapS || tex.wrapT != wrapT ||
                            tex.minFilter != minFilter || tex.magFilter != magFilter) {
                            tex.wrapS = wrapS; tex.wrapT = wrapT;
                            tex.minFilter = minFilter; tex.magFilter = magFilter;
                        }
                        return rainfall::texturecache::snapshotGpuTexture(tex, outIsEFB, outDataHash);
                    }

                    untrackEntryPagesLocked(rainfall::texturecache::entryImageAddr(it->first, tex), tex);
                    if (tex.gpuTexture && tex.isOverride) {
                        m_validTextures.erase(tex.gpuTexture);
                        incrementGeneration();
                    }
                    if (tex.gpuTexture && !tex.isEFB && !tex.isOverride)
                        deferDestroyImpl(tex.gpuTexture);
                    m_cache.erase(it);
                }
            }

            callbacks = m_callbacks;
            m_pendingDecodes.push_back(&pending);
            m_pendingDecodeCount.fetch_add(1, std::memory_order_seq_cst);
            pendingGuard.arm(this, &pending);
        }
        // Full barrier after publishing pending decode and before plain texel loads on weakly ordered CPUs (ARM64).
        std::atomic_thread_fence(std::memory_order_seq_cst);

        rainfall::Texture entry = decodeEntryOutsideLock(imagePtr, clampW, clampH, format,
                                                  wrapS, wrapT, minFilter, magFilter,
                                                  paletteRGBA, paletteFormat, paletteEntries,
                                                  paletteHash, tlutIdx, maxLOD, callbacks);
        if (!entry.gpuTexture) {
            {
                std::unique_lock<std::shared_mutex> lock(m_mutex);
                pendingGuard.releaseLocked();
            }
            const bool deferralExpected = callbacks.textureCreateDeferralExpected &&
                                          callbacks.textureCreateDeferralExpected();
            if (!deferralExpected) {
                g_rfOverflowStats.textureDecodeOrCreateFail++;
                RF_OVERFLOW_WARN("texture decode/create failed ptr=%p w=%u h=%u fmt=%u "
                                 "(object renders white)", imagePtr, clampW, clampH, format);
            }
            return nullptr;
        }

        void* discardTex = nullptr;
        bool retryInvalidated = false;
        void* winnerTex = nullptr;
        {
            std::unique_lock<std::shared_mutex> lock(m_mutex);
            if (pending.stale) {
                pendingGuard.releaseLocked();
                if (entry.gpuTexture && !entry.isOverride) {
                    discardTex = entry.gpuTexture;
                    if (m_validTextures.erase(discardTex))
                        incrementGeneration();
                }
                retryInvalidated = true;
            } else {
                auto range = m_cache.equal_range(key);
                for (auto cand = range.first; cand != range.second; ++cand) {
                    if (cand->second.gpuTexture &&
                        rainfall::texturecache::textureVariantIdentity(cand->second, clampW, clampH, format, minFilter)) {
                        if (entry.gpuTexture && !entry.isOverride) {
                            discardTex = entry.gpuTexture;
                            if (m_validTextures.erase(discardTex))
                                incrementGeneration();
                        }
                        winnerTex = rainfall::texturecache::snapshotGpuTexture(cand->second, outIsEFB, outDataHash);
                        break;
                    }
                }
                if (!winnerTex) {
                    auto it = m_cache.emplace(key, entry);
                    // Publish page refcounts before clearing pending decode so concurrent noteCpuWrite never misses both.
                    trackEntryPagesLocked(imgAddr, it->second);
                    if (entry.gpuTexture)
                        m_validTextures.insert(entry.gpuTexture);
                    pendingGuard.releaseLocked();
                    return rainfall::texturecache::snapshotGpuTexture(it->second, outIsEFB, outDataHash);
                }
                pendingGuard.releaseLocked();
            }
        }

        if (discardTex && callbacks.textureDestroy)
            callbacks.textureDestroy(discardTex);
        if (winnerTex)
            return winnerTex;
        if (!retryInvalidated)
            return nullptr;
    }

    return nullptr;
}

void* rainfall::TextureCache::lookupCached(const void* imagePtr) const {
    if (!imagePtr) return nullptr;
    uintptr_t addr = reinterpret_cast<uintptr_t>(imagePtr);
    std::shared_lock<std::shared_mutex> lock(m_mutex);
    auto range = m_cache.equal_range(addr);
    for (auto it = range.first; it != range.second; ++it) {
        if (it->second.gpuTexture) return it->second.gpuTexture;
    }
    for (auto it = m_cache.begin(); it != m_cache.end(); ++it) {
        if (it->second.isPaletted && it->second.gpuTexture &&
            rainfall::texturecache::entryImageAddr(it->first, it->second) == addr)
            return it->second.gpuTexture;
    }
    return nullptr;
}

void rainfall::TextureCache::noteCpuWrite(const void* addr, u32 size) {
    if (!addr || size == 0)
        return;
    // Order preceding non-atomic CPU texel stores before checking pending/tracked atomics.
    std::atomic_thread_fence(std::memory_order_seq_cst);
    const bool hasPending = m_pendingDecodeCount.load(std::memory_order_acquire) != 0;
    const bool hasTracked = m_trackedEntryCount.load(std::memory_order_acquire) != 0;
    if (!hasPending && !hasTracked)
        return;

    const uintptr_t start = reinterpret_cast<uintptr_t>(addr);
    const uintptr_t end = saturatedRangeEnd(start, size);
    if (hasPending) {
        invalidateRange(start, end);
        return;
    }

    const uintptr_t firstPage = start >> kPageShift;
    const uintptr_t lastPage = (end - 1) >> kPageShift;
    if ((lastPage - firstPage) >= kPageBucketCount) {
        invalidateRange(start, end);
        return;
    }

    for (uintptr_t page = firstPage; page <= lastPage; ++page) {
        if (m_pageRefCounts[pageBucketIndex(page)].load(std::memory_order_acquire) != 0) {
            invalidateRange(start, end);
            return;
        }
    }
}

void rainfall::TextureCache::invalidate(const void* imagePtr) {
    if (!imagePtr)
        return;
    const uintptr_t key = reinterpret_cast<uintptr_t>(imagePtr);
    const uintptr_t keyEnd = key < ~static_cast<uintptr_t>(0) ? key + 1 : key;
    std::unique_lock<std::shared_mutex> lock(m_mutex);
    markPendingStaleLocked(key, keyEnd);
    bool invalidated = false;
    for (auto it = m_cache.begin(); it != m_cache.end(); ++it) {
        if (!it->second.gpuTexture)
            continue;
        if (rainfall::texturecache::entryImageAddr(it->first, it->second) == key) {
            invalidateEntryLocked(it);
            invalidated = true;
        }
    }
    if (invalidated)
        incrementGeneration();
}

void rainfall::TextureCache::invalidateRange(uintptr_t start, uintptr_t end) {
    if (end <= start)
        return;
    if (rainfall::texturecache::s_hostInvalidateRange)
        rainfall::texturecache::s_hostInvalidateRange(start, end);
    void (*efbInvalidate)(uintptr_t, uintptr_t) = nullptr;
    {
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        markPendingStaleLocked(start, end);
        bool invalidated = false;
        for (auto it = m_cache.begin(); it != m_cache.end(); ++it) {
            if (!it->second.gpuTexture)
                continue;
            const uintptr_t entryStart = rainfall::texturecache::entryImageAddr(it->first, it->second);
            const uintptr_t entryEnd = saturatedRangeEnd(entryStart, it->second.sourceBytes > 0 ? it->second.sourceBytes : 1u);
            if (entryStart < end && entryEnd > start) {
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

void rainfall::TextureCache::invalidateDecodedAll() {
    if (rainfall::texturecache::s_hostInvalidateRange)
        rainfall::texturecache::s_hostInvalidateRange(0, ~(uintptr_t)0);
    std::unique_lock<std::shared_mutex> lock(m_mutex);
    markPendingStaleLocked(0, ~static_cast<uintptr_t>(0));
    if (m_cache.empty())
        return;
    bool any = false;
    for (auto it = m_cache.begin(); it != m_cache.end(); ++it) {
        if (it->second.isEFB || !it->second.gpuTexture)
            continue;
        invalidateEntryLocked(it);
        any = true;
    }
    if (!any)
        return;
    incrementGeneration();
}

void rainfall::TextureCache::invalidateAll() {
    invalidateDecodedAll();
}

void rainfall::TextureCache::destroyAll() {
    std::unique_lock<std::shared_mutex> lock(m_mutex);
    markPendingStaleLocked(0, ~static_cast<uintptr_t>(0));
    if (!m_cache.empty()) {
        for (auto& pair : m_cache) {
            untrackEntryPagesLocked(rainfall::texturecache::entryImageAddr(pair.first, pair.second), pair.second);
            if (pair.second.gpuTexture && (pair.second.isEFB || pair.second.isOverride))
                m_validTextures.erase(pair.second.gpuTexture);
            if (pair.second.gpuTexture && !pair.second.isEFB && !pair.second.isOverride)
                deferDestroyImpl(pair.second.gpuTexture);
        }
        m_cache.clear();
        m_pendingErase.clear();
        incrementGeneration();
    }
    if (!m_validTextures.empty()) {
        m_validTextures.clear();
        incrementGeneration();
    }
}

void rainfall::TextureCache::flushDeferred(bool forceAll) {
    std::vector<void*> toDestroy;
    rainfall::texturecache::Callbacks callbacks;
    {
        std::unique_lock<std::shared_mutex> lock(m_mutex);
        for (uintptr_t key : m_pendingErase) {
            auto range = m_cache.equal_range(key);
            for (auto it = range.first; it != range.second;) {
                if (it->second.gpuTexture) {
                    ++it;
                } else {
                    untrackEntryPagesLocked(rainfall::texturecache::entryImageAddr(it->first, it->second), it->second);
                    it = m_cache.erase(it);
                }
            }
        }
        m_pendingErase.clear();

        if (!forceAll)
            ++m_flushEpoch;

        callbacks = m_callbacks;
        size_t kept = 0;
        bool erasedAny = false;
        const u64 delay = static_cast<u64>(rainfall::gpu::kTextureDestroyDelay);
        for (size_t i = 0; i < m_deferredDestroy.size(); ++i) {
            const DeferredDestroyEntry& entry = m_deferredDestroy[i];
            if (!entry.texture)
                continue;
            const bool ready = forceAll || (m_flushEpoch - entry.deferEpoch >= delay);
            if (!ready) {
                m_deferredDestroy[kept++] = entry;
                continue;
            }
            void* ptr = (void*)entry.texture;
            if (m_deferredDestroySet.erase(ptr)) {
                if (callbacks.textureDestroy)
                    toDestroy.push_back(entry.texture);
            }
            if (m_validTextures.erase(ptr))
                erasedAny = true;
        }
        m_deferredDestroy.resize(kept);
        if (forceAll)
            m_deferredDestroySet.clear();
        if (erasedAny || !toDestroy.empty())
            incrementGeneration();
    }
    if (callbacks.textureDestroy) {
        for (void* tex : toDestroy) {
            callbacks.textureDestroy(tex);
        }
    }
}

int rainfall::TextureCache::isPendingDestroy(void* tex) const {
    std::shared_lock<std::shared_mutex> lock(m_mutex);
    return m_deferredDestroySet.count(tex) ? 1 : 0;
}

void rainfall::TextureCache::trackValid(void* tex) {
    std::unique_lock<std::shared_mutex> lock(m_mutex);
    if (tex) m_validTextures.insert(tex);
}

void rainfall::TextureCache::untrackValid(void* tex) {
    std::unique_lock<std::shared_mutex> lock(m_mutex);
    if (tex) {
        m_validTextures.erase(tex);
        incrementGeneration();
    }
}

bool rainfall::TextureCache::isValid(void* tex) const {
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

namespace rainfall::texturecache {
static const u8* getPaletteRGBA(rainfall::PaletteEntry* palettes, u32 tlutIdx, u8* format, u16* numEntries) {
    if (!palettes || tlutIdx >= rainfall::texturecache::kMaxPalettes || !palettes[tlutIdx].valid)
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
} // namespace rainfall::texturecache


static u64 mipChainTexels(u32 width, u32 height, u32 levels) {
    u64 total = 0;
    for (u32 m = 0; m < levels; m++) {
        total += (u64)width * height;
        width = width > 1 ? width / 2 : 1;
        height = height > 1 ? height / 2 : 1;
    }
    return total;
}

static u32 gpuFormatBytesPerTexel(u8 gpuFormat) {
    switch (gpuFormat) {
        case rainfall::texturecache::kFmtR8: return 1;
        case rainfall::texturecache::kFmtRg8: return 2;
        default: return 4;
    }
}

static void noteGpuFootprint(rainfall::Texture& t, u8 gpuFormat, u32 width, u32 height, u32 levels) {
    const u64 texels = mipChainTexels(width, height, levels);
    t.gpuFormat = gpuFormat;
    t.gpuBytes = texels * gpuFormatBytesPerTexel(gpuFormat);
}

rainfall::Texture rainfall::TextureCache::decodeEntryOutsideLock(const void* imagePtr, u16 width, u16 height,
                                                                 u8 format, u8 wrapS, u8 wrapT,
                                                                 u8 minFilter, u8 magFilter,
                                                                 const u8* paletteRGBA, u8 paletteFormat,
                                                                 u16 paletteEntries, u64 paletteHash, u32 tlutIdx,
                                                                 u8 maxLOD,
                                                                 const rainfall::texturecache::Callbacks& callbacks) const {
    rainfall::Texture result = {};

    rainfall::PhaseScope phaseScope(RF_PHASE_TEXTURE_DECODE, "texture-decode");

    if (paletteHash == rainfall::texturecache::kIndexModeHash && callbacks.textureCreateFmt &&
        (format == GX_TF_C4 || format == GX_TF_C8)) {
        const int authoredLevels = computeAuthoredMipLevels(imagePtr, width, height, format, minFilter, maxLOD);
        const int numLevels = computeMipLevelCount(width, height, minFilter, maxLOD);
        void* tex = nullptr;
        int uploadedLevels = 1;
        if (numLevels > 1 && authoredLevels > 1 && callbacks.textureCreateExplicitFmt) {
            using HostByteVec = std::vector<u8, rainfall::HostAllocator<u8> >;
            thread_local std::vector<HostByteVec, rainfall::HostAllocator<HostByteVec> > s_indexMips;
            thread_local std::vector<const u8*, rainfall::HostAllocator<const u8*> > s_indexPtrs;
            s_indexMips.resize(authoredLevels);
            s_indexPtrs.resize(authoredLevels);
            for (int m = 0; m < authoredLevels; m++) {
                const u16 mw = (u16)((width >> m) > 0 ? (width >> m) : 1);
                const u16 mh = (u16)((height >> m) > 0 ? (height >> m) : 1);
                const u32 srcOff = Rainfall::getMipByteOffset(format, width, height, m);
                const u8* src = static_cast<const u8*>(imagePtr) + srcOff;
                s_indexMips[m].resize((size_t)mw * mh);
                if (format == GX_TF_C4)
                    Rainfall::decodeC4ToR8(src, s_indexMips[m].data(), mw, mh);
                else
                    Rainfall::decodeI8ToR8(src, s_indexMips[m].data(), mw, mh);
                s_indexPtrs[m] = s_indexMips[m].data();
            }
            tex = callbacks.textureCreateExplicitFmt(width, height, rainfall::texturecache::kFmtR8,
                                                     authoredLevels, s_indexPtrs.data());
            if (tex)
                uploadedLevels = authoredLevels;
        }
        if (!tex) {
            const u8* src = static_cast<const u8*>(imagePtr);
            thread_local std::vector<u8, rainfall::HostAllocator<u8> > s_indices;
            s_indices.resize((size_t)width * height);
            if (format == GX_TF_C4)
                Rainfall::decodeC4ToR8(src, s_indices.data(), width, height);
            else
                Rainfall::decodeI8ToR8(src, s_indices.data(), width, height);
            tex = callbacks.textureCreateFmt(width, height, rainfall::texturecache::kFmtR8,
                                             s_indices.data(), 1);
            uploadedLevels = 1;
        }
        if (!tex) return result;
        result.gpuTexture = tex;
        result.width = width; result.height = height; result.format = format;
        result.wrapS = wrapS; result.wrapT = wrapT;
        result.minFilter = minFilter; result.magFilter = magFilter;
        result.minLOD = 0.0f;
        result.maxLOD = (f32)(uploadedLevels - 1);
        result.lodBias = 0.0f;
        result.hasMipmaps = (uploadedLevels > 1) ? 1 : 0;
        result.decodedLevels = (u8)((uploadedLevels > 255) ? 255 : uploadedLevels);
        result.isPaletted = 1;
        result.paletteHash = paletteHash;
        result.tlutIdx = tlutIdx;
        result.dataHash = computeDataHash(imagePtr, width, height, format);
        result.sourceBytes = computeSourceBytes(imagePtr, width, height, format, uploadedLevels);
        noteGpuFootprint(result, rainfall::texturecache::kFmtR8, width, height, (u32)uploadedLevels);
        return result;
    }

    if (callbacks.textureOverride) {
        u16 ovW = width, ovH = height;
        u32 ovMipLevels = 1;
        rainfall::texpack::noteTlutIndex(tlutIdx, format);
        rainfall::texpack::notePaletteHash(paletteHash);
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
            result.isPaletted = Rainfall::isTexFormatPaletted(format);
            result.paletteFormat = paletteFormat;
            result.tlutIdx = tlutIdx;
            result.paletteHash = paletteHash;
            result.dataHash = computeDataHash(imagePtr, width, height, format);
            result.sourceBytes = computeSourceBytes(imagePtr, width, height, format,
                                                    computeAuthoredMipLevels(imagePtr, width, height, format, minFilter, maxLOD));
            noteGpuFootprint(result, rainfall::texturecache::kFmtRgba8, ovW, ovH, ovMipLevels);
            return result;
        }
    }

    if (!callbacks.textureCreate) return result;

    u8 palFmt = paletteFormat;
    u16 palEntries = paletteEntries;

    if (rainfall::texpack::isDumpEnabled()) {
        rainfall::texpack::dumpTexture(imagePtr, width, height, format, tlutIdx,
                             (minFilter >= 2 && maxLOD > 0) ? 1 : 0,
                             paletteRGBA, palFmt, palEntries);
    }

    const int numLevels = computeMipLevelCount(width, height, minFilter, maxLOD);
    const int authoredLevels = computeAuthoredMipLevels(imagePtr, width, height, format, minFilter, maxLOD);

    void* gpuTex = nullptr;
    u32 mip0Size = (u32)width * height * 4;
    u8* rgba = rainfall::texturecache::getDecodeBuf(mip0Size);

    const u8 intensityFormat = rainfall::texturecache::intensityFormatFor(format);
    const bool wantIntensity = intensityFormat != rainfall::texturecache::kFmtRgba8 &&
                            callbacks.textureCreateFmt && callbacks.textureCreateExplicitFmt;
    u8 gpuTexFormat = rainfall::texturecache::kFmtRgba8;
    if (wantIntensity) {
        const u32 channels = intensityFormat == rainfall::texturecache::kFmtRg8 ? 2u : 1u;
        using HostByteVec = std::vector<u8, rainfall::HostAllocator<u8> >;
        thread_local std::vector<HostByteVec, rainfall::HostAllocator<HostByteVec> > s_intensityMips;
        thread_local std::vector<const u8*, rainfall::HostAllocator<const u8*> > s_intensityPtrs;
        s_intensityMips.resize(numLevels);
        s_intensityPtrs.resize(numLevels);

        for (int m = 0; m < numLevels; m++) {
            u16 mw = (u16)((width >> m) > 0 ? (width >> m) : 1);
            u16 mh = (u16)((height >> m) > 0 ? (height >> m) : 1);
            s_intensityMips[m].resize((size_t)mw * mh * channels);
            if (m < authoredLevels) {
                u32 srcOff = Rainfall::getMipByteOffset(format, width, height, m);
                const u8* src = static_cast<const u8*>(imagePtr) + srcOff;
                u8* dst = s_intensityMips[m].data();
                switch (format) {
                    case GX_TF_I4:  Rainfall::decodeI4ToR8(src, dst, mw, mh); break;
                    case GX_TF_I8:  Rainfall::decodeI8ToR8(src, dst, mw, mh); break;
                    case GX_TF_IA4: Rainfall::decodeIA4ToRG8(src, dst, mw, mh); break;
                    default:        Rainfall::decodeIA8ToRG8(src, dst, mw, mh); break;
                }
            } else {
                u32 pw = (width >> (m - 1)) > 0 ? (width >> (m - 1)) : 1;
                u32 ph = (height >> (m - 1)) > 0 ? (height >> (m - 1)) : 1;
                rainfall::texturecache::downscaleIntensity(s_intensityMips[m - 1].data(), pw, ph,
                                                        s_intensityMips[m].data(), mw, mh, channels);
            }
            s_intensityPtrs[m] = s_intensityMips[m].data();
        }

        if (numLevels > 1) {
            gpuTex = callbacks.textureCreateExplicitFmt(width, height, intensityFormat,
                                                        numLevels, s_intensityPtrs.data());
        } else {
            gpuTex = callbacks.textureCreateFmt(width, height, intensityFormat,
                                                s_intensityPtrs[0], 1);
        }
        if (gpuTex) gpuTexFormat = intensityFormat;
    }

    if (!gpuTex && numLevels > 1 && callbacks.textureCreateExplicit) {
        using HostByteVec = std::vector<u8, rainfall::HostAllocator<u8> >;
        thread_local std::vector<HostByteVec, rainfall::HostAllocator<HostByteVec> > s_mipBuffers;
        thread_local std::vector<const u8*, rainfall::HostAllocator<const u8*> > s_mipPtrs;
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
                rainfall::texturecache::downscaleRGBA8(s_mipBuffers[m - 1].data(), pw, ph,
                               s_mipBuffers[m].data(), mw, mh);
            }
            s_mipPtrs[m] = s_mipBuffers[m].data();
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
    result.sourceBytes = computeSourceBytes(imagePtr, width, height, format, authoredLevels);
    noteGpuFootprint(result, gpuTexFormat, width, height, numLevels);
    return result;
}

void rainfall::TextureCache::collectStats(rainfall::texturecache::CacheStats* out) const {
    if (!out) return;
    *out = {};
    std::shared_lock<std::shared_mutex> lock(m_mutex);
    for (const auto& kv : m_cache) {
        const rainfall::Texture& t = kv.second;
        if (!t.gpuTexture || t.isEFB) continue;
        out->entries++;
        if (t.isOverride) out->overrideEntries++;
        out->gpuBytes += t.gpuBytes;
        rainfall::texturecache::FormatStat& g = out->byGxFormat[t.format & 15];
        g.count++;
        g.gpuBytes += t.gpuBytes;
        rainfall::texturecache::FormatStat& p = out->byGpuFormat[t.gpuFormat < 3 ? t.gpuFormat : 0];
        p.count++;
        p.gpuBytes += t.gpuBytes;

        rainfall::texturecache::LargeTexture entry = {};
        entry.width = t.width;
        entry.height = t.height;
        entry.gxFormat = t.format;
        entry.gpuFormat = t.gpuFormat;
        entry.levels = t.decodedLevels;
        entry.indexed = t.paletteHash == rainfall::texturecache::kIndexModeHash;
        entry.isOverride = t.isOverride;
        entry.sourceAddr = rainfall::texturecache::entryImageAddr(kv.first, t);
        entry.gpuBytes = t.gpuBytes;
        rainfall::texturecache::LargeTexture* top = out->top;
        u32 n = out->topCount;
        if (n < rainfall::texturecache::kStatsTopTextures) {
            top[n] = entry;
            out->topCount = ++n;
        } else if (entry.gpuBytes > top[n - 1].gpuBytes) {
            top[n - 1] = entry;
        } else {
            continue;
        }
        for (u32 i = n - 1; i > 0 && top[i].gpuBytes > top[i - 1].gpuBytes; i--)
            std::swap(top[i], top[i - 1]);
    }
}

void rainfall::TextureCache::setOverride(
                                         void* (*fn)(const void*, u16, u16, u8, u16*, u16*, u32*)) {
    std::unique_lock<std::shared_mutex> lock(m_mutex);
    markPendingStaleLocked(0, ~static_cast<uintptr_t>(0));
    m_callbacks.textureOverride = fn;
}



namespace rainfall::texturecache {
void noteCpuWrite(const void* addr, u32 size) {
    g_rfTextureCache.noteCpuWrite(addr, size);
}

void invalidate(const void* imagePtr) {
    if (imagePtr) g_rfTextureCache.invalidate(imagePtr);
}

void invalidateRange(uintptr_t start, uintptr_t end) {
    g_rfTextureCache.invalidateRange(start, end);
}

void flushDeferred(bool forceAll) {
#if RAINFALL_DEV_MODE
    if (!forceAll) {
        dev::GXOverrides* ov = rainfall::dev::tweakerGetOverrides();
        if (ov && ov->freezeFrame) return;
    }
#endif
    g_rfTextureCache.flushDeferred(forceAll);
}

void trackValid(void* tex) {
    g_rfTextureCache.trackValid(tex);
}

void untrackValid(void* tex) {
    g_rfTextureCache.untrackValid(tex);
}

void collectStats(CacheStats* out) {
    g_rfTextureCache.collectStats(out);
}

u32 getSize() {
    return (u32)g_rfTextureCache.size();
}

size_t size() {
    return g_rfTextureCache.size();
}
} // namespace rainfall::texturecache



