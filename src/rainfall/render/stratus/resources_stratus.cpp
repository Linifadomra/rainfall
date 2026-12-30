#include "resources_stratus.h"
#include <algorithm>
#include <bit>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>
#include "rainfall/render/gpu/sampler_params.h"
#include "rainfall/render/gx_internal/internal.h"
#include "rainfall/render/rf/renderer.h"
#include "rainfall/render/texture/texture_cache.h"
#include "rainfall/render/texture/texture_pack.h"

namespace rainfall::stratusgpu {
namespace {

constexpr u8 kWrapRepeat = 1;
constexpr u8 kWrapMirror = 2;
constexpr u8 kFirstMipFilter = 2;
constexpr u8 kFirstLinearMipFilter = 4;
constexpr u8 kLinearMinFilterBit = 1;
constexpr int kMaxAnisoShift = 4;
constexpr uint32_t kBytesPerPixel = 4;
constexpr int kMaxTextureSize = 4096;

struct EfbTarget {
    stratus::TextureHandle texture;
    uint32_t width = 0;
    uint32_t height = 0;
    bool depthCopy = false;
    bool ctfCopy = false;
    std::unordered_map<uint64_t, stratus::TextureHandle> sizes;
};

stratus::Device* s_device = nullptr;
std::unordered_map<uintptr_t, EfbTarget> s_efbTargets;
std::unordered_map<uint64_t, stratus::SamplerHandle> s_samplers;
stratus::TextureHandle s_black;
std::vector<stratus::TextureHandle> s_retired;
std::vector<stratus::TextureHandle> s_expired;
std::mutex s_efbMutex;
std::mutex s_retiredMutex;

void retire(stratus::TextureHandle texture) {
    const std::lock_guard lock(s_retiredMutex);
    if (s_device && texture && texture.id != s_black.id)
        s_retired.push_back(texture);
}

stratus::AddressMode addressMode(u8 wrap) {
    switch (wrap) {
    case kWrapRepeat:
        return stratus::AddressMode::Repeat;
    case kWrapMirror:
        return stratus::AddressMode::MirroredRepeat;
    default:
        return stratus::AddressMode::ClampToEdge;
    }
}

bool formatInfo(u8 gpuFormat, stratus::TextureFormat& outFormat, uint32_t& outBpp) {
    switch (gpuFormat) {
    case rainfall::texturecache::kFmtR8:
        outFormat = stratus::TextureFormat::R8;
        outBpp = 1;
        return true;
    case rainfall::texturecache::kFmtRg8:
        outFormat = stratus::TextureFormat::RG8;
        outBpp = 2;
        return true;
    case rainfall::texturecache::kFmtRgba8:
        outFormat = stratus::TextureFormat::RGBA8;
        outBpp = kBytesPerPixel;
        return true;
    default:
        return false;
    }
}

void* createExplicitFormattedTexture(u16 width, u16 height, u8 gpuFormat, int levels,
                                     const u8* const* mipData) {
    stratus::TextureFormat format = stratus::TextureFormat::RGBA8;
    uint32_t bpp = 0;
    if (!s_device || !mipData || width == 0 || height == 0 || levels <= 0 ||
        !formatInfo(gpuFormat, format, bpp))
        return nullptr;
    const uint32_t full = std::bit_width(static_cast<uint32_t>(std::max(width, height)));
    const uint32_t limit = std::min<uint32_t>(static_cast<uint32_t>(levels), full);
    std::vector<std::byte> pixels;
    uint32_t used = 0;
    for (uint32_t level = 0; level < limit; level++) {
        if (!mipData[level])
            break;
        const uint32_t levelWidth = std::max(1u, static_cast<uint32_t>(width) >> level);
        const uint32_t levelHeight = std::max(1u, static_cast<uint32_t>(height) >> level);
        const size_t texels = size_t{levelWidth} * levelHeight;
        if (texels / levelWidth != levelHeight || texels > SIZE_MAX / bpp)
            return nullptr;
        const size_t levelBytes = texels * bpp;
        const auto* bytes = reinterpret_cast<const std::byte*>(mipData[level]);
        pixels.insert(pixels.end(), bytes, bytes + levelBytes);
        used++;
    }
    if (used == 0)
        return nullptr;
    return toPointer(s_device->createTexture({.format = format,
                                              .width = width,
                                              .height = height,
                                              .data = pixels,
                                              .mipLevels = used}));
}

void* createTexture(u16 width, u16 height, int levels, const u8* const* mipData) {
    return createExplicitFormattedTexture(width, height, rainfall::texturecache::kFmtRgba8, levels,
                                          mipData);
}

void* createFormattedTexture(u16 width, u16 height, u8 gpuFormat, const u8* data, int levels) {
    stratus::TextureFormat format = stratus::TextureFormat::RGBA8;
    uint32_t bpp = 0;
    if (!s_device || !data || width == 0 || height == 0 || !formatInfo(gpuFormat, format, bpp))
        return nullptr;
    const uint32_t full = std::bit_width(static_cast<uint32_t>(std::max(width, height)));
    const uint32_t count = std::clamp<uint32_t>(levels < 1 ? 1 : levels, 1, full);
    if (count > 1 && format != stratus::TextureFormat::RGBA8)
        return nullptr;
    const size_t texels = size_t{width} * height;
    if (texels / width != height || texels > SIZE_MAX / bpp)
        return nullptr;
    const std::span<const std::byte> pixels(reinterpret_cast<const std::byte*>(data),
                                            texels * bpp);
    return toPointer(s_device->createTexture({.format = format,
                                              .width = width,
                                              .height = height,
                                              .data = pixels,
                                              .mipLevels = count,
                                              .generateMipmaps = count > 1}));
}

void* createMipmappedTexture(u16 width, u16 height, const u8* data, int levels) {
    return createFormattedTexture(width, height, rainfall::texturecache::kFmtRgba8, data, levels);
}

void* efbLookup(const void* destPtr, u16, u16) {
    const std::lock_guard lock(s_efbMutex);
    const auto found = s_efbTargets.find(reinterpret_cast<uintptr_t>(destPtr));
    return found == s_efbTargets.end() ? nullptr : toPointer(found->second.texture);
}

int efbIsKnownDest(const void* destPtr) {
    const std::lock_guard lock(s_efbMutex);
    return s_efbTargets.contains(reinterpret_cast<uintptr_t>(destPtr)) ? 1 : 0;
}

void efbInvalidateRange(uintptr_t start, uintptr_t end) {
    const std::lock_guard lock(s_efbMutex);
    std::erase_if(s_efbTargets, [&](const auto& entry) {
        if (entry.first < start || entry.first >= end)
            return false;
        for (const auto& [size, texture] : entry.second.sizes)
            retire(texture);
        g_rfTextureCache.untrackExternalRange(reinterpret_cast<const void*>(entry.first), 1);
        return true;
    });
}

stratus::TextureFormat packFormat(rainfall::texpack::TexFormat format) {
    using Pack = rainfall::texpack::TexFormat;
    switch (format) {
    case Pack::Bc1:
        return stratus::TextureFormat::BC1;
    case Pack::Bc1Srgb:
        return stratus::TextureFormat::BC1Srgb;
    case Pack::Bc2:
        return stratus::TextureFormat::BC2;
    case Pack::Bc2Srgb:
        return stratus::TextureFormat::BC2Srgb;
    case Pack::Bc3:
        return stratus::TextureFormat::BC3;
    case Pack::Bc3Srgb:
        return stratus::TextureFormat::BC3Srgb;
    case Pack::Bc7:
        return stratus::TextureFormat::BC7;
    case Pack::Bc7Srgb:
        return stratus::TextureFormat::BC7Srgb;
    default:
        return stratus::TextureFormat::RGBA8;
    }
}

class PackStore final : public IRFTexturePackBackend {
public:
    bool supportsFormat(rainfall::texpack::TexFormat format) override {
        return s_device && format != rainfall::texpack::TexFormat::Invalid &&
               s_device->supportsFormat(packFormat(format));
    }

    bool canGenerateMips(rainfall::texpack::TexFormat format) override {
        return format == rainfall::texpack::TexFormat::Rgba8;
    }

    void* createTexture(const rainfall::PackTexUpload& upload) override {
        if (!s_device || !upload.levelCount)
            return nullptr;
        const stratus::TextureFormat format = packFormat(upload.format);
        const uint32_t width = upload.levelWidth[0];
        const uint32_t height = upload.levelHeight[0];
        std::vector<std::byte> pixels;
        uint32_t used = 0;
        for (; used < upload.levelCount; used++) {
            const size_t bytes = stratus::textureBytes(format, std::max(1u, width >> used),
                                                       std::max(1u, height >> used));
            if (upload.levelSize[used] < bytes)
                break;
            const auto* data = reinterpret_cast<const std::byte*>(upload.levelData[used]);
            pixels.insert(pixels.end(), data, data + bytes);
            if (upload.generateMips) {
                used++;
                break;
            }
        }
        if (!used)
            return nullptr;
        return toPointer(s_device->createTexture(
            {.format = format,
             .width = width,
             .height = height,
             .data = pixels,
             .mipLevels = upload.generateMips ? upload.totalLevels : used,
             .generateMipmaps = upload.generateMips && upload.totalLevels > 1}));
    }

    void releaseTexture(void* texture) override {
        if (texture)
            retire(toTexture(texture));
    }
};

PackStore s_packStore;

}  // namespace

IRFTexturePackBackend* texturePackStore() {
    return &s_packStore;
}

void resourcesInit(stratus::Device& device) {
    s_device = &device;
    constexpr uint32_t kOpaqueBlack = 0xFF000000;
    s_black = device.createTexture(
        {.width = 1, .height = 1, .data = std::as_bytes(std::span(&kOpaqueBlack, 1))});

    rainfall::texturecache::Callbacks callbacks = {};
    callbacks.efbLookup = efbLookup;
    callbacks.efbIsKnownDest = efbIsKnownDest;
    callbacks.efbInvalidateRange = efbInvalidateRange;
    callbacks.textureCreate = createMipmappedTexture;
    callbacks.textureCreateExplicit = createTexture;
    callbacks.textureCreateFmt = createFormattedTexture;
    callbacks.textureCreateExplicitFmt = createExplicitFormattedTexture;
    callbacks.paletteIndexSupported = 1;
    callbacks.textureDestroy = [](void* texture) {
        if (texture)
            retire(toTexture(texture));
    };
    g_rfTextureCache.init(callbacks, reinterpret_cast<rainfall::PaletteEntry*>(g_palettes));
}

void resourcesShutdown() {
    g_rfTextureCache.destroyAll();
    g_rfTextureCache.flushDeferred(true);
    g_rfTextureCache.init({}, nullptr);
    {
        const std::lock_guard lock(s_efbMutex);
        for (const auto& [destPtr, target] : s_efbTargets)
            g_rfTextureCache.untrackExternalRange(reinterpret_cast<const void*>(destPtr), 1);
        s_efbTargets.clear();
    }
    const std::lock_guard lock(s_retiredMutex);
    s_retired.clear();
    s_expired.clear();
    s_samplers.clear();
    s_black = {};
    s_device = nullptr;
}

stratus::SamplerHandle samplerFor(const rainfall::gpu::TexBinding& binding, float drawLodBias,
                                  bool smallEfbLod, bool clampToEdge) {
    const rainfall::gpu::SamplerParams params = rainfall::gpu::computeSamplerParams(
        binding, drawLodBias, smallEfbLod, rainfall::renderer::getGameWidth(), clampToEdge,
        binding.texture);

    stratus::SamplerDesc desc;
    desc.minFilter = (params.minFilter & kLinearMinFilterBit) ? stratus::Filter::Linear :
                                                                stratus::Filter::Nearest;
    desc.magFilter = params.magFilter ? stratus::Filter::Linear : stratus::Filter::Nearest;
    desc.addressU = addressMode(params.wrapS);
    desc.addressV = addressMode(params.wrapT);
    desc.mipFilter = params.minFilter >= kFirstLinearMipFilter ? stratus::Filter::Linear :
                                                                 stratus::Filter::Nearest;
    desc.maxAnisotropy = static_cast<float>(1 << std::min<int>(params.maxAniso, kMaxAnisoShift));
    desc.lodBias = params.lodBias;
    desc.minLod = params.minLOD;
    desc.maxLod =
        params.minFilter >= kFirstMipFilter ? std::max(params.minLOD, params.maxLOD) : 0.0f;

    struct Key {
        float lodBias;
        float minLod;
        float maxLod;
        float anisotropy;
        uint32_t modes;
    } key = {desc.lodBias, desc.minLod, desc.maxLod, desc.maxAnisotropy,
             static_cast<uint32_t>(desc.minFilter) | static_cast<uint32_t>(desc.magFilter) << 1 |
                 static_cast<uint32_t>(desc.addressU) << 8 |
                 static_cast<uint32_t>(desc.addressV) << 24 |
                 static_cast<uint32_t>(desc.mipFilter) << 16};
    const uint64_t hash = rainfall::gpu::hashBytes64(&key, sizeof(key), 0);
    auto found = s_samplers.find(hash);
    if (found == s_samplers.end())
        found = s_samplers.emplace(hash, s_device->createSampler(desc)).first;
    return found->second;
}

void* resolveTexture(const rainfall::gpu::FrameData& frame,
                     const rainfall::gpu::TexBinding& binding, bool* clampToEdge) {
    *clampToEdge = false;
    if (binding.sourceData) {
        if (void* copied = efbLookup(binding.sourceData, binding.width, binding.height)) {
            *clampToEdge = true;
            return copied;
        }
    }
    if (binding.texture)
        return binding.texture;
    if (!binding.sourceData || binding.width == 0 || binding.height == 0 ||
        binding.width > kMaxTextureSize || binding.height > kMaxTextureSize)
        return nullptr;
    bool isEfb = false;
    void* decoded = rainfall::frame::decodeTexBinding(&frame, binding, &isEfb);
    *clampToEdge = isEfb;
    return decoded;
}

stratus::TextureHandle efbTarget(const void* destPtr, uint32_t width, uint32_t height) {
    const std::lock_guard lock(s_efbMutex);
    const auto [entry, added] = s_efbTargets.try_emplace(reinterpret_cast<uintptr_t>(destPtr));
    if (added)
        g_rfTextureCache.trackExternalRange(destPtr, 1);
    EfbTarget& target = entry->second;
    stratus::TextureHandle& sized = target.sizes[static_cast<uint64_t>(height) << 32 | width];
    if (!sized)
        sized = s_device->createTexture({.width = width, .height = height, .renderTarget = true});
    target.texture = sized;
    target.width = width;
    target.height = height;
    return sized;
}

void efbNoteDepthCopy(const void* destPtr, bool depthCopy) {
    const std::lock_guard lock(s_efbMutex);
    const auto found = s_efbTargets.find(reinterpret_cast<uintptr_t>(destPtr));
    if (found != s_efbTargets.end())
        found->second.depthCopy = depthCopy;
}

void efbNoteCtfCopy(const void* destPtr, bool ctfCopy) {
    const std::lock_guard lock(s_efbMutex);
    const auto found = s_efbTargets.find(reinterpret_cast<uintptr_t>(destPtr));
    if (found != s_efbTargets.end())
        found->second.ctfCopy = ctfCopy;
}

bool efbIsColorCopyDest(const void* destPtr) {
    const std::lock_guard lock(s_efbMutex);
    const auto found = s_efbTargets.find(reinterpret_cast<uintptr_t>(destPtr));
    return found != s_efbTargets.end() && !found->second.depthCopy && !found->second.ctfCopy;
}

stratus::TextureHandle efbTexture(const void* destPtr) {
    const std::lock_guard lock(s_efbMutex);
    const auto found = s_efbTargets.find(reinterpret_cast<uintptr_t>(destPtr));
    return found == s_efbTargets.end() ? stratus::TextureHandle{} : found->second.texture;
}

void efbTrimSizes() {
    const std::lock_guard lock(s_efbMutex);
    for (auto& [destPtr, target] : s_efbTargets) {
        std::erase_if(target.sizes, [&target](const auto& sized) {
            if (sized.second.id == target.texture.id)
                return false;
            retire(sized.second);
            return true;
        });
    }
}

void efbCollectRetired() {
    const std::lock_guard lock(s_retiredMutex);
    for (const stratus::TextureHandle texture : s_expired)
        s_device->destroy(texture);
    s_expired.clear();
    s_expired.swap(s_retired);
}

}  // namespace rainfall::stratusgpu
