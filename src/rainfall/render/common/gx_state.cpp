#include "rainfall/render/gx_internal/state.h"
#include <cstring>
#include <cstddef>
#include <cstdint>

namespace rainfall::gx {
u32 getGXStateSize() {
    return (u32)sizeof(State);
}
} // namespace rainfall::gx


namespace rainfall::gx {

namespace state {

void init(State* state) {
    memset(state, 0, sizeof(State));

    for (int i = 0; i < GX_VA_MAX_ATTR; i++) {
        state->vtxDesc[i] = GX_NONE;
    }

    for (int fmt = 0; fmt < GX_MAX_VTXFMT; fmt++) {
        for (int attr = 0; attr < GX_VA_MAX_ATTR; attr++) {
            state->vtxFmts[fmt].attrs[attr].cnt = GX_POS_XYZ;
            state->vtxFmts[fmt].attrs[attr].type = GX_F32;
            state->vtxFmts[fmt].attrs[attr].frac = 0;
        }
    }

    state->numTevStages = 1;

    for (int i = 0; i < GX_MAX_TEVSTAGE; i++) {
        TevStage* stage = &state->tevStages[i];

        stage->colorIn.a = GX_CC_ZERO;
        stage->colorIn.b = GX_CC_ZERO;
        stage->colorIn.c = GX_CC_ZERO;
        stage->colorIn.d = GX_CC_CPREV;

        stage->colorOp.op = GX_TEV_ADD;
        stage->colorOp.bias = GX_TB_ZERO;
        stage->colorOp.scale = GX_CS_SCALE_1;
        stage->colorOp.outReg = GX_TEVPREV;
        stage->colorOp.clamp = GX_TRUE;

        stage->alphaIn.a = GX_CA_ZERO;
        stage->alphaIn.b = GX_CA_ZERO;
        stage->alphaIn.c = GX_CA_ZERO;
        stage->alphaIn.d = GX_CA_APREV;

        stage->alphaOp.op = GX_TEV_ADD;
        stage->alphaOp.bias = GX_TB_ZERO;
        stage->alphaOp.scale = GX_CS_SCALE_1;
        stage->alphaOp.outReg = GX_TEVPREV;
        stage->alphaOp.clamp = GX_TRUE;

        stage->kcSel = GX_TEV_KCSEL_1;
        stage->kaSel = GX_TEV_KASEL_1;

        stage->texCoordId = GX_TEXCOORD_NULL;
        stage->texMapId = GX_TEXMAP_NULL;
        stage->channelId = GX_COLOR_NULL;

        stage->rasSwap = GX_TEV_SWAP0;
        stage->texSwap = GX_TEV_SWAP0;

        stage->indTexStage = GX_INDTEXSTAGE0;
        stage->indTexFormat = GX_ITF_8;
        stage->indTexBiasSel = GX_ITB_NONE;
        stage->indTexAlphaSel = GX_ITBA_OFF;
        stage->indTexMtxId = GX_ITM_OFF;
        stage->indTexWrapS = GX_ITW_OFF;
        stage->indTexWrapT = GX_ITW_OFF;
        stage->indTexUseOrigLOD = GX_FALSE;
        stage->indTexAddPrev = GX_FALSE;
    }

    for (int i = 0; i < GX_MAX_TEVREG; i++) {
        state->tevRegs[i].r = 0;
        state->tevRegs[i].g = 0;
        state->tevRegs[i].b = 0;
        state->tevRegs[i].a = 255;
    }

    for (int i = 0; i < GX_MAX_KCOLOR; i++) {
        state->tevKColors[i].r = 255;
        state->tevKColors[i].g = 255;
        state->tevKColors[i].b = 255;
        state->tevKColors[i].a = 255;
    }

    state->tevSwapTable[0].red = GX_CH_RED;
    state->tevSwapTable[0].green = GX_CH_GREEN;
    state->tevSwapTable[0].blue = GX_CH_BLUE;
    state->tevSwapTable[0].alpha = GX_CH_ALPHA;

    state->tevSwapTable[1].red = GX_CH_RED;
    state->tevSwapTable[1].green = GX_CH_RED;
    state->tevSwapTable[1].blue = GX_CH_RED;
    state->tevSwapTable[1].alpha = GX_CH_ALPHA;

    state->tevSwapTable[2].red = GX_CH_GREEN;
    state->tevSwapTable[2].green = GX_CH_GREEN;
    state->tevSwapTable[2].blue = GX_CH_GREEN;
    state->tevSwapTable[2].alpha = GX_CH_ALPHA;

    state->tevSwapTable[3].red = GX_CH_BLUE;
    state->tevSwapTable[3].green = GX_CH_BLUE;
    state->tevSwapTable[3].blue = GX_CH_BLUE;
    state->tevSwapTable[3].alpha = GX_CH_ALPHA;

    state->numTexGens = 0;

    for (int i = 0; i < GX_MAX_TEXCOORD; i++) {
        state->texCoordGens[i].type = GX_TG_MTX2x4;
        state->texCoordGens[i].src = GX_TG_TEX0;
        state->texCoordGens[i].mtx = GX_IDENTITY;
        state->texCoordGens[i].postMtx = GX_PTIDENTITY;
        state->texCoordGens[i].normalize = GX_FALSE;
        state->texCoordScales[i].enable = GX_FALSE;
        state->texCoordScales[i].hwActive = 0;
        state->texCoordScales[i].scaleS = 0;
        state->texCoordScales[i].scaleT = 0;
        state->texCoordScales[i].biasS = 0;
        state->texCoordScales[i].biasT = 0;
        state->texCoordScales[i].cylWrapS = 0;
        state->texCoordScales[i].cylWrapT = 0;
    }

    for (int i = 0; i < kTexmtx; i++) {
        state->texMtx[i][0][0] = 1.0f; state->texMtx[i][0][1] = 0.0f;
        state->texMtx[i][0][2] = 0.0f; state->texMtx[i][0][3] = 0.0f;
        state->texMtx[i][1][0] = 0.0f; state->texMtx[i][1][1] = 1.0f;
        state->texMtx[i][1][2] = 0.0f; state->texMtx[i][1][3] = 0.0f;
        state->texMtx[i][2][0] = 0.0f; state->texMtx[i][2][1] = 0.0f;
        state->texMtx[i][2][2] = 1.0f; state->texMtx[i][2][3] = 0.0f;
        state->texMtxValid[i] = GX_FALSE;
    }

    for (int i = 0; i < kPttexmtx; i++) {
        state->ptTexMtx[i][0][0] = 1.0f; state->ptTexMtx[i][0][1] = 0.0f;
        state->ptTexMtx[i][0][2] = 0.0f; state->ptTexMtx[i][0][3] = 0.0f;
        state->ptTexMtx[i][1][0] = 0.0f; state->ptTexMtx[i][1][1] = 1.0f;
        state->ptTexMtx[i][1][2] = 0.0f; state->ptTexMtx[i][1][3] = 0.0f;
        state->ptTexMtx[i][2][0] = 0.0f; state->ptTexMtx[i][2][1] = 0.0f;
        state->ptTexMtx[i][2][2] = 1.0f; state->ptTexMtx[i][2][3] = 0.0f;
        state->ptTexMtxValid[i] = GX_FALSE;
    }

    state->numIndStages = 0;

    for (int i = 0; i < GX_MAX_INDTEXSTAGE; i++) {
        state->indStages[i].texCoordId = GX_TEXCOORD0;
        state->indStages[i].texMapId = GX_TEXMAP0;
        state->indStages[i].scaleS = GX_ITS_1;
        state->indStages[i].scaleT = GX_ITS_1;
    }

    for (int i = 0; i < 3; i++) {
        memset(&state->indTexMtx[i], 0, sizeof(IndTexMtxInfo));
        state->indTexMtx[i].mtx[0][0] = 0.5f;
        state->indTexMtx[i].mtx[1][1] = 0.5f;
        state->indTexMtx[i].scaleExp = 0;
    }

    state->currentPnMtx = 0;

    for (int i = 0; i < kPnmtx; i++) {
        state->pnMtx[i].pos[0][0] = 1.0f; state->pnMtx[i].pos[0][1] = 0.0f;
        state->pnMtx[i].pos[0][2] = 0.0f; state->pnMtx[i].pos[0][3] = 0.0f;
        state->pnMtx[i].pos[1][0] = 0.0f; state->pnMtx[i].pos[1][1] = 1.0f;
        state->pnMtx[i].pos[1][2] = 0.0f; state->pnMtx[i].pos[1][3] = 0.0f;
        state->pnMtx[i].pos[2][0] = 0.0f; state->pnMtx[i].pos[2][1] = 0.0f;
        state->pnMtx[i].pos[2][2] = 1.0f; state->pnMtx[i].pos[2][3] = 0.0f;

        state->pnMtx[i].nrm[0][0] = 1.0f; state->pnMtx[i].nrm[0][1] = 0.0f;
        state->pnMtx[i].nrm[0][2] = 0.0f; state->pnMtx[i].nrm[0][3] = 0.0f;
        state->pnMtx[i].nrm[1][0] = 0.0f; state->pnMtx[i].nrm[1][1] = 1.0f;
        state->pnMtx[i].nrm[1][2] = 0.0f; state->pnMtx[i].nrm[1][3] = 0.0f;
        state->pnMtx[i].nrm[2][0] = 0.0f; state->pnMtx[i].nrm[2][1] = 0.0f;
        state->pnMtx[i].nrm[2][2] = 1.0f; state->pnMtx[i].nrm[2][3] = 0.0f;
    }

    memset(state->projection, 0, sizeof(state->projection));
    state->projection[0][0] = 1.0f;
    state->projection[1][1] = 1.0f;
    state->projection[2][2] = 1.0f;
    state->projection[3][3] = 1.0f;
    state->projType = GX_PERSPECTIVE;

    state->vpLeft = 0.0f;
    state->vpTop = 0.0f;
    state->vpWidth = 640.0f;
    state->vpHeight = 480.0f;
    state->vpNearZ = 0.0f;
    state->vpFarZ = 1.0f;

    state->scissorLeft = 0;
    state->scissorTop = 0;
    state->scissorWidth = 640;
    state->scissorHeight = 480;

    state->blend.mode = GX_BM_NONE;
    state->blend.srcFactor = GX_BL_SRCALPHA;
    state->blend.dstFactor = GX_BL_INVSRCALPHA;
    state->blend.logicOp = GX_LO_CLEAR;

    state->alphaCompare.comp0 = GX_ALWAYS;
    state->alphaCompare.ref0 = 0;
    state->alphaCompare.op = GX_AOP_AND;
    state->alphaCompare.comp1 = GX_ALWAYS;
    state->alphaCompare.ref1 = 0;

    state->zMode.enable = GX_TRUE;
    state->zMode.func = GX_LEQUAL;
    state->zMode.updateEnable = GX_TRUE;

    state->zTexture.op = GX_ZT_DISABLE;
    state->zTexture.fmt = GX_TF_Z16;
    state->zTexture.bias = 0;
    state->zCompLoc = GX_TRUE;

    state->cullMode = GX_CULL_BACK;
    state->clipMode = GX_CLIP_ENABLE;

    state->lineWidth6 = 6;
    state->pointSize6 = 6;
    state->lineTexOffset = 0;
    state->pointTexOffset = 0;
    state->lineTexOffsetEnable = 0;
    state->pointTexOffsetEnable = 0;
    state->usePreTransformedPos = 0;

    state->colorUpdate = GX_TRUE;
    state->alphaUpdate = GX_TRUE;

    state->dstAlphaEnabled = GX_FALSE;
    state->dstAlpha = 0;

    state->pixel.fmt = (u8)GX_PF_RGB8_Z24;
    state->pixel.zFmt = (u8)GX_ZC_LINEAR;
    state->pixel.dither = GX_TRUE;

    state->numChans = 1;

    for (int i = 0; i < 4; i++) {
        state->channelConfig[i].matSrc = GX_SRC_REG;
        state->channelConfig[i].ambSrc = GX_SRC_REG;
        state->channelConfig[i].diffFn = GX_DF_NONE;
        state->channelConfig[i].attnFn = GX_AF_NONE;
        state->channelConfig[i].lightingEnabled = GX_FALSE;
        state->channelConfig[i].lightMask = 0;

        state->chanMatColor[i].r = 255;
        state->chanMatColor[i].g = 255;
        state->chanMatColor[i].b = 255;
        state->chanMatColor[i].a = 255;

        state->chanAmbColor[i].r = 0;
        state->chanAmbColor[i].g = 0;
        state->chanAmbColor[i].b = 0;
        state->chanAmbColor[i].a = 0;
    }

    for (int i = 0; i < kLights; i++) {
        state->lights[i].color.r = 1.0f;
        state->lights[i].color.g = 1.0f;
        state->lights[i].color.b = 1.0f;
        state->lights[i].color.a = 1.0f;
        state->lights[i].posX = 0.0f;
        state->lights[i].posY = 0.0f;
        state->lights[i].posZ = 0.0f;
        state->lights[i].dirX = 0.0f;
        state->lights[i].dirY = 0.0f;
        state->lights[i].dirZ = -1.0f;
        state->lights[i].a0 = 1.0f;
        state->lights[i].a1 = 0.0f;
        state->lights[i].a2 = 0.0f;
        state->lights[i].k0 = 1.0f;
        state->lights[i].k1 = 0.0f;
        state->lights[i].k2 = 0.0f;
    }

    state->fog.type = GX_FOG_NONE;
    state->fog.startZ = 0.0f;
    state->fog.endZ = 1.0f;
    state->fog.nearZ = 0.0f;
    state->fog.farZ = 1.0f;
    state->fog.color.r = 0.0f;
    state->fog.color.g = 0.0f;
    state->fog.color.b = 0.0f;
    state->fog.color.a = 0.0f;

    state->clearColor.r = 0;
    state->clearColor.g = 0;
    state->clearColor.b = 0;
    state->clearColor.a = 255;
    state->clearZ = 0xFFFFFF;

    for (int i = 0; i < GX_MAX_TEXMAP; i++) {
        state->textures[i].valid = GX_FALSE;
        state->textures[i].data = nullptr;
        state->textures[i].width = 0;
        state->textures[i].height = 0;
        state->textures[i].maxAniso = 0;
        state->textures[i].useIndexedSampling = 0;
        state->textures[i].efbLumaMode = 0;
        state->textures[i].indexedLinear = 0;
        state->textures[i].indexedMemory = 0;
        state->textures[i].minLOD = 0.0f;
        state->textures[i].maxLOD = 0.0f;
        state->textures[i].lodBias = 0.0f;
        state->textures[i].gpuTexture = nullptr;
    }

    state->dirtyFlags = gx::dirty::All;
}

void setDirty(State* state, u32 flags) {
    state->dirtyFlags |= flags;
}

u32 isDirty(const State* state, u32 flags) {
    return state->dirtyFlags & flags;
}

void clearDirty(State* state, u32 flags) {
    state->dirtyFlags &= ~flags;
}

} // namespace state

GXColorF32 colorU8ToF32(const GXColor* color) {
    GXColorF32 result;
    result.r = color->r / 255.0f;
    result.g = color->g / 255.0f;
    result.b = color->b / 255.0f;
    result.a = color->a / 255.0f;
    return result;
}

GXColorF32 colorS10ToF32(const GXColorS10* color) {
    GXColorF32 result;
    result.r = color->r / 255.0f;
    result.g = color->g / 255.0f;
    result.b = color->b / 255.0f;
    result.a = color->a / 255.0f;
    return result;
}

} // namespace rainfall::gx

static_assert(sizeof(GXBool) == 1);
static_assert(GX_VA_MAX_ATTR == 26);
static_assert(GX_MAX_VTXFMT == 8);
static_assert(GX_MAX_TEXMAP == 8);
static_assert(GX_MAX_TEXCOORD == 8);
static_assert(GX_MAX_TEVSTAGE == 16);
static_assert(GX_MAX_TEVREG == 4);
static_assert(GX_MAX_TEVSWAP == 4);
static_assert(GX_MAX_KCOLOR == 4);
static_assert(GX_MAX_INDTEXSTAGE == 4);
static_assert(rainfall::gx::kTexmtx == 10);
static_assert(rainfall::gx::kPttexmtx == 20);
static_assert(rainfall::gx::kPnmtx == 20);
static_assert(rainfall::gx::kLights == 8);

static_assert(sizeof(GXColor) == 4);
static_assert(sizeof(GXColorS10) == 8);
static_assert(sizeof(GXColorF32) == 16);
static_assert(sizeof(rainfall::Mtx34) == 48);
static_assert(sizeof(rainfall::Mtx44) == 64);
static_assert(sizeof(rainfall::TevColorPass) == 16);
static_assert(sizeof(rainfall::TevAlphaPass) == 16);
static_assert(sizeof(rainfall::TevOpConfig) == 20);
static_assert(sizeof(rainfall::TevStage) == 132);
static_assert(sizeof(rainfall::TevSwap) == 16);
static_assert(sizeof(rainfall::TexCoordGen) == 20);
static_assert(sizeof(rainfall::IndStage) == 16);
static_assert(sizeof(rainfall::IndTexMtxInfo) == 28);
static_assert(sizeof(rainfall::ChannelConfig) == 24);
static_assert(sizeof(rainfall::LightState) == 64);
static_assert(sizeof(rainfall::VtxAttrFmt) == 12);
static_assert(sizeof(rainfall::VtxFmtConfig) == 312);
static_assert(sizeof(rainfall::FogState) == 60);
static_assert(sizeof(rainfall::AlphaCompareState) == 20);
static_assert(sizeof(rainfall::BlendState) == 16);
static_assert(sizeof(rainfall::ZModeState) == 12);
static_assert(sizeof(rainfall::ZTextureState) == 12);
static_assert(sizeof(rainfall::PnMtx) == 96);

static_assert(offsetof(rainfall::LightState, color) == 0);
static_assert(offsetof(rainfall::LightState, posX) == 16);
static_assert(offsetof(rainfall::LightState, a0) == 40);
static_assert(offsetof(rainfall::LightState, k0) == 52);

#if UINTPTR_MAX == 0xFFFFFFFFu
static_assert(sizeof(rainfall::VtxArray) == 12);
static_assert(sizeof(rainfall::TexObjState) == 60);
static_assert(offsetof(rainfall::TexObjState, data) == 4);
static_assert(offsetof(rainfall::TexObjState, gpuTexture) == 56);
static_assert(sizeof(rainfall::gx::State) == 10324);
static_assert(offsetof(rainfall::gx::State, vtxDesc) == 0);
static_assert(offsetof(rainfall::gx::State, vtxFmts) == 104);
static_assert(offsetof(rainfall::gx::State, vtxArrays) == 2600);
static_assert(offsetof(rainfall::gx::State, tevStages) == 2912);
static_assert(offsetof(rainfall::gx::State, textures) == 5140);
static_assert(offsetof(rainfall::gx::State, texMtx) == 5864);
static_assert(offsetof(rainfall::gx::State, ptTexMtx) == 6356);
static_assert(offsetof(rainfall::gx::State, indStages) == 7336);
static_assert(offsetof(rainfall::gx::State, pnMtx) == 7488);
static_assert(offsetof(rainfall::gx::State, projection) == 9412);
static_assert(offsetof(rainfall::gx::State, channelConfig) == 9604);
static_assert(offsetof(rainfall::gx::State, lights) == 9736);
static_assert(offsetof(rainfall::gx::State, fog) == 10248);
static_assert(offsetof(rainfall::gx::State, pixel) == 10316);
static_assert(offsetof(rainfall::gx::State, dirtyFlags) == 10320);
#else
static_assert(sizeof(rainfall::VtxArray) == 16);
static_assert(sizeof(rainfall::TexObjState) == 72);
static_assert(offsetof(rainfall::TexObjState, data) == 8);
static_assert(offsetof(rainfall::TexObjState, gpuTexture) == 64);
static_assert(sizeof(rainfall::gx::State) == 10528);
static_assert(offsetof(rainfall::gx::State, vtxDesc) == 0);
static_assert(offsetof(rainfall::gx::State, vtxFmts) == 104);
static_assert(offsetof(rainfall::gx::State, vtxArrays) == 2600);
static_assert(offsetof(rainfall::gx::State, tevStages) == 3016);
static_assert(offsetof(rainfall::gx::State, textures) == 5248);
static_assert(offsetof(rainfall::gx::State, texMtx) == 6068);
static_assert(offsetof(rainfall::gx::State, ptTexMtx) == 6560);
static_assert(offsetof(rainfall::gx::State, indStages) == 7540);
static_assert(offsetof(rainfall::gx::State, pnMtx) == 7692);
static_assert(offsetof(rainfall::gx::State, projection) == 9616);
static_assert(offsetof(rainfall::gx::State, channelConfig) == 9808);
static_assert(offsetof(rainfall::gx::State, lights) == 9940);
static_assert(offsetof(rainfall::gx::State, fog) == 10452);
static_assert(offsetof(rainfall::gx::State, pixel) == 10520);
static_assert(offsetof(rainfall::gx::State, dirtyFlags) == 10524);
#endif
