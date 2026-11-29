#include "rainfall/render/backend.h"
#include "dolphin/gx.h"
#include "rainfall/render/gx_internal/internal.h"
#include "rainfall/render/texture/texture_cache.h"
#include "rainfall/render/gpu/pipeline_cache.h"
#include "backend_deko3d_internal.h"
#include "backend_deko3d.h"
#include "deko3d_context.h"
#include "rainfall/render/common/shader_gen_glsl.h"
#include "rainfall/render/common/shader_gen_common.h"
#include "rainfall/render/common/efb_copy_policy.h"
#include "rainfall/render/common/efb_dest_table.h"
#include "rainfall/render/common/gx_render_maps.h"
#include "rainfall/render/common/sampler_cache_key.h"
#include "rainfall/render/common/uniform_matrix_pack.h"

#include <cmath>
#include <cstddef>
#include <mutex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <unordered_map>
#include <vector>
#include <new>

namespace rainfall::deko3d {
bool shaderGetOrCreate(u64 hash,
                                          const shader::Config* config,
                                          DkShader* outVS, DkShader* outFS,
                                          u32* outNumSamplers);
} // namespace rainfall::deko3d


extern void deko3dShaderInit(DkDevice device, DkMemBlock* outCodeMemBlock,
                             uint32_t* outCodeMemOffset);

static constexpr u32 kBindDrawUniforms = 0;
static constexpr u32 kBindStateUniforms = 1;
static constexpr u32 kBindBoneUniforms = 2;
static constexpr u32 kBindFSUniforms = 0; /* fragment stage */
static constexpr u32 kBindFSPaletteUniforms = 1;
static constexpr u32 kBindFSSamplers = RF_SHADER_GEN_DEKO3D_FS_SAMPLER_BINDING_BASE;

namespace rainfall::deko {
struct Pipeline {
    DkShader vs;
    DkShader fs;
    DkRasterizerState rasterizer;
    DkBlendState blend;
    DkDepthStencilState depthStencil;
    DkColorState colorState;
    DkColorWriteState colorWrite;
    DkPrimitive primitiveType;
};
} // namespace rainfall::deko

namespace rainfall::gpu {
void switchPipelineCacheDeko3d(u64 newSourceHash) {
    g_rfPipelineCache.switchCache(newSourceHash);
}
} // namespace rainfall::gpu


static std::unordered_map<u64, u32> s_samplerCache;
static std::mutex s_samplerCacheMutex;

static bool s_instancingEnabled = true;

namespace rainfall::deko {
struct StateCache {
    bool initialized;
    const rainfall::deko::Pipeline* pipeline;
    DkGpuAddr vertexAddr;
    u32 vertexSize;
    DkViewport viewport;
    DkScissor scissor;
    bool viewportSet;
    bool scissorSet;
    u32 drawRangeOff;
    u32 stateRangeOff;
    u32 boneRangeOff;
    u32 fragRangeOff;
    u32 fragPaletteRangeOff;
    u32 instanceCount;
    u8 numTexBindings;
    u32 texBindingsOffset;
};
} // namespace rainfall::deko

static rainfall::deko::StateCache s_stateCache = {};

namespace rainfall::deko {
struct UniformRingBuffer {
    DkMemBlock block = nullptr;
    u8* mapped = nullptr;
    u32 capacity = 0;
    u32 cursor = 0;
    DkFence fence = {};
    bool fenceValid = false;
};
} // namespace rainfall::deko

static rainfall::deko::UniformRingBuffer s_drawUniformStream = {};
static rainfall::deko::UniformRingBuffer s_stateUniformStream = {};
static rainfall::deko::UniformRingBuffer s_boneUniformStream = {};
static rainfall::deko::UniformRingBuffer s_fragUniformStream = {};
static rainfall::deko::UniformRingBuffer s_fragPaletteUniformStream = {};
static std::vector<u32> s_prepDrawRangeOff;
static std::vector<u32> s_prepStateRangeOff;
static std::vector<u32> s_prepBoneRangeOff;
static std::vector<u32> s_prepFragRangeOff;
static std::vector<u32> s_prepFragPaletteRangeOff;
static bool s_uniformStreamsPrepared = false;
static u32 s_uniformBufferOffsetAlign = DK_UNIFORM_BUF_ALIGNMENT;

static rainfall::gpu::TexBinding s_flushTexBindings[8] = {};
static u8 s_flushNumTexBindings = 0;
static u32 s_flushTexBindingsOffset = RF_GPU_TEXBINDINGS_OFFSET_NONE;
static bool s_flushTexCacheValid = false;
static DkResHandle s_flushBoundTextures[8] = {};
static u32 s_flushBoundSamplers[8] = {};

static u32 s_whiteTextureIndex = 0;
static u32 s_defaultSamplerIndex = 0;
static u32 s_imageDescUsed = 1; /* slot 0 = white texture */
static u32 s_samplerDescUsed = 1;

static DkShader s_bootstrapVS = {};
static DkShader s_bootstrapFS = {};
static rainfall::deko::Pipeline* s_bootstrapPipelineTriList = nullptr;
static rainfall::deko::Pipeline* s_bootstrapPipelineTriStrip = nullptr;
static rainfall::deko::Pipeline* s_bootstrapPipelineLineList = nullptr;
static rainfall::deko::Pipeline* s_bootstrapPipelineLineStrip = nullptr;
static rainfall::deko::Pipeline* s_bootstrapPipelinePoints = nullptr;

#define RF_DEKO3D_VERTEX_ATTRIB_COUNT 8

static DkVtxAttribState s_vertexAttribState[RF_DEKO3D_VERTEX_ATTRIB_COUNT];
static DkVtxBufferState s_vertexBufferState[1];
static bool s_vertexLayoutReady = false;

namespace rainfall::deko3d {
static inline u32 alignUpU32(u32 value, u32 alignment) {
    return (value + alignment - 1u) & ~(alignment - 1u);
}

void setInstancingAllowed(bool isAllowed) {
    s_instancingEnabled = isAllowed;
}

static void invalidateCachedDrawStateInternal() {
    s_stateCache = {};
}

void invalidateCachedDrawState(void) {
    rainfall::deko3d::invalidateCachedDrawStateInternal();
    s_flushTexCacheValid = false;
}

void invalidateFlushTextureCache(void) {
    s_flushTexCacheValid = false;
}

void invalidateRasterStateAfterPass(void) {
    if (s_stateCache.initialized) {
        s_stateCache.pipeline = nullptr;
    }
}

static void waitFence(DkFence* fence, bool* valid) {
    if (!fence || !valid || !*valid) {
        return;
    }
    dkFenceWait(fence, -1);
    *valid = false;
}

static void waitForUniformStreams(void) {
    rainfall::deko3d::waitFence(&s_drawUniformStream.fence, &s_drawUniformStream.fenceValid);
    rainfall::deko3d::waitFence(&s_stateUniformStream.fence, &s_stateUniformStream.fenceValid);
    rainfall::deko3d::waitFence(&s_boneUniformStream.fence, &s_boneUniformStream.fenceValid);
    rainfall::deko3d::waitFence(&s_fragUniformStream.fence, &s_fragUniformStream.fenceValid);
    rainfall::deko3d::waitFence(&s_fragPaletteUniformStream.fence,
                      &s_fragPaletteUniformStream.fenceValid);
}

static bool initUniformStream(deko::UniformRingBuffer* stream,
                                      deko::UniformStream which) {
    if (!stream) {
        return false;
    }
    DkMemBlock block = deko3dGetUniformMemBlock(which);
    if (!block) {
        return false;
    }
    stream->block = block;
    stream->mapped = static_cast<u8*>(dkMemBlockGetCpuAddr(block));
    stream->capacity = dkMemBlockGetSize(block);
    stream->cursor = 0;
    return stream->mapped != nullptr;
}

static void beginUniformStreamUpload(deko::UniformRingBuffer* stream) {
    if (!stream || !stream->block) {
        return;
    }
    rainfall::deko3d::waitFence(&stream->fence, &stream->fenceValid);
    stream->cursor = 0;
}

static void signalUniformStreamFence(DkCmdBuf cmdbuf,
                                             deko::UniformRingBuffer* stream) {
    if (!cmdbuf || !stream || !stream->block) {
        return;
    }
    memset(&stream->fence, 0, sizeof(stream->fence));
    dkCmdBufSignalFence(cmdbuf, &stream->fence, true);
    stream->fenceValid = true;
}

void signalUniformStreamFences(DkCmdBuf cmdbuf) {
    rainfall::deko3d::signalUniformStreamFence(cmdbuf, &s_drawUniformStream);
    rainfall::deko3d::signalUniformStreamFence(cmdbuf, &s_stateUniformStream);
    rainfall::deko3d::signalUniformStreamFence(cmdbuf, &s_boneUniformStream);
    rainfall::deko3d::signalUniformStreamFence(cmdbuf, &s_fragUniformStream);
    rainfall::deko3d::signalUniformStreamFence(cmdbuf, &s_fragPaletteUniformStream);
}

static u32 streamUpload(deko::UniformRingBuffer* stream, const void* data, u32 size,
                                u32 alignment) {
    if (!stream || !stream->mapped || !data || size == 0) {
        return 0;
    }

    u32 offset = rainfall::deko3d::alignUpU32(stream->cursor, alignment);
    if (offset + size > stream->capacity) {
        static bool s_loggedWrap = false;
        if (!s_loggedWrap) {
            s_loggedWrap = true;
            fprintf(stderr,
                    "[deko3d] uniform stream wrap (%u+%u > %u) - increase stream size\n",
                    offset, size, stream->capacity);
            fflush(stderr);
        }
        rainfall::deko3d::waitFence(&stream->fence, &stream->fenceValid);
        if (DkQueue queue = deko3dGetQueue()) {
            dkQueueWaitIdle(queue);
        }
        offset = 0;
        stream->cursor = 0;
    }

    memcpy(stream->mapped + offset, data, size);
    dkMemBlockFlushCpuCache(stream->block, offset, size);
    stream->cursor = offset + size;
    return offset;
}
} // namespace rainfall::deko3d


/* ── Texture / descriptor helpers ────────────────────────────────────── */
namespace rainfall::deko {
struct TextureSlot {
    rainfall::deko::GpuMem mem = RF_DEKO3D_GPU_MEM_EMPTY;
    DkImage image = {};
    DkImageLayout layout = {};
    u16 width = 0;
    u16 height = 0;
    u8 mipLevels = 1;
    bool valid = false;
};
} // namespace rainfall::deko

static std::vector<rainfall::deko::TextureSlot> s_textureSlots;
static std::mutex s_textureSlotsMutex;

static uintptr_t s_diagSeenEfbBindings[64] = {};
static u32 s_diagSeenEfbBindingCount = 0;

namespace rainfall::deko3d {
static void diagEfbBinding(const gpu::TexBinding* binding, u32 textureIndex,
                                   f32 lodBias, u8 minFilter, u8 magFilter) {
    if (!binding || !binding->sourceData || !textureIndex) {
        return;
    }
    const uintptr_t key = reinterpret_cast<uintptr_t>(binding->sourceData) ^
                          (static_cast<uintptr_t>(textureIndex) << 1);
    for (u32 i = 0; i < s_diagSeenEfbBindingCount; i++) {
        if (s_diagSeenEfbBindings[i] == key) {
            return;
        }
    }
    if (s_diagSeenEfbBindingCount < (sizeof(s_diagSeenEfbBindings) /
                                     sizeof(s_diagSeenEfbBindings[0]))) {
        s_diagSeenEfbBindings[s_diagSeenEfbBindingCount++] = key;
    }
    fprintf(stderr,
            "[deko3d-diag] EFB sample source=%p textureIndex=%u tex=%ux%u fmt=%u min=%u mag=%u lodBias=%0.2f\n",
            binding->sourceData, textureIndex, binding->width, binding->height,
            binding->format, minFilter, magFilter, lodBias);
    fflush(stderr);
}
} // namespace rainfall::deko3d


static std::vector<u32> s_deferredTextureDestroys;

namespace rainfall::deko3d {
static void queueTextureDestroy(u32 index) {
    if (!index) {
        return;
    }
    for (u32 queued : s_deferredTextureDestroys) {
        if (queued == index) {
            return;
        }
    }
    s_deferredTextureDestroys.push_back(index);
}

static DkImageDescriptor* imageDescCpu(u32 index) {
    DkMemBlock block = deko3dGetDescriptorMemBlock();
    if (!block) {
        return nullptr;
    }
    return reinterpret_cast<DkImageDescriptor*>(
        static_cast<u8*>(dkMemBlockGetCpuAddr(block)) + index * sizeof(DkImageDescriptor));
}

static DkSamplerDescriptor* samplerDescCpu(u32 index) {
    DkMemBlock block = deko3dGetDescriptorMemBlock();
    if (!block) {
        return nullptr;
    }
    const u32 imageBytes =
        deko3dGetImageDescriptorCount() * static_cast<u32>(sizeof(DkImageDescriptor));
    return reinterpret_cast<DkSamplerDescriptor*>(
        static_cast<u8*>(dkMemBlockGetCpuAddr(block)) + imageBytes +
        index * sizeof(DkSamplerDescriptor));
}

static bool writeImageDescriptor(u32 index, const DkImage* image) {
    DkImageDescriptor* desc = rainfall::deko3d::imageDescCpu(index);
    if (!desc || !image) {
        return false;
    }
    DkImageView view;
    dkImageViewDefaults(&view, image);
    dkImageDescriptorInitialize(desc, &view, false, false);
    dkMemBlockFlushCpuCache(deko3dGetDescriptorMemBlock(),
                           index * static_cast<u32>(sizeof(DkImageDescriptor)),
                           static_cast<u32>(sizeof(DkImageDescriptor)));
    if (index + 1 > s_imageDescUsed) {
        s_imageDescUsed = index + 1;
    }
    return true;
}

static bool writeSamplerDescriptor(u32 index, const DkSampler* sampler) {
    DkSamplerDescriptor* desc = rainfall::deko3d::samplerDescCpu(index);
    if (!desc || !sampler) {
        return false;
    }
    dkSamplerDescriptorInitialize(desc, sampler);
    const u32 imageBytes =
        deko3dGetImageDescriptorCount() * static_cast<u32>(sizeof(DkImageDescriptor));
    dkMemBlockFlushCpuCache(deko3dGetDescriptorMemBlock(),
                           imageBytes + index * static_cast<u32>(sizeof(DkSamplerDescriptor)),
                           static_cast<u32>(sizeof(DkSamplerDescriptor)));
    if (index + 1 > s_samplerDescUsed) {
        s_samplerDescUsed = index + 1;
    }
    return true;
}

static u32 allocImageIndex(void) {
    std::lock_guard<std::mutex> lock(s_textureSlotsMutex);
    /* Index 0 is the null texture handle (gpu::Handle 0 == failure / unbound). */
    if (s_textureSlots.empty()) {
        s_textureSlots.resize(1);
    }
    for (u32 i = 1; i < s_textureSlots.size(); i++) {
        if (!s_textureSlots[i].valid) {
            return i;
        }
    }
    if (s_textureSlots.size() >= deko3dGetImageDescriptorCount()) {
        return 0;
    }
    s_textureSlots.resize(s_textureSlots.size() + 1);
    return static_cast<u32>(s_textureSlots.size() - 1);
}

static u32 computeMipLevels(u32 w, u32 h, int requested) {
    if (requested <= 1) {
        return 1;
    }
    u32 dim = (w < h) ? w : h;
    u32 levels = 1;
    while (dim > 1 && static_cast<int>(levels) < requested) {
        dim /= 2;
        levels++;
    }
    return levels;
}
} // namespace rainfall::deko3d


constexpr u32 kTexStagingSize = 16u * 1024u * 1024u;
constexpr u32 kTexStagingAlign = 512u;
constexpr u32 kTexMaxMipLevels = 16u;

static DkMemBlock s_texStagingBlock = nullptr;
static u8* s_texStagingCpu = nullptr;
static u32 s_texStagingCursor = 0;

namespace rainfall::deko3d {
static bool texStagingInit(void) {
    if (s_texStagingBlock) {
        return s_texStagingCpu != nullptr;
    }
    s_texStagingBlock = deko3dCreateMemBlock(
        kTexStagingSize, DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached,
        "texture staging");
    if (!s_texStagingBlock) {
        return false;
    }
    s_texStagingCpu = static_cast<u8*>(dkMemBlockGetCpuAddr(s_texStagingBlock));
    s_texStagingCursor = 0;
    return s_texStagingCpu != nullptr;
}

void textureStagingReset(void) { s_texStagingCursor = 0; }

static void texStagingRecycle(void) {
    DkCmdBuf cmdbuf = deko3dGetCmdBuf();
    DkQueue queue = deko3dGetQueue();
    if (cmdbuf && queue) {
        DkCmdList list = dkCmdBufFinishList(cmdbuf);
        if (list) {
            dkQueueSubmitCommands(queue, list);
        }
        dkQueueWaitIdle(queue);
        deko3dResetCmdBuf();
    }
    s_texStagingCursor = 0;
}
} // namespace rainfall::deko3d


namespace {
 struct TexMipLevel {
    u32 offset;
    u16 width;
    u16 height;
}; 
}

namespace rainfall::deko3d {
/* Lay out a linear mip chain and return its total size. */
static u32 buildMipTable(u16 width, u16 height, u32 mipLevels,
                                 TexMipLevel* levels) {
    u32 offset = 0;
    for (u32 i = 0; i < mipLevels; i++) {
        levels[i].offset = offset;
        levels[i].width = width;
        levels[i].height = height;
        offset = rainfall::deko3d::alignUpU32(
            offset + static_cast<u32>(width) * static_cast<u32>(height) * 4u, kTexStagingAlign);
        width = (width > 1) ? static_cast<u16>(width >> 1) : 1;
        height = (height > 1) ? static_cast<u16>(height >> 1) : 1;
    }
    return offset;
}

static void downsampleRgba(const u8* src, u32 srcW, u32 srcH, u8* dst, u32 dstW,
                                   u32 dstH) {
    for (u32 y = 0; y < dstH; y++) {
        const u32 sy0 = (y * 2u < srcH) ? y * 2u : srcH - 1u;
        const u32 sy1 = (sy0 + 1u < srcH) ? sy0 + 1u : sy0;
        const u8* row0 = src + sy0 * srcW * 4u;
        const u8* row1 = src + sy1 * srcW * 4u;
        u8* out = dst + y * dstW * 4u;
        for (u32 x = 0; x < dstW; x++) {
            const u32 x0 = (x * 2u < srcW) ? x * 2u : srcW - 1u;
            const u32 x1 = (x0 + 1u < srcW) ? x0 + 1u : x0;
            const u32 sx0 = x0 * 4u;
            const u32 sx1 = x1 * 4u;
            for (u32 c = 0; c < 4; c++) {
                out[x * 4u + c] = static_cast<u8>(
                    (static_cast<u32>(row0[sx0 + c]) + row0[sx1 + c] + row1[sx0 + c] +
                     row1[sx1 + c] + 2u) >> 2);
            }
        }
    }
}
} // namespace rainfall::deko3d


namespace {
 struct PendingTexUpload {
    u32 textureIndex;
    u8* transfer; /* level 0 followed by room for the generated/authored mip chain */
    u16 width;
    u16 height;
    u8 mipLevels;
    bool generateMips; /* false when transfer already holds authored levels */
}; 
}
static std::vector<PendingTexUpload> s_pendingTexUploads;
static std::mutex s_pendingTexUploadsMutex;

namespace rainfall::deko3d {
static bool textureHasPendingUpload(u32 texIndex) {
    std::lock_guard<std::mutex> lock(s_pendingTexUploadsMutex);
    for (const auto& pending : s_pendingTexUploads) {
        if (pending.textureIndex == texIndex) {
            return true;
        }
    }
    return false;
}

static void textureDropPendingUpload(u32 texIndex) {
    std::lock_guard<std::mutex> lock(s_pendingTexUploadsMutex);
    for (size_t i = 0; i < s_pendingTexUploads.size();) {
        if (s_pendingTexUploads[i].textureIndex == texIndex) {
            free(s_pendingTexUploads[i].transfer);
            s_pendingTexUploads[i] = s_pendingTexUploads.back();
            s_pendingTexUploads.pop_back();
        } else {
            i++;
        }
    }
}

static void textureFlushUploadsInternal(void) {
    std::vector<PendingTexUpload> batch;
    {
        std::lock_guard<std::mutex> lock(s_pendingTexUploadsMutex);
        if (s_pendingTexUploads.empty()) {
            return;
        }
        batch.swap(s_pendingTexUploads);
    }

    DkCmdBuf cmdbuf = deko3dGetCmdBuf();
    if (!cmdbuf || !rainfall::deko3d::texStagingInit()) {
        std::lock_guard<std::mutex> lock(s_pendingTexUploadsMutex);
        s_pendingTexUploads.insert(s_pendingTexUploads.begin(), batch.begin(), batch.end());
        return;
    }

    const DkGpuAddr stagingBase = dkMemBlockGetGpuAddr(s_texStagingBlock);

    for (auto& p : batch) {
        DkImage image = {};
        bool live = false;
        {
            std::lock_guard<std::mutex> lock(s_textureSlotsMutex);
            if (p.textureIndex < s_textureSlots.size() &&
                s_textureSlots[p.textureIndex].valid) {
                image = s_textureSlots[p.textureIndex].image;
                live = true;
            }
        }
        if (!live) {
            free(p.transfer);
            continue;
        }

        TexMipLevel levels[kTexMaxMipLevels];
        rainfall::deko3d::buildMipTable(p.width, p.height, p.mipLevels, levels);

        if (p.generateMips) {
            for (u32 i = 1; i < p.mipLevels; i++) {
                rainfall::deko3d::downsampleRgba(p.transfer + levels[i - 1].offset, levels[i - 1].width,
                                       levels[i - 1].height, p.transfer + levels[i].offset,
                                       levels[i].width, levels[i].height);
            }
        }

        for (u32 i = 0; i < p.mipLevels; i++) {
            const u32 levelBytes =
                static_cast<u32>(levels[i].width) * static_cast<u32>(levels[i].height) * 4u;
            if (levelBytes > kTexStagingSize) {
                fprintf(stderr, "[deko3d] texture mip %u %ux%u too large to stage (%u KiB)\n", i,
                        levels[i].width, levels[i].height, levelBytes >> 10);
                break;
            }
            if (s_texStagingCursor + levelBytes > kTexStagingSize) {
                rainfall::deko3d::texStagingRecycle();
            }

            const u32 base = s_texStagingCursor;
            memcpy(s_texStagingCpu + base, p.transfer + levels[i].offset, levelBytes);
            dkMemBlockFlushCpuCache(s_texStagingBlock, base, levelBytes);
            s_texStagingCursor = rainfall::deko3d::alignUpU32(base + levelBytes, kTexStagingAlign);

            DkImageView view;
            dkImageViewDefaults(&view, &image);
            view.mipLevelOffset = static_cast<u8>(i);
            view.mipLevelCount = 1;

            DkCopyBuf src = {};
            src.addr = stagingBase + base;
            /* rowLength is pitch in bytes; 0 = tightly packed width*bpp. */
            src.rowLength = 0;
            src.imageHeight = 0;

            DkImageRect rect = rainfall::deko3d::dkImageRect2D(0, 0, levels[i].width, levels[i].height);
            dkCmdBufCopyBufferToImage(cmdbuf, &src, &view, &rect, 0);
        }

        rainfall::deko3d::writeImageDescriptor(p.textureIndex, &image);
        free(p.transfer);
    }

    /* Copy engine writes must be visible to texture fetches in later draws. */
    dkCmdBufBarrier(cmdbuf, DkBarrier_None,
                    DkInvalidateFlags_Image | DkInvalidateFlags_Descriptors);
}

static u32 textureCreateInternal(u16 width, u16 height, const u8* rgbaData,
                                         int numLevels) {
    if (!rgbaData || width == 0 || height == 0) {
        return 0;
    }
    if (numLevels < 1) {
        numLevels = 1;
    }

    DkDevice device = deko3dGetDevice();
    if (!device) {
        return 0;
    }

    u32 mipLevels = rainfall::deko3d::computeMipLevels(width, height, numLevels);
    if (mipLevels > kTexMaxMipLevels) {
        mipLevels = kTexMaxMipLevels;
    }

    DkImageLayoutMaker maker;
    dkImageLayoutMakerDefaults(&maker, device);
    maker.format = DkImageFormat_RGBA8_Unorm;
    maker.dimensions[0] = width;
    maker.dimensions[1] = height;
    maker.mipLevels = mipLevels;

    DkImageLayout layout;
    dkImageLayoutInitialize(&layout, &maker);

    const u32 size = static_cast<u32>(dkImageLayoutGetSize(&layout));
    const u32 align = dkImageLayoutGetAlignment(&layout);

    deko::GpuMem mem = RF_DEKO3D_GPU_MEM_EMPTY;
    if (!deko3dGpuMemAlloc(&mem, size, align,
                           DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached |
                               DkMemBlockFlags_Image)) {
        return 0;
    }

    /* Staging scratch holds level 0 plus the mip chain generated at flush time. */
    TexMipLevel levels[kTexMaxMipLevels];
    const u32 chainBytes = rainfall::deko3d::buildMipTable(width, height, mipLevels, levels);
    u8* copy = static_cast<u8*>(malloc(chainBytes));
    if (!copy) {
        deko3dGpuMemFree(&mem);
        return 0;
    }
    memcpy(copy, rgbaData, static_cast<u32>(width) * static_cast<u32>(height) * 4u);

    u32 index = rainfall::deko3d::allocImageIndex();
    if (!index) {
        free(copy);
        deko3dGpuMemFree(&mem);
        return 0;
    }
    rainfall::deko3d::textureDropPendingUpload(index);

    DkImage image;
    dkImageInitialize(&image, &layout, mem.block, mem.offset);

    {
        std::lock_guard<std::mutex> lock(s_textureSlotsMutex);
        if (index >= s_textureSlots.size()) {
            s_textureSlots.resize(index + 1);
        }
        deko::TextureSlot& slot = s_textureSlots[index];
        deko3dGpuMemFree(&slot.mem);
        slot.mem = mem;
        slot.image = image;
        slot.layout = layout;
        slot.width = width;
        slot.height = height;
        slot.mipLevels = static_cast<u8>(mipLevels);
        slot.valid = true;
    }

    PendingTexUpload pending = {};
    pending.textureIndex = index;
    pending.width = width;
    pending.height = height;
    pending.mipLevels = static_cast<u8>(mipLevels);
    pending.transfer = copy;
    pending.generateMips = (mipLevels > 1);
    {
        std::lock_guard<std::mutex> lock(s_pendingTexUploadsMutex);
        s_pendingTexUploads.push_back(pending);
    }

    rainfall::deko3d::writeImageDescriptor(index, &image);
    return index;
}

static u32 textureCreateExplicitInternal(u16 width, u16 height, int numLevels,
                                                 const u8* const* mipData) {
    if (!mipData || width == 0 || height == 0 || numLevels < 1) {
        return 0;
    }
    if (!mipData[0]) {
        return 0;
    }

    DkDevice device = deko3dGetDevice();
    if (!device) {
        return 0;
    }

    u32 mipLevels = rainfall::deko3d::computeMipLevels(width, height, numLevels);
    if (mipLevels > kTexMaxMipLevels) {
        mipLevels = kTexMaxMipLevels;
    }

    DkImageLayoutMaker maker;
    dkImageLayoutMakerDefaults(&maker, device);
    maker.format = DkImageFormat_RGBA8_Unorm;
    maker.dimensions[0] = width;
    maker.dimensions[1] = height;
    maker.mipLevels = mipLevels;

    DkImageLayout layout;
    dkImageLayoutInitialize(&layout, &maker);

    const u32 size = static_cast<u32>(dkImageLayoutGetSize(&layout));
    const u32 align = dkImageLayoutGetAlignment(&layout);

    deko::GpuMem mem = RF_DEKO3D_GPU_MEM_EMPTY;
    if (!deko3dGpuMemAlloc(&mem, size, align,
                           DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached |
                               DkMemBlockFlags_Image)) {
        return 0;
    }

    TexMipLevel levels[kTexMaxMipLevels];
    const u32 chainBytes = rainfall::deko3d::buildMipTable(width, height, mipLevels, levels);
    u8* copy = static_cast<u8*>(malloc(chainBytes));
    if (!copy) {
        deko3dGpuMemFree(&mem);
        return 0;
    }
    memset(copy, 0, chainBytes);
    for (u32 i = 0; i < mipLevels; i++) {
        if (!mipData[i]) {
            continue;
        }
        const u32 levelBytes =
            static_cast<u32>(levels[i].width) * static_cast<u32>(levels[i].height) * 4u;
        memcpy(copy + levels[i].offset, mipData[i], levelBytes);
    }

    u32 index = rainfall::deko3d::allocImageIndex();
    if (!index) {
        free(copy);
        deko3dGpuMemFree(&mem);
        return 0;
    }
    rainfall::deko3d::textureDropPendingUpload(index);

    DkImage image;
    dkImageInitialize(&image, &layout, mem.block, mem.offset);

    {
        std::lock_guard<std::mutex> lock(s_textureSlotsMutex);
        if (index >= s_textureSlots.size()) {
            s_textureSlots.resize(index + 1);
        }
        deko::TextureSlot& slot = s_textureSlots[index];
        deko3dGpuMemFree(&slot.mem);
        slot.mem = mem;
        slot.image = image;
        slot.layout = layout;
        slot.width = width;
        slot.height = height;
        slot.mipLevels = static_cast<u8>(mipLevels);
        slot.valid = true;
    }

    PendingTexUpload pending = {};
    pending.textureIndex = index;
    pending.width = width;
    pending.height = height;
    pending.mipLevels = static_cast<u8>(mipLevels);
    pending.transfer = copy;
    pending.generateMips = false;
    {
        std::lock_guard<std::mutex> lock(s_pendingTexUploadsMutex);
        s_pendingTexUploads.push_back(pending);
    }

    rainfall::deko3d::writeImageDescriptor(index, &image);
    return index;
}
} // namespace rainfall::deko3d


static DkBlendFactor gxToDkBlendFactor(u8 gxFactor, bool isSrcFactor) {
    switch (rainfall::gx::resolveBlendFactor(gxFactor, isSrcFactor ? 1 : 0)) {
        case rainfall::gpu::BlendFactor::Zero: return DkBlendFactor_Zero;
        case rainfall::gpu::BlendFactor::One: return DkBlendFactor_One;
        case rainfall::gpu::BlendFactor::SrcColor: return DkBlendFactor_SrcColor;
        case rainfall::gpu::BlendFactor::InvSrcColor: return DkBlendFactor_InvSrcColor;
        case rainfall::gpu::BlendFactor::DstColor: return DkBlendFactor_DstColor;
        case rainfall::gpu::BlendFactor::InvDstColor: return DkBlendFactor_InvDstColor;
        case rainfall::gpu::BlendFactor::SrcAlpha: return DkBlendFactor_SrcAlpha;
        case rainfall::gpu::BlendFactor::InvSrcAlpha: return DkBlendFactor_InvSrcAlpha;
        case rainfall::gpu::BlendFactor::DstAlpha: return DkBlendFactor_DstAlpha;
        case rainfall::gpu::BlendFactor::InvDstAlpha: return DkBlendFactor_InvDstAlpha;
        default: return DkBlendFactor_One;
    }
}

static DkCompareOp gxToDkCompareOp(u8 gxFunc) {
    switch (rainfall::gx::resolveCompareOp(gxFunc)) {
        case rainfall::gpu::CompareOp::Never: return DkCompareOp_Never;
        case rainfall::gpu::CompareOp::Less: return DkCompareOp_Less;
        case rainfall::gpu::CompareOp::Equal: return DkCompareOp_Equal;
        case rainfall::gpu::CompareOp::Lequal: return DkCompareOp_Lequal;
        case rainfall::gpu::CompareOp::Greater: return DkCompareOp_Greater;
        case rainfall::gpu::CompareOp::Nequal: return DkCompareOp_NotEqual;
        case rainfall::gpu::CompareOp::Gequal: return DkCompareOp_Gequal;
        case rainfall::gpu::CompareOp::Always: return DkCompareOp_Always;
        default: return DkCompareOp_Lequal;
    }
}

static void gxToDkCullFace(u8 gxCull, DkFace& outFace, bool& outEnabled) {
    rainfall::gx::CullState c = rainfall::gx::resolveCull(gxCull);
    outEnabled = c.enabled != 0;
    if (!c.enabled)
        outFace = DkFace_None;
    else
        outFace = c.cullFront ? DkFace_Front : DkFace_Back;
}

static DkWrapMode gxToDkWrap(u8 gxWrap) {
    switch (rainfall::gx::resolveWrap(gxWrap)) {
        case rainfall::gpu::WrapMode::Clamp: return DkWrapMode_ClampToEdge;
        case rainfall::gpu::WrapMode::Repeat: return DkWrapMode_Repeat;
        case rainfall::gpu::WrapMode::Mirror: return DkWrapMode_MirroredRepeat;
        default: return DkWrapMode_Repeat;
    }
}

static DkFilter gxToDkFilter(u8 gxFilter) {
    return rainfall::gx::filterIsNearest(gxFilter) ? DkFilter_Nearest : DkFilter_Linear;
}

static DkPrimitive gxPrimToDk(u8 primType) {
    switch (rainfall::gx::resolvePrim(primType)) {
        case rainfall::gpu::PrimType::Triangles: return DkPrimitive_Triangles;
        case rainfall::gpu::PrimType::Tristrip: return DkPrimitive_TriangleStrip;
        case rainfall::gpu::PrimType::Lines: return DkPrimitive_Lines;
        case rainfall::gpu::PrimType::Linestrip: return DkPrimitive_LineStrip;
        case rainfall::gpu::PrimType::Points: return DkPrimitive_Points;
        default: return DkPrimitive_Triangles;
    }
}

static rainfall::deko::Pipeline* createPipelineWithState(const DkShader& vs, const DkShader& fs,
                                                 DkPrimitive primType,
                                                 const rainfall::gpu::RenderState* state) {
    rainfall::deko::Pipeline* p = new rainfall::deko::Pipeline();
    memset(p, 0, sizeof(*p));
    p->vs = vs;
    p->fs = fs;
    p->primitiveType = primType;

    dkRasterizerStateDefaults(&p->rasterizer);
    dkBlendStateDefaults(&p->blend);
    dkDepthStencilStateDefaults(&p->depthStencil);
    dkColorStateDefaults(&p->colorState);
    dkColorWriteStateDefaults(&p->colorWrite);

    p->rasterizer.frontFace = DkFrontFace_CW;

    bool cullEnabled = false;
    DkFace cullFace = DkFace_Back;
    if (state) {
        gxToDkCullFace(state->cullMode, cullFace, cullEnabled);
    }
    if (primType != DkPrimitive_Triangles && primType != DkPrimitive_TriangleStrip) {
        cullEnabled = false;
    }
    p->rasterizer.cullMode = cullEnabled ? cullFace : DkFace_None;

    p->rasterizer.depthClampEnable =
        (state && state->depthClip == 0) ? true : false;

    if (state && state->depthTest) {
        p->depthStencil.depthTestEnable = true;
        p->depthStencil.depthWriteEnable = (state->depthWrite != 0);
        p->depthStencil.depthCompareOp = gxToDkCompareOp(state->depthFunc);
    } else {
        p->depthStencil.depthTestEnable = false;
        p->depthStencil.depthWriteEnable = false;
        p->depthStencil.depthCompareOp = DkCompareOp_Always;
    }

    dkColorStateSetBlendEnable(&p->colorState, 0, false);
    if (state) {
        switch (state->blendMode) {
            case 1:
                dkColorStateSetBlendEnable(&p->colorState, 0, true);
                dkBlendStateSetFactors(&p->blend,
                                       gxToDkBlendFactor(state->srcFactor, true),
                                       gxToDkBlendFactor(state->dstFactor, false),
                                       gxToDkBlendFactor(state->srcFactor, true),
                                       gxToDkBlendFactor(state->dstFactor, false));
                break;
            case 2: {
                dkColorStateSetBlendEnable(&p->colorState, 0, true);
                DkBlendFactor src = DkBlendFactor_One;
                DkBlendFactor dst = DkBlendFactor_Zero;
                switch (state->logicOp) {
                    case 0:  src = DkBlendFactor_Zero; dst = DkBlendFactor_Zero; break;
                    case 1:  src = DkBlendFactor_DstColor; dst = DkBlendFactor_Zero; break;
                    case 3:  src = DkBlendFactor_One; dst = DkBlendFactor_Zero; break;
                    case 4:  src = DkBlendFactor_Zero; dst = DkBlendFactor_One; break;
                    case 5:  src = DkBlendFactor_InvDstColor; dst = DkBlendFactor_Zero; break;
                    case 7:  src = DkBlendFactor_One; dst = DkBlendFactor_One; break;
                    default: src = DkBlendFactor_One; dst = DkBlendFactor_Zero; break;
                }
                dkBlendStateSetFactors(&p->blend, src, dst, src, dst);
                break;
            }
            case 3:
                dkColorStateSetBlendEnable(&p->colorState, 0, true);
                dkBlendStateSetOps(&p->blend, DkBlendOp_RevSub, DkBlendOp_RevSub);
                dkBlendStateSetFactors(&p->blend, DkBlendFactor_One, DkBlendFactor_One,
                                       DkBlendFactor_One, DkBlendFactor_One);
                break;
            default:
                dkBlendStateSetFactors(&p->blend, DkBlendFactor_One, DkBlendFactor_Zero,
                                       DkBlendFactor_One, DkBlendFactor_Zero);
                break;
        }
        if (state->dstAlphaEnabled && p->colorState.blendEnableMask) {
            dkBlendStateSetFactors(&p->blend,
                                   p->blend.srcColorBlendFactor, p->blend.dstColorBlendFactor,
                                   DkBlendFactor_One, DkBlendFactor_Zero);
            dkBlendStateSetOps(&p->blend, p->blend.colorBlendOp, DkBlendOp_Add);
        }
        u32 writeMask = 0;
        if (state->colorWrite) {
            writeMask |= DkColorMask_R | DkColorMask_G | DkColorMask_B;
        }
        if (state->alphaWrite) {
            writeMask |= DkColorMask_A;
        }
        dkColorWriteStateSetMask(&p->colorWrite, 0, writeMask);
    } else {
        dkColorStateSetBlendEnable(&p->colorState, 0, true);
        dkBlendStateSetFactors(&p->blend, DkBlendFactor_SrcAlpha,
                               DkBlendFactor_InvSrcAlpha,
                               DkBlendFactor_One, DkBlendFactor_InvSrcAlpha);
        dkColorWriteStateSetMask(&p->colorWrite, 0, DkColorMask_RGBA);
    }

    return p;
}

static void applyRenderState(DkCmdBuf cmdbuf, const rainfall::deko::Pipeline* p) {
    DkShader const* shaders[] = {&p->vs, &p->fs};
    dkCmdBufBindShaders(cmdbuf, DkStageFlag_GraphicsMask, shaders, 2);
    dkCmdBufBindRasterizerState(cmdbuf, &p->rasterizer);
    dkCmdBufBindBlendStates(cmdbuf, 0, &p->blend, 1);
    dkCmdBufBindColorState(cmdbuf, &p->colorState);
    dkCmdBufBindColorWriteState(cmdbuf, &p->colorWrite);
    dkCmdBufBindDepthStencilState(cmdbuf, &p->depthStencil);
}

u64 rainfall::backend::Deko3d::hashPipelineKey(u64 shaderHash, u8 primType,
                                     const rainfall::gpu::RenderState* state) {
    return rainfall::PipelineCache::hashKey(shaderHash, primType, state);
}

static void* pipelineCacheCreate(u64 shaderHash, u8 primType, const rainfall::gpu::RenderState* state,
                                 const rainfall::shader::Config* shaderConfig) {
    DkShader vs = {};
    DkShader fs = {};
    if (!rainfall::deko3d::shaderGetOrCreate(shaderHash, shaderConfig, &vs, &fs, nullptr)) {
        return nullptr;
    }

    DkShader shaders[2] = {vs, fs};
    return createPipelineWithState(shaders[0], shaders[1], gxPrimToDk(primType), state);
}

static void pipelineCacheDestroy(void* pipeline) {
    delete (rainfall::deko::Pipeline*)pipeline;
}

static rainfall::deko::Pipeline* getOrCreatePipeline(u64 shaderHash, u8 primType,
                                             const rainfall::gpu::RenderState* state,
                                             const rainfall::shader::Config* shaderConfig) {
    return (rainfall::deko::Pipeline*)g_rfPipelineCache.getOrCreate(shaderHash, primType, state,
                                                            shaderConfig);
}

static rainfall::deko::Pipeline* getBootstrapPipeline(u8 primType) {
    switch (primType) {
        case 0: return s_bootstrapPipelineTriList;
        case 1: return s_bootstrapPipelineTriStrip;
        case 2: return s_bootstrapPipelineLineList;
        case 3: return s_bootstrapPipelineLineStrip;
        case 4: return s_bootstrapPipelinePoints;
        default: return s_bootstrapPipelineTriList;
    }
}

namespace rainfall::deko3d {
static u32 samplerGetOrCreateInternal(u8 wrapS, u8 wrapT, u8 minFilter, u8 magFilter,
                                              f32 lodBias, u8 maxAniso, f32 minLOD, f32 maxLOD) {
    u64 key = rainfall::gpu::samplerCachePackKey(wrapS, wrapT, minFilter, magFilter, minLOD, maxLOD, &lodBias,
                                    maxAniso, gpu::SamplerBiasKeyMode::Quant116);
    const f32 clampedMin = (minLOD < 0.0f) ? 0.0f : (minLOD > 15.0f) ? 15.0f : minLOD;
    const f32 clampedMax = (maxLOD < 0.0f) ? 0.0f : (maxLOD > 15.0f) ? 15.0f : maxLOD;
    {
        std::lock_guard<std::mutex> cacheLock(s_samplerCacheMutex);
        auto it = s_samplerCache.find(key);
        if (it != s_samplerCache.end()) {
            return it->second;
        }
    }

    DkSampler sampler;
    dkSamplerDefaults(&sampler);
    sampler.wrapMode[0] = gxToDkWrap(wrapS);
    sampler.wrapMode[1] = gxToDkWrap(wrapT);
    sampler.wrapMode[2] = DkWrapMode_Repeat;
    sampler.magFilter = gxToDkFilter(magFilter);
    sampler.lodBias = lodBias;

    const bool wantsMips = (minFilter >= 2);
    if (wantsMips) {
        sampler.minFilter = gxToDkFilter(minFilter & 1u);
        switch (minFilter) {
            case 2: sampler.mipFilter = DkMipFilter_Nearest; break;
            case 3: sampler.mipFilter = DkMipFilter_Nearest; break;
            case 4: sampler.mipFilter = DkMipFilter_Linear; break;
            case 5:
            default: sampler.mipFilter = DkMipFilter_Linear; break;
        }
        sampler.lodClampMin = clampedMin;
        sampler.lodClampMax = (maxLOD > 0.0f || minLOD > 0.0f) ? clampedMax : 16.0f;
        if (gxToDkFilter(minFilter & 1u) == DkFilter_Linear &&
            gxToDkFilter(magFilter) == DkFilter_Linear) {
            sampler.maxAnisotropy = (maxAniso >= 2) ? 4.0f : (maxAniso == 1 ? 2.0f : 1.0f);
        }
    } else {
        sampler.minFilter = gxToDkFilter(minFilter);
        sampler.mipFilter = DkMipFilter_None;
        sampler.lodClampMin = clampedMin;
        sampler.lodClampMax = (maxLOD > 0.0f) ? clampedMax : 0.0f;
    }

    u32 index = 0;
    {
        std::lock_guard<std::mutex> cacheLock(s_samplerCacheMutex);
        if (s_samplerDescUsed >= deko3dGetSamplerDescriptorCount()) {
            return 0;
        }
        index = s_samplerDescUsed;
        auto [it, inserted] = s_samplerCache.emplace(key, index);
        if (!inserted) {
            return it->second;
        }
        s_samplerDescUsed++;
    }
    rainfall::deko3d::writeSamplerDescriptor(index, &sampler);
    return index;
}
} // namespace rainfall::deko3d


rainfall::gpu::Handle rainfall::backend::Deko3d::samplerGetOrCreate(u8 wrapS, u8 wrapT, u8 minFilter,
                                                  u8 magFilter, f32 lodBias, u8 maxAniso,
                                                  f32 minLOD, f32 maxLOD) {
    u32 index = rainfall::deko3d::samplerGetOrCreateInternal(wrapS, wrapT, minFilter, magFilter,
                                                   lodBias, maxAniso, minLOD, maxLOD);
    return static_cast<rainfall::gpu::Handle>(index);
}

namespace rainfall::deko3d {
void textureFlushUploads(void) {
    rainfall::deko3d::textureFlushUploadsInternal();
}

bool lookupTextureImage(u32 textureIndex, DkImage* outImage) {
    if (!outImage || textureIndex == 0) {
        return false;
    }
    std::lock_guard<std::mutex> lock(s_textureSlotsMutex);
    if (textureIndex >= s_textureSlots.size() || !s_textureSlots[textureIndex].valid) {
        return false;
    }
    *outImage = s_textureSlots[textureIndex].image;
    return true;
}

bool lookupTextureExtents(u32 textureIndex, u16* outWidth, u16* outHeight,
                                 u8* outMipLevels) {
    if (textureIndex == 0) {
        return false;
    }
    std::lock_guard<std::mutex> lock(s_textureSlotsMutex);
    if (textureIndex >= s_textureSlots.size() || !s_textureSlots[textureIndex].valid) {
        return false;
    }
    const deko::TextureSlot& slot = s_textureSlots[textureIndex];
    if (outWidth) {
        *outWidth = slot.width;
    }
    if (outHeight) {
        *outHeight = slot.height;
    }
    if (outMipLevels) {
        *outMipLevels = slot.mipLevels;
    }
    return true;
}

void generateTextureMipChain(DkCmdBuf cmdbuf, u32 textureIndex) {
    if (!cmdbuf || textureIndex == 0) {
        return;
    }

    DkImage image;
    u16 width = 0;
    u16 height = 0;
    u8 mipLevels = 1;
    {
        std::lock_guard<std::mutex> lock(s_textureSlotsMutex);
        if (textureIndex >= s_textureSlots.size() || !s_textureSlots[textureIndex].valid) {
            return;
        }
        const deko::TextureSlot& slot = s_textureSlots[textureIndex];
        image = slot.image;
        width = slot.width;
        height = slot.height;
        mipLevels = slot.mipLevels;
    }
    if (mipLevels <= 1 || width == 0 || height == 0) {
        return;
    }

    dkCmdBufBarrier(cmdbuf, DkBarrier_Primitives, DkInvalidateFlags_Image);

    const DkImageRect srcRect = rainfall::deko3d::dkImageRect2D(0, 0, width, height);
    u32 dstW = width;
    u32 dstH = height;
    for (u8 level = 1; level < mipLevels; level++) {
        dstW = (dstW > 1u) ? (dstW >> 1) : 1u;
        dstH = (dstH > 1u) ? (dstH >> 1) : 1u;

        DkImageView srcView;
        DkImageView dstView;
        dkImageViewDefaults(&srcView, &image);
        dkImageViewDefaults(&dstView, &image);
        srcView.mipLevelOffset = 0;
        srcView.mipLevelCount = 1;
        dstView.mipLevelOffset = level;
        dstView.mipLevelCount = 1;

        DkImageRect dstRect = rainfall::deko3d::dkImageRect2D(0, 0, dstW, dstH);
        dkCmdBufBlitImage(cmdbuf, &srcView, &srcRect, &dstView, &dstRect,
                          DkBlitFlag_FilterLinear, 0);
    }

    /* Drain the mip blits before later 3D draws sample the EFB texture. */
    dkCmdBufBarrier(cmdbuf, DkBarrier_Primitives, DkInvalidateFlags_Image);
}

u32 registerTransientImageDescriptor(const DkImage* image, bool isDepth) {
    if (!image) {
        return 0;
    }
    u32 index = rainfall::deko3d::allocImageIndex();
    if (!index) {
        return 0;
    }
    DkImageDescriptor* desc = rainfall::deko3d::imageDescCpu(index);
    if (!desc) {
        return 0;
    }
    DkImageView view;
    dkImageViewDefaults(&view, image);
    dkImageDescriptorInitialize(desc, &view, false, false);
    dkMemBlockFlushCpuCache(deko3dGetDescriptorMemBlock(),
                           index * static_cast<u32>(sizeof(DkImageDescriptor)),
                           static_cast<u32>(sizeof(DkImageDescriptor)));
    if (index + 1 > s_imageDescUsed) {
        s_imageDescUsed = index + 1;
    }
    
    {
        std::lock_guard<std::mutex> lock(s_textureSlotsMutex);
        if (index >= s_textureSlots.size()) {
            s_textureSlots.resize(index + 1);
        }
        s_textureSlots[index].valid = true;
    }

    return index;
}

u32 getDefaultSamplerIndex(void) {
    return s_defaultSamplerIndex;
}
} // namespace rainfall::deko3d


void rainfall::backend::Deko3d::textureFlushUploads() {
    rainfall::deko3d::textureFlushUploads();
}

rainfall::gpu::Handle rainfall::backend::Deko3d::textureCreate(u16 width, u16 height, const u8* rgbaData,
                                           int numLevels) {
    u32 index = rainfall::deko3d::textureCreateInternal(width, height, rgbaData, numLevels);
    return static_cast<rainfall::gpu::Handle>(index);
}

void rainfall::backend::Deko3d::textureDestroy(rainfall::gpu::Handle tex) {
    const u32 index = static_cast<u32>(tex);
    if (!index) {
        return;
    }
    rainfall::deko3d::textureDropPendingUpload(index);
    std::lock_guard<std::mutex> lock(s_textureSlotsMutex);
    if (index >= s_textureSlots.size()) {
        return;
    }
    rainfall::deko::TextureSlot& slot = s_textureSlots[index];
    deko3dGpuMemFree(&slot.mem);
    slot = {};
}

namespace rainfall::deko3d {
void textureFlushDeferredDestroy(void) {
    if (s_deferredTextureDestroys.empty()) {
        return;
    }

    std::vector<u32> retired;
    retired.swap(s_deferredTextureDestroys);
    for (u32 index : retired) {
        if (g_rfBackend) {
            g_rfBackend->textureDestroy(static_cast<gpu::Handle>(index));
        }
    }
}
} // namespace rainfall::deko3d


namespace {
static rainfall::efb::DestTable s_efbTable;
static u32 s_efbDeferredDestroy[RF_GPU_MAX_EFB_COPIES];
static int s_efbDeferredDestroyCount = 0;

static void efbDeferDestroy(u32 texIndex) {
    if (!texIndex)
        return;
    for (int i = 0; i < s_efbDeferredDestroyCount; i++) {
        if (s_efbDeferredDestroy[i] == texIndex)
            return;
    }
    if (s_efbDeferredDestroyCount < RF_GPU_MAX_EFB_COPIES) {
        s_efbDeferredDestroy[s_efbDeferredDestroyCount++] = texIndex;
    } else {
        rainfall::deko3d::queueTextureDestroy(texIndex);
    }
}

static u32 createEFBTexture(u16 w, u16 h, u8 isDepth) {
    (void)isDepth;
    DkDevice device = deko3dGetDevice();
    DkImageLayoutMaker maker;
    dkImageLayoutMakerDefaults(&maker, device);
    maker.flags = DkImageFlags_UsageRender | DkImageFlags_Usage2DEngine;
    maker.format = DkImageFormat_RGBA8_Unorm;
    maker.dimensions[0] = w;
    maker.dimensions[1] = h;
    maker.mipLevels = 1;

    DkImageLayout layout;
    dkImageLayoutInitialize(&layout, &maker);

    const u32 size = static_cast<u32>(dkImageLayoutGetSize(&layout));
    const u32 align = dkImageLayoutGetAlignment(&layout);

    rainfall::deko::GpuMem mem = RF_DEKO3D_GPU_MEM_EMPTY;
    if (!deko3dGpuMemAlloc(&mem, size, align,
                           DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached |
                               DkMemBlockFlags_Image)) {
        return 0;
    }

    DkImage image;
    dkImageInitialize(&image, &layout, mem.block, mem.offset);

    u32 index = rainfall::deko3d::allocImageIndex();
    if (!index) {
        deko3dGpuMemFree(&mem);
        return 0;
    }
    rainfall::deko3d::textureDropPendingUpload(index);

    {
        std::lock_guard<std::mutex> lock(s_textureSlotsMutex);
        if (index >= s_textureSlots.size()) {
            s_textureSlots.resize(index + 1);
        }
        rainfall::deko::TextureSlot& slot = s_textureSlots[index];
        deko3dGpuMemFree(&slot.mem);
        slot.mem = mem;
        slot.image = image;
        slot.layout = layout;
        slot.width = w;
        slot.height = h;
        slot.mipLevels = static_cast<u8>(maker.mipLevels);
        slot.valid = true;
    }
    rainfall::deko3d::writeImageDescriptor(index, &image);
    return index;
}

static rainfall::efb::TexHandle efbTableCreate(u16 w, u16 h, u8 isDepth, void* ctx) {
    (void)ctx;
    return (rainfall::efb::TexHandle)createEFBTexture(w, h, isDepth);
}

static void efbTableDestroy(rainfall::efb::TexHandle handle, rainfall::efb::DestroyMode mode, void* ctx) {
    (void)ctx;
    u32 texIndex = (u32)handle;
    if (!texIndex)
        return;
    if (mode == rainfall::efb::DestroyMode::Now) {
        rainfall::deko3d::textureDropPendingUpload(texIndex);
        std::lock_guard<std::mutex> lock(s_textureSlotsMutex);
        if (texIndex < s_textureSlots.size()) {
            rainfall::deko::TextureSlot& slot = s_textureSlots[texIndex];
            deko3dGpuMemFree(&slot.mem);
            slot = {};
        }
    } else {
        efbDeferDestroy(texIndex);
    }
}

static void efbTableEnsureInit(void) {
    static bool s_inited = false;
    if (s_inited)
        return;
    rainfall::efb::DestTableOps ops = {};
    ops.create = efbTableCreate;
    ops.destroy = efbTableDestroy;
    rainfall::efb::destTableInit(&s_efbTable, &ops, 0, 0);
    s_inited = true;
}
}

constexpr int kEfbCopyMaxDim = 2048;
static float s_gameBaseW = 640.0f;
static float s_gameBaseH = 480.0f;

namespace rainfall::deko3d {
void setGameBase(float w, float h) {
    s_gameBaseW = w > 0.0f ? w : 640.0f;
    s_gameBaseH = h > 0.0f ? h : 480.0f;
}

gpu::Handle efbGetOrCreate(const void* destPtr, u16 w, u16 h, u8 isDepth) {
    efbTableEnsureInit();
    u16 uw = w, uh = h;
    const bool fullFrame =
        static_cast<float>(w) == s_gameBaseW && static_cast<float>(h) == s_gameBaseH;
    if (isDepth || !fullFrame) {
        rainfall::efb::copyComputeExtentScaled(isDepth, w, h,
                                     g_rfRenderState.renderWidth, g_rfRenderState.renderHeight,
                                     g_rfRenderState.gameWidth, g_rfRenderState.gameHeight,
                                     kEfbCopyMaxDim, &uw, &uh);
    }
    return (gpu::Handle)rainfall::efb::destTableGetOrCreate(&s_efbTable, destPtr, w, h, uw, uh, isDepth);
}
} // namespace rainfall::deko3d


rainfall::gpu::Handle rainfall::backend::Deko3d::efbGetOrCreate(const void* destPtr, u16 w, u16 h, u8 isDepth) {
    return rainfall::deko3d::efbGetOrCreate(destPtr, w, h, isDepth);
}

namespace rainfall::deko3d {
void efbNoteIsCtf(const void* destPtr, u8 isCtf) {
    efbTableEnsureInit();
    rainfall::efb::destTableNoteIsCtf(&s_efbTable, destPtr, isCtf);
}

int efbIsCtfDest(const void* destPtr) {
    efbTableEnsureInit();
    return rainfall::efb::destTableIsCtfDest(&s_efbTable, destPtr);
}

static int efbIsKnownDest(const void* destPtr) {
    efbTableEnsureInit();
    return rainfall::efb::destTableIsKnownDest(&s_efbTable, destPtr);
}
} // namespace rainfall::deko3d


int rainfall::backend::Deko3d::efbIsKnownDest(const void* destPtr) {
    return rainfall::deko3d::efbIsKnownDest(destPtr);
}

namespace rainfall::deko3d {
static gpu::Handle efbLookup(const void* destPtr, u16 w, u16 h) {
    efbTableEnsureInit();
    return (gpu::Handle)rainfall::efb::destTableLookup(&s_efbTable, destPtr, w, h);
}
} // namespace rainfall::deko3d


rainfall::gpu::Handle rainfall::backend::Deko3d::efbLookup(const void* destPtr, u16 w, u16 h) {
    return rainfall::deko3d::efbLookup(destPtr, w, h);
}

void rainfall::backend::Deko3d::efbFlushDeferredDestroy() {
    for (int i = 0; i < s_efbDeferredDestroyCount; i++) {
        rainfall::deko3d::queueTextureDestroy(s_efbDeferredDestroy[i]);
    }
    s_efbDeferredDestroyCount = 0;
    efbTableEnsureInit();
    rainfall::efb::destTableAdvanceFrame(&s_efbTable);
}

void rainfall::backend::Deko3d::efbCopyCleanup() {
    efbTableEnsureInit();
    rainfall::efb::destTableCleanup(&s_efbTable);
}

namespace rainfall::deko3d {
static void efbInvalidateRange(uintptr_t start, uintptr_t end) {
    efbTableEnsureInit();
    rainfall::efb::destTableInvalidateRange(&s_efbTable, start, end);
}

static bool compileShaderStage(pipeline_stage stage, const char* glsl, DkShader* out) {
    return deko3dCompileShaderToDk(deko3dGetCodeMemBlock(), deko3dGetCodeMemOffsetPtr(), out,
                                   stage, glsl);
}


static void setupVertexLayout(void) {
    struct AttribDef { u32 offset; DkVtxAttribSize size; DkVtxAttribType type; };
    static const AttribDef defs[] = {
        {0, DkVtxAttribSize_3x32, DkVtxAttribType_Float},
        {12, DkVtxAttribSize_3x32, DkVtxAttribType_Float},
        {24, DkVtxAttribSize_4x8, DkVtxAttribType_Unorm},
        {28, DkVtxAttribSize_4x8, DkVtxAttribType_Unorm},
        {32, DkVtxAttribSize_2x32, DkVtxAttribType_Float},
        {40, DkVtxAttribSize_2x32, DkVtxAttribType_Float},
        {48, DkVtxAttribSize_1x32, DkVtxAttribType_Uint},
        {52, DkVtxAttribSize_2x32, DkVtxAttribType_Float},
    };
    for (u32 i = 0; i < RF_DEKO3D_VERTEX_ATTRIB_COUNT; i++) {
        s_vertexAttribState[i] = {};
        s_vertexAttribState[i].bufferId = 0;
        s_vertexAttribState[i].offset = defs[i].offset;
        s_vertexAttribState[i].size = defs[i].size;
        s_vertexAttribState[i].type = defs[i].type;
    }
    s_vertexBufferState[0] = {};
    s_vertexBufferState[0].stride = RF_GPU_FIXED_VERTEX_STRIDE;
    s_vertexBufferState[0].divisor = 0;
    s_vertexLayoutReady = true;
}

void backendSetupVertexAttribs(void) {
    rainfall::deko3d::setupVertexLayout();
}
} // namespace rainfall::deko3d


static void createWhiteTexture(void) {
    u8 white[4] = {255, 255, 255, 255};
    u32 index = rainfall::deko3d::textureCreateInternal(1, 1, white, 1);
    if (!index) {
        fprintf(stderr, "[deko3d] failed to create white texture\n");
        fflush(stderr);
        return;
    }
    s_whiteTextureIndex = index;
    s_defaultSamplerIndex = rainfall::deko3d::samplerGetOrCreateInternal(1, 1, 0, 0, 0.0f, 0, 0.0f, 0.0f);
    if (!s_defaultSamplerIndex) {
        fprintf(stderr, "[deko3d] failed to create default sampler\n");
        fflush(stderr);
    }

    DkImage whiteImage;
    if (rainfall::deko3d::lookupTextureImage(index, &whiteImage)) {
        rainfall::deko3d::writeImageDescriptor(0, &whiteImage);
    }
    DkSampler fallbackSampler;
    dkSamplerDefaults(&fallbackSampler);
    rainfall::deko3d::writeSamplerDescriptor(0, &fallbackSampler);
}

static SDL_GPUTexture* deko3dTexCacheCreate(u16 w, u16 h, const u8* d, int lvl) {
    u32 index = rainfall::deko3d::textureCreateInternal(w, h, d, lvl);
    return reinterpret_cast<SDL_GPUTexture*>(static_cast<uintptr_t>(index));
}

static SDL_GPUTexture* deko3dTexCacheCreateExplicit(u16 w, u16 h, int lvl,
                                                    const u8* const* mipData) {
    u32 index = rainfall::deko3d::textureCreateExplicitInternal(w, h, lvl, mipData);
    return reinterpret_cast<SDL_GPUTexture*>(static_cast<uintptr_t>(index));
}

static void deko3dTexCacheDestroy(SDL_GPUTexture* tex) {
    rainfall::deko3d::queueTextureDestroy(static_cast<u32>(reinterpret_cast<uintptr_t>(tex)));
}

static SDL_GPUTexture* deko3dTexCacheEFBLookup(const void* destPtr, u16 w, u16 h) {
    return reinterpret_cast<SDL_GPUTexture*>(static_cast<uintptr_t>(rainfall::deko3d::efbLookup(destPtr, w, h)));
}

namespace rainfall::deko {
struct ResolvedTextureBinding {
    u32 textureIndex;
    bool clampToEdge;
};
} // namespace rainfall::deko

namespace rainfall::deko3d {
static deko::ResolvedTextureBinding resolveTextureBinding(const gpu::FrameData* frame,
                                                                    const gpu::TexBinding& binding) {
    deko::ResolvedTextureBinding resolved = {};
    if (binding.texture && binding.texture != binding.sourceData) {
        u32 texIndex = static_cast<u32>(reinterpret_cast<uintptr_t>(binding.texture));
        if (rainfall::deko3d::textureHasPendingUpload(texIndex)) {
            rainfall::deko3d::textureFlushUploadsInternal();
        }
        if (texIndex < s_textureSlots.size() && s_textureSlots[texIndex].valid) {
            void* cachedGpu =
                binding.sourceData ? g_rfTextureCache.lookupCached(binding.sourceData) : nullptr;
            if (!cachedGpu || cachedGpu == binding.texture) {
                resolved.textureIndex = texIndex;
                return resolved;
            }
        }
    }
    if (!binding.sourceData || binding.width == 0 || binding.height == 0 ||
        binding.width > 4096 || binding.height > 4096) {
        return resolved;
    }
    resolved.textureIndex =
        static_cast<u32>(rainfall::deko3d::efbLookup(binding.sourceData, binding.width, binding.height));
    if (resolved.textureIndex) {
        resolved.clampToEdge = true;
        return resolved;
    }
    bool isEFB = false;
    const u8* snapRGBA = nullptr;
    u8 snapFmt = 0;
    u16 snapEntries = 0;
    u64 snapHash = 0;
    if (frame && binding.paletteSnapshotIdx != RF_GPU_PALETTE_SNAPSHOT_NONE) {
        snapRGBA = rainfall::frame::getPaletteSnapshot(frame, binding.paletteSnapshotIdx, &snapFmt,
                                                &snapEntries, &snapHash);
    }
    void* gpuTex = nullptr;
    if (snapRGBA) {
        gpuTex = g_rfTextureCache.getOrDecodeWithPalette(
            binding.sourceData, binding.width, binding.height, binding.format, binding.wrapS,
            binding.wrapT, binding.minFilter, binding.magFilter, snapRGBA, snapFmt, snapEntries,
            snapHash, binding.maxLOD, &isEFB);
    } else {
        gpuTex = g_rfTextureCache.getOrDecode(binding.sourceData, binding.width, binding.height,
                                              binding.format, binding.wrapS, binding.wrapT,
                                              binding.minFilter, binding.magFilter,
                                              binding.tlutIdx, binding.maxLOD, &isEFB);
    }
    rainfall::deko3d::textureFlushUploadsInternal();
    if (gpuTex) {
        resolved.textureIndex = static_cast<u32>(reinterpret_cast<uintptr_t>(gpuTex));
        resolved.clampToEdge = isEFB;
    }
    return resolved;
}

static u8 minFilterForTexture(u32 texIndex, u8 minFilter) {
    if (minFilter < 2 || texIndex == 0) {
        return minFilter;
    }
    u16 tw = 0, th = 0;
    u8 mipLevels = 1;
    if (rainfall::deko3d::lookupTextureExtents(texIndex, &tw, &th, &mipLevels) && mipLevels <= 1) {
        return static_cast<u8>(minFilter & 1u);
    }
    return minFilter;
}

static void prepareTexBinding(const gpu::FrameData* frame, gpu::TexBinding* binding) {
    if (!binding) {
        return;
    }
    const int isCtf = binding->sourceData && rainfall::deko3d::efbIsCtfDest(binding->sourceData);
    const int applySmallEfbLod =
        !isCtf && !binding->texture && binding->sourceData && binding->width > 0 && g_rfBackend &&
        g_rfBackend->efbIsKnownDest(binding->sourceData);
    int gw = g_rfRenderState.gameWidth > 0 ? g_rfRenderState.gameWidth : 640;
    f32 effectiveLodBias = binding->lodBias;
    u8 effectiveMinFilter = binding->minFilter;
    u8 effectiveMagFilter = binding->magFilter;
    rainfall::efb::applyTexSamplerPolicy(applySmallEfbLod, binding->width, gw, binding->lodBias,
                               binding->minFilter, binding->magFilter, &effectiveLodBias,
                               &effectiveMinFilter, &effectiveMagFilter);

    deko::ResolvedTextureBinding resolved = {};
    if (!binding->texture && binding->sourceData) {
        resolved = rainfall::deko3d::resolveTextureBinding(frame, *binding);
        if (resolved.textureIndex) {
            binding->texture = reinterpret_cast<void*>(static_cast<uintptr_t>(resolved.textureIndex));
        }
    } else if (binding->texture) {
        u32 texIndex = static_cast<u32>(reinterpret_cast<uintptr_t>(binding->texture));
        if (rainfall::deko3d::textureHasPendingUpload(texIndex)) {
            rainfall::deko3d::textureFlushUploadsInternal();
        }
        resolved.textureIndex = texIndex;
        if (binding->sourceData) {
            u32 efbTex = static_cast<u32>(
                rainfall::deko3d::efbLookup(binding->sourceData, binding->width, binding->height));
            if (efbTex) {
                resolved.textureIndex = efbTex;
                resolved.clampToEdge = true;
                binding->texture = reinterpret_cast<void*>(static_cast<uintptr_t>(efbTex));
            }
        }
    }

    u32 samplerTexIndex = resolved.textureIndex;
    if (!samplerTexIndex && binding->texture) {
        samplerTexIndex = static_cast<u32>(reinterpret_cast<uintptr_t>(binding->texture));
    }
    if (samplerTexIndex) {
        effectiveMinFilter = rainfall::deko3d::minFilterForTexture(samplerTexIndex, effectiveMinFilter);
    }

    if (!binding->sampler && (binding->texture || binding->sourceData)) {
        u8 wrapS = resolved.clampToEdge ? 0 : binding->wrapS;
        u8 wrapT = resolved.clampToEdge ? 0 : binding->wrapT;
        const f32 bindMaxLOD =
            (binding->maxLODFloat > 0.0f) ? binding->maxLODFloat : (f32)binding->maxLOD;
        u32 samplerIndex = rainfall::deko3d::samplerGetOrCreateInternal(
            wrapS, wrapT, effectiveMinFilter, effectiveMagFilter, effectiveLodBias,
            binding->maxAniso, binding->minLOD, bindMaxLOD);
        if (samplerIndex) {
            binding->sampler = reinterpret_cast<void*>(static_cast<uintptr_t>(samplerIndex));
        }
    }

    if (resolved.clampToEdge && resolved.textureIndex) {
        rainfall::deko3d::diagEfbBinding(binding, resolved.textureIndex, effectiveLodBias,
                               effectiveMinFilter, effectiveMagFilter);
    }
}

static void bindDescriptorSets(DkCmdBuf cmdbuf) {
    dkCmdBufBindImageDescriptorSet(cmdbuf, deko3dGetImageDescriptorSetAddr(),
                                   deko3dGetImageDescriptorCount());
    dkCmdBufBindSamplerDescriptorSet(cmdbuf, deko3dGetSamplerDescriptorSetAddr(),
                                     deko3dGetSamplerDescriptorCount());
}

static void bindTextures(DkCmdBuf cmdbuf, const gpu::FrameData* frame,
                                 const gpu::TexBinding* bindings, u8 count) {
    DkResHandle handles[8];
    u8 numToBind = count > 8 ? 8 : count;
    for (u8 t = 0; t < numToBind; t++) {
        u32 texIndex = s_whiteTextureIndex;
        u32 samplerIndex = s_defaultSamplerIndex;
        const gpu::TexBinding& bind = bindings[t];
        if (bind.texture && bind.sampler) {
            texIndex = static_cast<u32>(reinterpret_cast<uintptr_t>(bind.texture));
            samplerIndex = static_cast<u32>(reinterpret_cast<uintptr_t>(bind.sampler));
        } else if (bind.sourceData) {
            deko::ResolvedTextureBinding resolved = rainfall::deko3d::resolveTextureBinding(frame, bind);
            if (resolved.textureIndex) {
                texIndex = resolved.textureIndex;
            }
            if (bind.sampler) {
                samplerIndex = static_cast<u32>(reinterpret_cast<uintptr_t>(bind.sampler));
            } else if (resolved.textureIndex) {
                u8 wrapS = resolved.clampToEdge ? 0 : bind.wrapS;
                u8 wrapT = resolved.clampToEdge ? 0 : bind.wrapT;
                u8 minF = bind.minFilter;
                u8 magF = bind.magFilter;
                f32 lodBias = bind.lodBias;
                rainfall::efb::applyTexSamplerPolicy(
                    0, bind.width, 0, bind.lodBias, bind.minFilter, bind.magFilter, &lodBias,
                    &minF, &magF);
                minF = rainfall::deko3d::minFilterForTexture(texIndex, minF);
                /* Index 0 means "could not allocate": keep the default sampler
                 * rather than pointing the fetch at an unwritten descriptor. */
                const f32 bindMaxLOD2 =
                    (bind.maxLODFloat > 0.0f) ? bind.maxLODFloat : (f32)bind.maxLOD;
                const u32 resolvedSampler =
                    rainfall::deko3d::samplerGetOrCreateInternal(wrapS, wrapT, minF, magF, lodBias,
                                                        bind.maxAniso, bind.minLOD, bindMaxLOD2);
                if (resolvedSampler) {
                    samplerIndex = resolvedSampler;
                }
            }
        }
        if (!texIndex) {
            texIndex = s_whiteTextureIndex;
        }
        if (!samplerIndex) {
            samplerIndex = s_defaultSamplerIndex;
        }
        handles[t] = dkMakeTextureHandle(texIndex, samplerIndex);
    }
    if (numToBind > 0) {
        dkCmdBufBindTextures(cmdbuf, DkStage_Fragment, kBindFSSamplers, handles, numToBind);
    }
}
} // namespace rainfall::deko3d


static constexpr u32 kDrawVtxUniformStride =
    static_cast<u32>((sizeof(rainfall::gpu::DrawVtxUniforms) + 15u) & ~15u);

namespace rainfall::deko3d {
static void ensurePreparedUniformCapacity(u32 commandCount) {
    if (s_prepDrawRangeOff.size() < commandCount) {
        s_prepDrawRangeOff.resize(commandCount);
        s_prepStateRangeOff.resize(commandCount);
        s_prepBoneRangeOff.resize(commandCount);
        s_prepFragRangeOff.resize(commandCount);
        s_prepFragPaletteRangeOff.resize(commandCount);
    }
}

static void prepareUniformStreams(gpu::FrameData* frame, u32 startCmd, u32 endCmd) {
    if (!frame || startCmd >= endCmd) {
        return;
    }

    rainfall::deko3d::beginUniformStreamUpload(&s_drawUniformStream);
    rainfall::deko3d::beginUniformStreamUpload(&s_stateUniformStream);
    rainfall::deko3d::beginUniformStreamUpload(&s_boneUniformStream);
    rainfall::deko3d::beginUniformStreamUpload(&s_fragUniformStream);
    rainfall::deko3d::beginUniformStreamUpload(&s_fragPaletteUniformStream);
    rainfall::deko3d::ensurePreparedUniformCapacity(endCmd);

    static const gpu::BoneVtxUniforms s_noBoneVtxUniforms = {};
    static gpu::BoneVtxUniforms s_packedBoneVtx;
    static gpu::DrawVtxUniforms s_packedDrawVtx;
    static gpu::StateVtxUniforms s_packedStateVtx;

    static std::unordered_map<u32, u32> drawSrcToRange;
    static std::unordered_map<u32, u32> stateSrcToRange;
    static std::unordered_map<u32, u32> boneSrcToRange;
    static std::unordered_map<u32, u32> fragSrcToRange;
    static std::unordered_map<u32, u32> fragPaletteSrcToRange;
    drawSrcToRange.clear();
    stateSrcToRange.clear();
    boneSrcToRange.clear();
    fragSrcToRange.clear();
    fragPaletteSrcToRange.clear();

    for (u32 i = startCmd; i < endCmd; i++) {
        const gpu::DrawCommand& cmd = frame->commands[i];
        if (cmd.vertexCount == 0) {
            continue;
        }

        {
            auto it = drawSrcToRange.find(cmd.drawVtxUniformOffset);
            if (it == drawSrcToRange.end()) {
                const gpu::DrawVtxUniforms* src =
                    reinterpret_cast<const gpu::DrawVtxUniforms*>(frame->uniformBuffer +
                                                                  cmd.drawVtxUniformOffset);
                rainfall::uniforms::packDrawVtxUniformsColumnMajor(&s_packedDrawVtx, src);
                u32 rangeOff = rainfall::deko3d::streamUpload(&s_drawUniformStream, &s_packedDrawVtx,
                                                    sizeof(gpu::DrawVtxUniforms),
                                                    s_uniformBufferOffsetAlign);
                drawSrcToRange.emplace(cmd.drawVtxUniformOffset, rangeOff);
                s_prepDrawRangeOff[i] = rangeOff;
            } else {
                s_prepDrawRangeOff[i] = it->second;
            }
        }

        {
            auto it = stateSrcToRange.find(cmd.stateVtxUniformOffset);
            if (it == stateSrcToRange.end()) {
                const gpu::StateVtxUniforms* su =
                    reinterpret_cast<const gpu::StateVtxUniforms*>(frame->uniformBuffer +
                                                                   cmd.stateVtxUniformOffset);
                rainfall::uniforms::packStateVtxUniformsColumnMajor(&s_packedStateVtx, su);
                u32 rangeOff = rainfall::deko3d::streamUpload(&s_stateUniformStream, &s_packedStateVtx,
                                                    sizeof(gpu::StateVtxUniforms),
                                                    s_uniformBufferOffsetAlign);
                stateSrcToRange.emplace(cmd.stateVtxUniformOffset, rangeOff);
                s_prepStateRangeOff[i] = rangeOff;
            } else {
                s_prepStateRangeOff[i] = it->second;
            }
        }

        {
            u32 boneKey = cmd.boneVtxUniformOffset;
            auto it = boneSrcToRange.find(boneKey);
            if (it == boneSrcToRange.end()) {
                const gpu::BoneVtxUniforms* bu = &s_noBoneVtxUniforms;
                if (boneKey != 0xFFFFFFFFu) {
                    bu = reinterpret_cast<const gpu::BoneVtxUniforms*>(frame->uniformBuffer +
                                                                       boneKey);
                }
                rainfall::uniforms::packBoneVtxUniformsColumnMajor(&s_packedBoneVtx, bu);
                u32 rangeOff = rainfall::deko3d::streamUpload(&s_boneUniformStream, &s_packedBoneVtx,
                                                    sizeof(gpu::BoneVtxUniforms),
                                                    s_uniformBufferOffsetAlign);
                boneSrcToRange.emplace(boneKey, rangeOff);
                s_prepBoneRangeOff[i] = rangeOff;
            } else {
                s_prepBoneRangeOff[i] = it->second;
            }
        }

        {
            auto it = fragSrcToRange.find(cmd.fragUniformOffset);
            if (it == fragSrcToRange.end()) {
                const void* fu = frame->uniformBuffer + cmd.fragUniformOffset;
                u32 rangeOff = rainfall::deko3d::streamUpload(&s_fragUniformStream, fu,
                                                    sizeof(gpu::FragUniforms),
                                                    s_uniformBufferOffsetAlign);
                fragSrcToRange.emplace(cmd.fragUniformOffset, rangeOff);
                s_prepFragRangeOff[i] = rangeOff;
            } else {
                s_prepFragRangeOff[i] = it->second;
            }
        }

        if (cmd.fragPaletteUniformOffset != 0xFFFFFFFFu) {
            auto it = fragPaletteSrcToRange.find(cmd.fragPaletteUniformOffset);
            if (it == fragPaletteSrcToRange.end()) {
                const void* pu = frame->uniformBuffer + cmd.fragPaletteUniformOffset;
                u32 rangeOff =
                    rainfall::deko3d::streamUpload(&s_fragPaletteUniformStream, pu,
                                         sizeof(gpu::FragPaletteUniforms),
                                         s_uniformBufferOffsetAlign);
                fragPaletteSrcToRange.emplace(cmd.fragPaletteUniformOffset, rangeOff);
                s_prepFragPaletteRangeOff[i] = rangeOff;
            } else {
                s_prepFragPaletteRangeOff[i] = it->second;
            }
        } else {
            s_prepFragPaletteRangeOff[i] = 0xFFFFFFFFu;
        }
    }

    s_uniformStreamsPrepared = true;
}

void prepareUniformStreamsForFrame(gpu::FrameData* frame) {
    if (!frame || frame->commandCount == 0) {
        return;
    }
    rainfall::deko3d::waitForUniformStreams();
    s_uniformStreamsPrepared = false;
    rainfall::deko3d::prepareUniformStreams(frame, 0, frame->commandCount);
}

static void prepareDrawResources(gpu::FrameData* frame, u32 startCmd, u32 endCmd) {
    if (!frame || startCmd >= endCmd) {
        return;
    }
    for (u32 i = startCmd; i < endCmd; i++) {
        gpu::DrawCommand& cmd = frame->commands[i];
        if (cmd.vertexCount == 0) {
            continue;
        }
        if (!cmd.resolvedPipeline && cmd.shaderHash != 0) {
            const shader::Config* shaderConfig = nullptr;
            if (cmd.shaderConfigOffset != 0xFFFFFFFFu) {
                shaderConfig = reinterpret_cast<const shader::Config*>(
                    frame->uniformBuffer + cmd.shaderConfigOffset);
            }
            cmd.resolvedPipeline =
                getOrCreatePipeline(cmd.shaderHash, cmd.primitiveType, &cmd.renderState, shaderConfig);
        }
        if (cmd.numTexBindings == 0 ||
            cmd.texBindingsOffset == RF_GPU_TEXBINDINGS_OFFSET_NONE) {
            continue;
        }
        gpu::TexBinding* texBindings =
            reinterpret_cast<gpu::TexBinding*>(frame->texBindingsPool + cmd.texBindingsOffset);
        for (u8 t = 0; t < cmd.numTexBindings; t++) {
            rainfall::deko3d::prepareTexBinding(frame, &texBindings[t]);
        }
    }
    rainfall::deko3d::textureFlushUploadsInternal();
}

void prepareDrawCommandRange(gpu::FrameData* frame, u32 startCmd, u32 endCmd) {
    if (!frame || startCmd >= endCmd) {
        return;
    }
    rainfall::deko3d::prepareDrawResources(frame, startCmd, endCmd);
}

static bool drawCommandsShareInstanceBatch(const gpu::DrawCommand& a,
                                                   const gpu::DrawCommand& b) {
    if (!s_instancingEnabled) {
        return false;
    }
    if (b.vertexCount == 0 || b.vertexCount == 1) {
        return false;
    }
    if (a.orthographicProjection || b.orthographicProjection) {
        return false;
    }
    if (a.vertexBufferHandle != b.vertexBufferHandle) {
        return false;
    }
    if (a.vertexOffset != b.vertexOffset) {
        return false;
    }
    if (a.vertexCount != b.vertexCount) {
        return false;
    }
    if (a.indexOffset != b.indexOffset) {
        return false;
    }
    if (a.indexCount != b.indexCount) {
        return false;
    }
    if (a.primitiveType != b.primitiveType) {
        return false;
    }
    if (a.pipelineKey != b.pipelineKey) {
        return false;
    }
    if (a.shaderHash != b.shaderHash) {
        return false;
    }
    if (a.boneVtxUniformOffset != b.boneVtxUniformOffset) {
        return false;
    }
    if (a.stateVtxUniformOffset != b.stateVtxUniformOffset) {
        return false;
    }
    if (a.fragUniformOffset != b.fragUniformOffset) {
        return false;
    }
    if (a.fragPaletteUniformOffset != b.fragPaletteUniformOffset) {
        return false;
    }
    if (a.numTexBindings != b.numTexBindings) {
        return false;
    }
    if (a.texBindingsOffset != b.texBindingsOffset) {
        return false;
    }
    if (a.texBindingsHash != b.texBindingsHash) {
        return false;
    }
    if (memcmp(&a.viewport, &b.viewport, sizeof(gpu::Viewport)) != 0) {
        return false;
    }
    if (memcmp(&a.scissor, &b.scissor, sizeof(gpu::Scissor)) != 0) {
        return false;
    }
    return true;
}

static void bindUniforms(DkCmdBuf cmdbuf, u32 drawOff, u32 stateOff, u32 boneOff,
                                 u32 fragOff, u32 fragPaletteOff, u32 instanceCount,
                                 bool hasFragPalette) {
    const DkGpuAddr drawBase = dkMemBlockGetGpuAddr(s_drawUniformStream.block) + drawOff;
    const DkGpuAddr stateBase = dkMemBlockGetGpuAddr(s_stateUniformStream.block) + stateOff;
    const DkGpuAddr boneBase = dkMemBlockGetGpuAddr(s_boneUniformStream.block) + boneOff;
    const DkGpuAddr fragBase = dkMemBlockGetGpuAddr(s_fragUniformStream.block) + fragOff;

    DkBufExtents vtxUniforms[3] = {
        {drawBase, instanceCount * kDrawVtxUniformStride},
        {stateBase, sizeof(gpu::StateVtxUniforms)},
        {boneBase, sizeof(gpu::BoneVtxUniforms)},
    };
    dkCmdBufBindUniformBuffers(cmdbuf, DkStage_Vertex, kBindDrawUniforms, vtxUniforms, 3);

    DkBufExtents fragUniforms[2] = {
        {fragBase, sizeof(gpu::FragUniforms)},
        {0, 0},
    };
    u32 fragCount = 1;
    if (hasFragPalette) {
        fragUniforms[1].addr =
            dkMemBlockGetGpuAddr(s_fragPaletteUniformStream.block) + fragPaletteOff;
        fragUniforms[1].size = sizeof(gpu::FragPaletteUniforms);
        fragCount = 2;
    }
    dkCmdBufBindUniformBuffers(cmdbuf, DkStage_Fragment, kBindFSUniforms, fragUniforms, fragCount);
}

void flushDrawCommandRangeInternal(DkGpuAddr defaultVertexAddr,
                                                      u32 defaultVertexSize,
                                                      gpu::FrameData* frame,
                                                      u32 startCmd, u32 endCmd,
                                                      int winVpX, int winVpY,
                                                      int winVpW, int winVpH) {
    if (!frame || startCmd >= endCmd || !deko3dContextIsReady()) {
        return;
    }

    DkCmdBuf cmdbuf = deko3dGetCmdBuf();
    if (!s_vertexLayoutReady) {
        rainfall::deko3d::setupVertexLayout();
    }

    rainfall::deko3d::setInstancingAllowed(true);
    rainfall::deko3d::bindDescriptorSets(cmdbuf);
    /* CPU-written descriptor memory + any newly compiled shader code. */
    dkCmdBufBarrier(cmdbuf, DkBarrier_None,
                    DkInvalidateFlags_Descriptors | DkInvalidateFlags_Shader);

    const deko::Pipeline* lastPipeline = nullptr;
    DkGpuAddr lastVertexAddr = 0;
    u32 lastVertexSize = 0;
    DkGpuAddr lastIndexAddr = 0;
    gpu::Viewport lastVp = {};
    gpu::Scissor lastSc = {};
    bool vpSet = false;
    bool scSet = false;
    u8 lastNumTexBindings = s_flushNumTexBindings;
    u32 lastTexBindingsOffset = s_flushTexBindingsOffset;
    bool texBindingsSet = s_flushTexCacheValid;

    const float scaleX = static_cast<float>(winVpW) / s_gameBaseW;
    const float scaleY = static_cast<float>(winVpH) / s_gameBaseH;

    if (!s_uniformStreamsPrepared) {
        rainfall::deko3d::prepareUniformStreams(frame, startCmd, endCmd);
    }

    static gpu::DrawVtxUniforms s_drawInstRepack[RF_DEKO3D_MAX_DRAW_INSTANCES];

    for (u32 i = startCmd; i < endCmd;) {
        gpu::DrawCommand& cmd0 = frame->commands[i];
        if (cmd0.vertexCount == 0) {
            i++;
            continue;
        }
        if ((cmd0.renderState.cullMode & 3u) == 3u &&
            (cmd0.primitiveType == 0 || cmd0.primitiveType == 1)) {
            i++;
            continue;
        }

        const deko::Pipeline* pipeline =
            reinterpret_cast<const deko::Pipeline*>(cmd0.resolvedPipeline);
        if (!pipeline && cmd0.shaderHash != 0) {
            const shader::Config* shaderConfig = nullptr;
            if (cmd0.shaderConfigOffset != 0xFFFFFFFFu) {
                shaderConfig = reinterpret_cast<const shader::Config*>(
                    frame->uniformBuffer + cmd0.shaderConfigOffset);
            }
            pipeline = getOrCreatePipeline(cmd0.shaderHash, cmd0.primitiveType,
                                           &cmd0.renderState, shaderConfig);
            cmd0.resolvedPipeline = const_cast<deko::Pipeline*>(pipeline);
        }

        u32 instanceCount = 1;
        u32 cmdSpan = 1;
        while (i + cmdSpan < endCmd) {
            const gpu::DrawCommand& cn = frame->commands[i + cmdSpan];
            if (cn.vertexCount == 0) {
                ++cmdSpan;
                continue;
            }
            if (instanceCount >= static_cast<u32>(RF_DEKO3D_MAX_DRAW_INSTANCES)) {
                break;
            }
            if (!rainfall::deko3d::drawCommandsShareInstanceBatch(cmd0, cn)) {
                break;
            }
            ++instanceCount;
            ++cmdSpan;
        }
        const gpu::DrawCommand& cmd = cmd0;
        const bool hasShaderPipeline = (pipeline != nullptr);
        if (!pipeline) {
            pipeline = getBootstrapPipeline(cmd.primitiveType);
        }
        if (!pipeline) {
            i++;
            continue;
        }

        if (pipeline != lastPipeline) {
            applyRenderState(cmdbuf, pipeline);
            lastPipeline = pipeline;
        }

        DkGpuAddr vertexAddr = defaultVertexAddr;
        u32 vertexSize = defaultVertexSize;
        if (cmd.vertexBufferHandle != 0) {
            vertexAddr = rainfall::deko3d::resolveVertexBufferAddr(cmd.vertexBufferHandle, &vertexSize);
            if (!vertexAddr) {
                vertexAddr = defaultVertexAddr;
                vertexSize = defaultVertexSize;
            }
        }

        if (vertexAddr != lastVertexAddr || vertexSize != lastVertexSize) {
            dkCmdBufBindVtxAttribState(cmdbuf, s_vertexAttribState, RF_DEKO3D_VERTEX_ATTRIB_COUNT);
            dkCmdBufBindVtxBufferState(cmdbuf, s_vertexBufferState, 1);
            dkCmdBufBindVtxBuffer(cmdbuf, 0, vertexAddr, vertexSize);
            lastVertexAddr = vertexAddr;
            lastVertexSize = vertexSize;
        }

        if (!vpSet || memcmp(&cmd.viewport, &lastVp, sizeof(gpu::Viewport)) != 0) {
            DkViewport vp;
            if (cmd.viewport.w > 0 && cmd.viewport.h > 0) {
                const float scaledX = cmd.viewport.x * scaleX;
                const float scaledY = cmd.viewport.y * scaleY;
                const float scaledW = cmd.viewport.w * scaleX;
                const float scaledH = cmd.viewport.h * scaleY;
                vp.x = static_cast<float>(winVpX) + scaledX;
                vp.y = static_cast<float>(winVpY + winVpH) - (scaledY + scaledH);
                vp.width = scaledW;
                vp.height = scaledH;
                vp.near = cmd.viewport.minDepth;
                vp.far = cmd.viewport.maxDepth;
            } else {
                vp.x = static_cast<float>(winVpX);
                vp.y = static_cast<float>(winVpY);
                vp.width = static_cast<float>(winVpW);
                vp.height = static_cast<float>(winVpH);
                vp.near = 0.0f;
                vp.far = 1.0f;
            }
            dkCmdBufSetViewports(cmdbuf, 0, &vp, 1);
            lastVp = cmd.viewport;
            vpSet = true;
        }

        if (!scSet || memcmp(&cmd.scissor, &lastSc, sizeof(gpu::Scissor)) != 0) {
            DkScissor sc;
            if (cmd.scissor.w > 0 && cmd.scissor.h > 0) {
                const float scX = static_cast<float>(cmd.scissor.x) * scaleX;
                const float scY = static_cast<float>(cmd.scissor.y) * scaleY;
                const float scW = static_cast<float>(cmd.scissor.w) * scaleX;
                const float scH = static_cast<float>(cmd.scissor.h) * scaleY;
                sc.x = winVpX + static_cast<s32>(scX);
                sc.y = static_cast<s32>(static_cast<float>(winVpY + winVpH) - (scY + scH));
                sc.width = static_cast<u32>(scW + 0.5f);
                sc.height = static_cast<u32>(scH + 0.5f);
            } else {
                sc.x = winVpX;
                sc.y = winVpY;
                sc.width = static_cast<u32>(winVpW);
                sc.height = static_cast<u32>(winVpH);
            }
            dkCmdBufSetScissors(cmdbuf, 0, &sc, 1);
            lastSc = cmd.scissor;
            scSet = true;
        }

        u32 drawRangeOff = s_prepDrawRangeOff[i];
        if (instanceCount > 1) {
            for (u32 p = 0; p < instanceCount; ++p) {
                const gpu::DrawCommand& c = frame->commands[i + p];
                if (c.vertexCount == 0) {
                    continue;
                }
                const gpu::DrawVtxUniforms* src = reinterpret_cast<const gpu::DrawVtxUniforms*>(
                    frame->uniformBuffer + c.drawVtxUniformOffset);
                rainfall::uniforms::packDrawVtxUniformsColumnMajor(&s_drawInstRepack[p], src);
            }
            drawRangeOff = rainfall::deko3d::streamUpload(
                &s_drawUniformStream, s_drawInstRepack,
                static_cast<u32>(instanceCount * sizeof(gpu::DrawVtxUniforms)),
                s_uniformBufferOffsetAlign);
        }

        const u32 stateRangeOff = s_prepStateRangeOff[i];
        const u32 boneRangeOff = s_prepBoneRangeOff[i];
        const u32 fragRangeOff = s_prepFragRangeOff[i];
        const u32 fragPaletteRangeOff = s_prepFragPaletteRangeOff[i];
        const bool hasFragPalette = (cmd.fragPaletteUniformOffset != 0xFFFFFFFFu);

        rainfall::deko3d::bindUniforms(cmdbuf, drawRangeOff, stateRangeOff, boneRangeOff, fragRangeOff,
                             fragPaletteRangeOff, instanceCount, hasFragPalette);

        if (hasShaderPipeline && cmd.numTexBindings > 0 &&
            cmd.texBindingsOffset != RF_GPU_TEXBINDINGS_OFFSET_NONE) {
            const gpu::TexBinding* cmdBindings = reinterpret_cast<const gpu::TexBinding*>(
                frame->texBindingsPool + cmd.texBindingsOffset);
            bool texChanged =
                !texBindingsSet || cmd.numTexBindings != lastNumTexBindings ||
                cmd.texBindingsOffset != lastTexBindingsOffset ||
                memcmp(cmdBindings, s_flushTexBindings, cmd.numTexBindings * sizeof(gpu::TexBinding)) != 0;
            if (texChanged) {
                rainfall::deko3d::bindTextures(cmdbuf, frame, cmdBindings, cmd.numTexBindings);
                memcpy(s_flushTexBindings, cmdBindings,
                       cmd.numTexBindings * sizeof(gpu::TexBinding));
                lastNumTexBindings = cmd.numTexBindings;
                lastTexBindingsOffset = cmd.texBindingsOffset;
                texBindingsSet = true;
            }
        }

        if (cmd.indexCount > 0) {
            DkMemBlock idxMem = deko3dGetIndexMemBlock();
            if (idxMem) {
                const DkGpuAddr indexAddr = dkMemBlockGetGpuAddr(idxMem);
                if (indexAddr != lastIndexAddr) {
                    dkCmdBufBindIdxBuffer(cmdbuf, DkIdxFormat_Uint32, indexAddr);
                    lastIndexAddr = indexAddr;
                }
                const u32 firstIndex = static_cast<u32>(cmd.indexOffset / sizeof(u32));
                dkCmdBufDrawIndexed(cmdbuf, pipeline->primitiveType, cmd.indexCount, instanceCount,
                                    firstIndex, 0, 0);
            }
        } else {
            const u32 firstVertex = cmd.vertexOffset / RF_GPU_FIXED_VERTEX_STRIDE;
            dkCmdBufDraw(cmdbuf, pipeline->primitiveType, cmd.vertexCount, instanceCount,
                         firstVertex, 0);
        }
        i += cmdSpan;
    }

    s_flushNumTexBindings = lastNumTexBindings;
    s_flushTexBindingsOffset = lastTexBindingsOffset;
    s_flushTexCacheValid = texBindingsSet;
}
} // namespace rainfall::deko3d


static constexpr u32 kPersistentVertexPageSize = 4u * 1024u * 1024u;
static constexpr u32 kMaxPersistentVertexPages = 16u;

namespace rainfall::deko {
struct PersistentVertexPage {
    rainfall::deko::GpuMem mem = RF_DEKO3D_GPU_MEM_EMPTY;
    u32 capacity = 0;
    u32 writeOffset = 0;
    u32 uploadedOffset = 0;
    std::vector<u8> shadow;
};
} // namespace rainfall::deko

static rainfall::deko::PersistentVertexPage s_persistentVertexPages[kMaxPersistentVertexPages];
static std::vector<rainfall::deko::GpuMem> s_retiredVertexPageMem;
static std::mutex s_persistentVertexMutex;
static u32 s_persistentVertexPageCount = 0;

namespace rainfall::deko3d {
static u32 getPersistentVertexPageCapacity(u32 size) {
    u32 capacity = kPersistentVertexPageSize;
    while (capacity < size) {
        if (capacity > 0x80000000u) {
            return 0;
        }
        capacity <<= 1;
    }
    return capacity;
}
} // namespace rainfall::deko3d


bool rainfall::backend::Deko3d::allocPersistentVertices(const void* data, u32 size,
                                              u64* outBufferHandle, u32* outOffset) {
    if (!data || size == 0 || !outBufferHandle || !outOffset) {
        return false;
    }

    rainfall::deko::PersistentVertexPage* targetPage = nullptr;
    u32 offset = 0;
    u32 pageIndex = 0;
    {
        std::lock_guard<std::mutex> lock(s_persistentVertexMutex);
        pageIndex = s_persistentVertexPageCount;
        if (pageIndex > 0) {
            rainfall::deko::PersistentVertexPage& page = s_persistentVertexPages[pageIndex - 1];
            if (page.writeOffset + size <= page.capacity) {
                pageIndex--;
            }
        }
        if (pageIndex == s_persistentVertexPageCount) {
            if (pageIndex >= kMaxPersistentVertexPages) {
                return false;
            }
            const u32 capacity = rainfall::deko3d::getPersistentVertexPageCapacity(size);
            if (capacity < size) {
                return false;
            }
            rainfall::deko::PersistentVertexPage& page = s_persistentVertexPages[pageIndex];
            page = {};
            try {
                page.shadow.resize(capacity);
            } catch (const std::bad_alloc&) {
                page = {};
                return false;
            }
            page.capacity = capacity;
            s_persistentVertexPageCount++;
        }
        rainfall::deko::PersistentVertexPage& page = s_persistentVertexPages[pageIndex];
        offset = page.writeOffset;
        page.writeOffset += size;
        targetPage = &page;
        *outBufferHandle = static_cast<u64>(pageIndex + 1u);
        *outOffset = offset;
        memcpy(targetPage->shadow.data() + offset, data, size);
    }
    return true;
}

namespace rainfall::deko3d {
static void freeRetiredVertexPagesLocked(void) {
    for (deko::GpuMem& retired : s_retiredVertexPageMem) {
        deko3dGpuMemFree(&retired);
    }
    s_retiredVertexPageMem.clear();
}

void flushPersistentVertexUploads(void) {
    std::lock_guard<std::mutex> lock(s_persistentVertexMutex);

    rainfall::deko3d::freeRetiredVertexPagesLocked();

    DkDevice device = deko3dGetDevice();
    for (u32 i = 0; i < s_persistentVertexPageCount; i++) {
        deko::PersistentVertexPage& page = s_persistentVertexPages[i];
        if (page.uploadedOffset >= page.writeOffset) {
            continue;
        }
        if (!deko3dGpuMemValid(&page.mem)) {
            deko3dGpuMemAlloc(&page.mem, page.capacity, 256u,
                              DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached);
        }
        u8* dst = static_cast<u8*>(deko3dGpuMemCpuAddr(&page.mem));
        if (!dst) {
            continue;
        }
        const u32 uploadOffset = page.uploadedOffset;
        const u32 uploadSize = page.writeOffset - uploadOffset;
        memcpy(dst + uploadOffset, page.shadow.data() + uploadOffset, uploadSize);
        deko3dGpuMemFlush(&page.mem, uploadOffset, uploadSize);
        page.uploadedOffset = page.writeOffset;
    }
}

DkGpuAddr resolveVertexBufferAddr(u64 vertexBufferHandle, u32* outSize) {
    if (vertexBufferHandle == 0) {
        DkMemBlock block = deko3dGetVertexMemBlock();
        if (!block) {
            return DK_GPU_ADDR_INVALID;
        }
        if (outSize) {
            *outSize = dkMemBlockGetSize(block);
        }
        return dkMemBlockGetGpuAddr(block);
    }
    const u32 pageIndex = static_cast<u32>(vertexBufferHandle - 1u);
    std::lock_guard<std::mutex> lock(s_persistentVertexMutex);
    if (pageIndex >= s_persistentVertexPageCount) {
        return DK_GPU_ADDR_INVALID;
    }
    deko::PersistentVertexPage& page = s_persistentVertexPages[pageIndex];
    if (!deko3dGpuMemValid(&page.mem)) {
        return DK_GPU_ADDR_INVALID;
    }
    if (outSize) {
        *outSize = page.writeOffset;
    }
    return deko3dGpuMemGpuAddr(&page.mem);
}
} // namespace rainfall::deko3d


void rainfall::backend::Deko3d::resetPersistentVertices() {
    rainfall::deko3d::resetPersistentVertices(nullptr);
}

namespace rainfall::deko3d {
void resetPersistentVertices(void* /*state*/) {
    std::lock_guard<std::mutex> lock(s_persistentVertexMutex);
    for (u32 i = 0; i < s_persistentVertexPageCount; i++) {
        deko::PersistentVertexPage& page = s_persistentVertexPages[i];
        if (deko3dGpuMemValid(&page.mem)) {
            try {
                s_retiredVertexPageMem.push_back(page.mem);
            } catch (const std::bad_alloc&) {
                deko3dGpuMemFree(&page.mem);
            }
        }
        page = {};
    }
    s_persistentVertexPageCount = 0;
}

void backendBootstrapInit(void) {
    if (!deko3dContextIsReady()) {
        deko3dContextInit();
    }
    if (!deko3dContextIsReady()) {
        return;
    }

    DkMemBlock codeMem = deko3dGetCodeMemBlock();
    uint32_t* codeOffset = deko3dGetCodeMemOffsetPtr();
    deko3dShaderInit(deko3dGetDevice(), &codeMem, codeOffset);

    PipelineCacheCallbacks pipelineCb = {};
    pipelineCb.createPipelineWithState = pipelineCacheCreate;
    pipelineCb.destroyPipeline = pipelineCacheDestroy;
    g_rfPipelineCache.init(pipelineCb);
    g_rfPipelineCache.clear();

    rainfall::deko3d::initUniformStream(&s_drawUniformStream, deko::UniformStream::Draw);
    rainfall::deko3d::initUniformStream(&s_stateUniformStream, deko::UniformStream::State);
    rainfall::deko3d::initUniformStream(&s_boneUniformStream, deko::UniformStream::Bone);
    rainfall::deko3d::initUniformStream(&s_fragUniformStream, deko::UniformStream::Frag);
    rainfall::deko3d::initUniformStream(&s_fragPaletteUniformStream, deko::UniformStream::FragPalette);
    rainfall::deko3d::invalidateCachedDrawStateInternal();
    rainfall::deko3d::setupVertexLayout();

    rainfall::shader::BootstrapTarget bp;
    bp.language = shader::Lang::Glsl;
    bp.maxDrawInstances = RF_DEKO3D_MAX_DRAW_INSTANCES;
    bp.explicitBindings = true;
    bp.boneWithPrev = false;
    bp.drawArray = true;
    std::string bootstrapVSSource = std::string("#version 460\n") +
                                    rainfall::shader::bootstrapVertex(bp);
    std::string bootstrapFSSource = std::string("#version 460\n") +
                                    rainfall::shader::bootstrapFragment(bp);
    if (!rainfall::deko3d::compileShaderStage(pipeline_stage_vertex, bootstrapVSSource.c_str(), &s_bootstrapVS) ||
        !rainfall::deko3d::compileShaderStage(pipeline_stage_fragment, bootstrapFSSource.c_str(), &s_bootstrapFS)) {
        fprintf(stderr, "[deko3d] failed to compile bootstrap shaders\n");
        return;
    }

    s_bootstrapPipelineTriList =
        createPipelineWithState(s_bootstrapVS, s_bootstrapFS, DkPrimitive_Triangles, nullptr);
    s_bootstrapPipelineTriStrip =
        createPipelineWithState(s_bootstrapVS, s_bootstrapFS, DkPrimitive_TriangleStrip, nullptr);
    s_bootstrapPipelineLineList =
        createPipelineWithState(s_bootstrapVS, s_bootstrapFS, DkPrimitive_Lines, nullptr);
    s_bootstrapPipelineLineStrip =
        createPipelineWithState(s_bootstrapVS, s_bootstrapFS, DkPrimitive_LineStrip, nullptr);
    s_bootstrapPipelinePoints =
        createPipelineWithState(s_bootstrapVS, s_bootstrapFS, DkPrimitive_Points, nullptr);

    createWhiteTexture();

    {
        texturecache::Callbacks texCb = {};
        texCb.textureCreate = deko3dTexCacheCreate;
        texCb.textureCreateExplicit = deko3dTexCacheCreateExplicit;
        texCb.textureDestroy = deko3dTexCacheDestroy;
        texCb.efbLookup = deko3dTexCacheEFBLookup;
        texCb.efbIsKnownDest = rainfall::deko3d::efbIsKnownDest;
        texCb.efbInvalidateRange = rainfall::deko3d::efbInvalidateRange;
        g_rfTextureCache.init(texCb, reinterpret_cast<PaletteEntry*>(g_palettes));
    }
}

void backendBootstrapShutdown(void) {
    rainfall::deko3d::invalidateCachedDrawStateInternal();
    rainfall::deko3d::waitForUniformStreams();

    g_rfPipelineCache.clear();
    g_rfPipelineCache.shutdown();

    delete s_bootstrapPipelineTriList;
    delete s_bootstrapPipelineTriStrip;
    delete s_bootstrapPipelineLineList;
    delete s_bootstrapPipelineLineStrip;
    delete s_bootstrapPipelinePoints;
    s_bootstrapPipelineTriList = nullptr;
    s_bootstrapPipelineTriStrip = nullptr;
    s_bootstrapPipelineLineList = nullptr;
    s_bootstrapPipelineLineStrip = nullptr;
    s_bootstrapPipelinePoints = nullptr;

    s_samplerCache.clear();
    for (auto& slot : s_textureSlots) {
        deko3dGpuMemFree(&slot.mem);
    }
    s_textureSlots.clear();
    s_imageDescUsed = 1;
    s_samplerDescUsed = 1;

    {
        std::lock_guard<std::mutex> lock(s_pendingTexUploadsMutex);
        for (auto& p : s_pendingTexUploads) {
            free(p.transfer);
        }
        s_pendingTexUploads.clear();
    }

    rainfall::deko3d::resetPersistentVertices(nullptr);
    {
        std::lock_guard<std::mutex> lock(s_persistentVertexMutex);
        rainfall::deko3d::freeRetiredVertexPagesLocked();
    }

    if (g_rfBackend) {
        g_rfBackend->efbCopyCleanup();
        g_rfBackend->efbFlushDeferredDestroy();
        g_rfBackend->shaderShutdown();
    }
    s_deferredTextureDestroys.clear();
}
} // namespace rainfall::deko3d


void rainfall::backend::Deko3d::flushDrawCommands(rainfall::gpu::FrameData* /*frame*/) {}
void rainfall::backend::Deko3d::flushDrawCommandRange(rainfall::gpu::FrameData* /*frame*/, u32 /*startCmd*/,
                                            u32 /*endCmd*/) {}
