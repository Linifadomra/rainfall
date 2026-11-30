#include "rainfall/dev/tweaker.h"
#include "rainfall/dev/core.h"
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/backend.h"
#include "dolphin/gx/GXEnum.h"

#if RAINFALL_DEV_MODE

#include <cstring>
#include <cstdlib>

namespace rainfall::dev {
static rainfall::dev::GXOverrides s_overrides = {};
static bool s_initialized = false;

static rainfall::gpu::Handle s_whiteTexture = rainfall::gpu::kHandleNull;
static rainfall::gpu::Handle s_checkerTexture = rainfall::gpu::kHandleNull;
static rainfall::gpu::Handle s_uvGradientTexture = rainfall::gpu::kHandleNull;
static rainfall::gpu::Handle s_debugSampler = rainfall::gpu::kHandleNull;

static void createDebugTextures() {
    if (!g_rfBackend) return;

    s_debugSampler = g_rfBackend->samplerGetOrCreate(
        GX_REPEAT, GX_REPEAT, GX_NEAR, GX_NEAR, 0.0f, 1);

    u32 whitePixels[4] = { 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF };
    s_whiteTexture = g_rfBackend->textureCreate(2, 2, (const u8*)whitePixels, 1);

    u32 checkerPixels[16 * 16];
    for (int y = 0; y < 16; y++) {
        for (int x = 0; x < 16; x++) {
            bool bright = ((x / 4) + (y / 4)) % 2 == 0;
            checkerPixels[y * 16 + x] = bright ? 0xFFFF00FF : 0xFF202020;
        }
    }
    s_checkerTexture = g_rfBackend->textureCreate(16, 16, (const u8*)checkerPixels, 1);

    u32 uvPixels[64 * 64];
    for (int y = 0; y < 64; y++) {
        for (int x = 0; x < 64; x++) {
            u8 r = (u8)(x * 255 / 63);
            u8 g = (u8)(y * 255 / 63);
            uvPixels[y * 64 + x] = 0xFF000000 | ((u32)g << 8) | r;
        }
    }
    s_uvGradientTexture = g_rfBackend->textureCreate(64, 64, (const u8*)uvPixels, 1);

    g_rfBackend->textureFlushUploads();
}
} // namespace rainfall::dev


void rainfall::dev::tweakerInit() {
    rainfall::dev::tweakerReset();
    createDebugTextures();
    s_initialized = true;
}

void rainfall::dev::tweakerShutdown() {
    if (g_rfBackend) {
        if (s_whiteTexture) g_rfBackend->textureDestroy(s_whiteTexture);
        if (s_checkerTexture) g_rfBackend->textureDestroy(s_checkerTexture);
        if (s_uvGradientTexture) g_rfBackend->textureDestroy(s_uvGradientTexture);
    }
    s_whiteTexture = rainfall::gpu::kHandleNull;
    s_checkerTexture = rainfall::gpu::kHandleNull;
    s_uvGradientTexture = rainfall::gpu::kHandleNull;
    s_debugSampler = rainfall::gpu::kHandleNull;
    s_initialized = false;
}

void rainfall::dev::tweakerReset() {
    memset(&s_overrides, 0, sizeof(s_overrides));
    s_overrides.isolateTevStage = -1;
    s_overrides.alphaOverride = -1.0f;
    s_overrides.overrideBlendSrc = -1;
    s_overrides.overrideBlendDst = -1;
    s_overrides.overrideDepthFunc = -1;
    s_overrides.overrideCullMode = -1;
    s_overrides.filterShaderHash = 0;
    s_overrides.highlightShaderHash = 0;
}

rainfall::dev::GXOverrides* rainfall::dev::tweakerGetOverrides() {
    return &s_overrides;
}

bool rainfall::dev::tweakerShouldSkipDraw(u64 shaderHash) {
    if (!s_initialized) return false;

    if (s_overrides.freezeFrame) return true;

    if (s_overrides.filterShaderHash != 0) {
        bool matches = (shaderHash == s_overrides.filterShaderHash);
        if (s_overrides.invertShaderFilter) matches = !matches;
        if (!matches) return true;
    }

    return false;
}

void rainfall::dev::tweakerApplyRenderState(rainfall::gpu::RenderState* rs, u64 shaderHash) {
    if (!s_initialized) return;

    if (s_overrides.forceNoBlend) {
        rs->blendMode = 0;
        rs->srcFactor = 1;
        rs->dstFactor = 0;
    }
    if (s_overrides.overrideBlendSrc >= 0) rs->srcFactor = (u8)s_overrides.overrideBlendSrc;
    if (s_overrides.overrideBlendDst >= 0) rs->dstFactor = (u8)s_overrides.overrideBlendDst;

    if (s_overrides.forceNoDepthWrite) rs->depthWrite = 0;
    if (s_overrides.forceNoDepthTest)  rs->depthTest = 0;
    if (s_overrides.overrideDepthFunc >= 0) rs->depthFunc = (u8)s_overrides.overrideDepthFunc;

    if (s_overrides.forceNoCull) rs->cullMode = 0;
    if (s_overrides.overrideCullMode >= 0) rs->cullMode = (u8)s_overrides.overrideCullMode;

    (void)shaderHash;
}

void rainfall::dev::tweakerApplyTextures(void** texBindings, u8 numBindings) {
    if (!s_initialized) return;

    rainfall::gpu::Handle replacement = rainfall::gpu::kHandleNull;

    if (s_overrides.forceNoTextures && s_whiteTexture) {
        replacement = s_whiteTexture;
    } else if (s_overrides.replaceTexturesCheckerboard && s_checkerTexture) {
        replacement = s_checkerTexture;
    } else if (s_overrides.replaceTexturesUVGradient && s_uvGradientTexture) {
        replacement = s_uvGradientTexture;
    }

    if (!replacement) return;

    void* replacementPtr = (void*)(uintptr_t)replacement;
    void* samplerPtr = (void*)(uintptr_t)s_debugSampler;

    for (u8 i = 0; i < numBindings; i++) {
        rainfall::gpu::TexBinding* bind = (rainfall::gpu::TexBinding*)&texBindings[i * 2];
        if (bind->texture) {
            bind->texture = replacementPtr;
            bind->sampler = samplerPtr;
        }
    }
}

#endif
