#pragma once

#ifndef RAINFALL_ETC1_TRANSCODE_C3D_H
#define RAINFALL_ETC1_TRANSCODE_C3D_H

#include "dolphin/types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum RFPicaTexFormat {
    RF_PICA_L8 = 0,
    RF_PICA_LA8,
    RF_PICA_RGB565,
    RF_PICA_RGBA4,
    RF_PICA_RGBA8,
    RF_PICA_ETC1,
    RF_PICA_ETC1A4,
    RF_PICA_LA4,
    RF_PICA_L4
} RFPicaTexFormat;

RFPicaTexFormat rfPicaSelectFormat(u8 gxFormat, const u8* rgba,
                                   u32 texelCount, int uiQuality);

u32 rfPicaTiledByteSize(RFPicaTexFormat fmt, u16 potW, u16 potH);

int rfPicaFormatHasAlpha(RFPicaTexFormat fmt);

u64 rfEtc1EncodeBlockIndividual(const u8* blockRGBA);

void rfEtc1EncodeImage(const u8* rgba, u16 srcW, u16 srcH,
                       u16 potW, u16 potH, int withAlpha, u8* out);

void rfPicaPackNative(const u8* rgba, u16 srcW, u16 srcH,
                      u16 potW, u16 potH, RFPicaTexFormat fmt, u8* out);

void rfPicaBuildTiled(const u8* rgba, u16 srcW, u16 srcH,
                      u16 potW, u16 potH, RFPicaTexFormat fmt, u8* out);

u32 rfPicaHashDecoded(const u8* rgba, u16 srcW, u16 srcH,
                      u8 gxFormat, RFPicaTexFormat picaFmt);

int rfPicaHalfResDims(u16 w, u16 h, u16* outW, u16* outH);

void rfPicaDownscaleRGBA8(const u8* src, u16 srcW, u16 srcH,
                          u8* dst, u16 dstW, u16 dstH);

#define RF_C3D_TEX_MIN_DIM 8u
#define RF_C3D_TEX_MAX_DIM 1024u

#define RF_C3D_TEX_LADDER_STEPS 3

typedef struct RFC3DTexturePlan {
    u16 srcW;
    u16 srcH;
    u16 potW;
    u16 potH;
    u8  fmt;
    u8  hasAlpha;
    u8  halfRes;
    u8  ladderStep;
    u32 byteSize;
    f32 uScale;
    f32 vScale;
} RFC3DTexturePlan;

u16 rfPicaPotDim(u16 v);

bool rfC3DTexturePlanBuild(u16 width, u16 height, const u8* rgba,
                           u8 gxFormat, int dynamic, int halfRes,
                           RFC3DTexturePlan* out);

bool rfC3DTexturePlanDowngrade(RFC3DTexturePlan* plan, const u8* rgba);

#ifdef __cplusplus
}
#endif

#ifdef __3DS__
struct RFC3DTexture;
RFC3DTexture* rfC3DCreateTextureFmt(u16 width, u16 height, const u8* rgbaData,
                                    int numLevels, u8 gxFormat, u8 dynamic);
RFC3DTexture* rfC3DCreateTextureLadder(u16 width, u16 height, const u8* rgbaData,
                                       const RFC3DTexturePlan* initialPlan,
                                       u8 gxFormat);
#endif

#endif
