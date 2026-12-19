#include "rainfall/dev/tweaker.h"
#include "rainfall/dev/snapshot.h"
#include "rainfall/dev/core.h"
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/backend.h"
#include "dolphin/gx/GXEnum.h"
#include "rainfall/render/gx_internal/texture.h"

#if RAINFALL_DEV_MODE

#include <cstring>
#include <cstdlib>

namespace rainfall::dev {
static rainfall::dev::GXOverrides s_overrides = {};
static bool s_initialized = false;

} // namespace rainfall::dev


void rainfall::dev::tweakerInit() {
    rainfall::dev::tweakerReset();
    s_initialized = true;
}

void rainfall::dev::tweakerShutdown() {
    s_initialized = false;
}

void rainfall::dev::tweakerReset() {
    memset(&s_overrides, 0, sizeof(s_overrides));
    s_overrides.stopAfterDraw = -1;
    s_overrides.onlyDraw = -1;
    s_overrides.overrideBlendSrc = -1;
    s_overrides.overrideBlendDst = -1;
    s_overrides.overrideDepthFunc = -1;
    s_overrides.overrideCullMode = -1;
}

rainfall::dev::GXOverrides* rainfall::dev::tweakerGetOverrides() {
    return &s_overrides;
}

bool rainfall::dev::tweakerShouldSkipDraw() {
    if (!s_initialized) return false;
    if (rainfall::dev::frameSnapshotPending()) return false;
    return s_overrides.freezeFrame;
}

u8 rainfall::dev::tweakerTextureDebugMode() {
    if (!s_initialized) return 0;
    if (s_overrides.forceNoTextures) return 1;
    if (s_overrides.replaceTexturesCheckerboard) return 2;
    if (s_overrides.replaceTexturesUVGradient) return 3;
    return 0;
}

u8 rainfall::dev::tweakerOutputDebugMode() {
    return s_initialized ? (u8)s_overrides.outputView : 0;
}

bool rainfall::dev::tweakerForcesNoAlphaTest() {
    return s_initialized && s_overrides.forceNoAlphaTest;
}

u32 rainfall::dev::tweakerShaderKey() {
    return (u32)tweakerTextureDebugMode() | ((u32)tweakerOutputDebugMode() << 8) |
           ((u32)tweakerForcesNoAlphaTest() << 16);
}

bool rainfall::dev::tweakerChangesSampling() {
    return s_initialized && (s_overrides.filterMode != 0 || s_overrides.lodBias != 0.0f ||
                             s_overrides.anisoOverride != 0);
}

void rainfall::dev::tweakerApplyBindings(rainfall::gpu::TexBinding* bindings, u8 numBindings) {
    for (u8 i = 0; i < numBindings; i++) {
        rainfall::gpu::TexBinding& bind = bindings[i];
        if (!bind.texture && !bind.sourceData) continue;
        if (bind.indexedMemory || Rainfall::isTexFormatPaletted(bind.format)) continue;
        switch (s_overrides.filterMode) {
            case 1: bind.minFilter = GX_NEAR; bind.magFilter = GX_NEAR; break;
            case 2: bind.minFilter = GX_LINEAR; bind.magFilter = GX_LINEAR; break;
            case 3: bind.minFilter = GX_LIN_MIP_LIN; bind.magFilter = GX_LINEAR; break;
            default: break;
        }
        bind.lodBias += s_overrides.lodBias;
        if (s_overrides.anisoOverride > 0) bind.maxAniso = (u8)s_overrides.anisoOverride;
    }
}

void rainfall::dev::tweakerApplyRenderState(rainfall::gpu::RenderState* rs) {
    if (!s_initialized) return;

    if (s_overrides.overrideBlendSrc >= 0 || s_overrides.overrideBlendDst >= 0) {
        rs->blendMode = GX_BM_BLEND;
        if (s_overrides.overrideBlendSrc >= 0) rs->srcFactor = (u8)s_overrides.overrideBlendSrc;
        if (s_overrides.overrideBlendDst >= 0) rs->dstFactor = (u8)s_overrides.overrideBlendDst;
    }
    if (s_overrides.forceNoBlend) {
        rs->blendMode = 0;
        rs->srcFactor = 1;
        rs->dstFactor = 0;
    }
    if (s_overrides.outputView == 2) {
        rs->blendMode = GX_BM_BLEND;
        rs->srcFactor = GX_BL_ONE;
        rs->dstFactor = GX_BL_ONE;
        rs->depthTest = 0;
        rs->depthWrite = 0;
        rs->colorWrite = 1;
    }

    if (s_overrides.forceNoDepthTest)  rs->depthTest = 0;
    if (s_overrides.overrideDepthFunc >= 0) rs->depthFunc = (u8)s_overrides.overrideDepthFunc;

    if (s_overrides.forceNoCull) rs->cullMode = 0;
    if (s_overrides.overrideCullMode >= 0) rs->cullMode = (u8)s_overrides.overrideCullMode;

}

#endif
