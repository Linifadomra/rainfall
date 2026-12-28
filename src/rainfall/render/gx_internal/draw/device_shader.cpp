#include "rainfall/render/gx_internal/device.hpp"
#include "rainfall/render/gx_internal/shader.h"
#include "rainfall/render/gx_internal/texture.h"
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/rf/renderer.h"
#include "rainfall/render/rf/render.hpp"
#include "rainfall/render/backend.h"
#include "rainfall/render/texture/texture_cache.h"
#if RAINFALL_DEV_MODE
#include "rainfall/dev/tweaker.h"
#endif
#include <atomic>

namespace rainfall::gx {

static std::atomic<const void*> s_efbFallbackSource{nullptr};
static std::atomic<const void*> s_efbFallbackDest{nullptr};

void setEfbCopyFallback(const void* source, const void* fallback) {
    s_efbFallbackSource.store(source, std::memory_order_release);
    s_efbFallbackDest.store(fallback, std::memory_order_release);
}

const void* getEfbCopyFallbackSource() {
    return s_efbFallbackSource.load(std::memory_order_acquire);
}

const void* getEfbCopyFallback() {
    return s_efbFallbackDest.load(std::memory_order_acquire);
}

void Device::GetShaderConfig(shader::Config* config, int uniformMtx) {
    memset(config, 0, sizeof(shader::Config));

    config->numTevStages = m_submitState.numTevStages;
    if (config->numTevStages == 0)
        config->numTevStages = 1;
    if (config->numTevStages > 16)
        config->numTevStages = 16;

    for (int i = 0; i < config->numTevStages; i++) {
        const auto& src = m_submitState.tevStages[i];
        shader::TevStageConfig& dst = config->tevStages[i];

        dst.color.a = (u8)src.colorIn.a;
        dst.color.b = (u8)src.colorIn.b;
        dst.color.c = (u8)src.colorIn.c;
        dst.color.d = (u8)src.colorIn.d;
        dst.color.op = (u8)src.colorOp.op;
        dst.color.bias = (u8)src.colorOp.bias;
        dst.color.scale = (u8)src.colorOp.scale;
        dst.color.clamp = (u8)src.colorOp.clamp;
        dst.color.outReg = (u8)src.colorOp.outReg;

        dst.alpha.a = (u8)src.alphaIn.a;
        dst.alpha.b = (u8)src.alphaIn.b;
        dst.alpha.c = (u8)src.alphaIn.c;
        dst.alpha.d = (u8)src.alphaIn.d;
        dst.alpha.op = (u8)src.alphaOp.op;
        dst.alpha.bias = (u8)src.alphaOp.bias;
        dst.alpha.scale = (u8)src.alphaOp.scale;
        dst.alpha.clamp = (u8)src.alphaOp.clamp;
        dst.alpha.outReg = (u8)src.alphaOp.outReg;

        dst.kcSel = (u8)src.kcSel;
        dst.kaSel = (u8)src.kaSel;
        dst.texCoordId = (u8)src.texCoordId;
        dst.texMapId = (u8)src.texMapId;
        dst.channelId = (u8)src.channelId;
        dst.rasSwapSel = (u8)src.rasSwap;
        dst.texSwapSel = (u8)src.texSwap;

        if ((u8)src.texMapId < 8)
            config->texEnabled |= (1 << (u8)src.texMapId);
    }

    config->texIndexedSampling = 0;
    config->texIndexedLinear = 0;
    config->texEfbLuma = 0;
    config->texEfbLumaAlpha = 0;
    config->texEfbLuma4 = 0;
    config->texIntensity = 0;
    config->texIndexedMemory = 0;
    config->texCoordManualMask = 0;
    for (int i = 0; i < m_submitState.numTevStages && i < GX_MAX_TEVSTAGE; i++) {
        const u8 tm = (u8)m_submitState.tevStages[i].texMapId;
        const u8 tc = (u8)m_submitState.tevStages[i].texCoordId;
        if (tm >= 8 || tc >= 8)
            continue;
        const TexCoordScale& sc = m_submitState.texCoordScales[tc];
        const TexObjState& tex = m_submitState.textures[tm];
        if (sc.hwActive == 2 && tex.valid && (sc.scaleS != tex.width || sc.scaleT != tex.height))
            config->texCoordManualMask |= (u8)(1u << tc);
    }
    for (int i = 0; i < m_submitState.numIndStages && i < 4; i++) {
        const u8 tm = (u8)m_submitState.indStages[i].texMapId;
        if (tm < 8 && m_submitState.textures[tm].indexedMemory) {
            m_submitState.textures[tm].useIndexedSampling = 0;
            m_submitState.textures[tm].indexedMemory = 0;
            m_submitState.textures[tm].indexedLinear = 0;
        }
    }
    int firstIndexedTlut = -1;
    for (int i = 0; i < 8; i++) {
        TexObjState& ts = m_submitState.textures[i];
        if (!ts.valid || !ts.useIndexedSampling)
            continue;
        if (firstIndexedTlut < 0) {
            firstIndexedTlut = (int)ts.tlutName;
        } else if (ts.indexedMemory && (int)ts.tlutName != firstIndexedTlut) {
            ts.useIndexedSampling = 0;
            ts.indexedMemory = 0;
            ts.indexedLinear = 0;
        }
    }
    for (int i = 0; i < 8; i++) {
        if (m_submitState.textures[i].valid || m_submitState.textures[i].gpuTexture) {
            const u8 lumaMode = m_submitState.textures[i].efbLumaMode;
            if (lumaMode == 1 || lumaMode == 3)
                config->texEfbLuma |= (1 << i);
            else if (lumaMode == 2 || lumaMode == 4)
                config->texEfbLumaAlpha |= (1 << i);
            if (lumaMode >= 3)
                config->texEfbLuma4 |= (1 << i);
            if (lumaMode == 0 && !m_submitState.textures[i].useIndexedSampling &&
                rainfall::texturecache::intensityNeedsShaderSwizzle((u8)m_submitState.textures[i].format))
                config->texIntensity |= (1 << i);
        }
        if (m_submitState.textures[i].valid && m_submitState.textures[i].useIndexedSampling) {
            config->texIndexedSampling |= (1 << i);
            if (m_submitState.textures[i].indexedLinear)
                config->texIndexedLinear |= (1 << i);
            if (m_submitState.textures[i].indexedMemory)
                config->texIndexedMemory |= (1 << i);
        }
    }

    config->texDebugMode = 0;
    config->outDebugMode = 0;
#if RAINFALL_DEV_MODE
    config->outDebugMode = rainfall::dev::tweakerOutputDebugMode();
    if (rainfall::dev::tweakerForcesNoAlphaTest() || config->outDebugMode == 2)
        config->alphaCompareEnabled = 0;
    config->texDebugMode = rainfall::dev::tweakerTextureDebugMode();
    if (config->texDebugMode) {
        config->texEfbLuma = 0;
        config->texEfbLumaAlpha = 0;
        config->texEfbLuma4 = 0;
        config->texIntensity = 0;
        config->texIndexedSampling = 0;
        config->texIndexedLinear = 0;
        config->texIndexedMemory = 0;
    }
#endif

    config->numIndStages = m_submitState.numIndStages;
    if (config->numIndStages > 4)
        config->numIndStages = 4;
    if (config->numIndStages > 0) {
        for (int i = 0; i < config->numTevStages; i++) {
            const auto& src = m_submitState.tevStages[i];
            shader::TevStageConfig& dst = config->tevStages[i];
            dst.indTexStage = (u8)src.indTexStage;
            dst.indTexFormat = (u8)src.indTexFormat;
            dst.indTexBiasSel = (u8)src.indTexBiasSel;
            dst.indTexMtxId = (u8)src.indTexMtxId;
            dst.indTexWrapS = (u8)src.indTexWrapS;
            dst.indTexWrapT = (u8)src.indTexWrapT;
            dst.indTexAddPrev = (u8)src.indTexAddPrev;
            if (dst.indTexMtxId != GX_ITM_OFF && dst.indTexStage < config->numIndStages &&
                dst.texMapId < 8 && dst.indTexWrapS == GX_ITW_OFF &&
                dst.indTexWrapT == GX_ITW_OFF && rainfall::render::isDepthAwareRefractionEnabled() && g_rfBackend &&
                g_rfBackend->supportsDepthAwareRefraction()) {
                const TexObjState& tex = m_submitState.textures[dst.texMapId];
                const void* fallbackSource = getEfbCopyFallbackSource();
                if (tex.valid && tex.data && !tex.useIndexedSampling && fallbackSource &&
                    tex.data == fallbackSource && getEfbCopyFallback())
                    config->efbIndirectDepthMask |= (u8)(1u << dst.texMapId);
            }
        }
    }
    for (int i = 0; i < config->numIndStages; i++) {
        config->indStages[i].texCoordId = (u8)m_submitState.indStages[i].texCoordId;
        config->indStages[i].texMapId = (u8)m_submitState.indStages[i].texMapId;
        config->indStages[i].scaleS = (u8)m_submitState.indStages[i].scaleS;
        config->indStages[i].scaleT = (u8)m_submitState.indStages[i].scaleT;
        if ((u8)m_submitState.indStages[i].texMapId < 8)
            config->texEnabled |= (1 << (u8)m_submitState.indStages[i].texMapId);
    }

    config->numTexGens = m_submitState.numTexGens;
    if (config->numTexGens > 8)
        config->numTexGens = 8;
    for (int i = 0; i < config->numTexGens; i++) {
        u8 type = (u8)m_submitState.texCoordGens[i].type;
        u8 src = (u8)m_submitState.texCoordGens[i].src;
        u8 mtx = (u8)m_submitState.texCoordGens[i].mtx;
        u8 postMtx = (u8)m_submitState.texCoordGens[i].postMtx;
        u8 normalize = (u8)m_submitState.texCoordGens[i].normalize;
        if (mtx == GX_IDENTITY
            && type == GX_TG_MTX3x4
            && src == GX_TG_POS
            && postMtx == GX_PTIDENTITY
            && !normalize
            && i < kTexmtx
            && m_submitState.texMtxValid[i]) {
            mtx = (u8)(GX_TEXMTX0 + i * 3);
        }
        config->texGens[i].type = type;
        config->texGens[i].src = src;
        config->texGens[i].mtx = mtx;
        config->texGens[i].normalize = normalize;
        config->texGens[i].postMtx = postMtx;
    }

    for (int i = 0; i < 4; i++) {
        config->swapTable[i].r = (u8)m_submitState.tevSwapTable[i].red;
        config->swapTable[i].g = (u8)m_submitState.tevSwapTable[i].green;
        config->swapTable[i].b = (u8)m_submitState.tevSwapTable[i].blue;
        config->swapTable[i].a = (u8)m_submitState.tevSwapTable[i].alpha;
    }

    config->fogType = (u8)m_submitState.fog.type;
    config->fogRangeAdj =
        (m_submitState.fog.type != GX_FOG_NONE && m_submitState.fog.rangeAdjEnable) ? 1 : 0;

    config->dstAlphaEnabled = state::dstAlphaOverrideActive(&m_submitState) ? 1 : 0;
    config->dstAlphaValue = m_submitState.dstAlpha;

    config->numColorChans = m_submitState.numChans;
    for (int i = 0; i < 4; i++) {
        config->colorChans[i].lightingEnabled = (u8)m_submitState.channelConfig[i].lightingEnabled;
        config->colorChans[i].ambSrc = (u8)m_submitState.channelConfig[i].ambSrc;
        config->colorChans[i].matSrc = (u8)m_submitState.channelConfig[i].matSrc;
        config->colorChans[i].lightMask = m_submitState.channelConfig[i].lightMask;
        config->colorChans[i].diffFn = (u8)m_submitState.channelConfig[i].diffFn;
        config->colorChans[i].attnFn = (u8)m_submitState.channelConfig[i].attnFn;
    }

    if (m_submitState.vtxDesc[GX_VA_CLR0] != GX_NONE)
        config->vtxAttrMask |= shader::kVtxClr0;
    if (m_submitState.vtxDesc[GX_VA_CLR1] != GX_NONE)
        config->vtxAttrMask |= shader::kVtxClr1;

    const u8 comp0 = (u8)m_submitState.alphaCompare.comp0;
    const u8 comp1 = (u8)m_submitState.alphaCompare.comp1;
    const u8 op    = (u8)m_submitState.alphaCompare.op;
    const bool alwaysPass =
        (op == GX_AOP_AND  && comp0 == GX_ALWAYS && comp1 == GX_ALWAYS) ||
        (op == GX_AOP_OR   && (comp0 == GX_ALWAYS || comp1 == GX_ALWAYS)) ||
        (op == GX_AOP_XOR  && ((comp0 == GX_ALWAYS && comp1 == GX_NEVER) ||
                               (comp0 == GX_NEVER  && comp1 == GX_ALWAYS))) ||
        (op == GX_AOP_XNOR && ((comp0 == GX_ALWAYS && comp1 == GX_ALWAYS) ||
                               (comp0 == GX_NEVER  && comp1 == GX_NEVER))) ||
        (op != GX_AOP_AND && op != GX_AOP_OR && op != GX_AOP_XOR && op != GX_AOP_XNOR);
    if (alwaysPass) {
        config->alphaCompareEnabled = 0;
        config->alphaCompare.comp0 = 0;
        config->alphaCompare.ref0 = 0;
        config->alphaCompare.op = 0;
        config->alphaCompare.comp1 = 0;
        config->alphaCompare.ref1 = 0;
    } else {
        config->alphaCompareEnabled = 1;
        config->alphaCompare.comp0 = comp0;
        config->alphaCompare.ref0 = (comp0 == GX_ALWAYS || comp0 == GX_NEVER) ? 0 : m_submitState.alphaCompare.ref0;
        config->alphaCompare.op = op;
        config->alphaCompare.comp1 = comp1;
        config->alphaCompare.ref1 = (comp1 == GX_ALWAYS || comp1 == GX_NEVER) ? 0 : m_submitState.alphaCompare.ref1;
    }

    config->zTexOp = (u8)m_submitState.zTexture.op;
    config->zTexFmt = (u8)m_submitState.zTexture.fmt;
    config->zTexBias = m_submitState.zTexture.bias;
    config->zCompLoc = (u8)m_submitState.zCompLoc;
    config->pixelFmt = rainfall::renderer::isPixelFormatEmulationEnabled() ? m_submitState.pixel.fmt : (u8)GX_PF_RGB8_Z24;

    config->preTransformedPos = m_submitState.usePreTransformedPos ? 1 : 0;
    config->useBones = (m_submitState.vtxDesc[GX_VA_PNMTXIDX] == GX_DIRECT && uniformMtx < 0) ? 1 : 0;
    for (int i = 0; i < gpu::kTexmtxSlots; i++) {
        if (m_submitState.vtxDesc[GX_VA_TEX0MTXIDX + i] == GX_DIRECT)
            config->texMtxIdxMask |= (u8)(1 << i);
    }
}

} // namespace rainfall::gx
