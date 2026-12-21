#include "rainfall/log.h"
#include <rainfall/render/texture/texture_pack.h>
#include <rainfall/render/texture/texture_pack_backend.h>
#include <rainfall/render/texture/texture_cache.h>
#include <rainfall/render/gx_internal/texture.h>
#include <rainfall/render/gpu/gpu.h>
#include <dolphin/gx/GXEnum.h>

#define XXH_INLINE_ALL
#define XXH_STATIC_LINKING_ONLY
#include "xxhash.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdint>

uint32_t pcEmbeddedBlobByteSize(const void* ptr);

static u32 imageByteSize(const void* imagePtr, u16 width, u16 height, u8 format)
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
    return dataSize;
}

u64 rainfall::texpack::hashImage(const void* imagePtr, u16 width, u16 height, u8 format)
{
    const u32 dataSize = imageByteSize(imagePtr, width, height, format);
    if (dataSize == 0) {
        return 0;
    }
    return (u64)XXH64(imagePtr, (size_t)dataSize, 0);
}

#include <rainfall/render/rf_host_alloc.h>

#include <rainfall/platform.h>

#if HAS_SDL3
#include <SDL3/SDL.h>
#else
#include <strings.h>
#endif

#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

#include <algorithm>
#include <atomic>
#include <mutex>
#include <filesystem>
#include <map>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace fs = std::filesystem;

namespace rainfall {
using PackString = std::basic_string<char, std::char_traits<char>, rainfall::HostAllocator<char> >;
} // namespace rainfall

namespace rainfall::texpack {
namespace {

#if HAS_SDL3
void* readFile(const char* path, size_t* outSize)
{
    return SDL_LoadFile(path, outSize);
}

void freeFile(void* fileData)
{
    SDL_free(fileData);
}

bool equalsIgnoreCase(const char* left, const char* right, size_t length)
{
    return SDL_strncasecmp(left, right, length) == 0;
}
#else
void* readFile(const char* path, size_t* outSize)
{
    FILE* file = fopen(path, "rb");
    if (!file) {
        return nullptr;
    }

    fseek(file, 0, SEEK_END);
    const long fileSize = ftell(file);
    fseek(file, 0, SEEK_SET);

    void* fileData = fileSize > 0 ? malloc((size_t)fileSize) : nullptr;
    if (fileData && fread(fileData, 1, (size_t)fileSize, file) != (size_t)fileSize) {
        free(fileData);
        fileData = nullptr;
    }
    fclose(file);

    if (fileData) {
        *outSize = (size_t)fileSize;
    }
    return fileData;
}

void freeFile(void* fileData)
{
    free(fileData);
}

bool equalsIgnoreCase(const char* left, const char* right, size_t length)
{
    return strncasecmp(left, right, length) == 0;
}
#endif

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
    rainfall::PackString filePath;
    std::map<u32, rainfall::PackString, std::less<u32>,
             rainfall::HostAllocator<std::pair<const u32, rainfall::PackString> > > mipPaths;
};

using PackIndex = std::unordered_map<PackKey, PackEntry, PackKeyHash, std::equal_to<PackKey>,
                           rainfall::HostAllocator<std::pair<const PackKey, PackEntry> > >;

using TexHashSet = std::unordered_set<u64, std::hash<u64>, std::equal_to<u64>, rainfall::HostAllocator<u64> >;

struct TexturePack {
    rainfall::PackString name;
    rainfall::PackString rootPath;
    int priority;
    bool enabled;
    PackIndex index;
    TexHashSet paletteVariantTexHashes;
};

struct GPUEntry {
    void* texture;
    u32 mipLevels;
};

struct PackTexInfo {
    u32 levels;
};

struct DDSImage {
    const u8* levelData[16];
    u32 levelSize[16];
    u16 levelWidth[16];
    u16 levelHeight[16];
    u32 levelCount;
    rainfall::texpack::TexFormat gpuFormat;
    bool valid;
};

std::recursive_mutex s_mutex;

IRFTexturePackBackend* s_backend = nullptr;

std::vector<TexturePack, rainfall::HostAllocator<TexturePack> > s_packs;
std::vector<rainfall::PackString, rainfall::HostAllocator<rainfall::PackString> > s_packOrder;
std::vector<rainfall::PackString, rainfall::HostAllocator<rainfall::PackString> > s_disabledPacks;
std::unordered_map<PackKey, GPUEntry, PackKeyHash, std::equal_to<PackKey>,
                   rainfall::HostAllocator<std::pair<const PackKey, GPUEntry> > >
    s_gpuCache;
std::unordered_map<const void*, PackTexInfo, std::hash<const void*>, std::equal_to<const void*>,
                   rainfall::HostAllocator<std::pair<const void* const, PackTexInfo> > >
    s_packTexInfo;
std::mutex s_infoMutex;
std::atomic<bool> s_mipDisable{false};
std::atomic<s32> s_mipForceLevel{-1};
std::unordered_set<u64, std::hash<u64>, std::equal_to<u64>, rainfall::HostAllocator<u64> > s_dumped;

struct CustomPackDirEntry {
    rainfall::PackString name;
    rainfall::PackString path;
};
std::vector<CustomPackDirEntry, rainfall::HostAllocator<CustomPackDirEntry> > s_customPackDirs;

rainfall::PackString s_rootDir;
rainfall::PackString s_dumpDir;

bool s_initialized  = false;
bool s_enabled      = true;
bool s_dumpEnabled  = false;
volatile bool s_hasPacks = false;
u32  s_overrideHits = 0;
u32  s_unsupportedWarned = 0;

struct PaletteRecord {
    std::shared_ptr<const std::vector<u8> > raw;
    u64 legacyHash;
};

constexpr u64 kPaletteContentSeed = 0x9e3779b97f4a7c15ULL;
constexpr size_t kPaletteContentMaxEntries = 8192;
constexpr size_t kPaletteContentMaxBytes = 16u * 1024u * 1024u;

PaletteRecord s_tlutRecord[rainfall::texturecache::kMaxPalettes];
std::mutex s_tlutMutex;
std::unordered_map<u64, PaletteRecord> s_paletteByContent;
size_t s_paletteByContentBytes = 0;
thread_local u64 t_currentPaletteHash = 0;

thread_local u32 t_currentTlutIdx = 0;
thread_local u8  t_currentFormat  = 0xFF;

u32 blockBytesFor(rainfall::texpack::TexFormat fmt)
{
    switch (fmt) {
    case rainfall::texpack::TexFormat::Bc1:
    case rainfall::texpack::TexFormat::Bc1Srgb:
        return 8;
    case rainfall::texpack::TexFormat::Rgba8:
        return 0;
    default:
        return 16;
    }
}

u32 levelByteSize(rainfall::texpack::TexFormat fmt, u32 w, u32 h)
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
        r.gpuFormat = rainfall::texpack::TexFormat::Rgba8;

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
        r.gpuFormat = rainfall::texpack::TexFormat::Bc1;
    } else if (fourCC == 0x33545844u) {
        r.gpuFormat = rainfall::texpack::TexFormat::Bc2;
    } else if (fourCC == 0x35545844u) {
        r.gpuFormat = rainfall::texpack::TexFormat::Bc3;
    } else if (fourCC == 0x30315844u) {
        if (fileSize < 148) {
            return r;
        }
        dataOffset = 148;
        switch (readLE32(fileData + 128)) {
        case 71: r.gpuFormat = rainfall::texpack::TexFormat::Bc1; break;
        case 72: r.gpuFormat = rainfall::texpack::TexFormat::Bc1Srgb; break;
        case 74: r.gpuFormat = rainfall::texpack::TexFormat::Bc2; break;
        case 75: r.gpuFormat = rainfall::texpack::TexFormat::Bc2Srgb; break;
        case 77: r.gpuFormat = rainfall::texpack::TexFormat::Bc3; break;
        case 78: r.gpuFormat = rainfall::texpack::TexFormat::Bc3Srgb; break;
        case 98: r.gpuFormat = rainfall::texpack::TexFormat::Bc7; break;
        case 99: r.gpuFormat = rainfall::texpack::TexFormat::Bc7Srgb; break;
        case 87: r.gpuFormat = rainfall::texpack::TexFormat::Rgba8; break;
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

void* uploadLevels(rainfall::texpack::TexFormat fmt, u32 levelCount,
                   const u8* const* data, const u32* sizes,
                   const u16* widths, const u16* heights,
                   bool wantGeneratedMips, u32* outMipLevels)
{
    IRFTexturePackBackend* backend = s_backend;
    if (!backend || levelCount == 0 || widths[0] == 0 || heights[0] == 0) {
        return nullptr;
    }
    if (widths[0] > 16384 || heights[0] > 16384) {
        return nullptr;
    }

    if (!backend->supportsFormat(fmt)) {
        if (s_unsupportedWarned < 4) {
            s_unsupportedWarned++;
            rainfall::logging::warn("texpack", "GPU does not support texture format %d, skipping override",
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
            rainfall::logging::warn("texpack", "mip chain for %ux%u breaks at level %u "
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

    const bool canGenerate = wantGeneratedMips && levelCount == 1 && genLevels > 1 &&
                             backend->canGenerateMips(fmt);

    rainfall::PackTexUpload upload = {};
    upload.format      = fmt;
    upload.levelCount  = levelCount;
    upload.levelData   = data;
    upload.levelSize   = sizes;
    upload.levelWidth  = widths;
    upload.levelHeight = heights;
    upload.generateMips = canGenerate;
    upload.totalLevels = canGenerate ? genLevels : levelCount;

    void* tex = backend->createTexture(upload);
    if (tex && outMipLevels) {
        *outMipLevels = upload.totalLevels;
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

bool naturalLess(const std::string& a, const std::string& b)
{
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        const auto charA = static_cast<unsigned char>(a[i]);
        const auto charB = static_cast<unsigned char>(b[j]);
        if (isdigit(charA) && isdigit(charB)) {
            size_t ie = i, je = j;
            while (ie < a.size() && isdigit(static_cast<unsigned char>(a[ie]))) ie++;
            while (je < b.size() && isdigit(static_cast<unsigned char>(b[je]))) je++;
            while (i < ie - 1 && a[i] == '0') i++;
            while (j < je - 1 && b[j] == '0') j++;
            if ((ie - i) != (je - j)) {
                return (ie - i) < (je - j);
            }
            int c = a.compare(i, ie - i, b, j, je - j);
            if (c != 0) {
                return c < 0;
            }
            i = ie;
            j = je;
        } else {
            const int lowerA = tolower(charA);
            const int lowerB = tolower(charB);
            if (lowerA != lowerB) {
                return lowerA < lowerB;
            }
            i++;
            j++;
        }
    }
    return (a.size() - i) < (b.size() - j);
}

bool folderPriorityLess(const fs::path& a, const fs::path& b)
{
    auto ai = a.begin(), bi = b.begin();
    const auto ae = a.end(), be = b.end();
    for (; ai != ae && bi != be; ++ai, ++bi) {
        const bool aLast = std::next(ai) == ae;
        const bool bLast = std::next(bi) == be;
        if (aLast != bLast) {
            return aLast;
        }
        const std::string as = ai->string(), bs = bi->string();
        if (naturalLess(as, bs)) return true;
        if (naturalLess(bs, as)) return false;
    }
    return ai == ae && bi != be;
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
        rainfall::PackString path;
    };
    std::vector<PendingMip, rainfall::HostAllocator<PendingMip> > pendingMips;

    std::vector<fs::path> files;
    std::error_code ec;
    for (const auto& fileEntry : fs::recursive_directory_iterator(dirPath, ec)) {
        if (ec) {
            break;
        }
        if (fileEntry.is_regular_file(ec)) {
            files.push_back(fileEntry.path().lexically_relative(dirPath));
        }
    }
    std::sort(files.begin(), files.end(), folderPriorityLess);

    for (const fs::path& relPath : files) {
        const fs::path fullPath = dirPath / relPath;

        const std::string fname = relPath.filename().string();
        if (fname.find(".mat.") != std::string::npos) {
            continue;
        }

        std::string ext = relPath.extension().string();
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char c) { return (char)tolower(c); });
        if (ext != ".dds" && ext != ".png" && ext != ".tga" && ext != ".bmp" &&
            ext != ".jpg" && ext != ".jpeg") {
            continue;
        }

        const std::string stem = relPath.stem().string();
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
            pm.path     = fullPath.string().c_str();
            pendingMips.push_back(pm);
            continue;
        }

        PackEntry entry;
        entry.filePath = fullPath.string().c_str();
        pack.index.emplace(PackKey{ hash, tlutHash }, std::move(entry));
    }

    u32 mipsLinked = 0;
    for (const PendingMip& pm : pendingMips) {
        auto it = pack.index.find(PackKey{ pm.hash, pm.tlutHash });
        if (it != pack.index.end() &&
            fs::path(pm.path.c_str()).parent_path() ==
                fs::path(it->second.filePath.c_str()).parent_path()) {
            it->second.mipPaths[pm.mipIdx] = pm.path;
            mipsLinked++;
        }
    }

    pack.paletteVariantTexHashes.clear();
    for (const auto& kv : pack.index) {
        if (kv.first.tlutHash != 0) {
            pack.paletteVariantTexHashes.insert(kv.first.texHash);
        }
    }

    if (!pack.index.empty()) {
        rainfall::logging::info("texpack", "loaded '%s': %u textures (%u mip files linked)",
                pack.name.c_str(), (unsigned)pack.index.size(), (unsigned)mipsLinked);
    }
    return !pack.index.empty();
}

void releaseGpuCacheLocked()
{
    for (auto& kv : s_gpuCache) {
        if (kv.second.texture && s_backend) {
            s_backend->releaseTexture(kv.second.texture);
        }
    }
    s_gpuCache.clear();
    std::lock_guard<std::mutex> infoLock(s_infoMutex);
    s_packTexInfo.clear();
}

int packOrder(const rainfall::PackString& name)
{
    const auto found = std::find(s_packOrder.begin(), s_packOrder.end(), name);
    return (int)(found - s_packOrder.begin());
}

bool packDisabled(const rainfall::PackString& name)
{
    return std::find(s_disabledPacks.begin(), s_disabledPacks.end(), name) != s_disabledPacks.end();
}

void sortPacksLocked()
{
    for (TexturePack& pack : s_packs) {
        pack.enabled = !packDisabled(pack.name);
    }

    std::stable_sort(s_packs.begin(), s_packs.end(), [](const TexturePack& a, const TexturePack& b) {
        const int rankA = packOrder(a.name);
        const int rankB = packOrder(b.name);
        if (rankA != rankB) {
            return rankA < rankB;
        }
        if (a.priority != b.priority) {
            return a.priority > b.priority;
        }
        return naturalLess(a.name.c_str(), b.name.c_str());
    });
}

void refreshOverridesLocked()
{
    g_rfTextureCache.invalidateRange(0, UINTPTR_MAX);
    releaseGpuCacheLocked();
}

void* loadImageFile(const char* path, u32* outMipLevels, u16* outW, u16* outH)
{
    size_t fileSize = 0;
    void*  fileData = readFile(path, &fileSize);
    if (!fileData) {
        return nullptr;
    }

    const size_t len = strlen(path);
    bool isDDS       = false;
    if (len > 4) {
        isDDS = equalsIgnoreCase(path + len - 4, ".dds", 4);
    }

    void* tex = nullptr;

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
            tex = uploadLevels(rainfall::texpack::TexFormat::Rgba8, 1, &data, &size, &width,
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

    freeFile(fileData);
    return tex;
}

void* buildOverrideTexture(const PackEntry& entry, u32* outMipLevels, u16* outW,
                                     u16* outH)
{
    if (entry.filePath.empty()) {
        return nullptr;
    }
    if (entry.mipPaths.empty()) {
        return loadImageFile(entry.filePath.c_str(), outMipLevels, outW, outH);
    }

    std::vector<void*, rainfall::HostAllocator<void*> > blobs;
    std::vector<const u8*, rainfall::HostAllocator<const u8*> > data;
    std::vector<u32, rainfall::HostAllocator<u32> > sizes;
    std::vector<u16, rainfall::HostAllocator<u16> > widths;
    std::vector<u16, rainfall::HostAllocator<u16> > heights;

    rainfall::texpack::TexFormat fmt = rainfall::texpack::TexFormat::Invalid;
    bool ok                  = true;

    auto appendFile = [&](const char* path) -> bool {
        size_t fileSize = 0;
        void*  fileData = readFile(path, &fileSize);
        if (!fileData) {
            return false;
        }
        blobs.push_back(fileData);
        DDSImage dds = parseDDS((u8*)fileData, (u32)fileSize);
        if (!dds.valid) {
            return false;
        }
        if (fmt == rainfall::texpack::TexFormat::Invalid) {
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

    void* tex = nullptr;
    if (ok && !data.empty()) {
        tex = uploadLevels(fmt, (u32)data.size(), data.data(), sizes.data(), widths.data(),
                           heights.data(), false, outMipLevels);
        if (tex) {
            if (outW) *outW = widths[0];
            if (outH) *outH = heights[0];
        }
    }

    for (void* blob : blobs) {
        freeFile(blob);
    }

    if (!tex) {
        return loadImageFile(entry.filePath.c_str(), outMipLevels, outW, outH);
    }
    return tex;
}

u64 paletteContentHash(const u8* rgba, u32 entries)
{
    return rainfall::gpu::hashBytes64(rgba, entries * 4u, kPaletteContentSeed ^ entries);
}

PaletteRecord lookupPalette(u32 tlutIdx, u64 contentHash)
{
    std::lock_guard<std::mutex> lock(s_tlutMutex);
    if (contentHash != 0) {
        const auto found = s_paletteByContent.find(contentHash);
        if (found != s_paletteByContent.end()) {
            return found->second;
        }
    }
    if (tlutIdx < rainfall::texturecache::kMaxPalettes) {
        return s_tlutRecord[tlutIdx];
    }
    return PaletteRecord{};
}

bool scanPaletteIndexRange(const u8* data, u32 size, u8 format, u32* outMin, u32* outMax)
{
    u32 minIndex = 0xffff;
    u32 maxIndex = 0;
    switch (format) {
    case GX_TF_C4:
        for (u32 i = 0; i < size; i++) {
            const u32 lowNibble = data[i] & 0xf;
            const u32 highNibble = data[i] >> 4;
            minIndex = std::min({ minIndex, lowNibble, highNibble });
            maxIndex = std::max({ maxIndex, lowNibble, highNibble });
        }
        break;
    case GX_TF_C8:
        for (u32 i = 0; i < size; i++) {
            minIndex = std::min<u32>(minIndex, data[i]);
            maxIndex = std::max<u32>(maxIndex, data[i]);
        }
        break;
    case GX_TF_C14X2:
        for (u32 i = 0; i + 1 < size; i += 2) {
            const u32 halfword = (((u32)data[i] << 8) | data[i + 1]) & 0x3fff;
            minIndex = std::min(minIndex, halfword);
            maxIndex = std::max(maxIndex, halfword);
        }
        break;
    default:
        return false;
    }
    *outMin = minIndex;
    *outMax = maxIndex;
    return true;
}

u64 dolphinTlutHash(const PaletteRecord& palette, const void* imagePtr, u32 imageSize, u8 format)
{
    if (!palette.raw || palette.raw->empty() || imageSize == 0) {
        return 0;
    }
    u32 minIndex = 0;
    u32 maxIndex = 0;
    if (!scanPaletteIndexRange((const u8*)imagePtr, imageSize, format, &minIndex, &maxIndex)) {
        return 0;
    }
    const u32 entryCount = (u32)(palette.raw->size() / 2);
    if (minIndex >= entryCount) {
        return 0;
    }
    if (maxIndex >= entryCount) {
        maxIndex = entryCount - 1;
    }
    return (u64)XXH64(palette.raw->data() + 2u * minIndex, 2u * (maxIndex + 1u - minIndex), 0);
}

void* overrideCallback(const void* imagePtr, u16 width, u16 height, u8 format,
                                 u16* outWidth, u16* outHeight, u32* outMipLevels)
{
    if (!s_hasPacks) {
        return nullptr;
    }

    std::lock_guard<std::recursive_mutex> lock(s_mutex);

    if (!s_initialized || !s_enabled || !imagePtr || s_packs.empty() || !s_backend) {
        return nullptr;
    }

    const u64 texHash = rainfall::texpack::hashImage(imagePtr, width, height, format);
    if (texHash == 0) {
        return nullptr;
    }

    u64 tlutHash = 0;
    u64 legacyTlutHash = 0;
    if (Rainfall::isTexFormatPaletted(format) && t_currentFormat == format &&
        t_currentTlutIdx < rainfall::texturecache::kMaxPalettes) {
        const PaletteRecord palette = lookupPalette(t_currentTlutIdx, t_currentPaletteHash);
        tlutHash = dolphinTlutHash(palette, imagePtr, imageByteSize(imagePtr, width, height, format), format);
        legacyTlutHash = palette.legacyHash;
    }

    const PackKey key{ texHash, tlutHash };
    const PackKey legacyKey{ texHash, legacyTlutHash };
    const PackKey fallbackKey{ texHash, 0 };

    auto cached = s_gpuCache.find(key);
    if (cached != s_gpuCache.end()) {
        if (outMipLevels) *outMipLevels = cached->second.mipLevels;
        return cached->second.texture;
    }

    for (TexturePack& pack : s_packs) {
        if (!pack.enabled) {
            continue;
        }
        PackKey matchedKey = key;
        auto entryIt = pack.index.find(key);
        if (entryIt == pack.index.end() && legacyTlutHash != 0 && legacyTlutHash != tlutHash) {
            entryIt = pack.index.find(legacyKey);
            matchedKey = legacyKey;
        }
        if (entryIt == pack.index.end() && (tlutHash != 0 || legacyTlutHash != 0)) {
            entryIt = pack.index.find(fallbackKey);
            matchedKey = fallbackKey;
        }
        if (entryIt == pack.index.end()) {
            continue;
        }

        if (matchedKey != key) {
            const auto matchedCached = s_gpuCache.find(matchedKey);
            if (matchedCached != s_gpuCache.end()) {
                if (outMipLevels) *outMipLevels = matchedCached->second.mipLevels;
                return matchedCached->second.texture;
            }
        }

        u32 mipLevels = 1;
        u16 newW = width, newH = height;
        void* tex = buildOverrideTexture(entryIt->second, &mipLevels, &newW, &newH);
        if (!tex) {
            continue;
        }

        GPUEntry ge;
        ge.texture      = tex;
        ge.mipLevels    = mipLevels;
        s_gpuCache[matchedKey] = ge;
        {
            std::lock_guard<std::mutex> infoLock(s_infoMutex);
            s_packTexInfo[tex] = PackTexInfo{ mipLevels };
        }

        if (outMipLevels) *outMipLevels = mipLevels;
        if (outWidth) *outWidth = newW;
        if (outHeight) *outHeight = newH;

        s_overrideHits++;
        if (s_overrideHits <= 20) {
            rainfall::logging::info("texpack", "override #%u: %016llx/%016llx %ux%u fmt=%u -> %ux%u mips=%u",
                    (unsigned)s_overrideHits, (unsigned long long)texHash,
                    (unsigned long long)tlutHash, (unsigned)width, (unsigned)height,
                    (unsigned)format, (unsigned)newW, (unsigned)newH, (unsigned)mipLevels);
        } else if (s_overrideHits == 21) {
            rainfall::logging::warn("texpack", "(suppressing further override logs)");
        }
        return tex;
    }

    if (tlutHash != 0 || legacyTlutHash != 0) {
        static u32 s_paletteMissLogs = 0;
        if (s_paletteMissLogs < 16) {
            for (const TexturePack& pack : s_packs) {
                if (pack.enabled && pack.paletteVariantTexHashes.count(texHash)) {
                    s_paletteMissLogs++;
                    rainfall::logging::warn("texpack",
                            "palette variant not found in '%s': tex=%016llx tlut=%016llx legacy=%016llx fmt=%u",
                            pack.name.c_str(), (unsigned long long)texHash,
                            (unsigned long long)tlutHash, (unsigned long long)legacyTlutHash, (unsigned)format);
                    break;
                }
            }
        }
    }

    return nullptr;
}

}
} // namespace rainfall::texpack


namespace rainfall::texturepack {
void texPackSetBackend(IRFTexturePackBackend* backend)
{
    std::lock_guard<std::recursive_mutex> lock(rainfall::texpack::s_mutex);
    if (rainfall::texpack::s_backend == backend) {
        return;
    }
    if (rainfall::texpack::s_backend) {
        g_rfTextureCache.invalidateRange(0, UINTPTR_MAX);
        rainfall::texpack::releaseGpuCacheLocked();
    }
    rainfall::texpack::s_backend = backend;
}
} // namespace rainfall::texturepack


void rainfall::texpack::noteTlutData(u32 tlutIdx, const void* data, u32 byteSize,
                                     const u8* rgba, u16 entries)
{
    if (!s_hasPacks && !s_dumpEnabled) {
        return;
    }
    if (tlutIdx >= rainfall::texturecache::kMaxPalettes || !data || byteSize == 0) {
        return;
    }
    const u64 legacyHash = (u64)XXH64(data, (size_t)byteSize, 0);
    const bool hasContent = rgba && entries > 0;
    const u64 contentHash = hasContent ? paletteContentHash(rgba, entries) : 0;

    std::lock_guard<std::mutex> lock(s_tlutMutex);
    PaletteRecord record;
    bool newRaw = false;
    if (hasContent) {
        const auto found = s_paletteByContent.find(contentHash);
        if (found != s_paletteByContent.end() && found->second.legacyHash == legacyHash &&
            found->second.raw && found->second.raw->size() == byteSize) {
            record = found->second;
        }
    }
    if (!record.raw) {
        const u8* bytes = (const u8*)data;
        record.raw = std::make_shared<const std::vector<u8> >(bytes, bytes + byteSize);
        record.legacyHash = legacyHash;
        newRaw = true;
    }
    s_tlutRecord[tlutIdx] = record;
    if (!hasContent) {
        return;
    }
    if (s_paletteByContent.size() > kPaletteContentMaxEntries ||
        s_paletteByContentBytes > kPaletteContentMaxBytes) {
        s_paletteByContent.clear();
        s_paletteByContentBytes = 0;
    }
    s_paletteByContent[contentHash] = record;
    const u32 clamped[2] = { entries < 16u ? entries : 16u, entries < 256u ? entries : 256u };
    for (u32 n : clamped) {
        s_paletteByContent.emplace(paletteContentHash(rgba, n), record);
    }
    if (newRaw) {
        s_paletteByContentBytes += byteSize;
    }
}

void rainfall::texpack::notePaletteHash(u64 paletteContentHash)
{
    t_currentPaletteHash = paletteContentHash;
}

void rainfall::texpack::noteTlutIndex(u32 tlutIdx, u8 format)
{
    t_currentTlutIdx = tlutIdx;
    t_currentFormat  = format;
}

void rainfall::texpack::rescan()
{
    std::lock_guard<std::recursive_mutex> lock(s_mutex);
    if (!s_initialized) {
        return;
    }

    g_rfTextureCache.invalidateRange(0, UINTPTR_MAX);
    releaseGpuCacheLocked();
    s_packs.clear();
    s_hasPacks = false;

    std::error_code ec;
    const fs::path root(s_rootDir.c_str());
    const bool hasRoot = fs::exists(root, ec) && fs::is_directory(root, ec);
    if (!hasRoot && s_customPackDirs.empty()) {
        rainfall::logging::warn("texpack", "no texture pack directory at %s", s_rootDir.c_str());
        return;
    }

    std::vector<TexturePack, rainfall::HostAllocator<TexturePack> > found;
    for (const CustomPackDirEntry& dir : s_customPackDirs) {
        TexturePack pack;
        pack.priority = 1;
        pack.enabled  = true;
        if (loadPackFromDir(pack, fs::path(dir.path.c_str()))) {
            pack.name = dir.name;
            found.push_back(std::move(pack));
        }
    }
    for (fs::directory_iterator it(hasRoot ? root : fs::path(), ec), end; hasRoot && !ec && it != end; it.increment(ec)) {
        const auto& entry = *it;
        if (!entry.is_directory(ec)) {
            continue;
        }
        TexturePack pack;
        pack.priority = 0;
        pack.enabled  = true;
        if (loadPackFromDir(pack, entry.path())) {
            found.push_back(std::move(pack));
        }
    }

    s_packs = std::move(found);
    sortPacksLocked();

    u32 total = 0;
    for (const TexturePack& p : s_packs) {
        total += (u32)p.index.size();
    }
    s_hasPacks = !s_packs.empty();
    rainfall::logging::info("texpack", "%u pack(s), %u texture(s) indexed from %s%s", (unsigned)s_packs.size(),
            (unsigned)total, s_rootDir.c_str(),
            s_hasPacks ? "" : " (override path disabled, no hashing performed)");
}

void rainfall::texpack::init(const char* baseDir)
{
    std::lock_guard<std::recursive_mutex> lock(s_mutex);

    rainfall::PackString base;
    if (baseDir && baseDir[0]) {
        base = baseDir;
    } else if (const char* platformBase = rainfall::platform::getBasePath()) {
        base = platformBase;
        rainfall::platform::freePath(platformBase);
    } else {
        base = ".";
    }
    if (!base.empty() && base[base.size() - 1] != '/' && base[base.size() - 1] != '\\') {
        base += "/";
    }

    s_rootDir = base;
    s_rootDir += rainfall::texpack::kDirName;
    s_rootDir += "/";
    s_rootDir += rainfall::texpack::kSubdir;

    s_dumpDir = base;
    s_dumpDir += rainfall::texpack::kDumpDir;
    s_dumpDir += "/textures";

    std::error_code ec;
    fs::create_directories(fs::path(s_rootDir.c_str()), ec);

    s_dumpEnabled = false;
    s_initialized = true;
    s_enabled     = true;

    rainfall::texpack::rescan();
    g_rfTextureCache.setOverride(overrideCallback);
}

void rainfall::texpack::initCustom(const char* packDir, const char* dumpDir)
{
    std::lock_guard<std::recursive_mutex> lock(s_mutex);
    if (s_initialized) {
        rainfall::logging::warn("texpack", "already initialized");
        return;
    }

    s_rootDir = packDir ? packDir : "";
    s_dumpDir = dumpDir ? dumpDir : "";
    if (!s_dumpDir.empty()) {
        s_dumpDir += "/textures";
    }

    std::error_code ec;
    if (!s_rootDir.empty()) {
        fs::create_directories(fs::path(s_rootDir.c_str()), ec);
    }

    s_dumpEnabled = false;
    s_initialized = true;
    s_enabled     = true;

    rainfall::texpack::rescan();
    g_rfTextureCache.setOverride(overrideCallback);
}

void rainfall::texpack::shutdown()
{
    std::lock_guard<std::recursive_mutex> lock(s_mutex);
    g_rfTextureCache.setOverride(nullptr);
    g_rfTextureCache.invalidateRange(0, UINTPTR_MAX);
    releaseGpuCacheLocked();
    s_packs.clear();
    s_hasPacks = false;
    s_dumped.clear();
    s_initialized = false;
}

u32 rainfall::texpack::getPackCount()
{
    std::lock_guard<std::recursive_mutex> lock(s_mutex);
    return (u32)s_packs.size();
}

u32 rainfall::texpack::getTextureCount()
{
    std::lock_guard<std::recursive_mutex> lock(s_mutex);
    u32 total = 0;
    for (const TexturePack& p : s_packs) {
        total += (u32)p.index.size();
    }
    return total;
}

const char* rainfall::texpack::getPackName(u32 index)
{
    std::lock_guard<std::recursive_mutex> lock(s_mutex);
    if (index >= s_packs.size()) {
        return nullptr;
    }
    return s_packs[index].name.c_str();
}

const char* rainfall::texpack::getRootDir()
{
    return s_rootDir.c_str();
}

void rainfall::texpack::setEnabled(int enabled)
{
    std::lock_guard<std::recursive_mutex> lock(s_mutex);
    if (s_enabled == (enabled != 0)) {
        return;
    }
    s_enabled = (enabled != 0);
    g_rfTextureCache.invalidateRange(0, UINTPTR_MAX);
}

int rainfall::texpack::isEnabled()
{
    return s_enabled ? 1 : 0;
}

namespace rainfall::texpack {

void setPackEnabled(const char* name, bool enabled)
{
    std::lock_guard<std::recursive_mutex> lock(s_mutex);
    if (!name) {
        return;
    }

    const PackString key(name);
    const auto found = std::find(s_disabledPacks.begin(), s_disabledPacks.end(), key);
    const bool disabled = found != s_disabledPacks.end();
    if (disabled != enabled) {
        return;
    }

    if (enabled) {
        s_disabledPacks.erase(found);
    } else {
        s_disabledPacks.push_back(key);
    }
    sortPacksLocked();
    refreshOverridesLocked();
}

bool isPackEnabled(u32 index)
{
    std::lock_guard<std::recursive_mutex> lock(s_mutex);
    return index < s_packs.size() && s_packs[index].enabled;
}

void setCustomPackDirs(const CustomPackDir* packs, u32 count)
{
    std::lock_guard<std::recursive_mutex> lock(s_mutex);
    s_customPackDirs.clear();
    for (u32 index = 0; packs && index < count; ++index) {
        if (packs[index].name && packs[index].path) {
            s_customPackDirs.push_back({packs[index].name, packs[index].path});
        }
    }
    if (s_initialized) {
        rainfall::texpack::rescan();
    }
}

void setPackOrder(const char* const* names, u32 count)
{
    std::lock_guard<std::recursive_mutex> lock(s_mutex);
    s_packOrder.clear();
    for (u32 index = 0; index < count; ++index) {
        if (names && names[index]) {
            s_packOrder.emplace_back(names[index]);
        }
    }
    sortPacksLocked();
    refreshOverridesLocked();
}

}

void rainfall::texpack::setDumpEnabled(int enabled)
{
    std::lock_guard<std::recursive_mutex> lock(s_mutex);
    if (enabled && s_dumpDir.empty()) {
        rainfall::logging::warn("texpack", "no dump directory configured, cannot enable dumping");
        return;
    }
    if (enabled) {
        std::error_code ec;
        fs::create_directories(fs::path(s_dumpDir.c_str()), ec);
        rainfall::logging::info("texpack", "texture dumping enabled, writing to %s", s_dumpDir.c_str());
    }
    s_dumpEnabled = (enabled != 0);
}

int rainfall::texpack::isDumpEnabled()
{
    return s_dumpEnabled ? 1 : 0;
}

const char* rainfall::texpack::getDumpDir()
{
    return s_dumpDir.c_str();
}

void rainfall::texpack::dumpTexture(const void* imagePtr, u16 width, u16 height, u8 format,
                                    u32 tlutIdx, int hasMips, const u8* paletteRGBA,
                                    u8 paletteFormat, u16 paletteEntries)
{
    if (!s_dumpEnabled || !imagePtr || width == 0 || height == 0) {
        return;
    }

    const u64 texHash = rainfall::texpack::hashImage(imagePtr, width, height, format);
    if (texHash == 0) {
        return;
    }

    u64 tlutHash = 0;
    if (Rainfall::isTexFormatPaletted(format) && tlutIdx < rainfall::texturecache::kMaxPalettes) {
        const u64 contentHash = (paletteRGBA && paletteEntries > 0)
                                    ? paletteContentHash(paletteRGBA, paletteEntries)
                                    : 0;
        const PaletteRecord palette = lookupPalette(tlutIdx, contentHash);
        tlutHash = dolphinTlutHash(palette, imagePtr, imageByteSize(imagePtr, width, height, format), format);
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



rainfall::texpack::MipPolicy rainfall::texpack::getMipPolicy()
{
    return { s_mipDisable.load(std::memory_order_relaxed), s_mipForceLevel.load(std::memory_order_relaxed) };
}

void rainfall::texpack::setMipPolicy(const MipPolicy& policy)
{
    s_mipDisable.store(policy.disableMips, std::memory_order_relaxed);
    s_mipForceLevel.store(policy.forceLevel, std::memory_order_relaxed);
}

void rainfall::texpack::getMipStats(MipStats* out)
{
    if (!out) return;
    *out = {};
    std::lock_guard<std::mutex> lock(s_infoMutex);
    for (const auto& kv : s_packTexInfo) {
        out->total++;
        if (kv.second.levels > 1) out->withMips++;
    }
}

void rainfall::texpack::adjustSampler(const void* gpuTexture, u8* minFilter, f32* minLOD, f32* maxLOD)
{
    if (!s_hasPacks || !gpuTexture) return;

    PackTexInfo info;
    {
        std::lock_guard<std::mutex> lock(s_infoMutex);
        const auto found = s_packTexInfo.find(gpuTexture);
        if (found == s_packTexInfo.end()) return;
        info = found->second;
    }

    if (s_mipDisable.load(std::memory_order_relaxed)) {
        *minFilter = (u8)(*minFilter & 1u);
        *minLOD = 0.0f;
        *maxLOD = 0.0f;
        return;
    }
    if (info.levels <= 1) return;

    if (*minFilter == GX_LINEAR)
        *minFilter = GX_LIN_MIP_LIN;
    *minLOD = 0.0f;
    *maxLOD = (f32)(info.levels - 1);
    const s32 forced = s_mipForceLevel.load(std::memory_order_relaxed);
    if (forced >= 0) {
        const f32 level = (f32)(forced < (s32)info.levels ? forced : (s32)info.levels - 1);
        *minFilter = GX_NEAR_MIP_NEAR;
        *minLOD = level;
        *maxLOD = level;
    }
}
