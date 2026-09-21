#ifndef PC_GX_STRUCT_H
#define PC_GX_STRUCT_H

#ifndef _DOLPHIN_GX_GXSTRUCT_H_
#define _DOLPHIN_GX_GXSTRUCT_H_
#endif

#include "dolphin/types.h"
#include "dolphin/mtx.h"
#include "dolphin/gx/GXEnum.h"
#include "dolphin/vi/vitypes.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct _GXRenderModeObj {
    VITVMode viTVmode;
    u16 fbWidth;
    u16 efbHeight;
    u16 xfbHeight;
    u16 viXOrigin;
    u16 viYOrigin;
    u16 viWidth;
    u16 viHeight;
    VIXFBMode xFBmode;
    u8 field_rendering;
    u8 aa;
    u8 sample_pattern[12][2];
    u8 vfilter[7];
} GXRenderModeObj;

typedef struct _GXColor {
    u8 r, g, b, a;
} GXColor;

typedef struct _GXColorS10 {
    s16 r, g, b, a;
} GXColorS10;

typedef struct _GXTexObj {
    u32 dummy[16];
} GXTexObj;

typedef struct _GXLightObj {
    f32 posX, posY, posZ;
    f32 dirX, dirY, dirZ;
    GXColor color;
    f32 a0, a1, a2;
    f32 k0, k1, k2;
    f32 cutoff;
    u8 spotFn;
    f32 refDist;
    f32 refBr;
    u8 distFn;
    u8 pad[3];
} GXLightObj;

typedef struct _GXTexRegion {
    u32 dummy[4];
} GXTexRegion;

typedef struct _GXTlutObj {
    u32 dummy[4];
} GXTlutObj;

typedef struct _GXTlutRegion {
    u32 dummy[4];
} GXTlutRegion;

typedef struct _GXFogAdjTable {
    u16 r[10];
} GXFogAdjTable;

typedef struct _GXVtxDescList {
    GXAttr attr;
    GXAttrType type;
} GXVtxDescList;

typedef struct _GXVtxAttrFmtList {
    GXAttr attr;
    GXCompCnt cnt;
    GXCompType type;
    u8 frac;
} GXVtxAttrFmtList;

typedef struct {
    u8 pad[128];
} GXFifoObj;

#ifdef __cplusplus
}
#endif

#endif
