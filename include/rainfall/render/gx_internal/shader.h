#pragma once

#ifndef RAINFALL_GX_SHADER_H
#define RAINFALL_GX_SHADER_H

#include "dolphin/types.h"
#include "dolphin/gx/GXEnum.h"

#define RF_SHADER_MAX_TEV_STAGES    16
#define RF_SHADER_MAX_TEXTURES      8
#define RF_SHADER_MAX_TEX_COORDS    8
#define RF_SHADER_MAX_COLORS        2
#define RF_SHADER_CACHE_SIZE        256

typedef struct RFShaderTevColorConfig {
    u8 a;
    u8 b;
    u8 c;
    u8 d;
    u8 op;
    u8 bias;
    u8 scale;
    u8 clamp;
    u8 outReg;
} RFShaderTevColorConfig;

typedef struct RFShaderTevAlphaConfig {
    u8 a;
    u8 b;
    u8 c;
    u8 d;
    u8 op;
    u8 bias;
    u8 scale;
    u8 clamp;
    u8 outReg;
} RFShaderTevAlphaConfig;

typedef struct RFShaderTevStageConfig {
    RFShaderTevColorConfig color;
    RFShaderTevAlphaConfig alpha;

    u8 kcSel;
    u8 kaSel;

    u8 texCoordId;
    u8 texMapId;
    u8 channelId;

    u8 rasSwapSel;
    u8 texSwapSel;

    u8 indTexStage;
    u8 indTexFormat;
    u8 indTexBiasSel;
    u8 indTexMtxId;
    u8 indTexWrapS;
    u8 indTexWrapT;
    u8 indTexAddPrev;
} RFShaderTevStageConfig;

typedef struct RFShaderTexGenConfig {
    u8 type;
    u8 src;
    u8 mtx;
    u8 normalize;
    u8 postMtx;
} RFShaderTexGenConfig;

typedef struct RFShaderColorChanConfig {
    u8 lightingEnabled;
    u8 ambSrc;
    u8 matSrc;
    u32 lightMask;
    u8 diffFn;
    u8 attnFn;
} RFShaderColorChanConfig;

typedef struct RFShaderAlphaCompareConfig {
    u8 comp0;
    u8 ref0;
    u8 op;
    u8 comp1;
    u8 ref1;
} RFShaderAlphaCompareConfig;

typedef struct RFShaderSwapTableEntry {
    u8 r;
    u8 g;
    u8 b;
    u8 a;
} RFShaderSwapTableEntry;

#define RF_SHADER_VTX_CLR0 0x1u
#define RF_SHADER_VTX_CLR1 0x2u

typedef struct RFShaderConfig {
    u8 numTevStages;
    RFShaderTevStageConfig tevStages[RF_SHADER_MAX_TEV_STAGES];

    u8 numTexGens;
    RFShaderTexGenConfig texGens[RF_SHADER_MAX_TEX_COORDS];

    u8 numColorChans;
    RFShaderColorChanConfig colorChans[4];

    RFShaderSwapTableEntry swapTable[4];

    RFShaderAlphaCompareConfig alphaCompare;
    u8 alphaCompareEnabled;

    u8 fogType;
    u8 fogRangeAdj;

    u8 dstAlphaEnabled;
    u8 dstAlphaValue;

    u32 vtxAttrMask;

    u8 texFormats[RF_SHADER_MAX_TEXTURES];
    u8 texEnabled;
    u8 texIndexedSampling;
    u8 texIndexedLinear;
    u8 texEfbLuma;
    u8 texEfbLumaAlpha;
    u8 texEfbLuma4;
    u8 texCoordManualMask;
#if DEPTH_AWARE_REFRACTION
    u8 efbIndirectDepthMask;
#endif

    u8 numIndStages;
    struct {
        u8 texCoordId;
        u8 texMapId;
        u8 scaleS;
        u8 scaleT;
    } indStages[4];

    u8 zTexOp;
    u8 zTexFmt;
    u32 zTexBias;
    u8 zCompLoc;

    u8 pixelFmt;

    u8 preTransformedPos;
    u8 useBones;
    u8 texMtxIdxMask;
} RFShaderConfig;

namespace rainfall::shader {

bool hasNormalTexGen(const RFShaderConfig* config);

u64 configHash(const RFShaderConfig* config);

int countTexSamplers(const RFShaderConfig* config);

}

#include <string>
#include <unordered_map>

namespace rf {

struct ShaderCacheEntry {
    std::string vertexSource;
    std::string fragmentSource;
    u32 numSamplers;
};

}

#endif
