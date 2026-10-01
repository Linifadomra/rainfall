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

#if defined(_MSC_VER)
#  define GXCOLOR_ALIGN __declspec(align(4))
#else
#  define GXCOLOR_ALIGN __attribute__((aligned(4)))
#endif

typedef struct GXCOLOR_ALIGN _GXColor {
    u8 r, g, b, a;
} GXColor;

#undef GXCOLOR_ALIGN

#ifndef GXCOLOR_AS_U32
#define GXCOLOR_AS_U32(c) (*(u32*)&(c))
#endif

#ifndef RGBA_TO_U32
#define RGBA_TO_U32(r, g, b, a) (((u32)(r) << 24) | ((u32)(g) << 16) | ((u32)(b) << 8) | (u32)(a))
#endif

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
    union {
        u16 r[10];
        u16 fogVals[10];
    };
} GXFogAdjTable;

#ifndef GX_FIFO_CMD_LOAD_XF_REG
#define GX_FIFO_CMD_LOAD_XF_REG GX_CMD_LOAD_XF_REG
#endif

#ifndef GX_FIFO_CMD_LOAD_BP_REG
#define GX_FIFO_CMD_LOAD_BP_REG GX_CMD_LOAD_BP_REG
#endif

#ifndef GX_FIFO_CMD_LOAD_CP_REG
#define GX_FIFO_CMD_LOAD_CP_REG GX_CMD_LOAD_CP_REG
#endif

#ifndef GX_FIFO_CMD_LOAD_INDX_A
#define GX_FIFO_CMD_LOAD_INDX_A GX_CMD_LOAD_INDX_A
#endif

#ifndef GX_FIFO_CMD_LOAD_INDX_B
#define GX_FIFO_CMD_LOAD_INDX_B GX_CMD_LOAD_INDX_B
#endif

#ifndef GX_FIFO_CMD_LOAD_INDX_C
#define GX_FIFO_CMD_LOAD_INDX_C GX_CMD_LOAD_INDX_C
#endif

#ifndef GX_FIFO_CMD_LOAD_INDX_D
#define GX_FIFO_CMD_LOAD_INDX_D GX_CMD_LOAD_INDX_D
#endif

typedef struct _GXVtxDescList {
    union {
        GXAttr attr;
        GXAttr mAttr;
    };
    union {
        GXAttrType type;
        GXAttrType mType;
    };
} GXVtxDescList;

typedef struct _GXVtxAttrFmtList {
    union {
        GXAttr attr;
        GXAttr mAttr;
    };
    union {
        GXCompCnt cnt;
        GXCompCnt mCount;
        GXCompCnt count;
    };
    union {
        GXCompType type;
        GXCompType mType;
    };
    union {
        u8 frac;
        u8 mFrac;
    };
} GXVtxAttrFmtList;

typedef struct {
    u8 pad[128];
} GXFifoObj;

#ifdef __cplusplus
}
#endif

#endif
