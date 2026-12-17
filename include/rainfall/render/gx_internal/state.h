#pragma once

#include "dolphin/gx/GXExtra.h"
#include "dolphin/gx/GXStruct.h"
#ifndef RAINFALL_GX_STATE_H
#define RAINFALL_GX_STATE_H

#include "dolphin/types.h"
#include "dolphin/gx/GXEnum.h"
#include "rainfall/render/gx_internal/struct.h"

#ifndef RAINFALL_SKIP_STATE_TYPES

namespace rainfall::gx {
inline constexpr int kTexmtx = 10;
inline constexpr int kPttexmtx = 20;
inline constexpr int kPnmtx = 20;
inline constexpr int kLights = 8;
} // namespace rainfall::gx

namespace rainfall::gx::dirty {
inline constexpr u32 None = 0;
inline constexpr u32 Tev = 1 << 0;
inline constexpr u32 Texture = 1 << 1;
inline constexpr u32 Blend = 1 << 2;
inline constexpr u32 Vertex = 1 << 3;
inline constexpr u32 Matrix = 1 << 4;
inline constexpr u32 Viewport = 1 << 5;
inline constexpr u32 Lighting = 1 << 6;
inline constexpr u32 Fog = 1 << 7;
inline constexpr u32 Alpha = 1 << 8;
inline constexpr u32 Zmode = 1 << 9;
inline constexpr u32 Cull = 1 << 10;
inline constexpr u32 Texgen = 1 << 11;
inline constexpr u32 Indirect = 1 << 12;
inline constexpr u32 Posmtx = 1 << 13;
inline constexpr u32 Ztex = 1 << 14;
inline constexpr u32 Pixelfmt = 1 << 15;
inline constexpr u32 All = 0xFFFFFFFF;
} // namespace rainfall::gx::dirty

namespace rainfall {
struct TevColorPass {
    GXTevColorArg a;
    GXTevColorArg b;
    GXTevColorArg c;
    GXTevColorArg d;
};
} // namespace rainfall

namespace rainfall {
struct TevAlphaPass {
    GXTevAlphaArg a;
    GXTevAlphaArg b;
    GXTevAlphaArg c;
    GXTevAlphaArg d;
};
} // namespace rainfall

namespace rainfall {
struct TevOpConfig {
    GXTevOp op;
    GXTevBias bias;
    GXTevScale scale;
    GXTevRegID outReg;
    GXBool clamp;
};
} // namespace rainfall

namespace rainfall {
struct TevStage {
    rainfall::TevColorPass colorIn;
    rainfall::TevOpConfig colorOp;

    rainfall::TevAlphaPass alphaIn;
    rainfall::TevOpConfig alphaOp;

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
};
} // namespace rainfall

namespace rainfall {
struct TevSwap {
    GXTevColorChan red;
    GXTevColorChan green;
    GXTevColorChan blue;
    GXTevColorChan alpha;
};
} // namespace rainfall

namespace rainfall {
struct TexCoordGen {
    GXTexGenType type;
    GXTexGenSrc src;
    GXTexMtx mtx;
    GXPTTexMtx postMtx;
    GXBool normalize;
};
} // namespace rainfall

namespace rainfall {
struct TexCoordScale {
    GXBool enable;
    u8 hwActive;
    u16 scaleS;
    u16 scaleT;
    u8 biasS;
    u8 biasT;
    u8 cylWrapS;
    u8 cylWrapT;
};
} // namespace rainfall

namespace rainfall {
struct IndStage {
    GXTexCoordID texCoordId;
    GXTexMapID texMapId;
    GXIndTexScale scaleS;
    GXIndTexScale scaleT;
};
} // namespace rainfall

namespace rainfall {
struct IndTexMtxInfo {
    f32 mtx[2][3];
    s8 scaleExp;
    u8 adjScaleRaw;
};
} // namespace rainfall

namespace rainfall {
struct ChannelConfig {
    GXColorSrc matSrc;
    GXColorSrc ambSrc;
    GXDiffuseFn diffFn;
    GXAttnFn attnFn;
    GXBool lightingEnabled;
    u32 lightMask;
};
} // namespace rainfall

namespace rainfall {
struct LightState {
    GXColorF32 color;
    f32 posX, posY, posZ;
    f32 dirX, dirY, dirZ;
    f32 a0, a1, a2;
    f32 k0, k1, k2;
};
} // namespace rainfall

namespace rainfall {
struct VtxAttrFmt {
    GXCompCnt cnt;
    GXCompType type;
    u8 frac;
};
} // namespace rainfall

namespace rainfall {
struct VtxFmtConfig {
    rainfall::VtxAttrFmt attrs[GX_VA_MAX_ATTR];
};
} // namespace rainfall

namespace rainfall {
struct VtxArray {
    const void* data;
    u32 size;
    u8 stride;
    u8 nativeEndian;
    u8 immutable;
};
} // namespace rainfall

namespace rainfall {
struct FogState {
    GXFogType type;
    f32 startZ;
    f32 endZ;
    f32 nearZ;
    f32 farZ;
    GXColorF32 color;
    GXBool rangeAdjEnable;
    u16 rangeAdjCenter;
    u16 rangeAdjTable[10];
};
} // namespace rainfall

namespace rainfall {
struct AlphaCompareState {
    GXCompare comp0;
    u8 ref0;
    GXAlphaOp op;
    GXCompare comp1;
    u8 ref1;
};
} // namespace rainfall

namespace rainfall {
struct BlendState {
    GXBlendMode mode;
    GXBlendFactor srcFactor;
    GXBlendFactor dstFactor;
    GXLogicOp logicOp;
};
} // namespace rainfall

namespace rainfall {
struct ZModeState {
    GXBool enable;
    GXCompare func;
    GXBool updateEnable;
};
} // namespace rainfall

namespace rainfall {
struct ZTextureState {
    GXZTexOp op;
    GXTexFmt fmt;
    u32 bias;
};
} // namespace rainfall

namespace rainfall {
struct PixelState {
    u8 fmt;
    u8 zFmt;
    GXBool dither;
};
} // namespace rainfall

namespace rainfall {
struct TexObjState {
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
    u8 indexedMemory;
    u8 efbLumaMode;
    void* gpuTexture;
};
} // namespace rainfall

namespace rainfall {
struct PnMtx {
    rainfall::Mtx34 pos;
    rainfall::Mtx34 nrm;
};
} // namespace rainfall

namespace rainfall::gx {
struct State {
    GXAttrType vtxDesc[GX_VA_MAX_ATTR];
    rainfall::VtxFmtConfig vtxFmts[GX_MAX_VTXFMT];
    rainfall::VtxArray vtxArrays[GX_VA_MAX_ATTR];

    rainfall::TevStage tevStages[GX_MAX_TEVSTAGE];
    u8 numTevStages;

    GXColorS10 tevRegs[GX_MAX_TEVREG];
    GXColor tevKColors[GX_MAX_KCOLOR];
    rainfall::TevSwap tevSwapTable[GX_MAX_TEVSWAP];

    rainfall::TexObjState textures[GX_MAX_TEXMAP];
    rainfall::TexCoordGen texCoordGens[GX_MAX_TEXCOORD];
    rainfall::TexCoordScale texCoordScales[GX_MAX_TEXCOORD];
    u8 numTexGens;

    rainfall::Mtx34 texMtx[kTexmtx];
    GXBool texMtxValid[kTexmtx];

    rainfall::Mtx34 ptTexMtx[kPttexmtx];
    GXBool ptTexMtxValid[kPttexmtx];

    rainfall::IndStage indStages[GX_MAX_INDTEXSTAGE];
    rainfall::IndTexMtxInfo indTexMtx[3];
    u8 numIndStages;

    rainfall::PnMtx pnMtx[kPnmtx];
    u32 currentPnMtx;

    rainfall::Mtx44 projection;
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

    rainfall::BlendState blend;
    rainfall::AlphaCompareState alphaCompare;
    rainfall::ZModeState zMode;
    rainfall::ZTextureState zTexture;
    GXBool zCompLoc;
    GXCullMode cullMode;
    GXClipMode clipMode;

    GXBool colorUpdate;
    GXBool alphaUpdate;

    GXBool dstAlphaEnabled;
    u8 dstAlpha;

    rainfall::ChannelConfig channelConfig[4];
    u8 numChans;

    GXColor chanMatColor[4];
    GXColor chanAmbColor[4];

    rainfall::LightState lights[kLights];

    rainfall::FogState fog;

    GXColor clearColor;
    u32 clearZ;

    rainfall::PixelState pixel;

    u32 dirtyFlags;
};
} // namespace rainfall::gx

#endif

namespace rainfall::gx {

GXColorF32 colorU8ToF32(const GXColor* color);
GXColorF32 colorS10ToF32(const GXColorS10* color);

namespace state {

inline bool dstAlphaOverrideActive(const rainfall::gx::State* state) {
    if (!state->dstAlphaEnabled) return false;
    if (state->blend.mode != GX_BM_BLEND) return true;
    const bool srcUsesAlpha = state->blend.srcFactor == GX_BL_SRCALPHA || state->blend.srcFactor == GX_BL_INVSRCALPHA;
    const bool dstUsesAlpha = state->blend.dstFactor == GX_BL_SRCALPHA || state->blend.dstFactor == GX_BL_INVSRCALPHA;
    return !(srcUsesAlpha || dstUsesAlpha);
}

void init(rainfall::gx::State* state);
void setDirty(rainfall::gx::State* state, u32 flags);
u32  isDirty(const rainfall::gx::State* state, u32 flags);
void clearDirty(rainfall::gx::State* state, u32 flags);

}

}

#endif
