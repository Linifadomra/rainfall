#pragma once

#include "dolphin/gx/GXExtra.h"
#include "dolphin/gx/GXStruct.h"
#ifndef RAINFALL_GX_STATE_H
#define RAINFALL_GX_STATE_H

#include "dolphin/types.h"
#include "dolphin/gx/GXEnum.h"
#include "rainfall/render/gx_internal/struct.h"

#ifndef RAINFALL_SKIP_STATE_TYPES

#define RF_MAX_TEXMTX      10
#define RF_MAX_PTTEXMTX    20
#define RF_MAX_PNMTX       20
#define RF_MAX_LIGHTS        8

typedef enum RFDirtyFlags {
    RF_DIRTY_NONE       = 0,
    RF_DIRTY_TEV        = 1 << 0,
    RF_DIRTY_TEXTURE    = 1 << 1,
    RF_DIRTY_BLEND      = 1 << 2,
    RF_DIRTY_VERTEX     = 1 << 3,
    RF_DIRTY_MATRIX     = 1 << 4,
    RF_DIRTY_VIEWPORT   = 1 << 5,
    RF_DIRTY_LIGHTING   = 1 << 6,
    RF_DIRTY_FOG        = 1 << 7,
    RF_DIRTY_ALPHA      = 1 << 8,
    RF_DIRTY_ZMODE      = 1 << 9,
    RF_DIRTY_CULL       = 1 << 10,
    RF_DIRTY_TEXGEN     = 1 << 11,
    RF_DIRTY_INDIRECT   = 1 << 12,
    RF_DIRTY_POSMTX     = 1 << 13,
    RF_DIRTY_ZTEX       = 1 << 14,
    RF_DIRTY_PIXELFMT   = 1 << 15,
    RF_DIRTY_ALL        = 0xFFFFFFFF
} RFDirtyFlags;

typedef struct RFTevColorPass {
    GXTevColorArg a;
    GXTevColorArg b;
    GXTevColorArg c;
    GXTevColorArg d;
} RFTevColorPass;

typedef struct RFTevAlphaPass {
    GXTevAlphaArg a;
    GXTevAlphaArg b;
    GXTevAlphaArg c;
    GXTevAlphaArg d;
} RFTevAlphaPass;

typedef struct RFTevOpConfig {
    GXTevOp op;
    GXTevBias bias;
    GXTevScale scale;
    GXTevRegID outReg;
    GXBool clamp;
} RFTevOpConfig;

typedef struct RFTevStage {
    RFTevColorPass colorIn;
    RFTevOpConfig colorOp;

    RFTevAlphaPass alphaIn;
    RFTevOpConfig alphaOp;

    GXTevKColorSel kcSel;
    GXTevKAlphaSel kaSel;

    GXTexCoordID texCoordId;
    GXTexMapID texMapId;
    GXChannelID channelId;

    GXTevSwapSel rasSwap;
    GXTevSwapSel texSwap;

    GXIndTexStageID indTexStage;
    GXIndTexFormat indTexFormat;
    GXIndTexBiasSel indTexBiasSel;
    GXIndTexAlphaSel indTexAlphaSel;
    GXIndTexMtxID indTexMtxId;
    GXIndTexWrap indTexWrapS;
    GXIndTexWrap indTexWrapT;
    GXBool indTexUseOrigLOD;
    GXBool indTexAddPrev;
} RFTevStage;

typedef struct RFTevSwap {
    GXTevColorChan red;
    GXTevColorChan green;
    GXTevColorChan blue;
    GXTevColorChan alpha;
} RFTevSwap;

typedef struct RFTexCoordGen {
    GXTexGenType type;
    GXTexGenSrc src;
    GXTexMtx mtx;
    GXPTTexMtx postMtx;
    GXBool normalize;
} RFTexCoordGen;

typedef struct RFTexCoordScale {
    GXBool enable;
    u8 hwActive;
    u16 scaleS;
    u16 scaleT;
    u8 biasS;
    u8 biasT;
    u8 cylWrapS;
    u8 cylWrapT;
} RFTexCoordScale;

typedef struct RFIndStage {
    GXTexCoordID texCoordId;
    GXTexMapID texMapId;
    GXIndTexScale scaleS;
    GXIndTexScale scaleT;
} RFIndStage;

typedef struct RFIndTexMtxInfo {
    f32 mtx[2][3];
    s8 scaleExp;
    u8 adjScaleRaw;
} RFIndTexMtxInfo;

typedef struct RFChannelConfig {
    GXColorSrc matSrc;
    GXColorSrc ambSrc;
    GXDiffuseFn diffFn;
    GXAttnFn attnFn;
    GXBool lightingEnabled;
    u32 lightMask;
} RFChannelConfig;

typedef struct RFLightState {
    GXColorF32 color;
    f32 posX, posY, posZ;
    f32 dirX, dirY, dirZ;
    f32 a0, a1, a2;
    f32 k0, k1, k2;
} RFLightState;

typedef struct RFVtxAttrFmt {
    GXCompCnt cnt;
    GXCompType type;
    u8 frac;
} RFVtxAttrFmt;

typedef struct RFVtxFmtConfig {
    RFVtxAttrFmt attrs[GX_VA_MAX_ATTR];
} RFVtxFmtConfig;

typedef struct RFVtxArray {
    const void* data;
    u32 size;
    u8 stride;
    u8 nativeEndian;
    u8 immutable;
} RFVtxArray;

typedef struct RFFogState {
    GXFogType type;
    f32 startZ;
    f32 endZ;
    f32 nearZ;
    f32 farZ;
    GXColorF32 color;
    GXBool rangeAdjEnable;
    u16 rangeAdjCenter;
    u16 rangeAdjTable[10];
} RFFogState;

typedef struct RFAlphaCompareState {
    GXCompare comp0;
    u8 ref0;
    GXAlphaOp op;
    GXCompare comp1;
    u8 ref1;
} RFAlphaCompareState;

typedef struct RFBlendState {
    GXBlendMode mode;
    GXBlendFactor srcFactor;
    GXBlendFactor dstFactor;
    GXLogicOp logicOp;
} RFBlendState;

typedef struct RFZModeState {
    GXBool enable;
    GXCompare func;
    GXBool updateEnable;
} RFZModeState;

typedef struct RFZTextureState {
    GXZTexOp op;
    GXTexFmt fmt;
    u32 bias;
} RFZTextureState;

typedef struct RFPixelState {
    u8 fmt;
    u8 zFmt;
    GXBool dither;
} RFPixelState;

typedef struct RFTexObjState {
    GXBool valid;
    const void* data;
    u16 width;
    u16 height;
    GXTexFmt format;
    GXTexWrapMode wrapS;
    GXTexWrapMode wrapT;
    GXTexFilter minFilter;
    GXTexFilter magFilter;
    f32 minLOD;
    f32 maxLOD;
    f32 lodBias;
    u32 tlutName;
    u8 maxAniso;
    u8 biasClamp;
    u8 doEdgeLod;
    u8 useIndexedSampling;
    u8 indexedLinear;
    u8 efbLumaMode;
    void* gpuTexture;
} RFTexObjState;

typedef struct RFPnMtx {
    RFMtx34 pos;
    RFMtx34 nrm;
} RFPnMtx;

typedef struct RFGXState {
    GXAttrType vtxDesc[GX_VA_MAX_ATTR];
    RFVtxFmtConfig vtxFmts[GX_MAX_VTXFMT];
    RFVtxArray vtxArrays[GX_VA_MAX_ATTR];

    RFTevStage tevStages[GX_MAX_TEVSTAGE];
    u8 numTevStages;

    GXColorS10 tevRegs[GX_MAX_TEVREG];
    GXColor tevKColors[GX_MAX_KCOLOR];
    RFTevSwap tevSwapTable[GX_MAX_TEVSWAP];

    RFTexObjState textures[GX_MAX_TEXMAP];
    RFTexCoordGen texCoordGens[GX_MAX_TEXCOORD];
    RFTexCoordScale texCoordScales[GX_MAX_TEXCOORD];
    u8 numTexGens;

    RFMtx34 texMtx[RF_MAX_TEXMTX];
    GXBool texMtxValid[RF_MAX_TEXMTX];

    RFMtx34 ptTexMtx[RF_MAX_PTTEXMTX];
    GXBool ptTexMtxValid[RF_MAX_PTTEXMTX];

    RFIndStage indStages[GX_MAX_INDTEXSTAGE];
    RFIndTexMtxInfo indTexMtx[3];
    u8 numIndStages;

    RFPnMtx pnMtx[RF_MAX_PNMTX];
    u32 currentPnMtx;

    RFMtx44 projection;
    GXProjectionType projType;

    f32 vpLeft, vpTop, vpWidth, vpHeight;
    f32 vpNearZ, vpFarZ;

    u32 scissorLeft, scissorTop, scissorWidth, scissorHeight;

    u8 lineWidth6;
    u8 pointSize6;
    u8 lineTexOffset;
    u8 pointTexOffset;
    u8 lineTexOffsetEnable;
    u8 pointTexOffsetEnable;
    u8 usePreTransformedPos;

    RFBlendState blend;
    RFAlphaCompareState alphaCompare;
    RFZModeState zMode;
    RFZTextureState zTexture;
    GXBool zCompLoc;
    GXCullMode cullMode;
    GXClipMode clipMode;

    GXBool colorUpdate;
    GXBool alphaUpdate;

    GXBool dstAlphaEnabled;
    u8 dstAlpha;

    RFChannelConfig channelConfig[4];
    u8 numChans;

    GXColor chanMatColor[4];
    GXColor chanAmbColor[4];

    RFLightState lights[RF_MAX_LIGHTS];

    RFFogState fog;

    GXColor clearColor;
    u32 clearZ;

    RFPixelState pixel;

    u32 dirtyFlags;
} RFGXState;

#endif

namespace rainfall::gx {

GXColorF32 colorU8ToF32(const GXColor* color);
GXColorF32 colorS10ToF32(const GXColorS10* color);

namespace state {

inline bool dstAlphaOverrideActive(const RFGXState* state) {
    if (!state->dstAlphaEnabled) return false;
    if (state->blend.mode != GX_BM_BLEND) return true;
    const bool srcUsesAlpha = state->blend.srcFactor == GX_BL_SRCALPHA || state->blend.srcFactor == GX_BL_INVSRCALPHA;
    const bool dstUsesAlpha = state->blend.dstFactor == GX_BL_SRCALPHA || state->blend.dstFactor == GX_BL_INVSRCALPHA;
    return !(srcUsesAlpha || dstUsesAlpha);
}

void init(RFGXState* state);
void setDirty(RFGXState* state, u32 flags);
u32  isDirty(const RFGXState* state, u32 flags);
void clearDirty(RFGXState* state, u32 flags);

}

}

#endif
