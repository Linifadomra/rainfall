#pragma once

#ifndef RAINFALL_GX_SHADER_H
#define RAINFALL_GX_SHADER_H

#include "dolphin/types.h"
#include "dolphin/gx/GXEnum.h"

namespace rainfall::shader {
inline constexpr int kMaxTevStages = 16;
inline constexpr int kMaxTextures = 8;
inline constexpr int kMaxTexCoords = 8;
inline constexpr int kMaxColors = 2;
inline constexpr int kCacheSize = 256;
} // namespace rainfall::shader

namespace rainfall::shader {
struct TevColorConfig {
    u8 a;
    u8 b;
    u8 c;
    u8 d;
    u8 op;
    u8 bias;
    u8 scale;
    u8 clamp;
    u8 outReg;
};
} // namespace rainfall::shader

namespace rainfall::shader {
struct TevAlphaConfig {
    u8 a;
    u8 b;
    u8 c;
    u8 d;
    u8 op;
    u8 bias;
    u8 scale;
    u8 clamp;
    u8 outReg;
};
} // namespace rainfall::shader

namespace rainfall::shader {
struct TevStageConfig {
    rainfall::shader::TevColorConfig color;
    rainfall::shader::TevAlphaConfig alpha;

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
};
} // namespace rainfall::shader

namespace rainfall::shader {
struct TexGenConfig {
    u8 type;
    u8 src;
    u8 mtx;
    u8 normalize;
    u8 postMtx;
};
} // namespace rainfall::shader

namespace rainfall::shader {
struct ColorChanConfig {
    u8 lightingEnabled;
    u8 ambSrc;
    u8 matSrc;
    u32 lightMask;
    u8 diffFn;
    u8 attnFn;
};
} // namespace rainfall::shader

namespace rainfall::shader {
struct AlphaCompareConfig {
    u8 comp0;
    u8 ref0;
    u8 op;
    u8 comp1;
    u8 ref1;
};
} // namespace rainfall::shader

namespace rainfall::shader {
struct SwapTableEntry {
    u8 r;
    u8 g;
    u8 b;
    u8 a;
};
} // namespace rainfall::shader

namespace rainfall::shader {
inline constexpr u32 kVtxClr0 = 0x1u;
inline constexpr u32 kVtxClr1 = 0x2u;
} // namespace rainfall::shader

namespace rainfall::shader {
struct Config {
    u8 numTevStages;
    rainfall::shader::TevStageConfig tevStages[kMaxTevStages];

    u8 numTexGens;
    rainfall::shader::TexGenConfig texGens[kMaxTexCoords];

    u8 numColorChans;
    rainfall::shader::ColorChanConfig colorChans[4];

    rainfall::shader::SwapTableEntry swapTable[4];

    rainfall::shader::AlphaCompareConfig alphaCompare;
    u8 alphaCompareEnabled;

    u8 fogType;
    u8 fogRangeAdj;

    u8 dstAlphaEnabled;
    u8 dstAlphaValue;

    u32 vtxAttrMask;

    u8 texFormats[kMaxTextures];
    u8 texEnabled;
    u8 texIndexedSampling;
    u8 texIndexedLinear;
    u8 texEfbLuma;
    u8 texEfbLumaAlpha;
    u8 texEfbLuma4;
    u8 texIntensity;
    u8 texIndexedMemory;
    u8 texCoordManualMask;
    u8 efbIndirectDepthMask;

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
    u8 texDebugMode;
    u8 outDebugMode;
};
} // namespace rainfall::shader

namespace rainfall::shader {

bool hasNormalTexGen(const Config* config);

u64 configHash(const Config* config);

int countTexSamplers(const Config* config);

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
