#include "rainfall/dev/tweaker.h"
#include "rainfall/dev/stats.h"
#include "rainfall/render/rf_host_alloc.h"
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/gpu/gpu_hash.h"
#include "rainfall/render/gpu/gpu_pipeline.h"
#include "rainfall/render/rf/renderer.h"
#include "rainfall/render/common/efb_copy_policy.h"
#include "rainfall/render/common/efb_dest_table.h"
#include "rainfall/render/common/gx_render_maps.h"
#include "rainfall/render/common/sampler_cache_key.h"
#include "rainfall/render/common/shader_gen_common.h"
#include "rainfall/render/gpu/cache_io.h"
#include "rainfall/render/gpu/rf_overflow_log.h"
#include "dolphin/gx.h"
#include "rainfall/render/gx_internal/internal.h"
#include "rainfall/render/gx_internal/device.hpp"
#include "rainfall/render/gx_internal/shader.h"
#include "rainfall/render/texture/texture_cache.h"
#include "rainfall/render/gpu/pipeline_cache.h"
#include "rainfall/profiling.h"
#include "rainfall/phase.h"
#include "gpu_track_sdl.h"
#include "rainfall/log.h"
#include <string>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <unordered_set>
#include "backend_sdlgpu_internal.h"

#if defined(__APPLE__) && !PLATFORM_IOS
namespace rainfall::gpu {
bool isOnRenderThread();
bool isRenderThreadReady();
void textureWakeRenderThread();
bool textureHasDeferredMacOSWork();
} // namespace rainfall::gpu

#endif

#include <cmath>

namespace rainfall::gpu {
void shaderInit(SDL_GPUDevice* device);
void shaderPrecompile();
void shaderPrecompileBegin();
void shaderPrecompileCancel();
void shaderFlushCacheLogsSDL();
bool shaderGetOrCreate(u64 hash, const void* config, SDL_GPUShader** outVS,
                                       SDL_GPUShader** outFS, u32* outNumSamplers);
bool shaderLookupConfigSDL(u64 hash, void* outConfig);
} // namespace rainfall::gpu

#include <SDL3/SDL.h>
#if HAS_SHADERCROSS
#include <SDL3_shadercross/SDL_shadercross.h>
#endif
#if PLATFORM_IOS || PLATFORM_ANDROID
extern "C" {
#include <vkd3d_shader.h>
}
#endif
#if PLATFORM_ANDROID
#include <spirv-tools/optimizer.hpp>
#endif
#include <mutex>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <unordered_map>
#include <vector>

static SDL_GPUDevice* s_device = nullptr;
namespace rainfall::gpu {
static SDL_GPUTextureFormat s_swapchainFormat = SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
static SDL_GPUTextureFormat s_depthFormat = SDL_GPU_TEXTUREFORMAT_D24_UNORM_S8_UINT;

static rainfall::gpu::PipelineConfig s_config = {};

static SDL_GPUShader* s_bootstrapVS = nullptr;
static SDL_GPUShader* s_bootstrapFS = nullptr;

static SDL_GPUGraphicsPipeline* s_bootstrapPipelineTriList = nullptr;
static SDL_GPUGraphicsPipeline* s_bootstrapPipelineTriStrip = nullptr;
static SDL_GPUGraphicsPipeline* s_bootstrapPipelineLineList = nullptr;
static SDL_GPUGraphicsPipeline* s_bootstrapPipelineLineStrip = nullptr;
static SDL_GPUGraphicsPipeline* s_bootstrapPipelinePoints = nullptr;

static SDL_PropertiesID s_shaderProps = 0;


static bool s_shadercrossReady = false;
static SDL_GPUShaderFormat s_deviceFormats = SDL_GPU_SHADERFORMAT_INVALID;
static SDL_GPUShaderFormat s_targetFormat = SDL_GPU_SHADERFORMAT_INVALID;

static char s_shaderCacheDir[512] = "";
static std::atomic<u32> s_diskCacheHits(0);
static std::atomic<u32> s_diskCacheMisses(0);
} // namespace rainfall::gpu


namespace rainfall::gpu {
struct TextureDeferredReleaseEntry {
    SDL_GPUTexture* texture;
    u32 deferFrame;
};
} // namespace rainfall::gpu
namespace rainfall::gpu {
static std::vector<rainfall::gpu::TextureDeferredReleaseEntry, rainfall::HostAllocator<rainfall::gpu::TextureDeferredReleaseEntry> > s_textureDeferredRelease;
static std::mutex s_textureDeferredReleaseMutex;
static void releaseSamplerCallback(void* userdata);
static void releaseTextureCallback(void* userdata);
static void releaseTransferBufferCallback(void* userdata);

static std::mutex s_intensityTexturesMutex;
static std::unordered_map<SDL_GPUTexture*, u8> s_intensityTextures;

static void intensityTextureRemember(SDL_GPUTexture* tex, u8 gpuFormat) {
    std::lock_guard<std::mutex> lock(s_intensityTexturesMutex);
    s_intensityTextures[tex] = gpuFormat;
}

static void intensityTextureForget(SDL_GPUTexture* tex) {
    std::lock_guard<std::mutex> lock(s_intensityTexturesMutex);
    s_intensityTextures.erase(tex);
}

static u8 intensityTextureFormat(SDL_GPUTexture* tex) {
    std::lock_guard<std::mutex> lock(s_intensityTexturesMutex);
    auto it = s_intensityTextures.find(tex);
    return it != s_intensityTextures.end() ? it->second : (u8)rainfall::texturecache::kFmtRgba8;
}

static u32 intensityMaskForBindings(const TexBinding* bindings, u8 count) {
    u32 mask = 0;
    for (u8 t = 0; t < count && t < 8; t++) {
        const u8 fmt = (u8)bindings[t].format;
        if (!(fmt == GX_TF_I4 || fmt == GX_TF_I8 || fmt == GX_TF_IA4 || fmt == GX_TF_IA8) ||
            !bindings[t].texture)
            continue;
        const u8 intensity = intensityTextureFormat((SDL_GPUTexture*)bindings[t].texture);
        if (intensity == rainfall::texturecache::kFmtR8)
            mask |= (1u << t);
        else if (intensity == rainfall::texturecache::kFmtRg8)
            mask |= (1u << (t + 8));
    }
    return mask;
}


static bool loadCachedBytecode(u64 srcHash, SDL_GPUShaderFormat fmt, SDL_GPUShaderStage stage,
                               void** outData, size_t* outSize) {
    if (!s_shaderCacheDir[0])
        return false;
    char path[600];
    snprintf(path, sizeof(path), "%s/v%u_%016llx_%x_%d.bin", s_shaderCacheDir,
             (u32)rainfall::gpu::kCacheVersion, (unsigned long long)srcHash, fmt, (int)stage);
    return rainfall::cache::blobRead(path, outData, outSize);
}

static void saveCachedBytecode(u64 srcHash, SDL_GPUShaderFormat fmt, SDL_GPUShaderStage stage,
                               const void* data, size_t size) {
    if (!s_shaderCacheDir[0])
        return;
    char path[600];
    snprintf(path, sizeof(path), "%s/v%u_%016llx_%x_%d.bin", s_shaderCacheDir,
             (u32)rainfall::gpu::kCacheVersion, (unsigned long long)srcHash, fmt, (int)stage);
    rainfall::cache::blobWrite(path, data, size);
}

#if PLATFORM_IOS || PLATFORM_ANDROID
static std::mutex s_vkd3dCompileMutex;
} // namespace rainfall::gpu


namespace rainfall::gpu {
static void* compileSPIRVFromHLSLVKD3D(const char* source, const char* entrypoint,
                                         SDL_GPUShaderStage stage, size_t* outSize) {
    std::lock_guard<std::mutex> vkd3dGuard(s_vkd3dCompileMutex);
    const char* profile = (stage == SDL_GPU_SHADERSTAGE_VERTEX) ? "vs_5_1" : "ps_5_1";
    struct vkd3d_shader_resource_binding bindings[5 + 8 + 8];
    int bi = 0;
    for (int r = 0; r < 3; r++, bi++)
        bindings[bi] = { VKD3D_SHADER_DESCRIPTOR_TYPE_CBV, 1, (unsigned)r,
            VKD3D_SHADER_VISIBILITY_ALL, VKD3D_SHADER_BINDING_FLAG_BUFFER, { 1, (unsigned)r, 1 } };
    for (int r = 0; r < 2; r++, bi++)
        bindings[bi] = { VKD3D_SHADER_DESCRIPTOR_TYPE_CBV, 3, (unsigned)r,
            VKD3D_SHADER_VISIBILITY_ALL, VKD3D_SHADER_BINDING_FLAG_BUFFER, { 3, (unsigned)r, 1 } };
#if !PLATFORM_ANDROID
    for (int r = 0; r < 8; r++, bi++)
        bindings[bi] = { VKD3D_SHADER_DESCRIPTOR_TYPE_SRV, 2, (unsigned)r,
            VKD3D_SHADER_VISIBILITY_ALL, VKD3D_SHADER_BINDING_FLAG_IMAGE, { 2, (unsigned)r, 1 } };
    for (int r = 0; r < 8; r++, bi++)
        bindings[bi] = { VKD3D_SHADER_DESCRIPTOR_TYPE_SAMPLER, 2, (unsigned)r,
            VKD3D_SHADER_VISIBILITY_ALL, VKD3D_SHADER_BINDING_FLAG_IMAGE, { 2, (unsigned)r, 1 } };
#endif

    struct vkd3d_shader_interface_info iface = {};
    iface.type = VKD3D_SHADER_STRUCTURE_TYPE_INTERFACE_INFO;
    iface.bindings = bindings;
    iface.binding_count = (unsigned)bi;

#if PLATFORM_ANDROID
    struct vkd3d_shader_combined_resource_sampler combined[16];
    for (int r = 0; r < 8; r++) {
        combined[r] = { 2, (unsigned)r, 2, (unsigned)r, VKD3D_SHADER_VISIBILITY_ALL,
                        VKD3D_SHADER_BINDING_FLAG_IMAGE, { 2, (unsigned)r, 1 } };
        combined[8 + r] = { 2, (unsigned)r, 0, VKD3D_SHADER_DUMMY_SAMPLER_INDEX,
                            VKD3D_SHADER_VISIBILITY_ALL, VKD3D_SHADER_BINDING_FLAG_IMAGE,
                            { 2, (unsigned)r, 1 } };
    }
    iface.combined_samplers = combined;
    iface.combined_sampler_count = 16;

    struct vkd3d_shader_spirv_target_info spirvTarget = {};
    spirvTarget.type = VKD3D_SHADER_STRUCTURE_TYPE_SPIRV_TARGET_INFO;
    spirvTarget.entry_point = entrypoint;
    spirvTarget.environment = VKD3D_SHADER_SPIRV_ENVIRONMENT_VULKAN_1_0;
    iface.next = &spirvTarget;
#endif

    struct vkd3d_shader_hlsl_source_info hsrc = {};
    hsrc.type = VKD3D_SHADER_STRUCTURE_TYPE_HLSL_SOURCE_INFO;
    hsrc.entry_point = entrypoint;
    hsrc.profile = profile;
    hsrc.next = &iface;

    struct vkd3d_shader_compile_info ci = {};
    ci.type = VKD3D_SHADER_STRUCTURE_TYPE_COMPILE_INFO;
    ci.next = &hsrc;
    ci.source.code = source;
    ci.source.size = strlen(source);
    ci.source_type = VKD3D_SHADER_SOURCE_HLSL;
    ci.target_type = VKD3D_SHADER_TARGET_SPIRV_BINARY;

    struct vkd3d_shader_code output = {};
    char* msgs = nullptr;
    int ret = vkd3d_shader_compile(&ci, &output, &msgs);
    if (msgs) {
        if (ret != VKD3D_OK && msgs[0])
            rainfall::logging::info("sdl", "vkd3d: %s", msgs);
        vkd3d_shader_free_messages(msgs);
    }
    if (ret != VKD3D_OK)
        return nullptr;

    const uint32_t* words = (const uint32_t*)output.code;
    size_t wordCount = output.size / sizeof(uint32_t);

#if PLATFORM_ANDROID
    spvtools::Optimizer opt(SPV_ENV_VULKAN_1_0);
    opt.SetMessageConsumer([](spv_message_level_t, const char*, const spv_position_t&,
                              const char*) {});
    opt.RegisterPerformancePasses(true);
    std::vector<uint32_t> optimized;
    if (opt.Run(words, wordCount, &optimized) && !optimized.empty()) {
        void* result = SDL_malloc(optimized.size() * sizeof(uint32_t));
        if (result) {
            memcpy(result, optimized.data(), optimized.size() * sizeof(uint32_t));
            *outSize = optimized.size() * sizeof(uint32_t);
            vkd3d_shader_free_shader_code(&output);
            return result;
        }
    }
#endif

    void* raw = SDL_malloc(output.size);
    if (raw) {
        memcpy(raw, output.code, output.size);
        *outSize = output.size;
    }
    vkd3d_shader_free_shader_code(&output);
    return raw;
}
}

namespace rainfall::gpu {

#endif

#if HAS_SHADERCROSS || defined(__APPLE__)
static SDL_GPUShader* compileShaderDirect(SDL_GPUDevice* device, const char* source, u64 srcHash,
                                          const char* entrypoint, SDL_GPUShaderStage stage,
                                          u32 numUniformBuffers, u32 numSamplers) {
    void* compiledCode = nullptr;
    size_t compiledSize = 0;

    if (s_targetFormat == SDL_GPU_SHADERFORMAT_MSL && strstr(source, "<metal_stdlib>")) {
        compiledCode = SDL_strdup(source);
        compiledSize = strlen(source);
    }
#if HAS_SHADERCROSS
    else {
        SDL_ShaderCross_HLSL_Info hlslInfo = {};
        hlslInfo.source = source;
        hlslInfo.entrypoint = entrypoint;
        hlslInfo.shader_stage = (stage == SDL_GPU_SHADERSTAGE_VERTEX) ?
                                    SDL_SHADERCROSS_SHADERSTAGE_VERTEX :
                                    SDL_SHADERCROSS_SHADERSTAGE_FRAGMENT;
        hlslInfo.props = s_shaderProps;

        rainfall::PhaseScope dxcScope(RF_PHASE_DXC_COMPILE, "dxc-compile");
        if (s_targetFormat == SDL_GPU_SHADERFORMAT_SPIRV) {
#if PLATFORM_ANDROID
            compiledCode = rainfall::gpu::compileSPIRVFromHLSLVKD3D(source, entrypoint, stage, &compiledSize);
#else
            compiledCode = SDL_ShaderCross_CompileSPIRVFromHLSL(&hlslInfo, &compiledSize);
#endif
        } else if (s_targetFormat == SDL_GPU_SHADERFORMAT_DXIL) {
            compiledCode = SDL_ShaderCross_CompileDXILFromHLSL(&hlslInfo, &compiledSize);
        } else if (s_targetFormat == SDL_GPU_SHADERFORMAT_DXBC) {
            compiledCode = SDL_ShaderCross_CompileDXBCFromHLSL(&hlslInfo, &compiledSize);
        } else if (s_targetFormat == SDL_GPU_SHADERFORMAT_MSL) {
            size_t spirvSize = 0;
            void* spirvCode = nullptr;
#if PLATFORM_IOS
            spirvCode = rainfall::gpu::compileSPIRVFromHLSLVKD3D(source, entrypoint, stage, &spirvSize);
            if (spirvCode)
                entrypoint = "main";
#else
            spirvCode = SDL_ShaderCross_CompileSPIRVFromHLSL(&hlslInfo, &spirvSize);
#endif
            if (spirvCode) {
                SDL_ShaderCross_SPIRV_Info spirvInfo = {};
                spirvInfo.bytecode = (const Uint8*)spirvCode;
                spirvInfo.bytecode_size = spirvSize;
                spirvInfo.entrypoint = entrypoint;
                spirvInfo.shader_stage = hlslInfo.shader_stage;
                spirvInfo.props = 0;

                compiledCode = (void*)SDL_ShaderCross_TranspileMSLFromSPIRV(&spirvInfo);
                if (compiledCode) {
                    compiledSize = strlen((const char*)compiledCode);
                }
                SDL_free(spirvCode);
            }
        }
    }
#endif

    if (!compiledCode) {
        const char* err = SDL_GetError();
        rainfall::logging::error("sdl", "Compile FAILED fmt=%d stage=%d err=%s", (int)s_targetFormat,
                 (int)stage, (err && *err) ? err : "(none)");
        return nullptr;
    }

    saveCachedBytecode(srcHash, s_targetFormat, stage, compiledCode, compiledSize);

    SDL_GPUShaderCreateInfo shaderCI = {};
    shaderCI.entrypoint = entrypoint;
    shaderCI.stage = stage;
    shaderCI.format = s_targetFormat;
    shaderCI.num_samplers = numSamplers;
    shaderCI.num_uniform_buffers = numUniformBuffers;
    shaderCI.num_storage_textures = 0;
    shaderCI.num_storage_buffers = 0;
    shaderCI.code = (const Uint8*)compiledCode;
    shaderCI.code_size = compiledSize;

    const char* first = entrypoint;
    const char* second = nullptr;
    if (s_targetFormat == SDL_GPU_SHADERFORMAT_MSL && !strcmp(entrypoint, "main")) {
        first = "main0";
        second = "main";
    }

    shaderCI.entrypoint = first;
    SDL_GPUShader* shader;
    {
        rainfall::gpu::DeviceScopeLock lock;
        shader = SDL_CreateGPUShader(device, &shaderCI);
        if (!shader && second) {
            shaderCI.entrypoint = second;
            shader = SDL_CreateGPUShader(device, &shaderCI);
        }
    }
    SDL_free(compiledCode);
    return shader;
}
#endif
} // namespace rainfall::gpu


namespace rainfall::gpu {
u64 hashShaderSource(const char* source) {
    if (!source) return 0;
    return rainfall::hash::hashFnv1a(source, strlen(source));
}

SDL_GPUShader* createShaderFromCachedSource(SDL_GPUDevice* device, u64 srcHash,
                                                            const char* entrypoint,
                                                            SDL_GPUShaderStage stage,
                                                            u32 numUniformBuffers,
                                                            u32 numSamplers) {
#if HAS_SHADERCROSS || defined(__APPLE__)
    if (!s_shadercrossReady || s_targetFormat == SDL_GPU_SHADERFORMAT_INVALID)
        return nullptr;

    void* cachedData = nullptr;
    size_t cachedSize = 0;
    if (!loadCachedBytecode(srcHash, s_targetFormat, stage, &cachedData, &cachedSize))
        return nullptr;

    SDL_GPUShaderCreateInfo shaderCI = {};
    shaderCI.stage = stage;
    shaderCI.format = s_targetFormat;
    shaderCI.num_samplers = numSamplers;
    shaderCI.num_uniform_buffers = numUniformBuffers;
    shaderCI.num_storage_textures = 0;
    shaderCI.num_storage_buffers = 0;
    shaderCI.code = (const Uint8*)cachedData;
    shaderCI.code_size = cachedSize;

    const char* first = entrypoint;
    const char* second = nullptr;
    if (s_targetFormat == SDL_GPU_SHADERFORMAT_MSL && !strcmp(entrypoint, "main")) {
        first = "main0";
        second = "main";
    }

    shaderCI.entrypoint = first;
    SDL_GPUShader* shader;
    {
        rainfall::gpu::DeviceScopeLock lock;
        shader = SDL_CreateGPUShader(device, &shaderCI);
        if (!shader && second) {
            shaderCI.entrypoint = second;
            shader = SDL_CreateGPUShader(device, &shaderCI);
        }
    }

    rainfall::cache::blobFree(cachedData);
    if (shader)
        s_diskCacheHits++;
    return shader;
#else
    return nullptr;
#endif
}

SDL_GPUShader* compileShaderFromHLSLHashed(SDL_GPUDevice* device, const char* source,
                                                u64 srcHash, const char* entrypoint,
                                                SDL_GPUShaderStage stage, u32 numUniformBuffers,
                                                u32 numSamplers) {
#if HAS_SHADERCROSS || defined(__APPLE__)
    if (!s_shadercrossReady) {
        static int s_w = 0;
        if (s_w++ < 3)
            rainfall::logging::error("sdl", "NOT READY");
        return nullptr;
    }
    if (s_targetFormat == SDL_GPU_SHADERFORMAT_INVALID) {
        static int s_w2 = 0;
        if (s_w2++ < 3)
            rainfall::logging::error("sdl", "INVALID FORMAT");
        return nullptr;
    }

    SDL_GPUShader* cached = rainfall::gpu::createShaderFromCachedSource(device, srcHash, entrypoint, stage,
                                                              numUniformBuffers, numSamplers);
    if (cached)
        return cached;

    s_diskCacheMisses++;
    return compileShaderDirect(device, source, srcHash, entrypoint, stage, numUniformBuffers,
                               numSamplers);
#else
    return nullptr;
#endif
}

SDL_GPUShader* compileShaderFromHLSL(SDL_GPUDevice* device, const char* source,
                                          const char* entrypoint, SDL_GPUShaderStage stage,
                                          u32 numUniformBuffers, u32 numSamplers) {
    if (!source)
        return nullptr;
    return rainfall::gpu::compileShaderFromHLSLHashed(device, source, rainfall::hash::hashFnv1a(source, strlen(source)),
                                            entrypoint, stage, numUniformBuffers, numSamplers);
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
static SDL_GPUVertexAttribute s_vertexAttributes[] = {
    {rainfall::gpu::kAttrPosition, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0},
    {rainfall::gpu::kAttrNormal, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 12},
    {rainfall::gpu::kAttrColor0, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, 24},
    {rainfall::gpu::kAttrColor1, 0, SDL_GPU_VERTEXELEMENTFORMAT_UBYTE4_NORM, 28},
    {rainfall::gpu::kAttrTex0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 32},
    {rainfall::gpu::kAttrTex1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 40},
    {6, 0, SDL_GPU_VERTEXELEMENTFORMAT_UINT, 48},
    {7, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 52},
};

static SDL_GPUBlendFactor gxToSDLBlendFactor(u8 gxFactor, bool isSrcFactor) {
    switch (rainfall::gx::resolveBlendFactor(gxFactor, isSrcFactor ? 1 : 0)) {
    case rainfall::gpu::BlendFactor::Zero:
        return SDL_GPU_BLENDFACTOR_ZERO;
    case rainfall::gpu::BlendFactor::One:
        return SDL_GPU_BLENDFACTOR_ONE;
    case rainfall::gpu::BlendFactor::SrcColor:
        return SDL_GPU_BLENDFACTOR_SRC_COLOR;
    case rainfall::gpu::BlendFactor::InvSrcColor:
        return SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_COLOR;
    case rainfall::gpu::BlendFactor::DstColor:
        return SDL_GPU_BLENDFACTOR_DST_COLOR;
    case rainfall::gpu::BlendFactor::InvDstColor:
        return SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_COLOR;
    case rainfall::gpu::BlendFactor::SrcAlpha:
        return SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    case rainfall::gpu::BlendFactor::InvSrcAlpha:
        return SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    case rainfall::gpu::BlendFactor::DstAlpha:
        return SDL_GPU_BLENDFACTOR_DST_ALPHA;
    case rainfall::gpu::BlendFactor::InvDstAlpha:
        return SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_ALPHA;
    default:
        return SDL_GPU_BLENDFACTOR_ONE;
    }
}

static SDL_GPUCompareOp gxToSDLCompareOp(u8 gxFunc) {
    switch (rainfall::gx::resolveCompareOp(gxFunc)) {
    case rainfall::gpu::CompareOp::Never:
        return SDL_GPU_COMPAREOP_NEVER;
    case rainfall::gpu::CompareOp::Less:
        return SDL_GPU_COMPAREOP_GREATER;
    case rainfall::gpu::CompareOp::Equal:
        return SDL_GPU_COMPAREOP_EQUAL;
    case rainfall::gpu::CompareOp::Lequal:
        return SDL_GPU_COMPAREOP_GREATER_OR_EQUAL;
    case rainfall::gpu::CompareOp::Greater:
        return SDL_GPU_COMPAREOP_LESS;
    case rainfall::gpu::CompareOp::Nequal:
        return SDL_GPU_COMPAREOP_NOT_EQUAL;
    case rainfall::gpu::CompareOp::Gequal:
        return SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
    case rainfall::gpu::CompareOp::Always:
        return SDL_GPU_COMPAREOP_ALWAYS;
    default:
        return SDL_GPU_COMPAREOP_GREATER_OR_EQUAL;
    }
}

static SDL_GPUCullMode gxToSDLCullMode(u8 gxCull) {
    rainfall::gx::CullState c = rainfall::gx::resolveCull(gxCull);
    if (!c.enabled)
        return SDL_GPU_CULLMODE_NONE;
    return c.cullFront ? SDL_GPU_CULLMODE_FRONT : SDL_GPU_CULLMODE_BACK;
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
inline constexpr u32 kFailMaxDistinct = 32u;
} // namespace rainfall::gpu

namespace rainfall::gpu {
static std::mutex s_pipelineFailMutex;
static u64 s_pipelineFailHashes[rainfall::gpu::kFailMaxDistinct];
static u32 s_pipelineFailDistinct = 0;
static u32 s_pipelineFailTotal = 0;
static u32 s_pipelineFailNextSummary = 10;
static bool s_pipelineFailCapWarned = false;

static u64 hashPipelineFailWords(const u32* words, u32 count) {
    u64 h = 14695981039346656037ULL;
    for (u32 i = 0; i < count; i++) {
        for (u32 b = 0; b < 4; b++) {
            h ^= (u64)((words[i] >> (b * 8)) & 0xFFu);
            h *= 1099511628211ULL;
        }
    }
    return h;
}

static void reportPipelineFailuresLocked() {
    rainfall::logging::error("sdl", "pipeline failure summary: total=%u distinct=%u%s", s_pipelineFailTotal,
             s_pipelineFailDistinct,
             s_pipelineFailCapWarned ? " (distinct log cap reached, further configs silent)" : "");
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
void pipelineReportFailures() {
    std::lock_guard<std::mutex> lock(s_pipelineFailMutex);
    if (s_pipelineFailTotal == 0)
        return;
    reportPipelineFailuresLocked();
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
static SDL_GPUGraphicsPipeline* createPipelineWithState(SDL_GPUShader* vs, SDL_GPUShader* fs,
                                                        SDL_GPUPrimitiveType primType,
                                                        const rainfall::gpu::RenderState* state) {
    SDL_GPUVertexBufferDescription vbDesc = {};
    vbDesc.slot = 0;
    vbDesc.pitch = rainfall::gpu::kFixedVertexStride;
    vbDesc.input_rate = SDL_GPU_VERTEXINPUTRATE_VERTEX;
    vbDesc.instance_step_rate = 0;

    SDL_GPUVertexInputState vertexInput = {};
    vertexInput.vertex_buffer_descriptions = &vbDesc;
    vertexInput.num_vertex_buffers = 1;
    vertexInput.vertex_attributes = s_vertexAttributes;
    vertexInput.num_vertex_attributes = sizeof(s_vertexAttributes) / sizeof(s_vertexAttributes[0]);

    SDL_GPURasterizerState rasterizer = {};
#if RAINFALL_DEV_MODE
    {
        rainfall::dev::GXOverrides* ov = rainfall::dev::tweakerGetOverrides();
        rasterizer.fill_mode =
            (ov && ov->forceWireframe) ? SDL_GPU_FILLMODE_LINE : SDL_GPU_FILLMODE_FILL;
    }
#else
    rasterizer.fill_mode = SDL_GPU_FILLMODE_FILL;
#endif
    rasterizer.cull_mode = state ? gxToSDLCullMode(state->cullMode) : SDL_GPU_CULLMODE_NONE;
    rasterizer.front_face = SDL_GPU_FRONTFACE_CLOCKWISE;
    rasterizer.enable_depth_clip = state ? (state->depthClip ? true : false) : true;

    SDL_GPUMultisampleState multisample = {};
    multisample.sample_count = SDL_GPU_SAMPLECOUNT_1;

    SDL_GPUDepthStencilState depthStencil = {};
    if (state && state->depthTest) {
        depthStencil.compare_op = gxToSDLCompareOp(state->depthFunc);
        depthStencil.enable_depth_test = true;
        depthStencil.enable_depth_write = state->depthWrite ? true : false;
    } else {
        depthStencil.compare_op = SDL_GPU_COMPAREOP_ALWAYS;
        depthStencil.enable_depth_test = false;
        depthStencil.enable_depth_write = false;
    }

    SDL_GPUColorTargetBlendState blendState = {};
    if (state) {
        switch (state->blendMode) {
        case 1:
            blendState.enable_blend = true;
            blendState.src_color_blendfactor = gxToSDLBlendFactor(state->srcFactor, true);
            blendState.dst_color_blendfactor = gxToSDLBlendFactor(state->dstFactor, false);
            blendState.color_blend_op = SDL_GPU_BLENDOP_ADD;
            blendState.src_alpha_blendfactor = gxToSDLBlendFactor(state->srcFactor, true);
            blendState.dst_alpha_blendfactor = gxToSDLBlendFactor(state->dstFactor, false);
            blendState.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
            break;
        case 2: {
            blendState.enable_blend = true;
            blendState.color_blend_op = SDL_GPU_BLENDOP_ADD;
            blendState.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
            switch (state->logicOp) {
            case 0:
                blendState.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
                blendState.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
                break;
            case 1:
                blendState.src_color_blendfactor = SDL_GPU_BLENDFACTOR_DST_COLOR;
                blendState.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
                break;
            case 3:
                blendState.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
                blendState.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
                break;
            case 4:
                blendState.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
                blendState.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
                break;
            case 5:
                blendState.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_DST_COLOR;
                blendState.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
                break;
            case 7:
                blendState.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
                blendState.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
                break;
            case 15:
                blendState.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
                blendState.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
                break;
            default:
                blendState.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
                blendState.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
                break;
            }
            blendState.src_alpha_blendfactor = blendState.src_color_blendfactor;
            blendState.dst_alpha_blendfactor = blendState.dst_color_blendfactor;
            break;
        }
        case 3:
            blendState.enable_blend = true;
            blendState.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
            blendState.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
            blendState.color_blend_op = SDL_GPU_BLENDOP_REVERSE_SUBTRACT;
            blendState.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
            blendState.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
            blendState.alpha_blend_op = SDL_GPU_BLENDOP_REVERSE_SUBTRACT;
            break;
        default:
            blendState.enable_blend = false;
            blendState.src_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
            blendState.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
            blendState.color_blend_op = SDL_GPU_BLENDOP_ADD;
            blendState.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
            blendState.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
            blendState.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
            break;
        }

        if (state->dstAlphaEnabled && blendState.enable_blend) {
            blendState.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
            blendState.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
            blendState.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        }

        u8 mask = 0;
        if (state->colorWrite)
            mask |= SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B;
        if (state->alphaWrite)
            mask |= SDL_GPU_COLORCOMPONENT_A;
        blendState.color_write_mask = mask;
        blendState.enable_color_write_mask = true;
    } else {
        blendState.enable_blend = true;
        blendState.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
        blendState.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        blendState.color_blend_op = SDL_GPU_BLENDOP_ADD;
        blendState.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
        blendState.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
        blendState.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
        blendState.color_write_mask = SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G |
                                      SDL_GPU_COLORCOMPONENT_B | SDL_GPU_COLORCOMPONENT_A;
    }

    SDL_GPUColorTargetDescription colorTargets[2] = {};
    colorTargets[0].format = s_swapchainFormat;
    colorTargets[0].blend_state = blendState;

    SDL_GPUGraphicsPipelineTargetInfo targetInfo = {};
    targetInfo.color_target_descriptions = colorTargets;
    targetInfo.num_color_targets = 1;
    if (rainfall::gpu::motionVelocityMRTEnabled()) {
        colorTargets[1].format = SDL_GPU_TEXTUREFORMAT_R16G16_FLOAT;
        colorTargets[1].blend_state.enable_blend = false;
        colorTargets[1].blend_state.color_write_mask =
            SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G |
            SDL_GPU_COLORCOMPONENT_B | SDL_GPU_COLORCOMPONENT_A;
        targetInfo.num_color_targets = 2;
    }
    targetInfo.depth_stencil_format = s_depthFormat;
    targetInfo.has_depth_stencil_target = true;

    SDL_GPUGraphicsPipelineCreateInfo pipelineCI = {};
    pipelineCI.vertex_shader = vs;
    pipelineCI.fragment_shader = fs;
    pipelineCI.vertex_input_state = vertexInput;
    pipelineCI.primitive_type = primType;
    pipelineCI.rasterizer_state = rasterizer;
    pipelineCI.multisample_state = multisample;
    pipelineCI.depth_stencil_state = depthStencil;
    pipelineCI.target_info = targetInfo;

    SDL_GPUGraphicsPipeline* pipeline;
    {
        rainfall::gpu::DeviceScopeLock lock;
        pipeline = SDL_CreateGPUGraphicsPipeline(s_device, &pipelineCI);
    }
    if (!pipeline) {
        const char* sdlError = SDL_GetError();
        const int colorFmt =
            targetInfo.num_color_targets > 0 ? (int)targetInfo.color_target_descriptions[0].format : -1;
        const u32 words[] = {
            (u32)primType,
            vertexInput.num_vertex_buffers,
            vertexInput.num_vertex_attributes,
            targetInfo.num_color_targets,
            (u32)colorFmt,
            (u32)targetInfo.has_depth_stencil_target,
            (u32)targetInfo.depth_stencil_format,
            (u32)rasterizer.cull_mode,
            (u32)rasterizer.fill_mode,
            (u32)rasterizer.front_face,
            (u32)multisample.sample_count,
            (u32)depthStencil.enable_depth_test,
            (u32)depthStencil.enable_depth_write,
            (u32)depthStencil.compare_op,
            (u32)rasterizer.enable_depth_clip,
            (u32)blendState.enable_blend,
            (u32)blendState.src_color_blendfactor,
            (u32)blendState.dst_color_blendfactor,
            (u32)blendState.color_blend_op,
            (u32)blendState.src_alpha_blendfactor,
            (u32)blendState.dst_alpha_blendfactor,
            (u32)blendState.alpha_blend_op,
            (u32)blendState.color_write_mask,
        };
        const u64 cfgHash = hashPipelineFailWords(words, (u32)(sizeof(words) / sizeof(words[0])));

        std::lock_guard<std::mutex> lock(s_pipelineFailMutex);
        s_pipelineFailTotal++;

        bool seen = false;
        for (u32 i = 0; i < s_pipelineFailDistinct; i++) {
            if (s_pipelineFailHashes[i] == cfgHash) {
                seen = true;
                break;
            }
        }

        if (!seen && s_pipelineFailDistinct >= rainfall::gpu::kFailMaxDistinct) {
            if (!s_pipelineFailCapWarned) {
                s_pipelineFailCapWarned = true;
                rainfall::logging::warn("sdl", "pipeline failure log cap reached at %u distinct configs, further "
                               "configs will not be printed",
                        rainfall::gpu::kFailMaxDistinct);
            }
            seen = true;
        }

        if (!seen) {
            s_pipelineFailHashes[s_pipelineFailDistinct++] = cfgHash;
            rainfall::logging::error("sdl",
                     "SDL_CreateGPUGraphicsPipeline failed: %s "
                     "(cfg=%016llx distinct=%u total=%u "
                     "prim=%d vtxBuffers=%u vtxAttribs=%u colorTargets=%u colorFmt=%d "
                     "depth=%d depthFmt=%d cull=%d fill=%d frontFace=%d samples=%d "
                     "depthTest=%d depthWrite=%d compareOp=%d depthClip=%d "
                     "blend=%d srcC=%d dstC=%d opC=%d srcA=%d dstA=%d opA=%d mask=0x%X)",
                     sdlError, (unsigned long long)cfgHash, s_pipelineFailDistinct,
                     s_pipelineFailTotal, (int)primType, vertexInput.num_vertex_buffers,
                     vertexInput.num_vertex_attributes, targetInfo.num_color_targets, colorFmt,
                     (int)targetInfo.has_depth_stencil_target, (int)targetInfo.depth_stencil_format,
                     (int)rasterizer.cull_mode, (int)rasterizer.fill_mode, (int)rasterizer.front_face,
                     (int)multisample.sample_count,
                     (int)depthStencil.enable_depth_test, (int)depthStencil.enable_depth_write,
                     (int)depthStencil.compare_op, (int)rasterizer.enable_depth_clip,
                     (int)blendState.enable_blend, (int)blendState.src_color_blendfactor,
                     (int)blendState.dst_color_blendfactor, (int)blendState.color_blend_op,
                     (int)blendState.src_alpha_blendfactor, (int)blendState.dst_alpha_blendfactor,
                     (int)blendState.alpha_blend_op, (unsigned)blendState.color_write_mask);

            char vbText[256];
            u32 vbLen = 0;
            vbText[0] = '\0';
            for (u32 i = 0; i < vertexInput.num_vertex_buffers && vbLen + 1 < (u32)sizeof(vbText); i++) {
                const SDL_GPUVertexBufferDescription* vb = &vertexInput.vertex_buffer_descriptions[i];
                int n = snprintf(vbText + vbLen, sizeof(vbText) - vbLen, "%s[slot=%u pitch=%u rate=%d step=%u]",
                                 i > 0 ? " " : "", vb->slot, vb->pitch, (int)vb->input_rate,
                                 vb->instance_step_rate);
                if (n <= 0)
                    break;
                if ((u32)n >= (u32)sizeof(vbText) - vbLen) {
                    vbLen = (u32)sizeof(vbText) - 1;
                    break;
                }
                vbLen += (u32)n;
            }

            char attrText[768];
            u32 attrLen = 0;
            attrText[0] = '\0';
            for (u32 i = 0; i < vertexInput.num_vertex_attributes && attrLen + 1 < (u32)sizeof(attrText); i++) {
                const SDL_GPUVertexAttribute* attr = &vertexInput.vertex_attributes[i];
                int n = snprintf(attrText + attrLen, sizeof(attrText) - attrLen,
                                 "%s[loc=%u slot=%u fmt=%d off=%u]", i > 0 ? " " : "", attr->location,
                                 attr->buffer_slot, (int)attr->format, attr->offset);
                if (n <= 0)
                    break;
                if ((u32)n >= (u32)sizeof(attrText) - attrLen) {
                    attrLen = (u32)sizeof(attrText) - 1;
                    break;
                }
                attrLen += (u32)n;
            }

            rainfall::logging::error("sdl", "  cfg=%016llx vtxBuffers: %s", (unsigned long long)cfgHash, vbText);
            rainfall::logging::error("sdl", "  cfg=%016llx vtxAttribs: %s", (unsigned long long)cfgHash, attrText);
        }

        if (s_pipelineFailTotal >= s_pipelineFailNextSummary) {
            s_pipelineFailNextSummary *= 10;
            reportPipelineFailuresLocked();
        }
    }
    return pipeline;
}

static std::unordered_map<u64, SDL_GPUSampler*, std::hash<u64>, std::equal_to<u64>,
                          rainfall::HostAllocator<std::pair<const u64, SDL_GPUSampler*> > >
    s_samplerCache;
static std::mutex s_samplerCacheMutex;
static SDL_GPUTexture* s_whiteTexture = nullptr;
static SDL_GPUSampler* s_bgCopySampler = nullptr;
static SDL_GPUTexture* s_blackTexture = nullptr;
static SDL_GPUSampler* s_defaultSampler = nullptr;
} // namespace rainfall::gpu


namespace rainfall::gpu {
SDL_GPUDevice* getDevice() {
    return s_device;
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
static SDL_GPUSamplerAddressMode gxToSDLWrap(u8 gxWrap) {
    switch (rainfall::gx::resolveWrap(gxWrap)) {
    case rainfall::gpu::WrapMode::Clamp:
        return SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    case rainfall::gpu::WrapMode::Repeat:
        return SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    case rainfall::gpu::WrapMode::Mirror:
        return SDL_GPU_SAMPLERADDRESSMODE_MIRRORED_REPEAT;
    default:
        return SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    }
}

static SDL_GPUFilter gxToSDLFilter(u8 gxFilter) {
    return rainfall::gx::filterIsNearest(gxFilter) ? SDL_GPU_FILTER_NEAREST : SDL_GPU_FILTER_LINEAR;
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
SDL_GPUSampler* samplerGetOrCreate(u8 wrapS, u8 wrapT, u8 minFilter, u8 magFilter,
                                         f32 lodBias, u8 maxAniso,
                                         f32 minLOD, f32 maxLOD) {
    u64 key = rainfall::gpu::samplerCachePackKey(wrapS, wrapT, minFilter, magFilter, minLOD, maxLOD, &lodBias,
                                    maxAniso, SamplerBiasKeyMode::FloatBits);

    {
        std::lock_guard<std::mutex> cacheLock(s_samplerCacheMutex);
        auto it = s_samplerCache.find(key);
        if (it != s_samplerCache.end())
            return it->second;
    }

    bool wantsMips = (minFilter >= 2);

    SDL_GPUSamplerCreateInfo ci = {};
    ci.address_mode_u = gxToSDLWrap(wrapS);
    ci.address_mode_v = gxToSDLWrap(wrapT);
    ci.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    ci.mag_filter = gxToSDLFilter(magFilter);

    if (wantsMips) {
        switch (minFilter) {
        case 2:
            ci.min_filter = SDL_GPU_FILTER_NEAREST;
            ci.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
            break;
        case 3:
            ci.min_filter = SDL_GPU_FILTER_LINEAR;
            ci.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
            break;
        case 4:
            ci.min_filter = SDL_GPU_FILTER_NEAREST;
            ci.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
            break;
        case 5:
        default:
            ci.min_filter = SDL_GPU_FILTER_LINEAR;
            ci.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
            break;
        }
        ci.min_lod = minLOD;
        ci.max_lod = (maxLOD > minLOD) ? maxLOD : minLOD;
        ci.mip_lod_bias = lodBias;
    } else {
        ci.min_filter = gxToSDLFilter(minFilter);
        ci.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
        ci.min_lod = 0.0f;
        ci.max_lod = 0.0f;
    }

    int anisoLevel = 1;
    if (maxAniso == 1)
        anisoLevel = 4;
    else if (maxAniso >= 2)
        anisoLevel = 16;
    bool useAniso = wantsMips && (ci.min_filter == SDL_GPU_FILTER_LINEAR) &&
                    (ci.mag_filter == SDL_GPU_FILTER_LINEAR);
    ci.enable_anisotropy = useAniso;
    ci.max_anisotropy = useAniso ? (float)anisoLevel : 1.0f;

    SDL_GPUSampler* sampler = nullptr;
    {
        DeviceScopeLock lock;
        sampler = SDL_CreateGPUSampler(s_device, &ci);
        if (sampler) {
            std::lock_guard<std::mutex> cacheLock(s_samplerCacheMutex);
            auto [it, inserted] = s_samplerCache.emplace(key, sampler);
            if (!inserted) {
                rainfall::deferred::deferRelease(releaseSamplerCallback, sampler);
                sampler = it->second;
            }
        }
    }
    return sampler;
}
} // namespace rainfall::gpu


namespace rainfall {
struct PendingTexMipUpload {
    SDL_GPUTransferBuffer* transfer;
    u16 width;
    u16 height;
    u8 mipLevel;
};
} // namespace rainfall

namespace rainfall::gpu {
namespace {
 struct PendingTexUpload {
    SDL_GPUTexture* texture;
    std::vector<rainfall::PendingTexMipUpload, rainfall::HostAllocator<rainfall::PendingTexMipUpload> > mipUploads;
    bool generateMips;
}; 
}
} // namespace rainfall::gpu


namespace rainfall {
using PendingTexUploadVec = std::vector<rainfall::gpu::PendingTexUpload, rainfall::HostAllocator<rainfall::gpu::PendingTexUpload> >;
} // namespace rainfall

namespace rainfall::gpu {
static rainfall::PendingTexUploadVec s_pendingTexUploads;
static std::mutex s_pendingTexUploadsMutex;

#if defined(__APPLE__) && !PLATFORM_IOS
} // namespace rainfall::gpu

namespace rainfall {
struct MacOSTexCreateJob {
    bool waiting = false;
    u16 width = 0;
    u16 height = 0;
    u32 numLevels = 1;
    bool generateMips = false;
    std::vector<u8, rainfall::HostAllocator<u8> > pixels;
    SDL_GPUTexture* result = nullptr;
};
} // namespace rainfall

namespace rainfall::gpu {
static rainfall::MacOSTexCreateJob s_macosTexCreateJob;
static std::mutex s_macosTexCreateMutex;
static std::condition_variable s_macosTexCreateCv;
} // namespace rainfall::gpu


namespace rainfall::gpu {
static SDL_GPUTexture* textureCreateOnRenderThread(
    u16 width, u16 height, const u8* rgbaData, int numLevels)
{
    u32 dataSize = (u32)width * height * 4;
    std::unique_lock<std::mutex> lock(s_macosTexCreateMutex);
    s_macosTexCreateJob = {};
    s_macosTexCreateJob.waiting = true;
    s_macosTexCreateJob.width = width;
    s_macosTexCreateJob.height = height;
    s_macosTexCreateJob.numLevels = (u32)numLevels;
    s_macosTexCreateJob.pixels.assign(rgbaData, rgbaData + dataSize);
    if (numLevels > 1 &&
        SDL_GPUTextureSupportsFormat(s_device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM,
                                     SDL_GPU_TEXTURETYPE_2D,
                                     SDL_GPU_TEXTUREUSAGE_SAMPLER |
                                         SDL_GPU_TEXTUREUSAGE_COLOR_TARGET)) {
        s_macosTexCreateJob.generateMips = true;
    } else {
        s_macosTexCreateJob.numLevels = 1;
    }
    lock.unlock();
    rainfall::gpu::textureWakeRenderThread();
    lock.lock();
    s_macosTexCreateCv.wait(lock, [] { return !s_macosTexCreateJob.waiting; });
    return s_macosTexCreateJob.result;
}

static void textureProcessDeferredMacOSCreates() {
    MacOSTexCreateJob job;
    {
        std::lock_guard<std::mutex> lock(s_macosTexCreateMutex);
        if (!s_macosTexCreateJob.waiting)
            return;
        job = s_macosTexCreateJob;
    }

    SDL_GPUTexture* tex = nullptr;
    {
        DeviceScopeLock lock;
        SDL_GPUTextureCreateInfo tci = {};
        tci.type = SDL_GPU_TEXTURETYPE_2D;
        tci.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        tci.width = job.width;
        tci.height = job.height;
        tci.layer_count_or_depth = 1;
        tci.num_levels = job.numLevels;
        tci.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
        if (job.generateMips)
            tci.usage |= SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;

        tex = SDL_CreateGPUTexture(s_device, &tci);
        if (tex) {
            SDL_GPUTransferBufferCreateInfo tbci = {};
            tbci.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
            tbci.size = (u32)job.pixels.size();
            SDL_GPUTransferBuffer* transfer = SDL_CreateGPUTransferBuffer(s_device, &tbci);
            if (!transfer) {
                rainfall::deferred::deferRelease(releaseTextureCallback, tex);
                tex = nullptr;
            } else {
                void* mapped = SDL_MapGPUTransferBuffer(s_device, transfer, false);
                if (!mapped) {
                    rainfall::deferred::deferRelease(releaseTransferBufferCallback, transfer);
                    rainfall::deferred::deferRelease(releaseTextureCallback, tex);
                    tex = nullptr;
                } else {
                    memcpy(mapped, job.pixels.data(), job.pixels.size());
                    SDL_UnmapGPUTransferBuffer(s_device, transfer);

                    PendingTexUpload pending = {};
                    pending.texture = tex;
                    pending.generateMips = job.generateMips;
                    PendingTexMipUpload mip = {};
                    mip.transfer = transfer;
                    mip.width = job.width;
                    mip.height = job.height;
                    mip.mipLevel = 0;
                    pending.mipUploads.push_back(mip);

                    PendingTexUploadVec uploads;
                    uploads.push_back(std::move(pending));

                    SDL_GPUCommandBuffer* uploadCmd = SDL_AcquireGPUCommandBuffer(s_device);
                    if (!uploadCmd) {
                        rainfall::deferred::deferRelease(releaseTransferBufferCallback, transfer);
                        rainfall::deferred::deferRelease(releaseTextureCallback, tex);
                        tex = nullptr;
                    } else {
                        SDL_GPUCopyPass* copyPass = SDL_BeginGPUCopyPass(uploadCmd);
                        for (auto& p : uploads) {
                            for (auto& up : p.mipUploads) {
                                SDL_GPUTextureTransferInfo src = {};
                                src.transfer_buffer = up.transfer;
                                SDL_GPUTextureRegion dst = {};
                                dst.texture = p.texture;
                                dst.mip_level = (Uint32)up.mipLevel;
                                dst.w = up.width;
                                dst.h = up.height;
                                dst.d = 1;
                                SDL_UploadToGPUTexture(copyPass, &src, &dst, false);
                            }
                        }
                        SDL_EndGPUCopyPass(copyPass);
                        if (job.generateMips)
                            SDL_GenerateMipmapsForGPUTexture(uploadCmd, tex);
                        SDL_SubmitGPUCommandBuffer(uploadCmd);
                        rainfall::deferred::deferRelease(releaseTransferBufferCallback, transfer);
                    }
                }
            }
        }
    }

    {
        std::lock_guard<std::mutex> lock(s_macosTexCreateMutex);
        s_macosTexCreateJob.result = tex;
        s_macosTexCreateJob.waiting = false;
        s_macosTexCreateCv.notify_one();
    }
}

bool textureHasDeferredMacOSWork() {
    std::lock_guard<std::mutex> lock(s_macosTexCreateMutex);
    return s_macosTexCreateJob.waiting;
}
}

namespace rainfall::gpu {

#endif
} // namespace rainfall::gpu


namespace rainfall::gpu {
void textureFlushUploads() {
#if defined(__APPLE__) && !PLATFORM_IOS
    rainfall::gpu::textureProcessDeferredMacOSCreates();
#endif
    rainfall::PendingTexUploadVec uploads;
    {
        std::lock_guard<std::mutex> lock(s_pendingTexUploadsMutex);
        if (s_pendingTexUploads.empty())
            return;
        uploads.swap(s_pendingTexUploads);
    }

    if (!s_device) {
        uploads.clear();
        return;
    }

    rainfall::gpu::DeviceScopeLock lock;
#if defined(__APPLE__) && !PLATFORM_IOS
    for (auto& p : uploads) {
        if (!p.texture)
            continue;
        SDL_GPUCommandBuffer* uploadCmd = SDL_AcquireGPUCommandBuffer(s_device);
        if (!uploadCmd) {
            for (auto& mip : p.mipUploads)
                if (mip.transfer)
                    SDL_ReleaseGPUTransferBuffer(s_device, mip.transfer);
            continue;
        }
        SDL_GPUCopyPass* copyPass = SDL_BeginGPUCopyPass(uploadCmd);
        for (auto& mip : p.mipUploads) {
            if (!mip.transfer) continue;
            SDL_GPUTextureTransferInfo src = {};
            src.transfer_buffer = mip.transfer;
            SDL_GPUTextureRegion dst = {};
            dst.texture = p.texture;
            dst.mip_level = (Uint32)mip.mipLevel;
            dst.w = mip.width;
            dst.h = mip.height;
            dst.d = 1;
            SDL_UploadToGPUTexture(copyPass, &src, &dst, false);
        }
        SDL_EndGPUCopyPass(copyPass);
        if (p.generateMips)
            SDL_GenerateMipmapsForGPUTexture(uploadCmd, p.texture);
        SDL_SubmitGPUCommandBuffer(uploadCmd);
        for (auto& mip : p.mipUploads)
            if (mip.transfer)
                SDL_ReleaseGPUTransferBuffer(s_device, mip.transfer);
    }
#else
    SDL_GPUCommandBuffer* uploadCmd = SDL_AcquireGPUCommandBuffer(s_device);
    if (!uploadCmd) {
        for (auto& p : uploads)
            for (auto& mip : p.mipUploads)
                if (mip.transfer)
                    SDL_ReleaseGPUTransferBuffer(s_device, mip.transfer);
        return;
    }

    SDL_GPUCopyPass* copyPass = SDL_BeginGPUCopyPass(uploadCmd);
    for (auto& p : uploads) {
        for (auto& mip : p.mipUploads) {
            if (!mip.transfer) continue;
            SDL_GPUTextureTransferInfo src = {};
            src.transfer_buffer = mip.transfer;
            src.offset = 0;

            SDL_GPUTextureRegion dst = {};
            dst.texture = p.texture;
            dst.mip_level = (Uint32)mip.mipLevel;
            dst.w = mip.width;
            dst.h = mip.height;
            dst.d = 1;

            SDL_UploadToGPUTexture(copyPass, &src, &dst, false);
        }
    }
    SDL_EndGPUCopyPass(copyPass);

    for (auto& p : uploads) {
        if (p.generateMips)
            SDL_GenerateMipmapsForGPUTexture(uploadCmd, p.texture);
    }

    SDL_SubmitGPUCommandBuffer(uploadCmd);

    for (auto& p : uploads)
        for (auto& mip : p.mipUploads)
            if (mip.transfer)
                SDL_ReleaseGPUTransferBuffer(s_device, mip.transfer);
#endif
}

SDL_GPUTexture* textureCreate(u16 width, u16 height, const u8* rgbaData, int numLevels) {
    if (!s_device || !rgbaData || width == 0 || height == 0)
        return nullptr;

    if (numLevels < 1)
        numLevels = 1;

#if defined(__APPLE__) && !PLATFORM_IOS
    if (!rainfall::gpu::isOnRenderThread() && rainfall::gpu::isRenderThreadReady())
        return rainfall::gpu::textureCreateOnRenderThread(width, height, rgbaData, numLevels);
#endif

    rainfall::gpu::DeviceScopeLock lock;

    SDL_GPUTextureCreateInfo tci = {};
    tci.type = SDL_GPU_TEXTURETYPE_2D;
    tci.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    tci.width = width;
    tci.height = height;
    tci.layer_count_or_depth = 1;
    tci.num_levels = (Uint32)numLevels;
    tci.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;
    bool canGenerateMips = false;
    if (numLevels > 1) {
        if (SDL_GPUTextureSupportsFormat(
                s_device, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM, SDL_GPU_TEXTURETYPE_2D,
                SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET))
        {
            tci.usage |= SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
            canGenerateMips = true;
        } else {
            tci.num_levels = 1;
        }
    }

    SDL_GPUTexture* tex = SDL_CreateGPUTexture(s_device, &tci);
    if (!tex) {
        g_rfOverflowStats.gpuTextureCreateFail++;
        RF_OVERFLOW_WARN("SDL_CreateGPUTexture failed %ux%u: %s (object renders white)",
                         width, height, SDL_GetError());
        return nullptr;
    }

    u32 dataSize = (u32)width * height * 4;

    SDL_GPUTransferBufferCreateInfo tbci = {};
    tbci.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    tbci.size = dataSize;
    SDL_GPUTransferBuffer* transfer = SDL_CreateGPUTransferBuffer(s_device, &tbci);
    if (!transfer) {
        g_rfOverflowStats.gpuTransferMapFail++;
        RF_OVERFLOW_WARN("texture transfer buffer create failed size=%u: %s", dataSize,
                         SDL_GetError());
        rainfall::deferred::deferRelease(releaseTextureCallback, tex);
        return nullptr;
    }

    void* mapped = SDL_MapGPUTransferBuffer(s_device, transfer, false);
    if (!mapped) {
        g_rfOverflowStats.gpuTransferMapFail++;
        RF_OVERFLOW_WARN("texture transfer map failed size=%u: %s", dataSize, SDL_GetError());
        rainfall::deferred::deferRelease(releaseTransferBufferCallback, transfer);
        rainfall::deferred::deferRelease(releaseTextureCallback, tex);
        return nullptr;
    }
    memcpy(mapped, rgbaData, dataSize);
    SDL_UnmapGPUTransferBuffer(s_device, transfer);

#if PLATFORM_IOS
    {
        SDL_GPUCommandBuffer* uploadCmd = SDL_AcquireGPUCommandBuffer(s_device);
        if (uploadCmd) {
            SDL_GPUCopyPass* copyPass = SDL_BeginGPUCopyPass(uploadCmd);
            if (copyPass) {
                SDL_GPUTextureTransferInfo src = {};
                src.transfer_buffer = transfer;
                SDL_GPUTextureRegion dst = {};
                dst.texture = tex;
                dst.w = width;
                dst.h = height;
                dst.d = 1;
                SDL_UploadToGPUTexture(copyPass, &src, &dst, false);
                SDL_EndGPUCopyPass(copyPass);
                if (canGenerateMips)
                    SDL_GenerateMipmapsForGPUTexture(uploadCmd, tex);
            }
            SDL_SubmitGPUCommandBuffer(uploadCmd);
        }
        rainfall::deferred::deferRelease(releaseTransferBufferCallback, transfer);
    }
#else
    PendingTexUpload pending = {};
    pending.texture = tex;
    pending.generateMips = canGenerateMips;
    {
        rainfall::PendingTexMipUpload mip = {};
        mip.transfer = transfer;
        mip.width = width;
        mip.height = height;
        mip.mipLevel = 0;
        pending.mipUploads.push_back(mip);
    }
    {
        std::lock_guard<std::mutex> lock(s_pendingTexUploadsMutex);
        s_pendingTexUploads.push_back(std::move(pending));
    }
#endif

    if (tex && s_config.callbacks.textureTrackValid)
        s_config.callbacks.textureTrackValid(tex);

    return tex;
}

SDL_GPUTexture* textureCreateExplicit(u16 width, u16 height, int numLevels,
                                            const u8* const* mipData) {
    return textureCreateExplicitFmt(width, height, rainfall::texturecache::kFmtRgba8, numLevels, mipData);
}

SDL_GPUTexture* textureCreateFmt(u16 width, u16 height, u8 gpuFormat, const u8* data, int numLevels) {
    if (numLevels > 1) return nullptr;
    const u8* levels[1] = { data };
    return textureCreateExplicitFmt(width, height, gpuFormat, 1, levels);
}

SDL_GPUTexture* textureCreateExplicitFmt(u16 width, u16 height, u8 gpuFormat, int numLevels,
                                            const u8* const* mipData) {
    if (!s_device || !mipData || width == 0 || height == 0 || numLevels < 1)
        return nullptr;

    const bool isIntensity = gpuFormat == rainfall::texturecache::kFmtR8 || gpuFormat == rainfall::texturecache::kFmtRg8;
    const u32 bytesPerPixel = gpuFormat == rainfall::texturecache::kFmtR8 ? 1u
                            : gpuFormat == rainfall::texturecache::kFmtRg8 ? 2u : 4u;
    const SDL_GPUTextureFormat sdlFormat = gpuFormat == rainfall::texturecache::kFmtR8 ? SDL_GPU_TEXTUREFORMAT_R8_UNORM
                                         : gpuFormat == rainfall::texturecache::kFmtRg8 ? SDL_GPU_TEXTUREFORMAT_R8G8_UNORM
                                         : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

    rainfall::gpu::DeviceScopeLock lock;
    SDL_GPUTextureCreateInfo tci = {};
    tci.type = SDL_GPU_TEXTURETYPE_2D;
    tci.format = sdlFormat;
    tci.width = width;
    tci.height = height;
    tci.layer_count_or_depth = 1;
    tci.num_levels = (Uint32)numLevels;
    tci.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER;

    SDL_GPUTexture* tex = SDL_CreateGPUTexture(s_device, &tci);
    if (!tex)
        return nullptr;
    if (isIntensity)
        intensityTextureRemember(tex, gpuFormat);

    PendingTexUpload pending = {};
    pending.texture = tex;
    pending.generateMips = false;

    for (int m = 0; m < numLevels; m++) {
        if (!mipData[m]) continue;
        u16 mw = (u16)((width >> m) > 0 ? (width >> m) : 1);
        u16 mh = (u16)((height >> m) > 0 ? (height >> m) : 1);
        u32 mipSize = (u32)mw * mh * bytesPerPixel;

        SDL_GPUTransferBufferCreateInfo tbci = {};
        tbci.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        tbci.size = mipSize;
        SDL_GPUTransferBuffer* xfer = SDL_CreateGPUTransferBuffer(s_device, &tbci);
        if (!xfer) {
            for (auto& upload : pending.mipUploads)
                if (upload.transfer)
                    rainfall::deferred::deferRelease(releaseTransferBufferCallback, upload.transfer);
            rainfall::deferred::deferRelease(releaseTextureCallback, tex);
            return nullptr;
        }

        void* mapped = SDL_MapGPUTransferBuffer(s_device, xfer, false);
        if (!mapped) {
            g_rfOverflowStats.gpuTransferMapFail++;
            RF_OVERFLOW_WARN("mip transfer map failed size=%u: %s", mipSize, SDL_GetError());
            rainfall::deferred::deferRelease(releaseTransferBufferCallback, xfer);
            for (auto& upload : pending.mipUploads)
                if (upload.transfer)
                    rainfall::deferred::deferRelease(releaseTransferBufferCallback, upload.transfer);
            rainfall::deferred::deferRelease(releaseTextureCallback, tex);
            return nullptr;
        }
        memcpy(mapped, mipData[m], mipSize);
        SDL_UnmapGPUTransferBuffer(s_device, xfer);

        rainfall::PendingTexMipUpload mip = {};
        mip.transfer = xfer;
        mip.width = mw;
        mip.height = mh;
        mip.mipLevel = (u8)m;
        pending.mipUploads.push_back(mip);
    }

#if PLATFORM_IOS
    {
        SDL_GPUCommandBuffer* uploadCmd = SDL_AcquireGPUCommandBuffer(s_device);
        if (uploadCmd) {
            SDL_GPUCopyPass* copyPass = SDL_BeginGPUCopyPass(uploadCmd);
            if (copyPass) {
                for (auto& mip : pending.mipUploads) {
                    SDL_GPUTextureTransferInfo src = {};
                    src.transfer_buffer = mip.transfer;
                    SDL_GPUTextureRegion dst = {};
                    dst.texture = tex;
                    dst.mip_level = (Uint32)mip.mipLevel;
                    dst.w = mip.width;
                    dst.h = mip.height;
                    dst.d = 1;
                    SDL_UploadToGPUTexture(copyPass, &src, &dst, false);
                }
                SDL_EndGPUCopyPass(copyPass);
            }
            SDL_SubmitGPUCommandBuffer(uploadCmd);
        }
        for (auto& mip : pending.mipUploads)
            rainfall::deferred::deferRelease(releaseTransferBufferCallback, mip.transfer);
    }
#else
    {
        std::lock_guard<std::mutex> lock(s_pendingTexUploadsMutex);
        s_pendingTexUploads.push_back(std::move(pending));
    }
#endif

    if (tex && s_config.callbacks.textureTrackValid)
        s_config.callbacks.textureTrackValid(tex);

    return tex;
}

void textureDestroy(SDL_GPUTexture* tex) {
    if (s_device && tex) {
        intensityTextureForget(tex);
        SDL_ReleaseGPUTexture(s_device, tex);
    }
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
static void createWhiteTexture() {
    u8 white[4] = {255, 255, 255, 255};
    s_whiteTexture = rainfall::gpu::textureCreate(1, 1, white, 1);
    if (!s_whiteTexture) {
        rainfall::logging::error("sdl", "CRITICAL: Failed to create s_whiteTexture");
    }

    if (s_config.callbacks.textureTrackValid)
        s_config.callbacks.textureTrackValid(s_whiteTexture);

    u8 black[4] = {0, 0, 0, 0};
    s_blackTexture = rainfall::gpu::textureCreate(1, 1, black, 1);
    SDL_GPUSamplerCreateInfo bgci = {};
    bgci.min_filter = SDL_GPU_FILTER_LINEAR;
    bgci.mag_filter = SDL_GPU_FILTER_LINEAR;
    bgci.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_NEAREST;
    bgci.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    bgci.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    bgci.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    s_bgCopySampler = SDL_CreateGPUSampler(s_device, &bgci);

    SDL_GPUSamplerCreateInfo ci = {};
    ci.min_filter = SDL_GPU_FILTER_NEAREST;
    ci.mag_filter = SDL_GPU_FILTER_NEAREST;
    ci.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    ci.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    ci.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_REPEAT;
    s_defaultSampler = SDL_CreateGPUSampler(s_device, &ci);
    if (!s_defaultSampler) {
        rainfall::logging::error("sdl", "CRITICAL: Failed to create s_defaultSampler");
    }
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
u64 hashPipelineKey(u64 shaderHash, u8 primType, const RenderState* state) {
    u64 key = PipelineCache::hashKey(shaderHash, primType, state);
#if RAINFALL_DEV_MODE
    {
        dev::GXOverrides* ov = rainfall::dev::tweakerGetOverrides();
        if (ov && ov->forceWireframe)
            key ^= (u64)1 << 22;
    }
#endif
    return key;
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
static bool s_asyncPipelineCompile = true;
} // namespace rainfall::gpu


namespace rainfall::gpu {
void setAsyncPipelineCompileEnabled(int enabled) {
    s_asyncPipelineCompile = (enabled != 0);
}

int asyncPipelineCompileEnabled() {
    return s_asyncPipelineCompile ? 1 : 0;
}
} // namespace rainfall::gpu


namespace rainfall {
struct PipelineBuildRequest {
    u64             key;
    u64             shaderHash;
    u64             epoch;
    u8              primType;
    bool            hasConfig;
    bool            isPrewarm;
    bool            shaderOnly;
    rainfall::gpu::RenderState state;
    rainfall::shader::Config  config;
};
} // namespace rainfall

namespace rainfall {
struct PipelineBuildResult {
    u64                      key;
    u64                      epoch;
    SDL_GPUGraphicsPipeline* pipeline;
    bool                     isPrewarm;
    bool                     shaderOnly;
};
} // namespace rainfall

namespace rainfall::gpu {
static u64 s_pipelineCacheEpoch = 0;
} // namespace rainfall::gpu


namespace rainfall::renderthread { extern std::atomic<unsigned int> g_rfAsyncPipelineBuilds; }

namespace rainfall::gpu {
static std::mutex                        s_buildMutex;
static std::condition_variable           s_buildCv;
static std::condition_variable           s_buildDoneCv;
static std::deque<rainfall::PipelineBuildRequest> s_buildQueue;
static std::vector<rainfall::PipelineBuildResult> s_buildResults;
static std::unordered_set<u64>           s_buildPending;
} // namespace rainfall::gpu

namespace rainfall::gpu {
inline constexpr int kBuildMaxAttempts = 3;
inline constexpr int kStallMinMisses = 32;
inline constexpr int kStallBudgetMs = 250;
} // namespace rainfall::gpu
namespace rainfall::gpu {
static std::unordered_map<u64, u32>      s_pipelineBuildFailures;
static std::vector<std::thread>          s_buildThreads;
static bool                              s_buildThreadRunning = false;
static bool                              s_buildThreadStop = false;
static u32                               s_buildCompleted = 0;
static u32                               s_buildQueuedTotal = 0;
static u32                               s_prewarmOutstanding = 0;
static u32                               s_shaderOnlyOutstanding = 0;

static std::atomic<unsigned>             s_progShaderDone(0);
static std::atomic<unsigned>             s_progShaderTotal(0);
static std::atomic<unsigned>             s_progPipelineDone(0);
static std::atomic<unsigned>             s_progPipelineTotal(0);
static u64                               s_progLastLogTicks = 0;
static unsigned                          s_progLastLogDone = 0;
} // namespace rainfall::gpu


namespace rainfall::gpu {
void shaderPrecompileProgress(unsigned* outDone, unsigned* outTotal) {
    unsigned shaderTotal = s_progShaderTotal.load(std::memory_order_acquire);
    unsigned pipelineTotal = s_progPipelineTotal.load(std::memory_order_acquire);
    unsigned shaderDone = s_progShaderDone.load(std::memory_order_acquire);
    unsigned pipelineDone = s_progPipelineDone.load(std::memory_order_acquire);
    if (shaderDone > shaderTotal)
        shaderDone = shaderTotal;
    if (pipelineDone > pipelineTotal)
        pipelineDone = pipelineTotal;
    if (outDone)
        *outDone = shaderDone + pipelineDone;
    if (outTotal)
        *outTotal = shaderTotal + pipelineTotal;
}

static void precompileLogReset() {
    s_progLastLogTicks = SDL_GetPerformanceCounter();
    s_progLastLogDone = 0;
}

static void precompileLogProgress(bool force) {
    unsigned shaderTotal = s_progShaderTotal.load(std::memory_order_acquire);
    unsigned pipelineTotal = s_progPipelineTotal.load(std::memory_order_acquire);
    unsigned total = shaderTotal + pipelineTotal;
    if (total == 0)
        return;

    unsigned shaderDone = s_progShaderDone.load(std::memory_order_acquire);
    unsigned pipelineDone = s_progPipelineDone.load(std::memory_order_acquire);
    if (shaderDone > shaderTotal)
        shaderDone = shaderTotal;
    if (pipelineDone > pipelineTotal)
        pipelineDone = pipelineTotal;
    unsigned done = shaderDone + pipelineDone;

    if (!force) {
        u64 now = SDL_GetPerformanceCounter();
        u64 freq = SDL_GetPerformanceFrequency();
        u64 minTicks = freq / 4;
        if (now - s_progLastLogTicks < minTicks)
            return;
        unsigned step = total / 10;
        if (step < 1)
            step = 1;
        if (done < s_progLastLogDone || done - s_progLastLogDone < step)
            return;
    }

    s_progLastLogTicks = SDL_GetPerformanceCounter();
    s_progLastLogDone = done;
    rainfall::logging::info("sdl", "precompile %u/%u shaders, %u/%u pipelines", shaderDone, shaderTotal,
            pipelineDone, pipelineTotal);
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
static void joinBuildThreads() {
    for (std::thread& t : s_buildThreads) {
        if (t.joinable())
            t.join();
    }
    s_buildThreads.clear();
}

struct SFBuildThreadGuard {
    ~SFBuildThreadGuard() {
        if (!s_buildThreadRunning && s_buildThreads.empty())
            return;
        {
            std::lock_guard<std::mutex> lock(s_buildMutex);
            s_buildThreadStop = true;
            s_buildQueue.clear();
            s_buildPending.clear();
            rainfall::renderthread::g_rfAsyncPipelineBuilds.store(0, std::memory_order_relaxed);
        }
        s_buildCv.notify_all();
        s_buildDoneCv.notify_all();
        joinBuildThreads();
        s_buildThreadRunning = false;
    }
};
static SFBuildThreadGuard s_buildThreadGuard;

static SDL_GPUGraphicsPipeline* buildPipelineNow(u64 shaderHash, u8 primType,
                                                 const rainfall::gpu::RenderState* state,
                                                 const rainfall::shader::Config* shaderConfig, u64 key);
} // namespace rainfall::gpu


namespace rainfall::gpu {
static void pipelineBuildThreadMain() {
    SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_NORMAL);
    for (;;) {
        PipelineBuildRequest req;
        {
            std::unique_lock<std::mutex> lock(s_buildMutex);
            s_buildCv.wait(lock, []() { return s_buildThreadStop || !s_buildQueue.empty(); });
            if (s_buildThreadStop && s_buildQueue.empty())
                break;
            req = s_buildQueue.front();
            s_buildQueue.pop_front();
        }

        SDL_GPUGraphicsPipeline* pipeline = nullptr;
        try {
            if (req.shaderOnly) {
                SDL_GPUShader* vs = nullptr;
                SDL_GPUShader* fs = nullptr;
                rainfall::gpu::shaderGetOrCreate(req.shaderHash, &req.config, &vs, &fs, nullptr);
            } else {
                pipeline = buildPipelineNow(req.shaderHash, req.primType, &req.state,
                                            req.hasConfig ? &req.config : nullptr, req.key);
            }
        } catch (const std::exception& e) {
            pipeline = nullptr;
            rainfall::logging::error("sdl", "build worker exception key=%016llx: %s",
                     (unsigned long long)req.key, e.what());
        } catch (...) {
            pipeline = nullptr;
            rainfall::logging::error("sdl", "build worker exception key=%016llx: (unknown)",
                     (unsigned long long)req.key);
        }

        {
            std::lock_guard<std::mutex> lock(s_buildMutex);
            PipelineBuildResult r;
            r.key = req.key;
            r.epoch = req.epoch;
            r.pipeline = pipeline;
            r.isPrewarm = req.isPrewarm;
            r.shaderOnly = req.shaderOnly;
            s_buildResults.push_back(r);
            s_buildCompleted++;
        }
        s_buildDoneCv.notify_all();
    }
}

static u32 pipelineBuildWorkerCount() {
    unsigned hw = std::thread::hardware_concurrency();
    if (hw == 0)
        hw = 2;
    unsigned n = (hw > 1) ? (hw - 1) : 1;
    if (n > 8)
        n = 8;
    return (u32)n;
}

static void pipelineStartBuildThread() {
    if (!s_asyncPipelineCompile || s_buildThreadRunning)
        return;
    s_buildThreadStop = false;
    joinBuildThreads();
    u32 workers = rainfall::gpu::pipelineBuildWorkerCount();
    s_buildThreads.reserve(workers);
    for (u32 i = 0; i < workers; i++)
        s_buildThreads.push_back(std::thread(rainfall::gpu::pipelineBuildThreadMain));
    s_buildThreadRunning = true;
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
static void flushPipelineRecipes();
} // namespace rainfall::gpu


namespace rainfall::gpu {
static void pipelineStopBuildThread() {
    flushPipelineRecipes();
    if (!s_buildThreadRunning)
        return;
    {
        std::lock_guard<std::mutex> lock(s_buildMutex);
        s_buildThreadStop = true;
        s_buildQueue.clear();
    }
    s_buildCv.notify_all();
    s_buildDoneCv.notify_all();
    joinBuildThreads();
    s_buildThreadRunning = false;
    std::lock_guard<std::mutex> lock(s_buildMutex);
    s_buildQueue.clear();
    s_buildResults.clear();
    s_buildPending.clear();
    s_prewarmOutstanding = 0;
    s_shaderOnlyOutstanding = 0;
    rainfall::renderthread::g_rfAsyncPipelineBuilds.store(0, std::memory_order_relaxed);
}

void pipelineStopBuildThreads() {
    rainfall::gpu::pipelineStopBuildThread();
}

static void pipelineDrainBuildResults() {
    if (!s_buildThreadRunning)
        return;
    std::vector<PipelineBuildResult> done;
    {
        std::lock_guard<std::mutex> lock(s_buildMutex);
        if (s_buildResults.empty())
            return;
        done.swap(s_buildResults);
    }
    for (const PipelineBuildResult& r : done) {
        s_buildPending.erase(r.key);
        if (r.shaderOnly) {
            if (s_shaderOnlyOutstanding > 0)
                s_shaderOnlyOutstanding--;
            s_progShaderDone.fetch_add(1, std::memory_order_release);
            continue;
        }
        if (r.isPrewarm) {
            if (s_prewarmOutstanding > 0)
                s_prewarmOutstanding--;
            s_progPipelineDone.fetch_add(1, std::memory_order_release);
        }
        rainfall::renderthread::g_rfAsyncPipelineBuilds.fetch_sub(1, std::memory_order_relaxed);
        if (r.epoch != s_pipelineCacheEpoch) {
            if (r.pipeline)
                SDL_ReleaseGPUGraphicsPipeline(s_device, r.pipeline);
            continue;
        }
        if (!r.pipeline && r.isPrewarm) {
            continue;
        }
        if (!r.pipeline) {
            u32& attempts = s_pipelineBuildFailures[r.key];
            attempts++;
            static u32 s_failLog = 0;
            if (s_failLog++ < 32)
                rainfall::logging::error("sdl", " BUILD FAILED key=%016llx attempt=%u\n (draws using it are dropped)",
                       (unsigned long long)r.key, attempts);
            if (attempts >= kBuildMaxAttempts)
                g_rfPipelineCache.insert(r.key, nullptr);
            continue;
        }
        s_pipelineBuildFailures.erase(r.key);
        void* existing = nullptr;
        if (g_rfPipelineCache.find(r.key, &existing) && existing) {
            SDL_ReleaseGPUGraphicsPipeline(s_device, r.pipeline);
            continue;
        }
        g_rfPipelineCache.insert(r.key, r.pipeline);
    }
}

void getPipelineBuildStats(unsigned* outQueued, unsigned* outCompleted,
                                           unsigned* outInFlight) {
    std::lock_guard<std::mutex> lock(s_buildMutex);
    if (outQueued) *outQueued = s_buildQueuedTotal;
    if (outCompleted) *outCompleted = s_buildCompleted;
    if (outInFlight) *outInFlight = (unsigned)s_buildQueue.size();
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
inline constexpr u32 kRecipeMagic = 0x504b4331u;
} // namespace rainfall::gpu

namespace rainfall {
struct PipelineRecipeRecord {
    u64              shaderHash;
    u8               primType;
    u8               pad[3];
    rainfall::gpu::RenderState state;
};
} // namespace rainfall

namespace rainfall::gpu {
static std::unordered_set<u64> s_savedRecipeKeys;
static std::vector<rainfall::PipelineRecipeRecord> s_pendingRecipes;
static std::vector<rainfall::PipelineRecipeRecord> s_diskRecipes;
static bool s_diskRecipesValid = false;

static void recipeSnapshotCollect(const void* record, void* user) {
    rainfall::PipelineRecipeRecord rec;
    memcpy(&rec, record, sizeof(rec));
    ((std::vector<rainfall::PipelineRecipeRecord>*)user)->push_back(rec);
}

static void dropPipelineRecipeSnapshot() {
    s_diskRecipes.clear();
    s_diskRecipes.shrink_to_fit();
    s_diskRecipesValid = false;
}

static u32 loadPipelineRecipeSnapshot() {
    if (s_diskRecipesValid)
        return (u32)s_diskRecipes.size();
    if (!s_shaderCacheDir[0])
        return 0;

    char path[600];
    snprintf(path, sizeof(path), "%s/pipeline_keys_v%u.bin", s_shaderCacheDir,
             (u32)rainfall::gpu::kCacheVersion);

    s_diskRecipes.clear();
    rainfall::cache::logLoad(path, rainfall::gpu::kRecipeMagic, (u32)sizeof(rainfall::PipelineRecipeRecord),
                   recipeSnapshotCollect, &s_diskRecipes);
    s_diskRecipesValid = true;
    return (u32)s_diskRecipes.size();
}

static void flushPipelineRecipes() {
    if (s_pendingRecipes.empty() || !s_shaderCacheDir[0])
        return;

    dropPipelineRecipeSnapshot();

    char path[600];
    snprintf(path, sizeof(path), "%s/pipeline_keys_v%u.bin", s_shaderCacheDir,
             (u32)rainfall::gpu::kCacheVersion);

    rainfall::cache::logAppendMany(path, rainfall::gpu::kRecipeMagic, (u32)sizeof(rainfall::PipelineRecipeRecord),
                         s_pendingRecipes.data(), s_pendingRecipes.size());
    s_pendingRecipes.clear();
}

static void savePipelineRecipe(u64 key, u64 shaderHash, u8 primType,
                               const rainfall::gpu::RenderState* state) {
    if (!s_shaderCacheDir[0] || !state || s_pipelineCacheEpoch != 0)
        return;
    if (!s_savedRecipeKeys.insert(key).second)
        return;

    rainfall::PipelineRecipeRecord rec = {};
    rec.shaderHash = shaderHash;
    rec.primType   = primType;
    rec.state      = *state;
    s_pendingRecipes.push_back(rec);
    if (s_pendingRecipes.size() >= 16)
        flushPipelineRecipes();
}

static bool enqueuePipelineBuild(u64 key, u64 shaderHash, u8 primType,
                                 const rainfall::gpu::RenderState* state,
                                 const rainfall::shader::Config* shaderConfig, bool isPrewarm) {
    if (s_buildPending.find(key) != s_buildPending.end())
        return false;

    rainfall::PipelineBuildRequest req;
    req.key        = key;
    req.shaderHash = shaderHash;
    req.primType   = primType;
    req.hasConfig  = (shaderConfig != nullptr);
    req.isPrewarm  = isPrewarm;
    req.shaderOnly = false;
    req.epoch      = s_pipelineCacheEpoch;
    if (state)
        req.state = *state;
    else
        memset(&req.state, 0, sizeof(req.state));
    if (shaderConfig)
        req.config = *shaderConfig;
    else
        memset(&req.config, 0, sizeof(req.config));

    s_buildPending.insert(key);
    rainfall::renderthread::g_rfAsyncPipelineBuilds.fetch_add(1, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(s_buildMutex);
        s_buildQueue.push_back(req);
        s_buildQueuedTotal++;
    }
    s_buildCv.notify_one();
    return true;
}

static u32 s_prewarmNoConfig = 0;

static void pipelineRecipeLogRecord(const void* record, void* user) {
    rainfall::PipelineRecipeRecord rec;
    memcpy(&rec, record, sizeof(rec));
    if (rec.primType > 4)
        return;

    u32* queued = (u32*)user;
    u64 key = rainfall::gpu::hashPipelineKey(rec.shaderHash, rec.primType, &rec.state);
    s_savedRecipeKeys.insert(key);
    if (g_rfPipelineCache.find(key, nullptr))
        return;

    rainfall::shader::Config config;
    const rainfall::shader::Config* configPtr = nullptr;
    if (rainfall::gpu::shaderLookupConfigSDL(rec.shaderHash, &config))
        configPtr = &config;
    else
        s_prewarmNoConfig++;

    if (enqueuePipelineBuild(key, rec.shaderHash, rec.primType, &rec.state, configPtr, true)) {
        (*queued)++;
        s_prewarmOutstanding++;
    }
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
u32 pipelinePrewarmFromDisk() {
    if (!s_buildThreadRunning || !s_shaderCacheDir[0])
        return 0;

    loadPipelineRecipeSnapshot();

    const u32 recipeCount = (u32)s_diskRecipes.size();
    u32 queued = 0;
    s_prewarmNoConfig = 0;
    for (size_t i = 0; i < s_diskRecipes.size(); i++)
        pipelineRecipeLogRecord(&s_diskRecipes[i], &queued);
    dropPipelineRecipeSnapshot();

    s_progPipelineTotal.store(queued, std::memory_order_release);
    s_progPipelineDone.store(0, std::memory_order_release);

    rainfall::logging::info("sdl", "Prewarm queued %u of %u pipeline recipes from disk (%u without shader config)",
            queued, recipeCount, s_prewarmNoConfig);
    if (queued > 0)
        rainfall::gpu::precompileLogProgress(true);
    return queued;
}

u32 pipelinePrewarmPump() {
    rainfall::gpu::pipelineDrainBuildResults();
    if (s_prewarmOutstanding > 0)
        rainfall::gpu::precompileLogProgress(false);
    return s_prewarmOutstanding;
}

u32 pipelineSeedImport(const char* seedDir) {
    if (!seedDir || !seedDir[0] || !s_shaderCacheDir[0])
        return 0;

    flushPipelineRecipes();

    char dst[600];
    snprintf(dst, sizeof(dst), "%s/pipeline_keys_v%u.bin", s_shaderCacheDir,
             (u32)kCacheVersion);
    char src[700];
    snprintf(src, sizeof(src), "%s/pipeline_keys_v%u.bin", seedDir,
             (u32)kCacheVersion);

    u32 merged = rainfall::cache::logMerge(src, dst, kRecipeMagic,
                                 (u32)sizeof(PipelineRecipeRecord));
    if (merged > 0)
        dropPipelineRecipeSnapshot();
    rainfall::logging::info("sdl", "Seed import merged %u pipeline keys from %s", merged, seedDir);
    return merged;
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
inline constexpr int kShaderBatch = 32;
inline constexpr int kShaderInFlight = 256;
} // namespace rainfall::gpu

namespace rainfall::gpu {
static std::mutex        s_prebuildMutex;
static char              s_prebuildSeedDir[600] = {0};
static std::atomic<int>  s_prebuildRequest(0);
static std::atomic<int>  s_prebuildCancel(0);
static std::atomic<int>  s_prebuildState(rainfall::gpu::kIdle);
static std::atomic<unsigned> s_prebuildTotal(0);
static std::atomic<unsigned> s_prebuildDone(0);
static int  s_prebuildPhase = 0;
static u32  s_prebuildShaderTotal = 0;
static u32  s_prebuildPipelineTotal = 0;
static u64  s_prebuildBatchHashes[rainfall::gpu::kShaderBatch];
static rainfall::shader::Config s_prebuildBatchConfigs[rainfall::gpu::kShaderBatch];
static u64  s_prebuildStartTicks = 0;
} // namespace rainfall::gpu


namespace rainfall::gpu {
static double prebuildElapsedMs() {
    if (s_prebuildStartTicks == 0)
        return 0.0;
    u64 freq = SDL_GetPerformanceFrequency();
    if (freq == 0)
        return 0.0;
    return (double)(SDL_GetPerformanceCounter() - s_prebuildStartTicks) * 1000.0 / (double)freq;
}

static u32 prebuildCountPipelineRecipes() {
    return loadPipelineRecipeSnapshot();
}

static u32 prebuildEnqueueShaderBatch() {
    if (s_shaderOnlyOutstanding >= kShaderInFlight)
        return 0;

    u32 room = kShaderInFlight - s_shaderOnlyOutstanding;
    if (room > kShaderBatch)
        room = kShaderBatch;

    u32 taken = rainfall::gpu::shaderPrecompileTakeBatch(s_prebuildBatchHashes, s_prebuildBatchConfigs, room);
    if (taken == 0)
        return 0;

    u32 queued = 0;
    for (u32 i = 0; i < taken; i++) {
        u64 key = s_prebuildBatchHashes[i];
        if (s_buildPending.find(key) != s_buildPending.end())
            continue;

        PipelineBuildRequest req;
        req.key        = key;
        req.shaderHash = key;
        req.primType   = 0;
        req.hasConfig  = true;
        req.isPrewarm  = false;
        req.shaderOnly = true;
        req.epoch      = s_pipelineCacheEpoch;
        memset(&req.state, 0, sizeof(req.state));
        req.config     = s_prebuildBatchConfigs[i];

        s_buildPending.insert(key);
        {
            std::lock_guard<std::mutex> lock(s_buildMutex);
            s_buildQueue.push_back(req);
            s_buildQueuedTotal++;
        }
        s_shaderOnlyOutstanding++;
        queued++;
    }
    if (queued > 0)
        s_buildCv.notify_all();
    return queued;
}

void shaderPrebuildBegin(const char* seedDir) {
    {
        std::lock_guard<std::mutex> lock(s_prebuildMutex);
        if (seedDir && seedDir[0])
            snprintf(s_prebuildSeedDir, sizeof(s_prebuildSeedDir), "%s", seedDir);
        else
            s_prebuildSeedDir[0] = 0;
    }
    s_prebuildCancel.store(0, std::memory_order_release);
    s_prebuildTotal.store(0, std::memory_order_release);
    s_prebuildDone.store(0, std::memory_order_release);
    s_prebuildState.store(kRunning, std::memory_order_release);
    s_prebuildRequest.store(1, std::memory_order_release);
}

void shaderPrebuildCancel() {
    if (s_prebuildState.load(std::memory_order_acquire) != kRunning)
        return;
    s_prebuildCancel.store(1, std::memory_order_release);
}

int shaderPrebuildState() {
    return s_prebuildState.load(std::memory_order_acquire);
}

int shaderPrebuildActive() {
    return (s_prebuildRequest.load(std::memory_order_acquire) != 0 ||
            s_prebuildState.load(std::memory_order_acquire) == kRunning)
               ? 1
               : 0;
}

u32 shaderPrebuildTotal() {
    return (u32)s_prebuildTotal.load(std::memory_order_acquire);
}

u32 shaderPrebuildCompleted() {
    return (u32)s_prebuildDone.load(std::memory_order_acquire);
}

u32 shaderPrebuildRemaining() {
    u32 total = rainfall::gpu::shaderPrebuildTotal();
    u32 done = rainfall::gpu::shaderPrebuildCompleted();
    return (done >= total) ? 0 : (total - done);
}

static void prebuildDropQueuedBackgroundWork() {
    std::lock_guard<std::mutex> lock(s_buildMutex);
    for (std::deque<PipelineBuildRequest>::iterator it = s_buildQueue.begin();
         it != s_buildQueue.end();) {
        if (it->isPrewarm || it->shaderOnly) {
            s_buildPending.erase(it->key);
            if (it->shaderOnly) {
                if (s_shaderOnlyOutstanding > 0)
                    s_shaderOnlyOutstanding--;
            } else {
                if (s_prewarmOutstanding > 0)
                    s_prewarmOutstanding--;
                rainfall::renderthread::g_rfAsyncPipelineBuilds.fetch_sub(1, std::memory_order_relaxed);
            }
            it = s_buildQueue.erase(it);
        } else {
            ++it;
        }
    }
}

static void prebuildFinish(int state) {
    if (state == kCancelled) {
        rainfall::gpu::shaderPrecompileCancel();
        rainfall::gpu::prebuildDropQueuedBackgroundWork();
    }
    flushPipelineRecipes();
    rainfall::gpu::shaderFlushCacheLogsSDL();
    s_prebuildPhase = 0;
    s_prebuildState.store(state, std::memory_order_release);
}

static void prebuildPublishProgress(u32 shaderRemaining, u32 pipelineRemaining) {
    u32 total = s_prebuildShaderTotal + s_prebuildPipelineTotal;
    u32 remaining = shaderRemaining + pipelineRemaining;
    s_prebuildTotal.store(total, std::memory_order_release);
    s_prebuildDone.store((remaining >= total) ? 0 : (total - remaining),
                         std::memory_order_release);
}

u32 shaderPrebuildStep(float budgetMs) {
    if (s_prebuildRequest.exchange(0, std::memory_order_acq_rel) != 0) {
        s_prebuildStartTicks = SDL_GetPerformanceCounter();
        char seedDir[600];
        {
            std::lock_guard<std::mutex> lock(s_prebuildMutex);
            snprintf(seedDir, sizeof(seedDir), "%s", s_prebuildSeedDir);
        }
        if (seedDir[0]) {
            rainfall::gpu::shaderSeedImportSDL(seedDir);
            rainfall::gpu::pipelineSeedImport(seedDir);
        }

        rainfall::gpu::shaderPrecompileBegin();
        s_prebuildShaderTotal = rainfall::gpu::shaderPrecompileTotal();
        s_prebuildPipelineTotal = rainfall::gpu::prebuildCountPipelineRecipes();
        s_prebuildTotal.store(s_prebuildShaderTotal + s_prebuildPipelineTotal,
                              std::memory_order_release);
        s_prebuildDone.store(0, std::memory_order_release);
        s_progShaderTotal.store(s_prebuildShaderTotal, std::memory_order_release);
        s_progShaderDone.store(0, std::memory_order_release);
        s_progPipelineTotal.store(s_prebuildPipelineTotal, std::memory_order_release);
        s_progPipelineDone.store(0, std::memory_order_release);
        rainfall::gpu::precompileLogReset();
        s_prebuildPhase = 1;
    }

    if (s_prebuildPhase == 0)
        return 0;

    if (s_prebuildCancel.load(std::memory_order_acquire) != 0) {
        rainfall::gpu::prebuildFinish(kCancelled);
        return 0;
    }

    rainfall::gpu::pipelineDrainBuildResults();

    if (s_prebuildPhase == 1) {
        if (s_buildThreadRunning) {
            rainfall::gpu::prebuildEnqueueShaderBatch();
        } else if (rainfall::gpu::shaderPrecompileRemaining() > 0) {
            rainfall::gpu::shaderPrecompileStep(budgetMs);
        }

        u32 shaderRemaining = rainfall::gpu::shaderPrecompileRemaining() + s_shaderOnlyOutstanding;
        if (shaderRemaining > s_prebuildShaderTotal)
            shaderRemaining = s_prebuildShaderTotal;
        rainfall::gpu::prebuildPublishProgress(shaderRemaining, s_prebuildPipelineTotal);
        if (!s_buildThreadRunning)
            s_progShaderDone.store(s_prebuildShaderTotal - shaderRemaining,
                                   std::memory_order_release);
        rainfall::gpu::precompileLogProgress(false);

        if (shaderRemaining > 0)
            return shaderRemaining + s_prebuildPipelineTotal;

        s_prebuildPipelineTotal = rainfall::gpu::pipelinePrewarmFromDisk();
        s_prebuildPhase = 2;
    }

    u32 pipelineRemaining = s_prewarmOutstanding;
    if (pipelineRemaining > s_prebuildPipelineTotal)
        pipelineRemaining = s_prebuildPipelineTotal;
    rainfall::gpu::prebuildPublishProgress(0, pipelineRemaining);

    if (pipelineRemaining > 0)
        return pipelineRemaining;

    s_prebuildDone.store(s_prebuildTotal.load(std::memory_order_acquire),
                         std::memory_order_release);
    rainfall::gpu::prebuildFinish(kComplete);
    rainfall::gpu::precompileLogProgress(true);
    rainfall::logging::info("sdl", "Finished: %u shaders, %u pipelines in %.1f ms", s_prebuildShaderTotal,
            s_prebuildPipelineTotal, rainfall::gpu::prebuildElapsedMs());
    return 0;
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
inline constexpr double kPrecompileStallMs = 30000.0;
} // namespace rainfall::gpu

namespace rainfall::gpu {
void precompileArm() {
    rainfall::gpu::shaderPrecompileBegin();
    const u32 total = rainfall::gpu::shaderPrecompileTotal();
    s_progShaderTotal.store(total, std::memory_order_release);
    s_progShaderDone.store(0, std::memory_order_release);
    rainfall::gpu::precompileLogReset();
    if (total == 0)
        return;
    rainfall::logging::info("sdl", "Precompile armed: %u shaders, %u worker threads", total,
            s_buildThreadRunning ? (unsigned)s_buildThreads.size() : 0u);
    if (s_buildThreadRunning) {
        rainfall::gpu::prebuildEnqueueShaderBatch();
    }
    rainfall::gpu::precompileLogProgress(true);
}

int precompilePump(float budgetMs) {
    const u32 total = s_progShaderTotal.load(std::memory_order_acquire);
    if (total == 0)
        return (s_buildThreadRunning && rainfall::gpu::pipelinePrewarmPump() > 0) ? 1 : 0;

    if (!s_buildThreadRunning) {
        if (rainfall::gpu::shaderPrecompileRemaining() == 0)
            return 0;
        rainfall::gpu::shaderPrecompileStep(budgetMs);
        u32 remaining = rainfall::gpu::shaderPrecompileRemaining();
        if (remaining > total)
            remaining = total;
        s_progShaderDone.store(total - remaining, std::memory_order_release);
        rainfall::gpu::precompileLogProgress(false);
        if (rainfall::gpu::shaderPrecompileRemaining() == 0) {
            rainfall::gpu::precompileLogProgress(true);
            rainfall::gpu::shaderFlushCacheLogsSDL();
            s_progShaderTotal.store(0, std::memory_order_release);
            return (rainfall::gpu::pipelinePrewarmPump() > 0) ? 1 : 0;
        }
        return 1;
    }

    rainfall::gpu::prebuildEnqueueShaderBatch();
    rainfall::gpu::pipelineDrainBuildResults();
    const u32 remaining = rainfall::gpu::shaderPrecompileRemaining() + s_shaderOnlyOutstanding;
    if (remaining == 0) {
        rainfall::gpu::precompileLogProgress(true);
        rainfall::gpu::shaderFlushCacheLogsSDL();
        s_progShaderTotal.store(0, std::memory_order_release);
        return (rainfall::gpu::pipelinePrewarmPump() > 0) ? 1 : 0;
    }
    rainfall::gpu::precompileLogProgress(false);
    return 1;
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
static SDL_GPUGraphicsPipeline* getOrCreatePipeline(u64 shaderHash, u8 primType,
                                                    const rainfall::gpu::RenderState* state,
                                                    const rainfall::shader::Config* shaderConfig,
                                                    u64 cachedPipelineKey) {
    u64 key = cachedPipelineKey ? cachedPipelineKey : rainfall::gpu::hashPipelineKey(shaderHash, primType, state);
    void* cached = nullptr;
    if (g_rfPipelineCache.find(key, &cached))
        return (SDL_GPUGraphicsPipeline*)cached;

    savePipelineRecipe(key, shaderHash, primType, state);

    if (s_buildThreadRunning) {
        if (s_buildPending.find(key) == s_buildPending.end()) {
            rainfall::PipelineBuildRequest req;
            req.key        = key;
            req.shaderHash = shaderHash;
            req.primType   = primType;
            req.hasConfig  = (shaderConfig != nullptr);
            req.isPrewarm  = false;
            req.shaderOnly = false;
            req.epoch      = s_pipelineCacheEpoch;
            if (state)
                req.state = *state;
            else
                memset(&req.state, 0, sizeof(req.state));
            if (shaderConfig)
                req.config = *shaderConfig;
            else
                memset(&req.config, 0, sizeof(req.config));

            s_buildPending.insert(key);
            rainfall::renderthread::g_rfAsyncPipelineBuilds.fetch_add(1, std::memory_order_relaxed);
            {
                std::lock_guard<std::mutex> lock(s_buildMutex);
                s_buildQueue.push_front(req);
                s_buildQueuedTotal++;
            }
            s_buildCv.notify_one();
        }
        return nullptr;
    }

    SDL_GPUGraphicsPipeline* pipeline =
        buildPipelineNow(shaderHash, primType, state, shaderConfig, key);
    g_rfPipelineCache.insert(key, pipeline);
    return pipeline;
}

static SDL_GPUGraphicsPipeline* buildPipelineNow(u64 shaderHash, u8 primType,
                                                 const rainfall::gpu::RenderState* state,
                                                 const rainfall::shader::Config* shaderConfig, u64 key) {
    (void)key;
    SDL_GPUShader* vs = nullptr;
    SDL_GPUShader* fs = nullptr;
    if (!rainfall::gpu::shaderGetOrCreate(shaderHash, shaderConfig, &vs, &fs, nullptr)) {
        return nullptr;
    }

    SDL_GPUGraphicsPipeline* pipeline = nullptr;
    {
        rainfall::PhaseScope phaseScope(RF_PHASE_PIPELINE_CREATE, "pipeline-create");
        pipeline = createPipelineWithState(vs, fs, (SDL_GPUPrimitiveType)primType, state);
    }
    return pipeline;
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
static bool texBindingEqual(const TexBinding& a, const TexBinding& b) {
    return a.texture == b.texture && a.sampler == b.sampler && a.sourceData == b.sourceData &&
           a.width == b.width && a.height == b.height && a.wrapS == b.wrapS && a.wrapT == b.wrapT &&
           a.minFilter == b.minFilter && a.magFilter == b.magFilter && a.format == b.format &&
           a.maxAniso == b.maxAniso && a.tlutIdx == b.tlutIdx && a.lodBias == b.lodBias &&
           a.indexedMemory == b.indexedMemory;
}

static bool texBindingArrayEqual(const TexBinding* a, const TexBinding* b,
                                      u8 count) {
    for (u8 i = 0; i < count; i++) {
        if (!rainfall::gpu::texBindingEqual(a[i], b[i]))
            return false;
    }
    return true;
}
} // namespace rainfall::gpu


namespace rainfall::sdlgpu {
struct ResolvedTextureBinding {
    SDL_GPUTexture* texture;
    bool clampToEdge;
};
} // namespace rainfall::sdlgpu

namespace rainfall::gpu {
static bool textureIsDeferredDestroyed(void* tex);

static sdlgpu::ResolvedTextureBinding resolveTextureBinding(const FrameData* frame,
                                                                const TexBinding& binding) {
    sdlgpu::ResolvedTextureBinding resolved = {};
    SDL_GPUTexture* texture = (SDL_GPUTexture*)binding.texture;
    if (texture && !rainfall::gpu::textureIsDeferredDestroyed(texture)) {
        resolved.texture = texture;
        return resolved;
    }
    if (!binding.sourceData || binding.width == 0 || binding.height == 0 || binding.width > 4096 ||
        binding.height > 4096)
    {
        return resolved;
    }

    texture = rainfall::gpu::efbLookupTexture(binding.sourceData, binding.width, binding.height);
    if (texture) {
        resolved.texture = texture;
        resolved.clampToEdge = true;
        return resolved;
    }

    bool isEFB = false;
    void* gpuTex = nullptr;
    const u8* snapRGBA = nullptr;
    u8 snapFmt = 0;
    u16 snapEntries = 0;
    u64 snapHash = 0;
    if (binding.paletteSnapshotIdx != kPaletteSnapshotNone) {
        snapRGBA = rainfall::frame::getPaletteSnapshot(frame, binding.paletteSnapshotIdx,
                                                &snapFmt, &snapEntries, &snapHash);
    }
    if (binding.indexedMemory) {
        gpuTex = g_rfTextureCache.getOrDecodeIndexed(
            binding.sourceData, binding.width, binding.height, binding.format, binding.wrapS,
            binding.wrapT, binding.minFilter, binding.magFilter, binding.maxLOD, &isEFB);
    } else if (snapRGBA) {
        gpuTex = g_rfTextureCache.getOrDecodeWithPalette(
            binding.sourceData, binding.width, binding.height, binding.format, binding.wrapS,
            binding.wrapT, binding.minFilter, binding.magFilter,
            snapRGBA, snapFmt, snapEntries, snapHash, binding.maxLOD, &isEFB);
    } else {
        gpuTex = g_rfTextureCache.getOrDecode(
            binding.sourceData, binding.width, binding.height, binding.format, binding.wrapS,
            binding.wrapT, binding.minFilter, binding.magFilter, binding.tlutIdx,
            binding.maxLOD, &isEFB);
    }
    if (gpuTex) {
        resolved.texture = (SDL_GPUTexture*)gpuTex;
        resolved.clampToEdge = isEFB;
    }
    return resolved;
}

static u64 drawPipelineKey(const DrawCommand& cmd) {
    return cmd.pipelineKey ? cmd.pipelineKey
                           : rainfall::gpu::hashPipelineKey(cmd.shaderHash, cmd.primitiveType,
                                                  &cmd.renderState);
}

static u32 forceBuildMissingPipelines(FrameData* frame, u32 startCmd, u32 endCmd,
                                           u32* outDropped) {
    u32 built = 0;
    u32 dropped = 0;
    for (u32 i = startCmd; i < endCmd; i++) {
        DrawCommand& cmd = frame->commands[i];
        if (cmd.vertexCount == 0 || cmd.shaderHash == 0 || cmd.resolvedPipeline)
            continue;

        const u64 key = rainfall::gpu::drawPipelineKey(cmd);
        void* cached = nullptr;
        if (g_rfPipelineCache.find(key, &cached)) {
            cmd.resolvedPipeline = cached;
            if (!cmd.resolvedPipeline)
                dropped++;
            continue;
        }

        const shader::Config* shaderConfig = nullptr;
        if (cmd.shaderConfigOffset != 0xFFFFFFFFu) {
            shaderConfig = (const shader::Config*)(frame->uniformBuffer + cmd.shaderConfigOffset);
        }

        SDL_GPUGraphicsPipeline* pipeline = buildPipelineNow(cmd.shaderHash, cmd.primitiveType,
                                                             &cmd.renderState, shaderConfig, key);
        if (pipeline) {
            g_rfPipelineCache.insert(key, pipeline);
            s_pipelineBuildFailures.erase(key);
            cmd.resolvedPipeline = pipeline;
            built++;
            continue;
        }

        u32& attempts = s_pipelineBuildFailures[key];
        attempts++;
        if (attempts >= kBuildMaxAttempts)
            g_rfPipelineCache.insert(key, nullptr);
        dropped++;
    }
    if (outDropped)
        *outDropped = dropped;
    return built;
}

static void waitForMissingPipelines(FrameData* frame, u32 startCmd, u32 endCmd) {
    if (!s_asyncPipelineCompile || !s_buildThreadRunning)
        return;

    u32 missCount = 0;
    for (u32 i = startCmd; i < endCmd; i++) {
        const DrawCommand& cmd = frame->commands[i];
        if (cmd.vertexCount == 0 || cmd.shaderHash == 0 || cmd.resolvedPipeline)
            continue;
        missCount++;
    }
    if (missCount == 0)
        return;

    const std::chrono::steady_clock::time_point stallStart = std::chrono::steady_clock::now();
    const u32 initialMisses = missCount;

    while (true) {
        rainfall::gpu::pipelineDrainBuildResults();

        missCount = 0;
        for (u32 i = startCmd; i < endCmd; i++) {
            DrawCommand& cmd = frame->commands[i];
            if (cmd.vertexCount == 0 || cmd.shaderHash == 0 || cmd.resolvedPipeline)
                continue;
            const shader::Config* shaderConfig = nullptr;
            if (cmd.shaderConfigOffset != 0xFFFFFFFFu) {
                shaderConfig =
                    (const shader::Config*)(frame->uniformBuffer + cmd.shaderConfigOffset);
            }
            cmd.resolvedPipeline = getOrCreatePipeline(cmd.shaderHash, cmd.primitiveType,
                                                       &cmd.renderState, shaderConfig,
                                                       cmd.pipelineKey);
            if (cmd.resolvedPipeline)
                continue;
            if (g_rfPipelineCache.find(rainfall::gpu::drawPipelineKey(cmd), nullptr))
                continue;
            missCount++;
        }
        if (missCount == 0)
            break;

        const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                                   std::chrono::steady_clock::now() - stallStart).count();
        if (elapsedMs >= kStallBudgetMs) {
            u32 dropped = 0;
            const u32 built = rainfall::gpu::forceBuildMissingPipelines(frame, startCmd, endCmd, &dropped);
            static u32 s_stallLog = 0;
            if (s_stallLog++ < 16) {
                rainfall::logging::warn("sdl",
                        "pipeline stall budget hit: %u draws unresolved, %u built inline, "
                        "%u dropped (shader disk cache %u hit / %u miss)",
                        initialMisses, built, dropped, (unsigned)s_diskCacheHits.load(),
                        (unsigned)s_diskCacheMisses.load());
            }
            break;
        }

        std::unique_lock<std::mutex> lock(s_buildMutex);
        s_buildDoneCv.wait_for(lock, std::chrono::milliseconds(2));
    }
}

static void prepareDrawCommandRangeInternal(FrameData* frame, u32 startCmd, u32 endCmd) {
    rainfall::gpu::pipelineDrainBuildResults();

    if (!frame || startCmd >= endCmd)
        return;

    int gwForBias = rainfall::renderer::getGameWidth();
    int rwForBias = rainfall::renderer::getRenderWidth();
    f32 resolutionLodBias = 0.0f;
    if (gwForBias > 0 && rwForBias > gwForBias) {
        resolutionLodBias = log2f((float)rwForBias / (float)gwForBias);
    }

    for (u32 i = startCmd; i < endCmd; i++) {
        DrawCommand& cmd = frame->commands[i];
        if (cmd.vertexCount == 0)
            continue;

        bool frozen = false;
#if RAINFALL_DEV_MODE
        dev::GXOverrides* ov = rainfall::dev::tweakerGetOverrides();
        if (ov && ov->freezeFrame)
            frozen = true;

        if (!frozen) {
            cmd.resolvedPipeline = nullptr;
        }
#endif

        if (cmd.shaderHash != 0) {
            const shader::Config* shaderConfig = nullptr;
            if (cmd.shaderConfigOffset != 0xFFFFFFFFu) {
                shaderConfig =
                    (const shader::Config*)(frame->uniformBuffer + cmd.shaderConfigOffset);
            }
            cmd.resolvedPipeline = getOrCreatePipeline(cmd.shaderHash, cmd.primitiveType,
                                                       &cmd.renderState, shaderConfig,
                                                       cmd.pipelineKey);
        }

        if (cmd.numTexBindings == 0 ||
            cmd.texBindingsOffset == kTexbindingsOffsetNone) {
            continue;
        }

        bool isGlowBlend = (cmd.renderState.blendMode == GX_BM_BLEND &&
                           cmd.renderState.srcFactor == GX_BL_SRCALPHA &&
                           cmd.renderState.dstFactor == GX_BL_ONE &&
                           cmd.renderState.depthWrite == 0);

        f32 drawLodBias = isGlowBlend ? resolutionLodBias : 0.0f;

        TexBinding* texBindings =
            (TexBinding*)(frame->texBindingsPool + cmd.texBindingsOffset);
        for (u8 t = 0; t < cmd.numTexBindings; t++) {
            TexBinding& binding = texBindings[t];

            f32 effectiveLodBias = binding.lodBias + drawLodBias;
            u8 effectiveMinFilter = binding.minFilter;
            u8 effectiveMagFilter = binding.magFilter;
            const int isCtf =
                binding.sourceData && rainfall::gpu::efbIsCtfDest(binding.sourceData) ? 1 : 0;
            const int applySmallEfbLod =
                !isCtf && !binding.texture && binding.sourceData && binding.width > 0 &&
                rainfall::gpu::efbIsKnownDest(binding.sourceData);
            int gw = rainfall::renderer::getGameWidth();
            if (gw <= 0)
                gw = 640;
            rainfall::efb::applyTexSamplerPolicy(applySmallEfbLod, binding.width, gw,
                                       binding.lodBias + drawLodBias, binding.minFilter,
                                       binding.magFilter, &effectiveLodBias, &effectiveMinFilter,
                                       &effectiveMagFilter);

            sdlgpu::ResolvedTextureBinding resolved = {};
            if (binding.texture && !rainfall::gpu::textureIsDeferredDestroyed(binding.texture)) {
                resolved.texture = (SDL_GPUTexture*)binding.texture;
            } else if (binding.sourceData) {
                resolved = rainfall::gpu::resolveTextureBinding(frame, binding);
            }
            binding.texture = resolved.texture;

            if (!binding.sampler && (binding.texture || binding.sourceData)) {
                u8 wrapS = resolved.clampToEdge ? 0 : binding.wrapS;
                u8 wrapT = resolved.clampToEdge ? 0 : binding.wrapT;
                f32 maxLOD = (binding.maxLODFloat > 0.0f) ? binding.maxLODFloat : (f32)binding.maxLOD;
                binding.sampler =
                    rainfall::gpu::samplerGetOrCreate(wrapS, wrapT, effectiveMinFilter,
                                            effectiveMagFilter, effectiveLodBias, binding.maxAniso,
                                            binding.minLOD, maxLOD);
            }
        }
    }

    rainfall::gpu::waitForMissingPipelines(frame, startCmd, endCmd);

    flushPipelineRecipes();
    {
        static u64 s_lastShaderLogFlushMs = 0;
        const u64 nowMs = SDL_GetTicks();
        if (nowMs - s_lastShaderLogFlushMs >= 1000) {
            s_lastShaderLogFlushMs = nowMs;
            rainfall::gpu::shaderFlushCacheLogsSDL();
        }
    }

    rainfall::gpu::textureFlushUploads();
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
static void pipelineCacheDestroy(void* pipeline) {
    if (pipeline && s_device)
        SDL_ReleaseGPUGraphicsPipeline(s_device, (SDL_GPUGraphicsPipeline*)pipeline);
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
void pipelineInit(SDL_GPUDevice* device, SDL_GPUTextureFormat swapchainFormat,
                       SDL_GPUTextureFormat depthFormat, const PipelineConfig* config) {
    s_device = device;

    PipelineCacheCallbacks pipelineCb = {};
    pipelineCb.destroyPipeline = pipelineCacheDestroy;
    g_rfPipelineCache.init(pipelineCb);
    s_swapchainFormat = swapchainFormat;
    s_depthFormat = depthFormat;
    s_shaderProps = SDL_CreateProperties();
#if HAS_SHADERCROSS
    SDL_SetBooleanProperty(s_shaderProps, SDL_SHADERCROSS_PROP_HLSL_SKIP_SPIRV_ROUNDTRIP_BOOLEAN,
                           true);
#endif

    if (config) {
        s_config = *config;
    } else {
        memset(&s_config, 0, sizeof(s_config));
    }

#if HAS_SHADERCROSS
    rainfall::logging::info("sdl", "SDL_ShaderCross_Init...");
    if (SDL_ShaderCross_Init()) {
        s_shadercrossReady = true;
        rainfall::logging::info("sdl", "SDL_ShaderCross_Init ok");
    } else {
        rainfall::logging::error("sdl", "SDL_ShaderCross_Init failed: %s", SDL_GetError());
    }
#else
    rainfall::logging::error("sdl", "HAS_SHADERCROSS=0 — HLSL→SPIR-V path unavailable");
#endif
#if defined(__APPLE__) || HAS_SHADERCROSS
    s_shadercrossReady = true;
    s_deviceFormats = SDL_GetGPUShaderFormats(device);

#ifdef __APPLE__
    if (s_deviceFormats & SDL_GPU_SHADERFORMAT_MSL)
        s_targetFormat = SDL_GPU_SHADERFORMAT_MSL;
    else if (s_deviceFormats & SDL_GPU_SHADERFORMAT_METALLIB)
        s_targetFormat = SDL_GPU_SHADERFORMAT_METALLIB;
    else
        s_targetFormat = SDL_GPU_SHADERFORMAT_MSL;
#else
    if (s_deviceFormats & SDL_GPU_SHADERFORMAT_SPIRV)
        s_targetFormat = SDL_GPU_SHADERFORMAT_SPIRV;
    else if (s_deviceFormats & SDL_GPU_SHADERFORMAT_DXIL)
        s_targetFormat = SDL_GPU_SHADERFORMAT_DXIL;
    else if (s_deviceFormats & SDL_GPU_SHADERFORMAT_DXBC)
        s_targetFormat = SDL_GPU_SHADERFORMAT_DXBC;
#endif
    rainfall::logging::info("sdl", "pipeline shader setup deviceFormats=0x%x targetFormat=%d cacheDir=%s",
            (unsigned)s_deviceFormats, (int)s_targetFormat,
            (config && config->shaderCacheDir) ? config->shaderCacheDir : "(none)");

    if (config && config->shaderCacheDir && config->shaderCacheDir[0]) {
        snprintf(s_shaderCacheDir, sizeof(s_shaderCacheDir), "%s", config->shaderCacheDir);
        SDL_CreateDirectory(s_shaderCacheDir);
    }

#endif
    createWhiteTexture();

    rainfall::gpu::shaderInit(device);
    rainfall::gpu::pipelineStartBuildThread();
    rainfall::gpu::precompileArm();
    rainfall::gpu::pipelinePrewarmFromDisk();

    rainfall::shader::BootstrapTarget target;
#ifdef __APPLE__
    target.language = shader::Lang::Msl;
#else
    target.language = shader::Lang::Hlsl;
#endif
    target.maxDrawInstances = sdlgpu::kMaxDrawInstances;
    target.explicitBindings = false;
    target.boneWithPrev = false;
#if PLATFORM_ANDROID
    target.drawArray = false;
#else
    target.drawArray = true;
#endif
    rainfall::logging::info("sdl", "compiling bootstrap shaders (lang=%d)...", (int)target.language);
    std::string bootstrapVSSource = rainfall::shader::bootstrapVertex(target);
    std::string bootstrapFSSource = rainfall::shader::bootstrapFragment(target);

    s_bootstrapVS = rainfall::gpu::compileShaderFromHLSL(device, bootstrapVSSource.c_str(), "main",
                                               SDL_GPU_SHADERSTAGE_VERTEX, 3, 0);
    s_bootstrapFS = rainfall::gpu::compileShaderFromHLSL(device, bootstrapFSSource.c_str(), "main",
                                               SDL_GPU_SHADERSTAGE_FRAGMENT, 0, 0);

    if (!s_bootstrapVS || !s_bootstrapFS) {
        rainfall::logging::error("sdl", "bootstrap shader compile failed vs=%p fs=%p shadercrossReady=%d targetFormat=%d",
                 (void*)s_bootstrapVS, (void*)s_bootstrapFS, (int)s_shadercrossReady,
                 (int)s_targetFormat);
        return;
    }
    rainfall::logging::info("sdl", "bootstrap shaders ok");

    s_bootstrapPipelineTriList = createPipelineWithState(
        s_bootstrapVS, s_bootstrapFS, SDL_GPU_PRIMITIVETYPE_TRIANGLELIST, nullptr);
    s_bootstrapPipelineTriStrip = createPipelineWithState(
        s_bootstrapVS, s_bootstrapFS, SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP, nullptr);
    s_bootstrapPipelineLineList = createPipelineWithState(
        s_bootstrapVS, s_bootstrapFS, SDL_GPU_PRIMITIVETYPE_LINELIST, nullptr);
    s_bootstrapPipelineLineStrip = createPipelineWithState(
        s_bootstrapVS, s_bootstrapFS, SDL_GPU_PRIMITIVETYPE_LINESTRIP, nullptr);
    s_bootstrapPipelinePoints = createPipelineWithState(
        s_bootstrapVS, s_bootstrapFS, SDL_GPU_PRIMITIVETYPE_POINTLIST, nullptr);
    rainfall::logging::info("sdl", "bootstrap pipelines triList=%p triStrip=%p lineList=%p",
            (void*)s_bootstrapPipelineTriList, (void*)s_bootstrapPipelineTriStrip,
            (void*)s_bootstrapPipelineLineList);

    {
        texturecache::Callbacks texCb = {};
        texCb.textureCreate = rainfall::gpu::textureCreate;
        texCb.textureCreateExplicit = rainfall::gpu::textureCreateExplicit;
        texCb.intensityNeedsShaderSwizzle = 1;
        texCb.paletteIndexSupported = 1;
        texCb.textureCreateFmt = rainfall::gpu::textureCreateFmt;
        texCb.textureCreateExplicitFmt = rainfall::gpu::textureCreateExplicitFmt;
        texCb.textureDestroy = [](SDL_GPUTexture* tex) {
            rainfall::gpu::textureDeferRelease(tex);
        };
        texCb.efbLookup = rainfall::gpu::efbLookupTexture;
        texCb.efbIsKnownDest = rainfall::gpu::efbIsKnownDest;
        texCb.efbInvalidateRange = rainfall::gpu::efbInvalidateRange;
        g_rfTextureCache.init(texCb, (PaletteEntry*)g_palettes);
    }
    rainfall::logging::info("sdl", "gpu::pipelineInit complete");
}

void pipelineShutdown() {
    rainfall::gpu::pipelineStopBuildThread();
    rainfall::gpu::shaderFlushCacheLogsSDL();
    rainfall::deferred::flushDeferredReleases();
    g_rfPipelineCache.clear();
    g_rfPipelineCache.shutdown();

    {
        std::lock_guard<std::mutex> cacheLock(s_samplerCacheMutex);
        for (auto& pair : s_samplerCache) {
            SDL_ReleaseGPUSampler(s_device, pair.second);
        }
        s_samplerCache.clear();
    }

    if (s_whiteTexture) {
        SDL_ReleaseGPUTexture(s_device, s_whiteTexture);
        s_whiteTexture = nullptr;
    }
    if (s_blackTexture) {
        SDL_ReleaseGPUTexture(s_device, s_blackTexture);
        s_blackTexture = nullptr;
    }
    if (s_bgCopySampler) {
        SDL_ReleaseGPUSampler(s_device, s_bgCopySampler);
        s_bgCopySampler = nullptr;
    }
    if (s_defaultSampler) {
        SDL_ReleaseGPUSampler(s_device, s_defaultSampler);
        s_defaultSampler = nullptr;
    }

    if (s_bootstrapPipelineTriList)
        SDL_ReleaseGPUGraphicsPipeline(s_device, s_bootstrapPipelineTriList);
    if (s_bootstrapPipelineTriStrip)
        SDL_ReleaseGPUGraphicsPipeline(s_device, s_bootstrapPipelineTriStrip);
    if (s_bootstrapPipelineLineList)
        SDL_ReleaseGPUGraphicsPipeline(s_device, s_bootstrapPipelineLineList);
    if (s_bootstrapPipelineLineStrip)
        SDL_ReleaseGPUGraphicsPipeline(s_device, s_bootstrapPipelineLineStrip);
    if (s_bootstrapPipelinePoints)
        SDL_ReleaseGPUGraphicsPipeline(s_device, s_bootstrapPipelinePoints);

    if (s_bootstrapVS)
        SDL_ReleaseGPUShader(s_device, s_bootstrapVS);
    if (s_bootstrapFS)
        SDL_ReleaseGPUShader(s_device, s_bootstrapFS);

    for (auto& p : s_pendingTexUploads)
        for (auto& mip : p.mipUploads)
            if (mip.transfer)
                SDL_ReleaseGPUTransferBuffer(s_device, mip.transfer);
    s_pendingTexUploads.clear();

    for (const TextureDeferredReleaseEntry& e : s_textureDeferredRelease) {
        if (e.texture)
            SDL_ReleaseGPUTexture(s_device, e.texture);
    }
    s_textureDeferredRelease.clear();

    s_bootstrapPipelineTriList = nullptr;
    s_bootstrapPipelineTriStrip = nullptr;
    s_bootstrapPipelineLineList = nullptr;
    s_bootstrapPipelineLineStrip = nullptr;
    s_bootstrapPipelinePoints = nullptr;
    s_bootstrapVS = nullptr;
    s_bootstrapFS = nullptr;
    s_device = nullptr;
    SDL_DestroyProperties(s_shaderProps);

#if HAS_SHADERCROSS
    SDL_ShaderCross_Quit();
#endif
    s_shadercrossReady = false;
    s_deviceFormats = SDL_GPU_SHADERFORMAT_INVALID;
    s_targetFormat = SDL_GPU_SHADERFORMAT_INVALID;
}

SDL_GPUGraphicsPipeline* pipelineGetBootstrap(u8 primitiveType) {
    switch (primitiveType) {
    case SDL_GPU_PRIMITIVETYPE_TRIANGLELIST:
        return s_bootstrapPipelineTriList;
    case SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP:
        return s_bootstrapPipelineTriStrip;
    case SDL_GPU_PRIMITIVETYPE_LINELIST:
        return s_bootstrapPipelineLineList;
    case SDL_GPU_PRIMITIVETYPE_LINESTRIP:
        return s_bootstrapPipelineLineStrip;
    case SDL_GPU_PRIMITIVETYPE_POINTLIST:
        return s_bootstrapPipelinePoints;
    default:
        return s_bootstrapPipelineTriList;
    }
// TODO remove hack
// using the testing suite this resulted in the most tests passing, tho this is a hack
}
} // namespace rainfall::gpu

namespace rainfall::gpu {
static const float kGxRasterOffset = 1.0f / 12.0f;
static int s_winVpX = 0, s_winVpY = 0, s_winVpW = 640, s_winVpH = 480;
static float s_gameBaseW = 640.0f, s_gameBaseH = 480.0f;
} // namespace rainfall::gpu


namespace rainfall::gpu {
void setWindowViewport(int x, int y, int w, int h) {
    s_winVpX = x;
    s_winVpY = y;
    s_winVpW = w;
    s_winVpH = h;
}

void setGameBase(float w, float h) {
    s_gameBaseW = w > 0 ? w : 640.0f;
    s_gameBaseH = h > 0 ? h : 480.0f;
}

const char* getShaderCacheDir() {
    return s_shaderCacheDir;
}

void getShaderDiskCacheStats(unsigned* outHits, unsigned* outMisses) {
    if (outHits) *outHits = s_diskCacheHits;
    if (outMisses) *outMisses = s_diskCacheMisses;
}

bool compileHLSLToBytecode(const char* source, const char* entrypoint,
                                          SDL_GPUShaderStage stage) {
#if HAS_SHADERCROSS || defined(__APPLE__)
    if (!s_shadercrossReady || s_targetFormat == SDL_GPU_SHADERFORMAT_INVALID) {
        return false;
    }

    u64 srcHash = rainfall::hash::hashFnv1a(source, strlen(source));

    {
        void* existing = nullptr;
        size_t existingSize = 0;
        if (loadCachedBytecode(srcHash, s_targetFormat, stage, &existing, &existingSize)) {
            rainfall::cache::blobFree(existing);
            return true;
        }
    }

    void* compiledCode = nullptr;
    size_t compiledSize = 0;

    if (s_targetFormat == SDL_GPU_SHADERFORMAT_MSL && strstr(source, "<metal_stdlib>")) {
        compiledCode = SDL_strdup(source);
        compiledSize = strlen(source);
    }
#if HAS_SHADERCROSS
    else {
        SDL_ShaderCross_HLSL_Info hlslInfo = {};
        hlslInfo.source = source;
        hlslInfo.entrypoint = entrypoint;
        hlslInfo.shader_stage = (stage == SDL_GPU_SHADERSTAGE_VERTEX) ?
                                    SDL_SHADERCROSS_SHADERSTAGE_VERTEX :
                                    SDL_SHADERCROSS_SHADERSTAGE_FRAGMENT;
        hlslInfo.props = s_shaderProps;

        if (s_targetFormat == SDL_GPU_SHADERFORMAT_SPIRV) {
#if PLATFORM_ANDROID
            compiledCode = rainfall::gpu::compileSPIRVFromHLSLVKD3D(source, entrypoint, stage, &compiledSize);
#else
            compiledCode = SDL_ShaderCross_CompileSPIRVFromHLSL(&hlslInfo, &compiledSize);
#endif
        } else if (s_targetFormat == SDL_GPU_SHADERFORMAT_DXIL) {
            compiledCode = SDL_ShaderCross_CompileDXILFromHLSL(&hlslInfo, &compiledSize);
        } else if (s_targetFormat == SDL_GPU_SHADERFORMAT_DXBC) {
            compiledCode = SDL_ShaderCross_CompileDXBCFromHLSL(&hlslInfo, &compiledSize);
        } else if (s_targetFormat == SDL_GPU_SHADERFORMAT_MSL) {
            size_t spirvSize = 0;
            void* spirvCode = nullptr;
#if PLATFORM_IOS
            spirvCode = rainfall::gpu::compileSPIRVFromHLSLVKD3D(source, entrypoint, stage, &spirvSize);
            if (spirvCode)
                entrypoint = "main";
#else
            spirvCode = SDL_ShaderCross_CompileSPIRVFromHLSL(&hlslInfo, &spirvSize);
#endif
            if (spirvCode) {
                SDL_ShaderCross_SPIRV_Info spirvInfo = {};
                spirvInfo.bytecode = (const Uint8*)spirvCode;
                spirvInfo.bytecode_size = spirvSize;
                spirvInfo.entrypoint = entrypoint;
                spirvInfo.shader_stage = hlslInfo.shader_stage;
                spirvInfo.props = 0;

                compiledCode = (void*)SDL_ShaderCross_TranspileMSLFromSPIRV(&spirvInfo);
                if (compiledCode) {
                    compiledSize = strlen((const char*)compiledCode);
                }
                SDL_free(spirvCode);
            }
        }
    }
#endif

    if (!compiledCode) {
        return false;
    }

    saveCachedBytecode(srcHash, s_targetFormat, stage, compiledCode, compiledSize);
    SDL_free(compiledCode);
    return true;
#else
    return false;
#endif
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
namespace {
 struct SdlOpCtx {
    SDL_GPUDevice* device;
    std::vector<SDL_GPUTexture*>* pendingUntrack;
    std::vector<SDL_GPUTexture*>* toReleaseNow;
    std::vector<const void*>* pendingLost;
    SDL_GPUTexture* lastCreated;
}; 

static rainfall::efb::DestTable s_efbTable;
static bool s_efbTableInited = false;
}

static std::atomic<u32> s_efbCurrentFrame{0};
static std::mutex s_efbTableMutex;

namespace {
 struct EFBDeferredEntry {
    SDL_GPUTexture* texture;
    u32 deferFrame;
}; 
}
static EFBDeferredEntry s_efbDeferredDestroy[rainfall::gpu::kMaxEfbCopies];
static int s_efbDeferredDestroyCount = 0;
} // namespace rainfall::gpu


namespace rainfall::gpu {
void efbSetContentLostCallback(void (*cb)(const void* destPtr)) {
    s_config.callbacks.efbContentLost = cb;
}

static void efbNotifyContentLost(const std::vector<const void*>& pendingLost) {
    void (*cb)(const void*) = s_config.callbacks.efbContentLost;
    if (!cb)
        return;
    for (const void* destPtr : pendingLost) {
        if (destPtr)
            cb(destPtr);
    }
}

static bool textureIsDeferredDestroyed(void* tex) {
    if (!tex) return false;
    {
        std::lock_guard<std::mutex> tableLock(s_efbTableMutex);
        for (int i = 0; i < s_efbDeferredDestroyCount; i++) {
            if (s_efbDeferredDestroy[i].texture == tex)
                return true;
        }
    }
    {
        std::lock_guard<std::mutex> lock(s_textureDeferredReleaseMutex);
        for (const auto& entry : s_textureDeferredRelease) {
            if (entry.texture == tex)
                return true;
        }
    }
    if (g_rfTextureCache.isPendingDestroy(tex)) {
        return true;
    }
    return false;
}

bool isGPUTextureActive(void* tex) {
    if (!tex) return false;
    return !rainfall::gpu::textureIsDeferredDestroyed(tex);
}

void textureDeferRelease(SDL_GPUTexture* tex) {
    if (!tex || !s_device) return;
    std::lock_guard<std::mutex> lock(s_textureDeferredReleaseMutex);
    s_textureDeferredRelease.push_back({tex, s_efbCurrentFrame.load(std::memory_order_relaxed)});
}

static void efbDeferDestroyLocked(SDL_GPUTexture* tex,
                                       std::vector<SDL_GPUTexture*>& pendingUntrack) {
    if (!tex) return;
    for (int i = 0; i < s_efbDeferredDestroyCount; i++) {
        if (s_efbDeferredDestroy[i].texture == tex) return;
    }
    pendingUntrack.push_back(tex);
    if (s_efbDeferredDestroyCount < kMaxEfbCopies) {
        s_efbDeferredDestroy[s_efbDeferredDestroyCount].texture = tex;
        s_efbDeferredDestroy[s_efbDeferredDestroyCount].deferFrame =
            s_efbCurrentFrame.load(std::memory_order_relaxed);
        s_efbDeferredDestroyCount++;
    } else {
        rainfall::gpu::textureDeferRelease(tex);
    }
}

static efb::TexHandle efbTableCreate(u16 w, u16 h, u8 isDepth, void* ctx) {
    (void)isDepth;
    SdlOpCtx* op = (SdlOpCtx*)ctx;
    if (!op || !op->device)
        return efb::kTexNull;
    SDL_GPUTextureCreateInfo tci = {};
    tci.type = SDL_GPU_TEXTURETYPE_2D;
    tci.format = s_swapchainFormat;
    tci.width = w;
    tci.height = h;
    tci.layer_count_or_depth = 1;
    tci.num_levels = 1;
    tci.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    SDL_GPUTexture* created = SDL_CreateGPUTexture(op->device, &tci);
    op->lastCreated = created;
    return (efb::TexHandle)(uintptr_t)created;
}

static void efbTableDestroy(efb::TexHandle handle, efb::DestroyMode mode, void* ctx) {
    SdlOpCtx* op = (SdlOpCtx*)ctx;
    SDL_GPUTexture* tex = (SDL_GPUTexture*)(uintptr_t)handle;
    if (!tex || !op)
        return;
    if (mode == efb::DestroyMode::Now) {
        if (op->pendingUntrack)
            op->pendingUntrack->push_back(tex);
        if (op->toReleaseNow)
            op->toReleaseNow->push_back(tex);
        return;
    }
    if (op->pendingUntrack)
        rainfall::gpu::efbDeferDestroyLocked(tex, *op->pendingUntrack);
}

static void efbTableContentLost(const void* destPtr, void* ctx) {
    SdlOpCtx* op = (SdlOpCtx*)ctx;
    if (op && op->pendingLost && destPtr)
        op->pendingLost->push_back(destPtr);
}

static void efbTableEnsureInit() {
    if (s_efbTableInited)
        return;
    efb::DestTableOps ops = {};
    ops.create = rainfall::gpu::efbTableCreate;
    ops.destroy = rainfall::gpu::efbTableDestroy;
    ops.onContentLost = rainfall::gpu::efbTableContentLost;
    rainfall::efb::destTableInit(&s_efbTable, &ops, 0, 1);
    s_efbTableInited = true;
}

static void efbTableSyncFrameLocked() {
    s_efbTable.currentFrame = s_efbCurrentFrame.load(std::memory_order_relaxed);
}

void efbFlushDeferredDestroy() {
#if RAINFALL_DEV_MODE
    dev::GXOverrides* ov = rainfall::dev::tweakerGetOverrides();
    if (ov && ov->freezeFrame)
        return;
#endif

    std::vector<SDL_GPUTexture*> toRelease;
    {
        std::lock_guard<std::mutex> tableLock(s_efbTableMutex);
        rainfall::gpu::efbTableEnsureInit();
        const u32 curFrame = s_efbCurrentFrame.load(std::memory_order_relaxed);
        int kept = 0;
        for (int i = 0; i < s_efbDeferredDestroyCount; i++) {
            if (s_efbDeferredDestroy[i].texture &&
                curFrame >= s_efbDeferredDestroy[i].deferFrame + kTextureDestroyDelay) {
                toRelease.push_back(s_efbDeferredDestroy[i].texture);
            } else {
                s_efbDeferredDestroy[kept++] = s_efbDeferredDestroy[i];
            }
        }
        s_efbDeferredDestroyCount = kept;
        s_efbCurrentFrame.store(curFrame + 1, std::memory_order_relaxed);
        s_efbTable.currentFrame = curFrame + 1;
    }
    for (SDL_GPUTexture* tex : toRelease) {
        intensityTextureForget(tex);
        SDL_ReleaseGPUTexture(s_device, tex);
    }
}

void textureFlushDeferredRelease() {
    if (!s_device) return;
    std::vector<SDL_GPUTexture*> toRelease;
    {
        std::lock_guard<std::mutex> lock(s_textureDeferredReleaseMutex);
        size_t kept = 0;
        for (size_t i = 0; i < s_textureDeferredRelease.size(); i++) {
            const TextureDeferredReleaseEntry& e = s_textureDeferredRelease[i];
            if (e.texture &&
                s_efbCurrentFrame.load(std::memory_order_relaxed) >=
                    e.deferFrame + kTextureDestroyDelay) {
                toRelease.push_back(e.texture);
            } else {
                s_textureDeferredRelease[kept++] = e;
            }
        }
        s_textureDeferredRelease.resize(kept);
    }
    for (SDL_GPUTexture* tex : toRelease) {
        SDL_ReleaseGPUTexture(s_device, tex);
    }
}
} // namespace rainfall::gpu


namespace rainfall::gpu {
static void releaseSamplerCallback(void* userdata) {
    if (s_device && userdata) {
        SDL_ReleaseGPUSampler(s_device, (SDL_GPUSampler*)userdata);
    }
}

static void releaseTextureCallback(void* userdata) {
    if (s_device && userdata) {
        intensityTextureForget((SDL_GPUTexture*)userdata);
        SDL_ReleaseGPUTexture(s_device, (SDL_GPUTexture*)userdata);
    }
}

static void releaseTransferBufferCallback(void* userdata) {
    if (s_device && userdata) {
        SDL_ReleaseGPUTransferBuffer(s_device, (SDL_GPUTransferBuffer*)userdata);
    }
}

#if PLATFORM_IOS
} // namespace rainfall::gpu

namespace rainfall::efb {
inline constexpr int kCopyMaxDim = 1280;
}

namespace rainfall::gpu {
#elif PLATFORM_ANDROID
} // namespace rainfall::gpu

namespace rainfall::efb {
inline constexpr int kCopyMaxDim = 2048;
}

namespace rainfall::gpu {
#else
} // namespace rainfall::gpu

namespace rainfall::efb {
inline constexpr int kCopyMaxDim = 4096;
}

namespace rainfall::gpu {
#endif
} // namespace rainfall::gpu


namespace rainfall::gpu {
static u32 efbComputeMipLevels(u32 w, u32 h) {
    u32 dim = (w < h) ? w : h;
    u32 levels = 1;
    while (dim > 1 && levels < 5) { dim /= 2; levels++; }
    return levels;
}

static void efbComputeCap(u8 isDepth, u16 w, u16 h, u16* uw, u16* uh) {
    int rw = 0, rh = 0;
    if (s_config.callbacks.getRenderWidth)
        rw = s_config.callbacks.getRenderWidth();
    if (s_config.callbacks.getRenderHeight)
        rh = s_config.callbacks.getRenderHeight();
    int gw = rainfall::renderer::getGameWidth();
    int gh = rainfall::renderer::getGameHeight();
    rainfall::efb::copyComputeExtentScaled(isDepth, w, h, rw, rh, gw, gh, rainfall::efb::kCopyMaxDim, uw, uh);
}

void efbGetCopyExtent(u16 w, u16 h, u16* outW, u16* outH) {
    rainfall::gpu::efbComputeCap(0, w, h, outW, outH);
}

SDL_GPUTexture* efbGetOrCreateTexture(SDL_GPUDevice* device, const void* destPtr, u16 w, u16 h,
                                           u8 isDepth) {
    rainfall::gpu::DeviceScopeLock lock;
    u16 uw, uh;
    rainfall::gpu::efbComputeCap(isDepth, w, h, &uw, &uh);

    std::vector<SDL_GPUTexture*> pendingUntrack;
    std::vector<const void*> pendingLost;
    SdlOpCtx opCtx = {};
    opCtx.device = device;
    opCtx.pendingUntrack = &pendingUntrack;
    opCtx.pendingLost = &pendingLost;
    SDL_GPUTexture* result = nullptr;
    {
        std::lock_guard<std::mutex> tableLock(s_efbTableMutex);
        rainfall::gpu::efbTableEnsureInit();
        rainfall::gpu::efbTableSyncFrameLocked();
        s_efbTable.ops.ctx = &opCtx;
        result = (SDL_GPUTexture*)(uintptr_t)rainfall::efb::destTableGetOrCreate(&s_efbTable, destPtr, w, h,
                                                                        uw, uh, isDepth);
        s_efbTable.ops.ctx = nullptr;
    }

    if (s_config.callbacks.textureUntrackValid) {
        for (SDL_GPUTexture* tex : pendingUntrack)
            s_config.callbacks.textureUntrackValid(tex);
    }
    if (opCtx.lastCreated && s_config.callbacks.textureTrackValid)
        s_config.callbacks.textureTrackValid(opCtx.lastCreated);
    rainfall::gpu::efbNotifyContentLost(pendingLost);
    return result;
}

void efbInvalidateRange(uintptr_t start, uintptr_t end) {
    rainfall::gpu::DeviceScopeLock lock;
    std::vector<SDL_GPUTexture*> pendingUntrack;
    std::vector<const void*> pendingLost;
    SdlOpCtx opCtx = {};
    opCtx.pendingUntrack = &pendingUntrack;
    opCtx.pendingLost = &pendingLost;
    {
        std::lock_guard<std::mutex> tableLock(s_efbTableMutex);
        rainfall::gpu::efbTableEnsureInit();
        rainfall::gpu::efbTableSyncFrameLocked();
        s_efbTable.ops.ctx = &opCtx;
        rainfall::efb::destTableInvalidateRange(&s_efbTable, start, end);
        s_efbTable.ops.ctx = nullptr;
    }
    if (s_config.callbacks.textureUntrackValid) {
        for (SDL_GPUTexture* tex : pendingUntrack)
            s_config.callbacks.textureUntrackValid(tex);
    }
    rainfall::gpu::efbNotifyContentLost(pendingLost);
}

int efbIsKnownDest(const void* ptr) {
    std::lock_guard<std::mutex> tableLock(s_efbTableMutex);
    rainfall::gpu::efbTableEnsureInit();
    return rainfall::efb::destTableIsKnownDest(&s_efbTable, ptr);
}

void efbNoteIsCtf(const void* destPtr, u8 isCtf) {
    std::lock_guard<std::mutex> tableLock(s_efbTableMutex);
    rainfall::gpu::efbTableEnsureInit();
    rainfall::efb::destTableNoteIsCtf(&s_efbTable, destPtr, isCtf);
}

int efbIsCtfDest(const void* destPtr) {
    std::lock_guard<std::mutex> tableLock(s_efbTableMutex);
    rainfall::gpu::efbTableEnsureInit();
    return rainfall::efb::destTableIsCtfDest(&s_efbTable, destPtr);
}

int efbIsColorCopyDest(const void* destPtr) {
    std::lock_guard<std::mutex> tableLock(s_efbTableMutex);
    rainfall::gpu::efbTableEnsureInit();
    return rainfall::efb::destTableIsColorCopy(&s_efbTable, destPtr);
}

void efbMarkContent(const void* destPtr, u8 isDepth) {
    if (!destPtr) return;
    rainfall::gpu::DeviceScopeLock lock;
    std::vector<SDL_GPUTexture*> pendingUntrack;
    SdlOpCtx opCtx = {};
    opCtx.pendingUntrack = &pendingUntrack;
    {
        std::lock_guard<std::mutex> tableLock(s_efbTableMutex);
        rainfall::gpu::efbTableEnsureInit();
        rainfall::gpu::efbTableSyncFrameLocked();
        s_efbTable.ops.ctx = &opCtx;
        rainfall::efb::destTableMarkContent(&s_efbTable, destPtr, isDepth);
        s_efbTable.ops.ctx = nullptr;
    }
    if (s_config.callbacks.textureUntrackValid) {
        for (SDL_GPUTexture* tex : pendingUntrack)
            s_config.callbacks.textureUntrackValid(tex);
    }
}

SDL_GPUTexture* efbLookupTextureEx(const void* destPtr, u16 w, u16 h, int* outIsColorCopy) {
    std::lock_guard<std::mutex> tableLock(s_efbTableMutex);
    rainfall::gpu::efbTableEnsureInit();
    rainfall::gpu::efbTableSyncFrameLocked();
    return (SDL_GPUTexture*)(uintptr_t)rainfall::efb::destTableLookupEx(&s_efbTable, destPtr, w, h,
                                                              outIsColorCopy);
}

SDL_GPUTexture* efbLookupTexture(const void* destPtr, u16 w, u16 h) {
    return rainfall::gpu::efbLookupTextureEx(destPtr, w, h, nullptr);
}

void efbCopyCleanup() {
    rainfall::gpu::DeviceScopeLock lock;
    std::vector<SDL_GPUTexture*> pendingUntrack;
    std::vector<SDL_GPUTexture*> toRelease;
    std::vector<const void*> pendingLost;
    SdlOpCtx opCtx = {};
    opCtx.pendingUntrack = &pendingUntrack;
    opCtx.toReleaseNow = &toRelease;
    opCtx.pendingLost = &pendingLost;
    {
        std::lock_guard<std::mutex> tableLock(s_efbTableMutex);
        rainfall::gpu::efbTableEnsureInit();
        s_efbTable.ops.ctx = &opCtx;
        rainfall::efb::destTableCleanup(&s_efbTable);
        s_efbTable.ops.ctx = nullptr;
        for (int i = 0; i < s_efbDeferredDestroyCount; i++) {
            if (s_efbDeferredDestroy[i].texture)
                toRelease.push_back(s_efbDeferredDestroy[i].texture);
        }
        s_efbDeferredDestroyCount = 0;
        s_efbCurrentFrame.store(0, std::memory_order_relaxed);
    }
    if (s_config.callbacks.textureUntrackValid) {
        for (SDL_GPUTexture* tex : pendingUntrack)
            s_config.callbacks.textureUntrackValid(tex);
    }
    for (SDL_GPUTexture* tex : toRelease)
        SDL_ReleaseGPUTexture(s_device, tex);
    rainfall::gpu::efbNotifyContentLost(pendingLost);
}

void efbGetTextureSize(const void* destPtr, u16* w, u16* h) {
    std::lock_guard<std::mutex> tableLock(s_efbTableMutex);
    rainfall::gpu::efbTableEnsureInit();
    rainfall::efb::destTableGetTextureSize(&s_efbTable, destPtr, w, h);
}
} // namespace rainfall::gpu


namespace rainfall::sdlgpu {
SDL_GPUBuffer* resolveVertexBufferHandle(u64 vertexBufferHandle,
                                                            SDL_GPUBuffer* transientBuffer);
} // namespace rainfall::sdlgpu


namespace rainfall::gpu {
static constexpr u32 kDrawVtxUniformStride =
    (u32)((sizeof(rainfall::gpu::DrawVtxUniforms) + 15u) & ~15u);

static bool drawSamplesSceneDepth(const rainfall::gpu::DrawCommand& cmd) {
    return (cmd.flags & rainfall::gpu::kSceneDepth) != 0 && cmd.vertexCount != 0 &&
           cmd.shaderConfigOffset != 0xFFFFFFFFu && cmd.renderState.depthTest &&
           cmd.renderState.depthFunc != GX_ALWAYS;
}
} // namespace rainfall::gpu


int rainfall::gpu::drawRangeSamplesSceneDepth(const rainfall::gpu::FrameData* frame, u32 startCmd, u32 endCmd) {
    if (!frame)
        return 0;
    for (u32 i = startCmd; i < endCmd && i < frame->commandCount; i++) {
        if (drawSamplesSceneDepth(frame->commands[i]))
            return 1;
    }
    return 0;
}

namespace rainfall::sdlgpu {
static bool drawCommandsShareInstanceBatch(const gpu::DrawCommand& a,
                                                   const gpu::DrawCommand& b) {
    if (b.vertexCount == 0 || b.vertexCount == 1) return false;
    if (a.orthographicProjection || b.orthographicProjection) return false;
    if (a.vertexBufferHandle != b.vertexBufferHandle) return false;
    if (a.vertexOffset != b.vertexOffset) return false;
    if (a.vertexCount != b.vertexCount) return false;
    if (a.indexOffset != b.indexOffset) return false;
    if (a.indexCount != b.indexCount) return false;
    if (a.primitiveType != b.primitiveType) return false;
    if (a.pipelineKey != b.pipelineKey) return false;
    if (a.shaderHash != b.shaderHash) return false;
    if (a.boneVtxUniformOffset != b.boneVtxUniformOffset) return false;
    if (a.stateVtxUniformOffset != b.stateVtxUniformOffset) return false;
    if (a.fragUniformOffset != b.fragUniformOffset) return false;
    if (a.fragPaletteUniformOffset != b.fragPaletteUniformOffset) return false;
    if (a.numTexBindings != b.numTexBindings) return false;
    if (a.texBindingsOffset != b.texBindingsOffset) return false;
    if (a.texBindingsHash != b.texBindingsHash) return false;
    if (memcmp(&a.viewport, &b.viewport, sizeof(gpu::Viewport)) != 0) return false;
    if (memcmp(&a.scissor, &b.scissor, sizeof(gpu::Scissor)) != 0) return false;
    return true;
}
} // namespace rainfall::sdlgpu


namespace rainfall::gpu {
static void flushDrawCommandRangeInternal(SDL_GPUCommandBuffer* cmdBuf,
                                               SDL_GPURenderPass* renderPass,
                                               SDL_GPUBuffer* vertexBuffer, FrameData* frame,
                                               u32 startCmd, u32 endCmd) {
    RF_ZONE_NAMED("gpu::flushDrawCommandRange");
    RF_ZONE_VALUE((uint64_t)(endCmd - startCmd));
    if (!frame || !s_device || !cmdBuf || !renderPass || startCmd >= endCmd)
        return;

    SDL_GPUBufferBinding vbBinding = {};
    vbBinding.buffer = vertexBuffer;

    SDL_GPUGraphicsPipeline* lastPipeline = nullptr;
    u32 lastDrawVtxOff = 0xFFFFFFFF;
    u32 lastBoneVtxOff = 0xFFFFFFFE;
    u32 lastStateVtxOff = 0xFFFFFFFF;
    u32 lastFragUniformOff = 0xFFFFFFFF;
    u32 lastFragIntensityMask = 0;
    u32 lastFragPaletteOff = 0xFFFFFFFF;
    u32 lastVBOffset = 0xFFFFFFFF;
    u64 lastVBHandle = ~0ull;
    SDL_GPUBuffer* lastVB = nullptr;
    Viewport lastVp = {};
    Scissor lastSc = {};
    bool vpSet = false, scSet = false;
    TexBinding lastTexBindings[8] = {};
    u8 lastNumTexBindings = 0;
    u32 lastTexBindingsOffset = kTexbindingsOffsetNone;
    bool texBindingsSet = false;
    bool indexBufferBound = false;

    float scaleX = (float)s_winVpW / s_gameBaseW;
    float scaleY = (float)s_winVpH / s_gameBaseH;

    static DrawVtxUniforms s_drawInstRepack[sdlgpu::kMaxDrawInstances];

    for (u32 i = startCmd; i < endCmd; ) {
        const DrawCommand& cmd = frame->commands[i];

        if (cmd.vertexCount == 0) {
            i++;
            continue;
        }
        if ((cmd.renderState.cullMode & 3u) == 3u &&
            (cmd.primitiveType == SDL_GPU_PRIMITIVETYPE_TRIANGLELIST ||
             cmd.primitiveType == SDL_GPU_PRIMITIVETYPE_TRIANGLESTRIP)) {
            i++;
            continue;
        }

        SDL_GPUGraphicsPipeline* pipeline = (SDL_GPUGraphicsPipeline*)cmd.resolvedPipeline;
        if (!pipeline && cmd.shaderHash != 0 && s_asyncPipelineCompile) {
            i++;
            continue;
        }
        bool hasShaderPipeline = (pipeline != nullptr);
        if (!pipeline) {
            pipeline = rainfall::gpu::pipelineGetBootstrap(cmd.primitiveType);
        }
        if (!pipeline) {
            i++;
            continue;
        }

        u32 instanceCount = 1;
        u32 cmdSpan = 1;
        bool drawUniformsContiguous = true;
        while (i + cmdSpan < endCmd) {
            const DrawCommand& next = frame->commands[i + cmdSpan];
            if (next.vertexCount == 0) {
                cmdSpan++;
                continue;
            }
            if (instanceCount >= (u32)sdlgpu::kMaxDrawInstances) break;
            if (!rainfall::sdlgpu::drawCommandsShareInstanceBatch(cmd, next)) break;
            if (next.drawVtxUniformOffset !=
                cmd.drawVtxUniformOffset + instanceCount * kDrawVtxUniformStride) {
                drawUniformsContiguous = false;
            }
            instanceCount++;
            cmdSpan++;
        }

        if (pipeline != lastPipeline) {
            SDL_BindGPUGraphicsPipeline(renderPass, pipeline);
            lastPipeline = pipeline;
            rainfall::dev::statsRecordPipelineSwitch();
        }

        if (!vpSet || memcmp(&cmd.viewport, &lastVp, sizeof(Viewport)) != 0) {
            if (cmd.viewport.w > 0 && cmd.viewport.h > 0) {
                SDL_GPUViewport vp = {};
                vp.x = s_winVpX + (cmd.viewport.x - kGxRasterOffset) * scaleX;
                vp.y = s_winVpY + (cmd.viewport.y - kGxRasterOffset) * scaleY;
                vp.w = cmd.viewport.w * scaleX;
                vp.h = cmd.viewport.h * scaleY;
                vp.min_depth = 1.0f - cmd.viewport.maxDepth;
                vp.max_depth = 1.0f - cmd.viewport.minDepth;
                SDL_SetGPUViewport(renderPass, &vp);
            } else {
                SDL_GPUViewport vp = {};
                vp.x = (float)s_winVpX;
                vp.y = (float)s_winVpY;
                vp.w = (float)s_winVpW;
                vp.h = (float)s_winVpH;
                vp.min_depth = 0.0f;
                vp.max_depth = 1.0f;
                SDL_SetGPUViewport(renderPass, &vp);
            }
            lastVp = cmd.viewport;
            vpSet = true;
        }

        if (!scSet || memcmp(&cmd.scissor, &lastSc, sizeof(Scissor)) != 0) {
            if (cmd.scissor.w > 0 && cmd.scissor.h > 0) {
                SDL_Rect sc = {};
                const int scLeft   = (int)floorf(cmd.scissor.x * scaleX + 0.5f);
                const int scTop    = (int)floorf(cmd.scissor.y * scaleY + 0.5f);
                const int scRight  = (int)floorf((cmd.scissor.x + cmd.scissor.w) * scaleX + 0.5f);
                const int scBottom = (int)floorf((cmd.scissor.y + cmd.scissor.h) * scaleY + 0.5f);
                sc.x = s_winVpX + scLeft;
                sc.y = s_winVpY + scTop;
                sc.w = scRight - scLeft;
                sc.h = scBottom - scTop;
                int maxW = s_winVpX + s_winVpW;
                int maxH = s_winVpY + s_winVpH;
                if (sc.x + sc.w > maxW)
                    sc.w = maxW - sc.x;
                if (sc.y + sc.h > maxH)
                    sc.h = maxH - sc.y;
                if (sc.x < 0) {
                    sc.w += sc.x;
                    sc.x = 0;
                }
                if (sc.y < 0) {
                    sc.h += sc.y;
                    sc.y = 0;
                }
                if (sc.w > 0 && sc.h > 0)
                    SDL_SetGPUScissor(renderPass, &sc);
            } else {
                SDL_Rect sc = {};
                sc.x = s_winVpX;
                sc.y = s_winVpY;
                sc.w = s_winVpW;
                sc.h = s_winVpH;
                SDL_SetGPUScissor(renderPass, &sc);
            }
            lastSc = cmd.scissor;
            scSet = true;
        }

        if (instanceCount == 1) {
            if (cmd.drawVtxUniformOffset != lastDrawVtxOff &&
                cmd.drawVtxUniformOffset != 0xFFFFFFFFu && frame->uniformBuffer != nullptr) {
                const void* du = frame->uniformBuffer + cmd.drawVtxUniformOffset;
                SDL_PushGPUVertexUniformData(cmdBuf, 0, du, sizeof(DrawVtxUniforms));
                lastDrawVtxOff = cmd.drawVtxUniformOffset;
            }
        } else {
            const u32 batchBytes = instanceCount * (u32)sizeof(DrawVtxUniforms);
            if (frame->uniformBuffer == nullptr || cmd.drawVtxUniformOffset == 0xFFFFFFFFu) {
            } else if (drawUniformsContiguous) {
                SDL_PushGPUVertexUniformData(cmdBuf, 0,
                                             frame->uniformBuffer + cmd.drawVtxUniformOffset,
                                             batchBytes);
            } else {
                u32 packed = 0;
                for (u32 s = 0; s < cmdSpan && packed < instanceCount; s++) {
                    const DrawCommand& c = frame->commands[i + s];
                    if (c.vertexCount == 0 || c.vertexCount == 1) continue;
                    memcpy(&s_drawInstRepack[packed],
                           frame->uniformBuffer + c.drawVtxUniformOffset,
                           sizeof(DrawVtxUniforms));
                    packed++;
                }
                SDL_PushGPUVertexUniformData(cmdBuf, 0, s_drawInstRepack, batchBytes);
            }
            lastDrawVtxOff = 0xFFFFFFFFu;
        }

        if (cmd.boneVtxUniformOffset != lastBoneVtxOff) {
            if (cmd.boneVtxUniformOffset != 0xFFFFFFFFu && frame->uniformBuffer != nullptr) {
                SDL_PushGPUVertexUniformData(cmdBuf, 2,
                    frame->uniformBuffer + cmd.boneVtxUniformOffset,
                    sizeof(BoneVtxUniforms));
            }
            lastBoneVtxOff = cmd.boneVtxUniformOffset;
        }

        if (cmd.stateVtxUniformOffset != lastStateVtxOff &&
            cmd.stateVtxUniformOffset != 0xFFFFFFFFu && frame->uniformBuffer != nullptr) {
            const void* su = frame->uniformBuffer + cmd.stateVtxUniformOffset;
            SDL_PushGPUVertexUniformData(cmdBuf, 1, su, sizeof(StateVtxUniforms));
            lastStateVtxOff = cmd.stateVtxUniformOffset;
        }

        if (hasShaderPipeline) {
            u32 intensityMask = 0;
            if (cmd.numTexBindings > 0 && cmd.texBindingsOffset != kTexbindingsOffsetNone) {
                intensityMask = intensityMaskForBindings(
                    (const TexBinding*)(frame->texBindingsPool + cmd.texBindingsOffset),
                    cmd.numTexBindings);
            }
            if ((cmd.fragUniformOffset != lastFragUniformOff || intensityMask != lastFragIntensityMask) &&
                cmd.fragUniformOffset != 0xFFFFFFFFu && frame->uniformBuffer != nullptr) {
                const FragUniforms* fu =
                    (const FragUniforms*)(frame->uniformBuffer + cmd.fragUniformOffset);
                if (intensityMask != 0) {
                    FragUniforms patched = *fu;
                    patched._timePad[2] = (float)intensityMask;
                    SDL_PushGPUFragmentUniformData(cmdBuf, 0, &patched, sizeof(FragUniforms));
                } else {
                    SDL_PushGPUFragmentUniformData(cmdBuf, 0, fu, sizeof(FragUniforms));
                }
                lastFragUniformOff = cmd.fragUniformOffset;
                lastFragIntensityMask = intensityMask;
            }

            if (cmd.fragPaletteUniformOffset != 0xFFFFFFFF &&
                cmd.fragPaletteUniformOffset != lastFragPaletteOff)
            {
                const FragPaletteUniforms* pu =
                    (const FragPaletteUniforms*)(frame->uniformBuffer +
                                                      cmd.fragPaletteUniformOffset);
                SDL_PushGPUFragmentUniformData(cmdBuf, 1, pu, sizeof(FragPaletteUniforms));
                lastFragPaletteOff = cmd.fragPaletteUniformOffset;
            }

            if (cmd.numTexBindings > 0 &&
                cmd.texBindingsOffset != kTexbindingsOffsetNone) {
                const TexBinding* cmdBindings =
                    (const TexBinding*)(frame->texBindingsPool + cmd.texBindingsOffset);
                u8 numToBind = cmd.numTexBindings;
                if (numToBind > 8)
                    numToBind = 8;

                bool texChanged =
                    !texBindingsSet || numToBind != lastNumTexBindings ||
                    (cmd.texBindingsOffset != lastTexBindingsOffset &&
                     !rainfall::gpu::texBindingArrayEqual(cmdBindings, lastTexBindings, numToBind));

                if (texChanged) {
                    SDL_GPUTextureSamplerBinding bindings[8];
                    for (int t = 0; t < numToBind; t++) {
                        if (cmdBindings[t].texture && cmdBindings[t].sampler) {
                            bindings[t].texture = (SDL_GPUTexture*)cmdBindings[t].texture;
                            bindings[t].sampler = (SDL_GPUSampler*)cmdBindings[t].sampler;
                        } else {
                            bindings[t].texture = s_whiteTexture;
                            bindings[t].sampler = s_defaultSampler;
                        }
                    }
                    SDL_BindGPUFragmentSamplers(renderPass, 0, bindings, numToBind);
                    memcpy(lastTexBindings, cmdBindings, numToBind * sizeof(TexBinding));
                    lastNumTexBindings = numToBind;
                    lastTexBindingsOffset = cmd.texBindingsOffset;
                    texBindingsSet = true;
                    rainfall::dev::statsRecordTextureSwitch();
                }
            }
            if ((cmd.flags & kSceneDepth) && cmd.shaderConfigOffset != 0xFFFFFFFFu &&
                s_blackTexture && s_defaultSampler && frame->uniformBuffer != NULL) {
                const shader::Config* shaderConfig =
                    (const shader::Config*)(frame->uniformBuffer + cmd.shaderConfigOffset);
                SDL_GPUTexture* sceneDepth = s_config.callbacks.getSceneDepthSnapshot
                                                 ? s_config.callbacks.getSceneDepthSnapshot()
                                                 : nullptr;
                SDL_GPUTextureSamplerBinding extraBindings[2] = {};
                extraBindings[0].texture = (sceneDepth && drawSamplesSceneDepth(cmd))
                                               ? sceneDepth
                                               : s_blackTexture;
                extraBindings[0].sampler = s_defaultSampler;
                SDL_GPUTexture* bgCopy = nullptr;
                if (const void* bgDest = rainfall::gx::getEfbCopyFallback())
                    bgCopy = rainfall::gpu::efbLookupTexture(bgDest, 0, 0);
                extraBindings[1].texture = bgCopy ? bgCopy : s_blackTexture;
                extraBindings[1].sampler = s_bgCopySampler ? s_bgCopySampler : s_defaultSampler;
                SDL_BindGPUFragmentSamplers(
                    renderPass, (Uint32)rainfall::shader::countTexSamplers(shaderConfig),
                    extraBindings, 2);
                texBindingsSet = false;
            }
        }

        SDL_GPUBuffer* drawVertexBuffer =
            rainfall::sdlgpu::resolveVertexBufferHandle(cmd.vertexBufferHandle, vertexBuffer);
        if (!drawVertexBuffer) {
            i += cmdSpan;
            continue;
        }

        u32 bindOffset = (cmd.indexCount > 0) ? 0 : cmd.vertexOffset;
        if (cmd.vertexBufferHandle != lastVBHandle || drawVertexBuffer != lastVB ||
            bindOffset != lastVBOffset) {
            vbBinding.buffer = drawVertexBuffer;
            vbBinding.offset = bindOffset;
            SDL_BindGPUVertexBuffers(renderPass, 0, &vbBinding, 1);
            lastVBHandle = cmd.vertexBufferHandle;
            lastVB = drawVertexBuffer;
            lastVBOffset = bindOffset;
        }
        if (cmd.indexCount > 0) {
            if (!indexBufferBound) {
                SDL_GPUBufferBinding ibBinding = {};
                ibBinding.buffer = (SDL_GPUBuffer*)rainfall::sdlgpu::getIndexBuffer();
                ibBinding.offset = 0;
                SDL_BindGPUIndexBuffer(renderPass, &ibBinding, SDL_GPU_INDEXELEMENTSIZE_32BIT);
                indexBufferBound = true;
            }
            RF_ZONE_NAMED("SDL_DrawGPUIndexedPrimitives");
            RF_ZONE_VALUE((uint64_t)cmd.indexCount);
            SDL_DrawGPUIndexedPrimitives(renderPass, cmd.indexCount, instanceCount,
                                         cmd.indexOffset / 4, 0, 0);
        } else {
            RF_ZONE_NAMED("SDL_DrawGPUPrimitives");
            RF_ZONE_VALUE((uint64_t)cmd.vertexCount);
            SDL_DrawGPUPrimitives(renderPass, cmd.vertexCount, instanceCount, 0, 0);
        }
        i += cmdSpan;
    }
}

void flushDrawCommandRange(SDL_GPUCommandBuffer* cmdBuf, SDL_GPURenderPass* renderPass,
                                SDL_GPUBuffer* vertexBuffer, FrameData* frame, u32 startCmd,
                                u32 endCmd) {
    if (!frame)
        return;
    rainfall::gpu::flushDrawCommandRangeInternal(cmdBuf, renderPass, vertexBuffer, frame, startCmd, endCmd);
}

void prepareDrawCommands(FrameData* frame, u32 startCmd, u32 endCmd) {
    rainfall::gpu::prepareDrawCommandRangeInternal(frame, startCmd, endCmd);
}

void applyPendingCustomHLSLSourcesSDL();

void prepareAllDrawCommands(FrameData* frame) {
    rainfall::gpu::applyPendingCustomHLSLSourcesSDL();
    if (!frame || frame->commandCount == 0)
        return;
    rainfall::gpu::prepareDrawCommandRangeInternal(frame, 0, frame->commandCount);
}

void flushDrawCommands(SDL_GPUCommandBuffer* cmdBuf, SDL_GPURenderPass* renderPass,
                            SDL_GPUBuffer* vertexBuffer, FrameData* frame) {
    if (!frame || frame->commandCount == 0)
        return;
    rainfall::gpu::flushDrawCommandRangeInternal(cmdBuf, renderPass, vertexBuffer, frame, 0,
                                       frame->commandCount);
}

SDL_GPUShader* loadShaderFromHLSLFile(const char* path, SDL_GPUShaderStage stage,
                                                       u32 numUniformBuffers, u32 numSamplers) {
    SDL_IOStream* io = SDL_IOFromFile(path, "r");
    if (!io) {
        io = SDL_IOFromFile(path, "rb");
    }
    if (!io) {
        rainfall::logging::error("sdl", "Failed to open shader file: %s", path);
        return nullptr;
    }

    Sint64 size = SDL_GetIOSize(io);
    if (size <= 0) {
        rainfall::logging::error("sdl", "Empty or invalid shader file: %s", path);
        SDL_CloseIO(io);
        return nullptr;
    }

    char* source = (char*)SDL_malloc(size + 1);
    if (!source) {
        SDL_CloseIO(io);
        return nullptr;
    }

    size_t readBytes = SDL_ReadIO(io, source, size);
    source[readBytes] = '\0';
    SDL_CloseIO(io);

    SDL_GPUDevice* device = rainfall::gpu::getDevice();
    if (!device) {
        rainfall::logging::info("sdl", "GPU device not initialized");
        SDL_free(source);
        return nullptr;
    }

    SDL_GPUShader* shader = rainfall::gpu::compileShaderFromHLSL(device, source, "main", stage, numUniformBuffers, numSamplers);
    SDL_free(source);
    if (shader) {
        rainfall::logging::info("sdl", "Successfully compiled and loaded shader: %s", path);
    } else {
        rainfall::logging::error("sdl", "Failed to compile shader: %s", path);
    }
    return shader;
}

void clearPipelineCache() {
    if (!s_device) return;
    g_rfPipelineCache.clear();
    s_pipelineBuildFailures.clear();
}

void switchPipelineCacheSDL(u64 newSourceHash) {
    if (!s_device) return;
    s_pipelineCacheEpoch++;
    g_rfPipelineCache.switchCache(newSourceHash);
    s_pipelineBuildFailures.clear();
}
} // namespace rainfall::gpu

