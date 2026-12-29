#include "rainfall/render/gx_internal/internal.h"
#include "rainfall/render/gx_internal/device.hpp"
#include "rainfall/render/rf/widescreen.h"
#include "rainfall/render/rf/renderer.h"
#include "rainfall/dev/dev.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/gx_internal/shader.h"
#include "rainfall/render/texture/decode.h"
#include "rainfall/render/texture/texture_cache.h"
#include "rainfall/profiling.h"
#include <chrono>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include "rainfall/render/rf_host_alloc.h"

#define g_gxState (*rainfall::gx::getDevice().SubmitState())
#define s_gpuFrameData (rainfall::gx::getDevice().GPUFrameData())

namespace rainfall::draw {
inline constexpr u32 kShaderDirty = (rainfall::gx::dirty::Tev | rainfall::gx::dirty::Texgen | rainfall::gx::dirty::Lighting | rainfall::gx::dirty::Alpha | rainfall::gx::dirty::Fog |           rainfall::gx::dirty::Indirect | rainfall::gx::dirty::Cull | rainfall::gx::dirty::Texture | rainfall::gx::dirty::Ztex | rainfall::gx::dirty::Pixelfmt);
inline constexpr u32 kTexbindDirty = (rainfall::gx::dirty::Tev | rainfall::gx::dirty::Texture);
inline constexpr u32 kVtxDirty = (rainfall::gx::dirty::Posmtx);
inline constexpr u32 kStateVtxDirty = (rainfall::gx::dirty::Matrix | rainfall::gx::dirty::Lighting);
inline constexpr u32 kFragDirty = (rainfall::gx::dirty::Tev | rainfall::gx::dirty::Fog | rainfall::gx::dirty::Lighting | rainfall::gx::dirty::Indirect | rainfall::gx::dirty::Texture);
inline constexpr u32 kRstateDirty = (rainfall::gx::dirty::Blend | rainfall::gx::dirty::Zmode | rainfall::gx::dirty::Cull);
} // namespace rainfall::draw

namespace rainfall::draw {
static f32 s_dlFogA = 0, s_dlFogB = 0.5f, s_dlFogC = 0;
static bool s_dlFogCoefValid = false;
} // namespace rainfall::draw


namespace rainfall::dl {
void setFogCoefs(f32 a, f32 b, f32 c) {
    rainfall::draw::s_dlFogA = a;
    rainfall::draw::s_dlFogB = b;
    rainfall::draw::s_dlFogC = c;
    rainfall::draw::s_dlFogCoefValid = true;
}
} // namespace rainfall::dl


namespace rainfall::draw {
static rainfall::shader::Config s_shaderConfig;
static u64 s_shaderHash;
static rainfall::gpu::FragUniforms s_fragUniforms;
static rainfall::gpu::RenderState s_renderState;
static rainfall::gpu::DrawVtxUniforms s_drawVtxUniforms;
} // namespace rainfall::draw

static_assert(sizeof(rainfall::gpu::DrawVtxUniforms) % 16 == 0, "gpu::DrawVtxUniforms must match the std140 array stride");
static_assert(sizeof(rainfall::gpu::DrawVtxUniforms) * rainfall::gpu::kMaxDrawInstances <= rainfall::gpu::kDrawUniformBlockLimit,
              "instanced draw uniform block exceeds RF_GPU_DRAW_UNIFORM_BLOCK_LIMIT");
namespace rainfall::draw {
static rainfall::gpu::BoneVtxUniforms s_boneVtxUniforms;
static bool s_boneVtxDirty = true;
static rainfall::gpu::StateVtxUniforms s_stateVtxUniforms;
static bool s_stateVtxDirty = true;
static bool s_fragUniformDirty = true;
static bool s_fragInitialized = false;
#if RF_GPU_MOTION_VECTORS
static u64 s_lastMotionKeyBuilt = ~(u64)0;
#endif

static float s_frameTime = 0.0f;
static float s_frameInvRenderW = 1.0f / 640.0f;
static float s_frameInvRenderH = 1.0f / 480.0f;
static float s_frameRenderW = 640.0f;
static float s_frameRenderH = 480.0f;

#if RF_GPU_MOTION_VECTORS
} // namespace rainfall::draw

namespace rainfall {
struct MotionXformEntry {
    float modelView[16];
    float boneMtx[rainfall::gpu::kMaxBoneMatrices][16];
    float projection[16];
    u32 hasBones;
};
} // namespace rainfall
namespace rainfall::draw {
#endif

static u64 s_motionXformKey = 0;
#if RF_GPU_MOTION_VECTORS
} // namespace rainfall::draw

namespace rainfall {
using MotionBank =
    std::unordered_map<u64, rainfall::MotionXformEntry, std::hash<u64>, std::equal_to<u64>,
                       rainfall::HostAllocator<std::pair<const u64, rainfall::MotionXformEntry>>>;
} // namespace rainfall
namespace rainfall::draw {
static rainfall::MotionBank s_motionPrevBank;
static rainfall::MotionBank s_motionCurrBank;
#endif
} // namespace rainfall::draw


namespace rainfall::gpu {

void setMotionXformKey(u64 key) { rainfall::draw::s_motionXformKey = key; }
u64 getMotionXformKey() { return rainfall::draw::s_motionXformKey; }

void motionXformBeginFrame() {
#if RF_GPU_MOTION_VECTORS
    rainfall::draw::s_motionPrevBank.swap(rainfall::draw::s_motionCurrBank);
    rainfall::draw::s_motionCurrBank.clear();
#endif
    rainfall::draw::s_motionXformKey = 0;
}

} // namespace rainfall::gpu

#if RF_GPU_MOTION_VECTORS
namespace rainfall::uniforms {
static void copyMat4(float dst[16], const float src[16]) {
    memcpy(dst, src, 16 * sizeof(float));
}

static void buildProjectionForMotion(float out[16]) {
    memcpy(out, g_gxState.projection, 64);
    if (rainfall::renderer::clipDepthRemapEnabled()) {
        const bool glClipDepth = (g_rfBackend != nullptr &&
                                  (g_rfBackend->kind == rainfall::backend::Kind::Opengl ||
                                   g_rfBackend->kind == rainfall::backend::Kind::Deko3d) &&
                                  !g_rfBackend->reversedDepth);
        if (glClipDepth) {
            for (int i = 0; i < 4; i++) {
                out[8 + i] = 2.0f * out[8 + i] + out[12 + i];
            }
        } else {
            for (int i = 0; i < 4; i++) {
                out[8 + i] += out[12 + i];
            }
        }
    }
}
} // namespace rainfall::uniforms

#endif

namespace rainfall::draw {
static rainfall::gpu::TexBinding s_texBindings[8];
static u8 s_numTexBindings;
static bool s_forceTexBindingRebuild = true;
static u32 s_lastTexCacheGen = 0;
static rainfall::gpu::Viewport s_viewport;
static rainfall::gpu::Scissor s_scissor;
} // namespace rainfall::draw


namespace rainfall::dl {
extern const u8* g_rfDLReplayCpuBase;
extern u64 g_rfDLReplayCpuHandle;
extern u32 g_rfDLReplayCpuBaseOffset;
extern int g_rfDLUniformMtx;
} // namespace rainfall::dl

namespace rainfall::draw {
static int s_uniformMtx = -1;

static u64 s_pipelineKey = 0;
static u8  s_pipelineKeyPrim = 0xFF;
static bool s_pipelineKeyValid = false;

static u64 s_zCompBaseHash = 0;
static u64 s_zCompDepthHash = 0;
static u64 s_zCompDepthKey = 0;
static u64 s_zCompColorKey = 0;
static bool s_zCompKeysValid = false;
} // namespace rainfall::draw


namespace rainfall::gpu {
static void invalidatePipelineKeys() {
    rainfall::draw::s_pipelineKeyValid = false;
    rainfall::draw::s_zCompKeysValid = false;
}

static void buildTexBinding(TexBinding* dst, TexObjState* src) {
    if (src && src->gpuTexture && !g_rfTextureCache.isValid(src->gpuTexture))
        src->gpuTexture = nullptr;
    rainfall::gx::getDevice().GetTexBinding(dst, src);
}
} // namespace rainfall::gpu


namespace rainfall::uniforms {
static void buildDrawVtxUniforms(gpu::DrawVtxUniforms* du) {
    rainfall::gx::getDevice().GetDrawVtxUniforms(du, rainfall::draw::s_uniformMtx);

#if RF_GPU_MOTION_VECTORS
    const MotionXformEntry* prev = nullptr;
    if (rainfall::draw::s_motionXformKey != 0) {
        auto it = rainfall::draw::s_motionPrevBank.find(rainfall::draw::s_motionXformKey);
        if (it != rainfall::draw::s_motionPrevBank.end())
            prev = &it->second;
    }
    if (prev) {
        rainfall::uniforms::copyMat4(du->prevModelView, prev->modelView);
    } else {
        rainfall::uniforms::copyMat4(du->prevModelView, du->modelView);
    }
#endif
}

static void buildBoneVtxUniforms(gpu::BoneVtxUniforms* bu) {
    rainfall::gx::getDevice().GetBoneVtxUniforms(bu);
    bool hasPnMtx = bu->hasBones != 0;

#if RF_GPU_MOTION_VECTORS
    const MotionXformEntry* prev = nullptr;
    if (rainfall::draw::s_motionXformKey != 0) {
        auto it = rainfall::draw::s_motionPrevBank.find(rainfall::draw::s_motionXformKey);
        if (it != rainfall::draw::s_motionPrevBank.end())
            prev = &it->second;
    }
    if (prev && prev->hasBones && hasPnMtx) {
        memcpy(bu->prevBoneMtx, prev->boneMtx, sizeof(bu->prevBoneMtx));
        rainfall::uniforms::copyMat4(bu->prevProjection, prev->projection);
    } else if (prev && !hasPnMtx) {
        memset(bu->prevBoneMtx, 0, sizeof(bu->prevBoneMtx));
        rainfall::uniforms::copyMat4(bu->prevProjection, prev->projection);
    } else {
        if (hasPnMtx) {
            memcpy(bu->prevBoneMtx, bu->boneMtx, sizeof(bu->prevBoneMtx));
        } else {
            memset(bu->prevBoneMtx, 0, sizeof(bu->prevBoneMtx));
        }
        rainfall::uniforms::buildProjectionForMotion(bu->prevProjection);
    }
#endif
}
} // namespace rainfall::uniforms


#if RF_GPU_MOTION_VECTORS
namespace rainfall::uniforms {
static void motionXformStoreCurrent(const rainfall::gpu::DrawVtxUniforms* du,
                                      const rainfall::gpu::BoneVtxUniforms* bu) {
    if (rainfall::draw::s_motionXformKey == 0)
        return;
    rainfall::MotionXformEntry& e = rainfall::draw::s_motionCurrBank[rainfall::draw::s_motionXformKey];
    rainfall::uniforms::copyMat4(e.modelView, du->modelView);
    e.hasBones = bu->hasBones;
    if (bu->hasBones) {
        memcpy(e.boneMtx, bu->boneMtx, sizeof(e.boneMtx));
    } else {
        memset(e.boneMtx, 0, sizeof(e.boneMtx));
    }
    rainfall::uniforms::buildProjectionForMotion(e.projection);
}
} // namespace rainfall::uniforms

#endif

namespace rainfall::draw {
static bool s_stateVtxInitialized = false;
} // namespace rainfall::draw


namespace rainfall::uniforms {
static void buildStateVtxUniforms(gpu::StateVtxUniforms* su, const shader::Config* config, u32 dirty, bool shaderChanged) {
    auto& device = rainfall::gx::getDevice();
    if (!rainfall::draw::s_stateVtxInitialized) {
        memset(su, 0, sizeof(gpu::StateVtxUniforms));
        device.GetStateVtxUniformsProjection(su);
        device.GetStateVtxUniformsTexMtx(su);
        device.GetStateVtxUniformsLighting(su);
        rainfall::draw::s_stateVtxInitialized = true;
    } else {
        if (dirty & gx::dirty::Matrix) {
            device.GetStateVtxUniformsProjection(su);
            device.GetStateVtxUniformsTexMtx(su);
        }
        if (dirty & gx::dirty::Lighting) {
            device.GetStateVtxUniformsLighting(su);
        }
    }
    for (int i = 0; i < 4; i++)
        su->lightMask[i] = config->colorChans[i].lightMask;
}
} // namespace rainfall::uniforms


namespace rainfall::draw {
void drawSubmitBeginFrame() {
    s_stateVtxInitialized = false;
    s_fragInitialized = false;
    s_forceTexBindingRebuild = true;
    s_scissor.x = 0;
    s_scissor.y = 0;
    s_scissor.w = 640;
    s_scissor.h = 480;
    static auto s_startTime = std::chrono::steady_clock::now();
    auto now = std::chrono::steady_clock::now();
    s_frameTime = std::chrono::duration<float>(now - s_startTime).count();
    float rw = (float)g_rfRenderState.renderWidth;
    float rh = (float)g_rfRenderState.renderHeight;
    s_frameRenderW = (rw > 0.0f) ? rw : 640.0f;
    s_frameRenderH = (rh > 0.0f) ? rh : 480.0f;
    s_frameInvRenderW = 1.0f / s_frameRenderW;
    s_frameInvRenderH = 1.0f / s_frameRenderH;
    rainfall::gpu::motionXformBeginFrame();
}

void submitDraw(u32 ringOffset, u32 vertCount, u8 sdlPrim) {
    rainfall::draw::submitDrawWithVertexBuffer(0, ringOffset, vertCount, sdlPrim);
}

void submitDrawWithVertexBuffer(u64 vertexBufferHandle, u32 ringOffset,
                                  u32 vertCount, u8 sdlPrim) {
    RF_ZONE_NAMED("draw::submitDrawWithVertexBuffer");
    RF_ZONE_VALUE((uint64_t)vertCount);
    if (!s_gpuFrameData)
        return;
    if (vertCount == 0)
        return;
    if (sdlPrim == 0 && vertCount < 3)
        return;
    if (sdlPrim == 1 && vertCount < 3)
        return;
    if (sdlPrim == 2 && vertCount < 2)
        return;
    if (sdlPrim == 4 && vertCount < 1)
        return;

#if RAINFALL_DEV_MODE
    rainfall::dev::statsRecordDraw();

    if (rainfall::dev::tweakerShouldSkipDraw()) {
        g_gxState.dirtyFlags = 0;
        rainfall::dev::incrementDrawIndex();
        return;
    }

    if (rainfall::dev::getConfig() && rainfall::dev::getConfig()->enableValidation) {
        dev::ValidationResult vr = rainfall::dev::validateDrawState(&g_gxState, rainfall::dev::getDrawIndex());
        if (vr.errorCount > 0 && rainfall::dev::getConfig()->dumpOnValidationError) {
            rainfall::dev::captureTrigger();
        }
    }
#endif

    u32 dirty = g_gxState.dirtyFlags;

    int uniformMtx = rainfall::dl::g_rfDLUniformMtx;
    bool uniformMtxChanged = (uniformMtx != s_uniformMtx);
    bool uniformMtxModeChanged = ((uniformMtx >= 0) != (s_uniformMtx >= 0));
    s_uniformMtx = uniformMtx;

    bool wantBones = (g_gxState.vtxDesc[GX_VA_PNMTXIDX] == GX_DIRECT && s_uniformMtx < 0);
    bool shaderChanged = (dirty & kShaderDirty) != 0 || uniformMtxModeChanged ||
                         wantBones != (s_shaderConfig.useBones != 0);
#if RAINFALL_DEV_MODE
    static u32 s_lastTweakShaderKey = 0;
    const u32 tweakShaderKey = rainfall::dev::tweakerShaderKey();
    shaderChanged = shaderChanged || tweakShaderKey != s_lastTweakShaderKey;
    s_lastTweakShaderKey = tweakShaderKey;
#endif
    const u32 texCacheGen = g_rfTextureCache.getGeneration();
    if (texCacheGen != s_lastTexCacheGen) {
        s_lastTexCacheGen = texCacheGen;
        s_forceTexBindingRebuild = true;
    }
    if (shaderChanged) {
        rainfall::gx::getDevice().GetShaderConfig(&s_shaderConfig, s_uniformMtx);
        u64 prevHash = s_shaderHash;
        s_shaderHash = rainfall::shader::configHash(&s_shaderConfig);
        if (s_shaderHash != prevHash) {
            rainfall::gpu::invalidatePipelineKeys();
#if RAINFALL_DEV_MODE
            rainfall::dev::statsRecordShaderSwitch();
#endif
        }

        static u64 s_lastSlotHash = 0;
        static u8 s_lastSlotMask = 0;
        static u8 s_lastSlotCount = 0;

        memset(s_texBindings, 0, sizeof(s_texBindings));
        bool slotUsed[8] = {};
        if (s_shaderHash == s_lastSlotHash && s_lastSlotCount > 0) {
            s_numTexBindings = s_lastSlotCount;
            for (int t = 0; t < 8; t++)
                slotUsed[t] = (s_lastSlotMask >> t) & 1;
        } else {
            s_numTexBindings = 0;
            u8 mask = 0;
            for (int i = 0; i < s_shaderConfig.numTevStages; i++) {
                u8 tm = s_shaderConfig.tevStages[i].texMapId;
                if (tm < 8 && !slotUsed[tm]) {
                    slotUsed[tm] = true;
                    mask |= (1 << tm);
                    if (tm + 1 > s_numTexBindings)
                        s_numTexBindings = tm + 1;
                }
            }
            for (int i = 0; i < s_shaderConfig.numIndStages; i++) {
                u8 tm = s_shaderConfig.indStages[i].texMapId;
                if (tm < 8 && !slotUsed[tm]) {
                    slotUsed[tm] = true;
                    mask |= (1 << tm);
                    if (tm + 1 > s_numTexBindings)
                        s_numTexBindings = tm + 1;
                }
            }
            s_lastSlotHash = s_shaderHash;
            s_lastSlotMask = mask;
            s_lastSlotCount = s_numTexBindings;
        }

        for (u8 t = 0; t < s_numTexBindings; t++) {
            if (slotUsed[t])
                rainfall::gpu::buildTexBinding(&s_texBindings[t], &g_gxState.textures[t]);
        }
    } else if ((dirty & kTexbindDirty) || s_forceTexBindingRebuild) {
        for (u8 t = 0; t < s_numTexBindings; t++) {
            rainfall::gpu::buildTexBinding(&s_texBindings[t], &g_gxState.textures[t]);
        }
    }
    s_forceTexBindingRebuild = false;

    if ((dirty & kFragDirty) || !s_fragInitialized) {
        rainfall::gx::getDevice().GetFragUniforms(&s_fragUniforms, s_fragInitialized ? dirty : (u32)gx::dirty::All,
                                                   s_dlFogCoefValid, s_dlFogA, s_dlFogB, s_dlFogC);
        s_fragInitialized = true;
        s_fragUniformDirty = true;
    }

    {
        const float rw = (float)g_rfRenderState.renderWidth;
        const float rh = (float)g_rfRenderState.renderHeight;
        if (rw > 0.0f && rh > 0.0f && (rw != s_frameRenderW || rh != s_frameRenderH)) {
            s_frameRenderW = rw;
            s_frameRenderH = rh;
            s_frameInvRenderW = 1.0f / rw;
            s_frameInvRenderH = 1.0f / rh;
        }
    }

    if (s_fragUniforms.time != s_frameTime ||
        s_fragUniforms._timePad[0] != s_frameInvRenderW ||
        s_fragUniforms._timePad[1] != s_frameInvRenderH)
    {
        s_fragUniforms.time = s_frameTime;
        s_fragUniforms._timePad[0] = s_frameInvRenderW;
        s_fragUniforms._timePad[1] = s_frameInvRenderH;
        s_fragUniformDirty = true;

        s_stateVtxUniforms.time = s_frameTime;
        s_stateVtxUniforms.resolutionX = s_frameRenderW;
        s_stateVtxUniforms.resolutionY = s_frameRenderH;
        s_stateVtxUniforms._timePad = 0.0f;
        s_stateVtxDirty = true;
    }
    if (dirty & kRstateDirty) {
        rainfall::gx::getDevice().GetRenderState(&s_renderState);
        rainfall::gpu::invalidatePipelineKeys();
    }

    static gpu::FragPaletteUniforms s_palUniforms;
    bool needPalette = (s_shaderConfig.texIndexedSampling != 0);
    if (needPalette) {
        int srcStage = -1;
        for (int t = 0; t < 8; t++) {
            if ((s_shaderConfig.texIndexedSampling >> t) & 1) {
                srcStage = t;
                break;
            }
        }
        if (srcStage >= 0) {
            u32 tlut = g_gxState.textures[srcStage].tlutName;
            if (tlut < GX_MAX_PALETTES && g_palettes[tlut].valid) {
                u16 n = g_palettes[tlut].numEntries;
                if (n > 256)
                    n = 256;
                for (int i = 0; i < 256; i++) {
                    if (i < n) {
                        s_palUniforms.palette[i][0] = g_palettes[tlut].rgba[i][0] * (1.0f / 255.0f);
                        s_palUniforms.palette[i][1] = g_palettes[tlut].rgba[i][1] * (1.0f / 255.0f);
                        s_palUniforms.palette[i][2] = g_palettes[tlut].rgba[i][2] * (1.0f / 255.0f);
                        s_palUniforms.palette[i][3] = g_palettes[tlut].rgba[i][3] * (1.0f / 255.0f);
                    } else {
                        s_palUniforms.palette[i][0] = 0.0f;
                        s_palUniforms.palette[i][1] = 0.0f;
                        s_palUniforms.palette[i][2] = 0.0f;
                        s_palUniforms.palette[i][3] = 0.0f;
                    }
                }
            } else {
                needPalette = false;
            }
        } else {
            needPalette = false;
        }
    }
    if ((dirty & kVtxDirty) || shaderChanged || uniformMtxChanged
#if RF_GPU_MOTION_VECTORS
        || s_motionXformKey != s_lastMotionKeyBuilt
#endif
    ) {
        rainfall::uniforms::buildDrawVtxUniforms(&s_drawVtxUniforms);
        rainfall::uniforms::buildBoneVtxUniforms(&s_boneVtxUniforms);
#if RF_GPU_MOTION_VECTORS
        rainfall::uniforms::motionXformStoreCurrent(&s_drawVtxUniforms, &s_boneVtxUniforms);
        s_lastMotionKeyBuilt = s_motionXformKey;
#endif
        s_boneVtxDirty = true;
    }
    if ((dirty & kStateVtxDirty) || shaderChanged) {
        rainfall::uniforms::buildStateVtxUniforms(&s_stateVtxUniforms, &s_shaderConfig, dirty, shaderChanged);
        s_stateVtxDirty = true;
    }

    if (dirty & gx::dirty::Viewport) {
        rainfall::gx::getDevice().GetViewportScissor(&s_viewport, &s_scissor);
    }

    g_gxState.dirtyFlags = 0;

#if RAINFALL_DEV_MODE
    if (rainfall::dev::captureIsCapturing()) {
        rainfall::dev::captureRecordDraw(&g_gxState, &s_shaderConfig, s_shaderHash, sdlPrim, ringOffset,
                               vertCount, &s_renderState, s_texBindings, s_numTexBindings,
                               &s_viewport);
    }
    rainfall::dev::tweakerApplyRenderState(&s_renderState);
    gpu::TexBinding tweakedTexBindings[8];
    const gpu::TexBinding* drawTexBindings = s_texBindings;
    if (rainfall::dev::tweakerChangesSampling()) {
        memcpy(tweakedTexBindings, s_texBindings, sizeof(tweakedTexBindings));
        rainfall::dev::tweakerApplyBindings(tweakedTexBindings, s_numTexBindings);
        drawTexBindings = tweakedTexBindings;
    }
#else
    const gpu::TexBinding* drawTexBindings = s_texBindings;
#endif

    u8 orthoProj = (g_gxState.projType != GX_PERSPECTIVE) ? 1u : 0u;

    gpu::Scissor scissorEff = s_scissor;
    if (orthoProj && rainfall::widescreen::isEnabled()
        && rainfall::widescreen::getOrthoMode() == widescreen::kOrthoPillarbox) {
        float wscale = rainfall::widescreen::getScale();
        float vpLeft = s_viewport.x;
        float vpRight = s_viewport.x + s_viewport.w;
        bool subRegion = ((float)s_scissor.x > vpLeft + 0.5f)
                      || ((float)(s_scissor.x + s_scissor.w) < vpRight - 0.5f);
        if (wscale > 1.0001f && s_viewport.w > 0.0f && subRegion) {
            float center = vpLeft + s_viewport.w * 0.5f;
            float inv = 1.0f / wscale;
            float left = center + ((float)s_scissor.x - center) * inv;
            float right = center + ((float)(s_scissor.x + s_scissor.w) - center) * inv;
            scissorEff.x = (s32)floorf(left);
            scissorEff.w = (s32)ceilf(right) - scissorEff.x;
        }
    }

    if (scissorEff.w <= 0 || scissorEff.h <= 0) {
        return;
    }

    const bool zCompLocPrepass =
        s_shaderConfig.zCompLoc && s_shaderConfig.alphaCompareEnabled &&
        s_shaderConfig.zTexOp == GX_ZT_DISABLE && s_renderState.depthTest &&
        s_renderState.depthWrite && (s_renderState.colorWrite || s_renderState.alphaWrite);

    auto emitDraw = [&](u64 shaderHash, const shader::Config* shaderConfig,
                        const gpu::RenderState* renderState, u64 pipeKey) {
        rainfall::frame::addDrawCommand(
            s_gpuFrameData, vertexBufferHandle, ringOffset, vertCount, sdlPrim, shaderHash,
            shaderConfig, &s_drawVtxUniforms,
            shaderConfig->useBones ? &s_boneVtxUniforms : nullptr, s_boneVtxDirty ? 1 : 0,
            &s_stateVtxUniforms, s_stateVtxDirty ? 1 : 0, &s_fragUniforms,
            s_fragUniformDirty ? 1 : 0, needPalette ? &s_palUniforms : nullptr, renderState,
            drawTexBindings, s_numTexBindings, &s_viewport, &scissorEff, orthoProj, pipeKey);
    };
    auto pipelineKeyFor = [&](u64 shaderHash, const gpu::RenderState* renderState) -> u64 {
        u64 key = g_rfBackend ? g_rfBackend->hashPipelineKey(shaderHash, sdlPrim, renderState) : 0;
        return key ? key : 1;
    };

    if (zCompLocPrepass) {
        shader::Config depthCfg = s_shaderConfig;
        depthCfg.alphaCompareEnabled = 0;

        gpu::RenderState depthRs = s_renderState;
        depthRs.colorWrite = 0;
        depthRs.alphaWrite = 0;

        gpu::RenderState colorRs = s_renderState;
        colorRs.depthWrite = 0;
        colorRs.depthFunc = (u8)GX_EQUAL;

        if (!s_zCompKeysValid || s_zCompBaseHash != s_shaderHash || s_pipelineKeyPrim != sdlPrim) {
            s_zCompDepthHash = rainfall::shader::configHash(&depthCfg);
            s_zCompDepthKey = pipelineKeyFor(s_zCompDepthHash, &depthRs);
            s_zCompColorKey = pipelineKeyFor(s_shaderHash, &colorRs);
            s_zCompBaseHash = s_shaderHash;
            s_pipelineKeyPrim = sdlPrim;
            s_zCompKeysValid = true;
            s_pipelineKeyValid = false;
        }

        emitDraw(s_zCompDepthHash, &depthCfg, &depthRs, s_zCompDepthKey);
        emitDraw(s_shaderHash, &s_shaderConfig, &colorRs, s_zCompColorKey);
    } else {
        s_zCompKeysValid = false;
        if (!s_pipelineKeyValid || s_pipelineKeyPrim != sdlPrim) {
            s_pipelineKey = pipelineKeyFor(s_shaderHash, &s_renderState);
            s_pipelineKeyPrim = sdlPrim;
            s_pipelineKeyValid = true;
        }
        emitDraw(s_shaderHash, &s_shaderConfig, &s_renderState, s_pipelineKey);
    }
    s_stateVtxDirty = false;
    s_fragUniformDirty = false;
    s_boneVtxDirty = false;

#if RAINFALL_DEV_MODE
    rainfall::dev::incrementDrawIndex();
#endif
}

void submitDrawIndexed(u64 vertexBufferHandle, u32 vertexOffset, u32 vertCount,
                         u32 indexByteOffset, u32 indexCount) {
    if (!s_gpuFrameData)
        return;
    const u32 cmdBefore = s_gpuFrameData->commandCount;
    rainfall::draw::submitDrawWithVertexBuffer(vertexBufferHandle, vertexOffset, vertCount, 0);
    for (u32 i = cmdBefore; i < s_gpuFrameData->commandCount; i++) {
        s_gpuFrameData->commands[i].indexOffset = indexByteOffset;
        s_gpuFrameData->commands[i].indexCount = indexCount;
    }
}
} // namespace rainfall::draw


#undef g_gxState
#undef s_gpuFrameData
