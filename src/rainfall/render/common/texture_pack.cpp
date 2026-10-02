#include "rainfall/log.h"
#include <rainfall/render/texture/texture_pack.h>
#include <rainfall/render/texture/texture_cache.h>
#include <rainfall/render/gx_internal/texture.h>
#include <dolphin/gx/GXEnum.h>

#define XXH_INLINE_ALL
#define XXH_STATIC_LINKING_ONLY
#include "xxhash.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>

extern "C" {
uint32_t pcEmbeddedBlobByteSize(const void* ptr);
}

extern "C" u64 rfTexPackHashImage(const void* imagePtr, u16 width, u16 height, u8 format)
{
    if (!imagePtr || width == 0 || height == 0) {
        return 0;
    }
    u32 dataSize = Rainfall::getMipByteSize(format, width, height);
    if (dataSize == 0) {
        return 0;
    }
    const u32 blobCap = pcEmbeddedBlobByteSize(imagePtr);
    if (blobCap > 0 && blobCap < dataSize) {
        dataSize = blobCap;
    }
    return (u64)XXH64(imagePtr, (size_t)dataSize, 0);
}

#if HAS_SDL3_GPU

#include <rainfall/render/gpu/gpu_pipeline.h>
#include <rainfall/render/rf_host_alloc.h>

#include <SDL3/SDL.h>

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include <algorithm>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fs = std::filesystem;

typedef std::basic_string<char, std::char_traits<char>, RFHostAllocator<char> > RFPackString;

namespace {

struct PackKey {
    u64 texHash;
    u64 tlutHash;
    bool operator==(const PackKey& o) const
    {
        return texHash == o.texHash && tlutHash == o.tlutHash;
    }
};

struct PackKeyHash {
    size_t operator()(const PackKey& k) const
    {
        return (size_t)(k.texHash ^ (k.tlutHash * 0x9e3779b97f4a7c15ULL));
    }
};

struct PackEntry {
    RFPackString filePath;
    std::map<u32, RFPackString, std::less<u32>,
             RFHostAllocator<std::pair<const u32, RFPackString> > > mipPaths;
};

typedef std::unordered_map<PackKey, PackEntry, PackKeyHash, std::equal_to<PackKey>,
                           RFHostAllocator<std::pair<const PackKey, PackEntry> > >
    PackIndex;

struct TexturePack {
    RFPackString name;
    RFPackString rootPath;
    int priority;
    PackIndex index;
};

struct GPUEntry {
    SDL_GPUTexture* texture;
    u32 mipLevels;
};

struct ImageHashEntry {
    u64 hash;
    u16 width;
    u16 height;
    u8 format;
};

struct DDSImage {
    const u8* levelData[16];
    u32 levelSize[16];
    u16 levelWidth[16];
    u16 levelHeight[16];
    u32 levelCount;
    SDL_GPUTextureFormat gpuFormat;
    bool valid;
};

std::recursive_mutex s_mutex;

std::vector<TexturePack, RFHostAllocator<TexturePack> > s_packs;
std::unordered_map<PackKey, GPUEntry, PackKeyHash, std::equal_to<PackKey>,
                   RFHostAllocator<std::pair<const PackKey, GPUEntry> > >
    s_gpuCache;
std::unordered_map<uintptr_t, ImageHashEntry, std::hash<uintptr_t>, std::equal_to<uintptr_t>,
                   RFHostAllocator<std::pair<const uintptr_t, ImageHashEntry> > >
    s_imageHashes;
std::unordered_set<u64, std::hash<u64>, std::equal_to<u64>, RFHostAllocator<u64> > s_dumped;

RFPackString s_rootDir;
RFPackString s_dumpDir;

bool s_initialized  = false;
bool s_enabled      = true;
bool s_dumpEnabled  = false;
volatile bool s_hasPacks = false;
u32  s_overrideHits = 0;
u32  s_unsupportedWarned = 0;

u64 s_tlutRawHash[RF_MAX_PALETTES] = { 0 };

thread_local u32 t_currentTlutIdx = 0;
thread_local u8  t_currentFormat  = 0xFF;

u32 blockBytesFor(SDL_GPUTextureFormat fmt)
{
    switch (fmt) {
    case SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM:
    case SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM_SRGB:
    case SDL_GPU_TEXTUREFORMAT_BC4_R_UNORM:
        return 8;
    case SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM:
        return 0;
    default:
        return 16;
    }
}

u32 levelByteSize(SDL_GPUTextureFormat fmt, u32 w, u32 h)
{
    const u32 bb = blockBytesFor(fmt);
    if (bb == 0) {
        return w * h * 4u;
    }
    u32 bw = (w + 3u) / 4u;
    u32 bh = (h + 3u) / 4u;
    if (bw == 0) bw = 1;
    if (bh == 0) bh = 1;
    return bw * bh * bb;
}

u32 readLE32(const u8* p)
{
    return (u32)p[0] | ((u32)p[1] << 8) | ((u32)p[2] << 16) | ((u32)p[3] << 24);
}

DDSImage parseDDS(u8* fileData, u32 fileSize)
{
    DDSImage r = {};

    if (fileSize < 128 || readLE32(fileData) != 0x20534444u) {
        return r;
    }

    const u8* hdr = fileData + 4;
    if (readLE32(hdr + 0) != 124u) {
        return r;
    }

    const u32 height   = readLE32(hdr + 8);
    const u32 width    = readLE32(hdr + 12);
    u32       mipCount = readLE32(hdr + 24);
    if (mipCount == 0) mipCount = 1;
    if (mipCount > 16) mipCount = 16;
    if (width == 0 || height == 0 || width > 16384 || height > 16384) {
        return r;
    }

    const u32 pfFlags = readLE32(hdr + 76);
    const u32 fourCC  = readLE32(hdr + 80);

    u32 dataOffset = 128;

    if (!(pfFlags & 0x4u)) {
        if (!(pfFlags & 0x40u)) {
            return r;
        }
        const u32 bitCount = readLE32(hdr + 84);
        const u32 rMask    = readLE32(hdr + 88);
        const u32 gMask    = readLE32(hdr + 92);
        const u32 bMask    = readLE32(hdr + 96);
        if (bitCount != 32) {
            return r;
        }
        bool bgra = (rMask == 0x00ff0000u && gMask == 0x0000ff00u && bMask == 0x000000ffu);
        bool rgba = (rMask == 0x000000ffu && gMask == 0x0000ff00u && bMask == 0x00ff0000u);
        if (!bgra && !rgba) {
            return r;
        }
        r.gpuFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

        u32 total = 0;
        u32 mw = width, mh = height;
        for (u32 i = 0; i < mipCount; i++) {
            total += mw * mh * 4u;
            if (mw > 1) mw >>= 1;
            if (mh > 1) mh >>= 1;
        }
        if (dataOffset + total > fileSize) {
            return r;
        }
        if (bgra) {
            u8* px = fileData + dataOffset;
            for (u32 i = 0; i < total; i += 4) {
                const u8 b = px[i + 0];
                px[i + 0]  = px[i + 2];
                px[i + 2]  = b;
            }
        }
    } else if (fourCC == 0x31545844u) {
        r.gpuFormat = SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM;
    } else if (fourCC == 0x33545844u) {
        r.gpuFormat = SDL_GPU_TEXTUREFORMAT_BC2_RGBA_UNORM;
    } else if (fourCC == 0x35545844u) {
        r.gpuFormat = SDL_GPU_TEXTUREFORMAT_BC3_RGBA_UNORM;
    } else if (fourCC == 0x30315844u) {
        if (fileSize < 148) {
            return r;
        }
        dataOffset = 148;
        switch (readLE32(fileData + 128)) {
        case 71: r.gpuFormat = SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM; break;
        case 72: r.gpuFormat = SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM_SRGB; break;
        case 74: r.gpuFormat = SDL_GPU_TEXTUREFORMAT_BC2_RGBA_UNORM; break;
        case 75: r.gpuFormat = SDL_GPU_TEXTUREFORMAT_BC2_RGBA_UNORM_SRGB; break;
        case 77: r.gpuFormat = SDL_GPU_TEXTUREFORMAT_BC3_RGBA_UNORM; break;
        case 78: r.gpuFormat = SDL_GPU_TEXTUREFORMAT_BC3_RGBA_UNORM_SRGB; break;
        case 98: r.gpuFormat = SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM; break;
        case 99: r.gpuFormat = SDL_GPU_TEXTUREFORMAT_BC7_RGBA_UNORM_SRGB; break;
        case 87: r.gpuFormat = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM; break;
        default: return r;
        }
    } else {
        return r;
    }

    u32 offset = dataOffset;
    u32 mw = width, mh = height;
    for (u32 i = 0; i < mipCount; i++) {
        const u32 sz = levelByteSize(r.gpuFormat, mw, mh);
        if (offset + sz > fileSize) {
            mipCount = i;
            break;
        }
        r.levelData[i]   = fileData + offset;
        r.levelSize[i]   = sz;
        r.levelWidth[i]  = (u16)mw;
        r.levelHeight[i] = (u16)mh;
        offset += sz;
        if (mw > 1) mw >>= 1;
        if (mh > 1) mh >>= 1;
    }

    if (mipCount == 0) {
        return r;
    }
    r.levelCount = mipCount;
    r.valid      = true;
    return r;
}

void releaseTextureCallback(void* userdata)
{
    SDL_GPUDevice* dev = rfGPUGetDevice();
    if (dev && userdata) {
        SDL_ReleaseGPUTexture(dev, (SDL_GPUTexture*)userdata);
    }
}

void releaseTransferCallback(void* userdata)
{
    SDL_GPUDevice* dev = rfGPUGetDevice();
    if (dev && userdata) {
        SDL_ReleaseGPUTransferBuffer(dev, (SDL_GPUTransferBuffer*)userdata);
    }
}

SDL_GPUTexture* uploadLevels(SDL_GPUTextureFormat fmt, u32 levelCount,
                             const u8* const* data, const u32* sizes,
                             const u16* widths, const u16* heights,
                             bool wantGeneratedMips, u32* outMipLevels)
{
    RFGPUDeviceScopeLock lock;
    SDL_GPUDevice* dev = rfGPUGetDevice();
    if (!dev || levelCount == 0 || widths[0] == 0 || heights[0] == 0) {
        return nullptr;
    }
    if (widths[0] > 16384 || heights[0] > 16384) {
        return nullptr;
    }

    if (!SDL_GPUTextureSupportsFormat(dev, fmt, SDL_GPU_TEXTURETYPE_2D,
                                      SDL_GPU_TEXTUREUSAGE_SAMPLER)) {
        if (s_unsupportedWarned < 4) {
            s_unsupportedWarned++;
            RF_WARN("texpack", "GPU does not support texture format %d, skipping override",
                    (int)fmt);
        }
        return nullptr;
    }

    u32 maxLevelsForDims = 1;
    {
        u32 w = widths[0], h = heights[0];
        while (w > 1 || h > 1) {
            w = (w > 1) ? (w >> 1) : 1;
            h = (h > 1) ? (h >> 1) : 1;
            maxLevelsForDims++;
        }
    }

    if (sizes[0] < levelByteSize(fmt, widths[0], heights[0])) {
        return nullptr;
    }

    u32 usableLevels = 1;
    {
        u32 expW = widths[0], expH = heights[0];
        while (usableLevels < levelCount && usableLevels < maxLevelsForDims) {
            expW = (expW > 1) ? (expW >> 1) : 1;
            expH = (expH > 1) ? (expH >> 1) : 1;
            if (widths[usableLevels] != expW || heights[usableLevels] != expH ||
                sizes[usableLevels] < levelByteSize(fmt, expW, expH)) {
                break;
            }
            usableLevels++;
        }
    }
    if (usableLevels < levelCount) {
        if (s_unsupportedWarned < 8) {
            s_unsupportedWarned++;
            RF_WARN("texpack", "mip chain for %ux%u breaks at level %u "
                    "(got %ux%u); using %u level(s)",
                    (unsigned)widths[0], (unsigned)heights[0], (unsigned)usableLevels,
                    (unsigned)widths[usableLevels], (unsigned)heights[usableLevels],
                    (unsigned)usableLevels);
        }
    }
    levelCount = usableLevels;

    u32 genLevels = 1;
    if (wantGeneratedMips && levelCount == 1) {
        u32 w = widths[0], h = heights[0];
        while (w > 1 || h > 1) {
            w = (w > 1) ? (w >> 1) : 1;
            h = (h > 1) ? (h >> 1) : 1;
            genLevels++;
        }
    }

    const bool canGenerate =
        wantGeneratedMips && levelCount == 1 && genLevels > 1 &&
        SDL_GPUTextureSupportsFormat(dev, fmt, SDL_GPU_TEXTURETYPE_2D,
                                     SDL_GPU_TEXTUREUSAGE_SAMPLER |
                                         SDL_GPU_TEXTUREUSAGE_COLOR_TARGET);

    SDL_GPUTextureCreateInfo tci = {};
    tci.type                  = SDL_GPU_TEXTURETYPE_2D;
    tci.format                = fmt;
    tci.width                 = widths[0];
    tci.height                = heights[0];
    tci.layer_count_or_depth  = 1;
    tci.num_levels            = canGenerate ? genLevels : levelCount;
    tci.usage                 = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    if (canGenerate) {
        tci.usage |= SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    }

    SDL_GPUTexture* tex = SDL_CreateGPUTexture(dev, &tci);
    if (!tex) {
        return nullptr;
    }

    SDL_GPUCommandBuffer* cmd = SDL_AcquireGPUCommandBuffer(dev);
    if (!cmd) {
        rfDeferRelease(releaseTextureCallback, tex);
        return nullptr;
    }

    std::vector<SDL_GPUTransferBuffer*, RFHostAllocator<SDL_GPUTransferBuffer*> > xfers;
    SDL_GPUCopyPass* cp = SDL_BeginGPUCopyPass(cmd);
    for (u32 i = 0; i < levelCount; i++) {
        SDL_GPUTransferBufferCreateInfo tbci = {};
        tbci.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        tbci.size  = sizes[i];
        SDL_GPUTransferBuffer* xfer = SDL_CreateGPUTransferBuffer(dev, &tbci);
        if (!xfer) {
            continue;
        }
        void* mapped = SDL_MapGPUTransferBuffer(dev, xfer, false);
        if (!mapped) {
            SDL_ReleaseGPUTransferBuffer(dev, xfer);
            continue;
        }
        memcpy(mapped, data[i], sizes[i]);
        SDL_UnmapGPUTransferBuffer(dev, xfer);

        SDL_GPUTextureTransferInfo src = {};
        src.transfer_buffer            = xfer;
        SDL_GPUTextureRegion dst       = {};
        dst.texture                    = tex;
        dst.mip_level                  = i;
        dst.w                          = widths[i] > 0 ? widths[i] : 1;
        dst.h                          = heights[i] > 0 ? heights[i] : 1;
        dst.d                          = 1;
        SDL_UploadToGPUTexture(cp, &src, &dst, false);
        xfers.push_back(xfer);
    }
    SDL_EndGPUCopyPass(cp);

    if (canGenerate) {
        SDL_GenerateMipmapsForGPUTexture(cmd, tex);
    }

    SDL_SubmitGPUCommandBuffer(cmd);
    for (SDL_GPUTransferBuffer* xfer : xfers) {
        rfDeferRelease(releaseTransferCallback, xfer);
    }

    if (outMipLevels) {
        *outMipLevels = tci.num_levels;
    }
    return tex;
}

bool isHexToken(const char* s, size_t len)
{
    if (len != 16) {
        return false;
    }
    for (size_t i = 0; i < len; i++) {
        const char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F'))) {
            return false;
        }
    }
    return true;
}

bool parseTexFilename(const std::string& stem, u64* outHash, u64* outTlutHash, u32* outMipIdx)
{
    *outHash     = 0;
    *outTlutHash = 0;
    *outMipIdx   = 0;

    if (stem.size() < 6 || stem.compare(0, 5, "tex1_") != 0) {
        return false;
    }

    int hashesFound = 0;
    size_t start    = 5;
    while (start <= stem.size()) {
        size_t end = stem.find('_', start);
        if (end == std::string::npos) {
            end = stem.size();
        }
        const size_t len = end - start;
        const char*  tok = stem.c_str() + start;

        if (len >= 4 && strncmp(tok, "mip", 3) == 0) {
            char* endPtr = nullptr;
            const long idx = strtol(tok + 3, &endPtr, 10);
            if (endPtr == tok + len && idx > 0 && idx < 16) {
                *outMipIdx = (u32)idx;
            }
        } else if (isHexToken(tok, len)) {
            char buf[17];
            memcpy(buf, tok, 16);
            buf[16] = '\0';
            if (hashesFound == 0) {
                *outHash = strtoull(buf, nullptr, 16);
                hashesFound++;
            } else if (hashesFound == 1) {
                *outTlutHash = strtoull(buf, nullptr, 16);
                hashesFound++;
            }
        }

        start = end + 1;
    }

    return hashesFound > 0;
}

bool loadPackFromDir(TexturePack& pack, const fs::path& dirPath)
{
    pack.index.clear();
    pack.rootPath = dirPath.string().c_str();
    pack.name     = dirPath.filename().string().c_str();

    struct PendingMip {
        u64 hash;
        u64 tlutHash;
        u32 mipIdx;
        RFPackString path;
    };
    std::vector<PendingMip, RFHostAllocator<PendingMip> > pendingMips;

    std::error_code ec;
    for (const auto& fileEntry : fs::recursive_directory_iterator(dirPath, ec)) {
        if (ec) {
            break;
        }
        if (!fileEntry.is_regular_file(ec)) {
            continue;
        }

        const std::string fname = fileEntry.path().filename().string();
        if (fname.find(".mat.") != std::string::npos) {
            continue;
        }

        std::string ext = fileEntry.path().extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return (char)tolower(c); });
        if (ext != ".dds" && ext != ".png" && ext != ".tga" && ext != ".bmp" &&
            ext != ".jpg" && ext != ".jpeg") {
            continue;
        }

        const std::string stem = fileEntry.path().stem().string();
        u64 hash, tlutHash;
        u32 mipIdx;
        if (!parseTexFilename(stem, &hash, &tlutHash, &mipIdx)) {
            continue;
        }

        if (mipIdx > 0) {
            PendingMip pm;
            pm.hash     = hash;
            pm.tlutHash = tlutHash;
            pm.mipIdx   = mipIdx;
            pm.path     = fileEntry.path().string().c_str();
            pendingMips.push_back(pm);
            continue;
        }

        PackEntry entry;
        entry.filePath = fileEntry.path().string().c_str();
        pack.index[PackKey{ hash, tlutHash }] = entry;
    }

    u32 mipsLinked = 0;
    for (const PendingMip& pm : pendingMips) {
        auto it = pack.index.find(PackKey{ pm.hash, pm.tlutHash });
        if (it != pack.index.end()) {
            it->second.mipPaths[pm.mipIdx] = pm.path;
            mipsLinked++;
        }
    }

    if (!pack.index.empty()) {
        RF_INFO("texpack", "loaded '%s': %u textures (%u mip files linked)",
                pack.name.c_str(), (unsigned)pack.index.size(), (unsigned)mipsLinked);
    }
    return !pack.index.empty();
}

void releaseGpuCacheLocked(void)
{
    for (auto& kv : s_gpuCache) {
        if (kv.second.texture) {
            rfDeferRelease(releaseTextureCallback, kv.second.texture);
        }
    }
    s_gpuCache.clear();
}

SDL_GPUTexture* loadImageFile(const char* path, u32* outMipLevels, u16* outW, u16* outH)
{
    size_t fileSize = 0;
    void*  fileData = SDL_LoadFile(path, &fileSize);
    if (!fileData) {
        return nullptr;
    }

    const size_t len = strlen(path);
    bool isDDS       = false;
    if (len > 4) {
        isDDS = (SDL_strncasecmp(path + len - 4, ".dds", 4) == 0);
    }

    SDL_GPUTexture* tex = nullptr;

    if (isDDS) {
        DDSImage dds = parseDDS((u8*)fileData, (u32)fileSize);
        if (dds.valid) {
            tex = uploadLevels(dds.gpuFormat, dds.levelCount, dds.levelData, dds.levelSize,
                               dds.levelWidth, dds.levelHeight, dds.levelCount == 1,
                               outMipLevels);
            if (tex) {
                if (outW) *outW = dds.levelWidth[0];
                if (outH) *outH = dds.levelHeight[0];
            }
        }
    } else {
        int w = 0, h = 0, ch = 0;
        stbi_uc* pixels =
            stbi_load_from_memory((const stbi_uc*)fileData, (int)fileSize, &w, &h, &ch, 4);
        if (pixels && w > 0 && h > 0) {
            const u8* data   = pixels;
            const u32 size   = (u32)w * (u32)h * 4u;
            const u16 width  = (u16)w;
            const u16 height = (u16)h;
            tex = uploadLevels(SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, 1, &data, &size, &width,
                               &height, true, outMipLevels);
            if (tex) {
                if (outW) *outW = width;
                if (outH) *outH = height;
            }
        }
        if (pixels) {
            stbi_image_free(pixels);
        }
    }

    SDL_free(fileData);
    return tex;
}

SDL_GPUTexture* buildOverrideTexture(const PackEntry& entry, u32* outMipLevels, u16* outW,
                                     u16* outH)
{
    if (entry.filePath.empty()) {
        return nullptr;
    }
    if (entry.mipPaths.empty()) {
        return loadImageFile(entry.filePath.c_str(), outMipLevels, outW, outH);
    }

    std::vector<void*, RFHostAllocator<void*> > blobs;
    std::vector<const u8*, RFHostAllocator<const u8*> > data;
    std::vector<u32, RFHostAllocator<u32> > sizes;
    std::vector<u16, RFHostAllocator<u16> > widths;
    std::vector<u16, RFHostAllocator<u16> > heights;

    SDL_GPUTextureFormat fmt = SDL_GPU_TEXTUREFORMAT_INVALID;
    bool ok                  = true;

    auto appendFile = [&](const char* path) -> bool {
        size_t fileSize = 0;
        void*  fileData = SDL_LoadFile(path, &fileSize);
        if (!fileData) {
            return false;
        }
        blobs.push_back(fileData);
        DDSImage dds = parseDDS((u8*)fileData, (u32)fileSize);
        if (!dds.valid) {
            return false;
        }
        if (fmt == SDL_GPU_TEXTUREFORMAT_INVALID) {
            fmt = dds.gpuFormat;
        } else if (fmt != dds.gpuFormat) {
            return false;
        }
        for (u32 i = 0; i < dds.levelCount; i++) {
            data.push_back(dds.levelData[i]);
            sizes.push_back(dds.levelSize[i]);
            widths.push_back(dds.levelWidth[i]);
            heights.push_back(dds.levelHeight[i]);
        }
        return true;
    };

    ok = appendFile(entry.filePath.c_str());
    if (ok) {
        for (const auto& kv : entry.mipPaths) {
            if (!appendFile(kv.second.c_str())) {
                ok = false;
                break;
            }
        }
    }

    SDL_GPUTexture* tex = nullptr;
    if (ok && !data.empty()) {
        tex = uploadLevels(fmt, (u32)data.size(), data.data(), sizes.data(), widths.data(),
                           heights.data(), false, outMipLevels);
        if (tex) {
            if (outW) *outW = widths[0];
            if (outH) *outH = heights[0];
        }
    }

    for (void* blob : blobs) {
        SDL_free(blob);
    }

    if (!tex) {
        return loadImageFile(entry.filePath.c_str(), outMipLevels, outW, outH);
    }
    return tex;
}

SDL_GPUTexture* overrideCallback(const void* imagePtr, u16 width, u16 height, u8 format,
                                 u16* outWidth, u16* outHeight, u32* outMipLevels)
{
    if (!s_hasPacks) {
        return nullptr;
    }

    std::lock_guard<std::recursive_mutex> lock(s_mutex);

    if (!s_initialized || !s_enabled || !imagePtr || s_packs.empty()) {
        return nullptr;
    }

    u64 texHash = 0;
    {
        const uintptr_t key = (uintptr_t)imagePtr;
        auto it = s_imageHashes.find(key);
        if (it != s_imageHashes.end() && it->second.width == width &&
            it->second.height == height && it->second.format == format) {
            texHash = it->second.hash;
        } else {
            texHash = rfTexPackHashImage(imagePtr, width, height, format);
            if (texHash == 0) {
                return nullptr;
            }
            ImageHashEntry e;
            e.hash            = texHash;
            e.width           = width;
            e.height          = height;
            e.format          = format;
            s_imageHashes[key] = e;
        }
    }

    u64 tlutHash = 0;
    if (Rainfall::isTexFormatPaletted(format) && t_currentFormat == format &&
        t_currentTlutIdx < RF_MAX_PALETTES) {
        tlutHash = s_tlutRawHash[t_currentTlutIdx];
    }

    const PackKey key{ texHash, tlutHash };
    const PackKey fallbackKey{ texHash, 0 };

    auto cached = s_gpuCache.find(key);
    if (cached != s_gpuCache.end()) {
        if (outMipLevels) *outMipLevels = cached->second.mipLevels;
        return cached->second.texture;
    }

    for (TexturePack& pack : s_packs) {
        auto entryIt = pack.index.find(key);
        if (entryIt == pack.index.end() && tlutHash != 0) {
            entryIt = pack.index.find(fallbackKey);
        }
        if (entryIt == pack.index.end()) {
            continue;
        }

        u32 mipLevels = 1;
        u16 newW = width, newH = height;
        SDL_GPUTexture* tex = buildOverrideTexture(entryIt->second, &mipLevels, &newW, &newH);
        if (!tex) {
            continue;
        }

        GPUEntry ge;
        ge.texture      = tex;
        ge.mipLevels    = mipLevels;
        s_gpuCache[key] = ge;

        if (outMipLevels) *outMipLevels = mipLevels;
        if (outWidth) *outWidth = newW;
        if (outHeight) *outHeight = newH;

        s_overrideHits++;
        if (s_overrideHits <= 20) {
            RF_INFO("texpack", "override #%u: %016llx/%016llx %ux%u fmt=%u -> %ux%u mips=%u",
                    (unsigned)s_overrideHits, (unsigned long long)texHash,
                    (unsigned long long)tlutHash, (unsigned)width, (unsigned)height,
                    (unsigned)format, (unsigned)newW, (unsigned)newH, (unsigned)mipLevels);
        } else if (s_overrideHits == 21) {
            RF_WARN("texpack", "(suppressing further override logs)");
        }
        return tex;
    }

    return nullptr;
}

}

extern "C" void rfTexPackNoteTlutData(u32 tlutIdx, const void* data, u32 byteSize)
{
    if (!s_hasPacks && !s_dumpEnabled) {
        return;
    }
    if (tlutIdx >= RF_MAX_PALETTES || !data || byteSize == 0) {
        return;
    }
    s_tlutRawHash[tlutIdx] = (u64)XXH64(data, (size_t)byteSize, 0);
}

extern "C" void rfTexPackNoteTlutIndex(u32 tlutIdx, u8 format)
{
    t_currentTlutIdx = tlutIdx;
    t_currentFormat  = format;
}

extern "C" void rfTexPackRescan(void)
{
    std::lock_guard<std::recursive_mutex> lock(s_mutex);
    if (!s_initialized) {
        return;
    }

    g_rfTextureCache.invalidateRange(0, UINTPTR_MAX);
    releaseGpuCacheLocked();
    s_packs.clear();
    s_hasPacks = false;
    s_imageHashes.clear();

    std::error_code ec;
    const fs::path root(s_rootDir.c_str());
    if (!fs::exists(root, ec) || !fs::is_directory(root, ec)) {
        RF_WARN("texpack", "no texture pack directory at %s", s_rootDir.c_str());
        return;
    }

    std::vector<TexturePack, RFHostAllocator<TexturePack> > found;
    for (const auto& entry : fs::directory_iterator(root, ec)) {
        if (ec) {
            break;
        }
        if (!entry.is_directory(ec)) {
            continue;
        }
        TexturePack pack;
        pack.priority = 0;
        if (loadPackFromDir(pack, entry.path())) {
            found.push_back(std::move(pack));
        }
    }

    std::sort(found.begin(), found.end(), [](const TexturePack& a, const TexturePack& b) {
        if (a.priority != b.priority) {
            return a.priority > b.priority;
        }
        return a.name < b.name;
    });

    s_packs = std::move(found);

    u32 total = 0;
    for (const TexturePack& p : s_packs) {
        total += (u32)p.index.size();
    }
    s_hasPacks = !s_packs.empty();
    RF_INFO("texpack", "%u pack(s), %u texture(s) indexed from %s%s", (unsigned)s_packs.size(),
            (unsigned)total, s_rootDir.c_str(),
            s_hasPacks ? "" : " (override path disabled, no hashing performed)");
}

extern "C" void rfTexPackInit(const char* baseDir)
{
    std::lock_guard<std::recursive_mutex> lock(s_mutex);

    RFPackString base;
    if (baseDir && baseDir[0]) {
        base = baseDir;
    } else if (const char* sdlBase = SDL_GetBasePath()) {
        base = sdlBase;
    } else {
        base = ".";
    }
    if (!base.empty() && base[base.size() - 1] != '/' && base[base.size() - 1] != '\\') {
        base += "/";
    }

    s_rootDir = base;
    s_rootDir += RF_TEXPACK_DIR_NAME;
    s_rootDir += "/";
    s_rootDir += RF_TEXPACK_SUBDIR;

    s_dumpDir = base;
    s_dumpDir += RF_TEXPACK_DUMP_DIR;

    std::error_code ec;
    fs::create_directories(fs::path(s_rootDir.c_str()), ec);

    s_dumpEnabled = fs::exists(fs::path(s_dumpDir.c_str()), ec) &&
                    fs::is_directory(fs::path(s_dumpDir.c_str()), ec);
    if (s_dumpEnabled) {
        RFPackString texDir = s_dumpDir;
        texDir += "/textures";
        fs::create_directories(fs::path(texDir.c_str()), ec);
        s_dumpDir = texDir;
        RF_INFO("texpack", "texture dumping ENABLED, writing to %s", s_dumpDir.c_str());
    }

    s_initialized = true;
    s_enabled     = true;

    rfTexPackRescan();
    g_rfTextureCache.setOverride(overrideCallback);
}

extern "C" void rfTexPackInitCustom(const char* packDir, const char* dumpDir)
{
    std::lock_guard<std::recursive_mutex> lock(s_mutex);
    if (s_initialized) {
        RF_WARN("texpack", "already initialized");
        return;
    }

    s_rootDir = packDir ? packDir : "";
    s_dumpDir = dumpDir ? dumpDir : "";

    std::error_code ec;
    if (!s_rootDir.empty()) {
        fs::create_directories(fs::path(s_rootDir.c_str()), ec);
    }

    s_dumpEnabled = !s_dumpDir.empty() &&
                    fs::exists(fs::path(s_dumpDir.c_str()), ec) &&
                    fs::is_directory(fs::path(s_dumpDir.c_str()), ec);
    if (s_dumpEnabled) {
        RFPackString texDir = s_dumpDir;
        texDir += "/textures";
        fs::create_directories(fs::path(texDir.c_str()), ec);
        s_dumpDir = texDir;
        RF_INFO("texpack", "texture dumping ENABLED, writing to %s", s_dumpDir.c_str());
    }

    s_initialized = true;
    s_enabled     = true;

    rfTexPackRescan();
    g_rfTextureCache.setOverride(overrideCallback);
}

extern "C" void rfTexPackShutdown(void)
{
    std::lock_guard<std::recursive_mutex> lock(s_mutex);
    g_rfTextureCache.setOverride(nullptr);
    g_rfTextureCache.invalidateRange(0, UINTPTR_MAX);
    releaseGpuCacheLocked();
    s_packs.clear();
    s_hasPacks = false;
    s_imageHashes.clear();
    s_dumped.clear();
    s_initialized = false;
}

extern "C" u32 rfTexPackGetPackCount(void)
{
    std::lock_guard<std::recursive_mutex> lock(s_mutex);
    return (u32)s_packs.size();
}

extern "C" u32 rfTexPackGetTextureCount(void)
{
    std::lock_guard<std::recursive_mutex> lock(s_mutex);
    u32 total = 0;
    for (const TexturePack& p : s_packs) {
        total += (u32)p.index.size();
    }
    return total;
}

extern "C" const char* rfTexPackGetPackName(u32 index)
{
    std::lock_guard<std::recursive_mutex> lock(s_mutex);
    if (index >= s_packs.size()) {
        return nullptr;
    }
    return s_packs[index].name.c_str();
}

extern "C" const char* rfTexPackGetRootDir(void)
{
    return s_rootDir.c_str();
}

extern "C" void rfTexPackSetEnabled(int enabled)
{
    std::lock_guard<std::recursive_mutex> lock(s_mutex);
    if (s_enabled == (enabled != 0)) {
        return;
    }
    s_enabled = (enabled != 0);
    g_rfTextureCache.invalidateRange(0, UINTPTR_MAX);
}

extern "C" int rfTexPackIsEnabled(void)
{
    return s_enabled ? 1 : 0;
}

extern "C" void rfTexPackSetDumpEnabled(int enabled)
{
    std::lock_guard<std::recursive_mutex> lock(s_mutex);
    s_dumpEnabled = (enabled != 0);
}

extern "C" int rfTexPackIsDumpEnabled(void)
{
    return s_dumpEnabled ? 1 : 0;
}

extern "C" const char* rfTexPackGetDumpDir(void)
{
    return s_dumpDir.c_str();
}

extern "C" void rfTexPackInvalidateRange(uintptr_t start, uintptr_t end)
{
    if (!s_initialized || end <= start || (!s_hasPacks && !s_dumpEnabled)) {
        return;
    }
    std::lock_guard<std::recursive_mutex> lock(s_mutex);
    if (s_imageHashes.empty()) {
        return;
    }
    if (end - start == 1) {
        s_imageHashes.erase(start);
        return;
    }
    for (auto it = s_imageHashes.begin(); it != s_imageHashes.end();) {
        if (it->first >= start && it->first < end) {
            it = s_imageHashes.erase(it);
        } else {
            ++it;
        }
    }
}

extern "C" void rfTexPackDumpTexture(const void* imagePtr, u16 width, u16 height, u8 format,
                                     u32 tlutIdx, int hasMips, const u8* paletteRGBA,
                                     u8 paletteFormat, u16 paletteEntries)
{
    if (!s_dumpEnabled || !imagePtr || width == 0 || height == 0) {
        return;
    }

    const u64 texHash = rfTexPackHashImage(imagePtr, width, height, format);
    if (texHash == 0) {
        return;
    }

    u64 tlutHash = 0;
    if (Rainfall::isTexFormatPaletted(format) && tlutIdx < RF_MAX_PALETTES) {
        tlutHash = s_tlutRawHash[tlutIdx];
    }

    {
        std::lock_guard<std::recursive_mutex> lock(s_mutex);
        const u64 dumpKey = texHash ^ (tlutHash * 0x9e3779b97f4a7c15ULL);
        if (s_dumped.find(dumpKey) != s_dumped.end()) {
            return;
        }
        s_dumped.insert(dumpKey);
    }

    const u32 rgbaSize = (u32)width * (u32)height * 4u;
    u8* rgba           = (u8*)malloc(rgbaSize);
    if (!rgba) {
        return;
    }

    if (!Rainfall::decodeTexture((const u8*)imagePtr, rgba, width, height, format, paletteRGBA,
                                 paletteFormat, paletteEntries)) {
        free(rgba);
        return;
    }

    char path[1024];
    if (tlutHash != 0) {
        snprintf(path, sizeof(path), "%s/tex1_%ux%u%s_%016llx_%016llx_%u.png",
                 s_dumpDir.c_str(), (unsigned)width, (unsigned)height, hasMips ? "_m" : "",
                 (unsigned long long)texHash, (unsigned long long)tlutHash, (unsigned)format);
    } else {
        snprintf(path, sizeof(path), "%s/tex1_%ux%u%s_%016llx_%u.png", s_dumpDir.c_str(),
                 (unsigned)width, (unsigned)height, hasMips ? "_m" : "",
                 (unsigned long long)texHash, (unsigned)format);
    }

    stbi_write_png(path, (int)width, (int)height, 4, rgba, (int)width * 4);
    free(rgba);
}

#else

extern "C" void rfTexPackInit(const char* baseDir) { (void)baseDir; }
extern "C" void rfTexPackInitCustom(const char* packDir, const char* dumpDir) { (void)packDir; (void)dumpDir; }
extern "C" void rfTexPackShutdown(void) { }
extern "C" void rfTexPackRescan(void) { }
extern "C" u32 rfTexPackGetPackCount(void) { return 0; }
extern "C" u32 rfTexPackGetTextureCount(void) { return 0; }
extern "C" const char* rfTexPackGetPackName(u32 index) { (void)index; return nullptr; }
extern "C" const char* rfTexPackGetRootDir(void) { return ""; }
extern "C" void rfTexPackSetEnabled(int enabled) { (void)enabled; }
extern "C" int rfTexPackIsEnabled(void) { return 0; }
extern "C" void rfTexPackSetDumpEnabled(int enabled) { (void)enabled; }
extern "C" int rfTexPackIsDumpEnabled(void) { return 0; }
extern "C" const char* rfTexPackGetDumpDir(void) { return ""; }
extern "C" void rfTexPackNoteTlutData(u32 a, const void* b, u32 c) { (void)a; (void)b; (void)c; }
extern "C" void rfTexPackNoteTlutIndex(u32 a, u8 b) { (void)a; (void)b; }
extern "C" void rfTexPackInvalidateRange(uintptr_t a, uintptr_t b) { (void)a; (void)b; }
extern "C" void rfTexPackDumpTexture(const void* a, u16 b, u16 c, u8 d, u32 e, int f,
                                     const u8* g, u8 h, u16 i)
{
    (void)a; (void)b; (void)c; (void)d; (void)e; (void)f; (void)g; (void)h; (void)i;
}

#endif
