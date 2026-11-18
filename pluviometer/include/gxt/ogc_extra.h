#ifndef GXT_OGC_EXTRA_H
#define GXT_OGC_EXTRA_H

#undef GXTexFmt
typedef u8 GXCompare;
typedef u8 GXAlphaOp;
typedef u8 GXBlendMode;
typedef u8 GXBlendFactor;
typedef u8 GXLogicOp;
typedef u8 GXCullMode;
typedef u8 GXTevColorArg;
typedef u8 GXTevAlphaArg;
typedef u8 GXTevOp;
typedef u8 GXTevBias;
typedef u8 GXTevScale;
typedef u8 GXTevRegID;
typedef u32 GXTexFmt;
typedef u8 GXFogType;
typedef u8 GXPixelFmt;
typedef u8 GXZFmt16;
typedef u8 GXTexOffset;
typedef u8 GXChannelID;

typedef u8 GXVtxFmt;
typedef u8 GXCompType;
typedef u8 GXCompCnt;
typedef u8 GXTevColorChan;
typedef u8 GXIndTexBiasSel;

typedef u8 GXDiffuseFn;
typedef u8 GXSpotFn;
typedef u8 GXAttnFn;
typedef u8 GXTexWrapMode;
typedef u8 GXTexFilter;
typedef u8 GXTlutFmt;
typedef u8 GXTevMode;
typedef u8 GXTevStageID;
typedef u8 GXTevKColorSel;
typedef u8 GXTevKAlphaSel;
typedef u8 GXBool;
typedef u8 GXTexCacheSize;
typedef GXVtxDesc GXVtxDescList;
typedef GXVtxAttrFmt GXVtxAttrFmtList;
typedef u8 GXZTexOp;
typedef u8 GXClipMode;
typedef GXFogAdjTbl GXFogAdjTable;
typedef u8 GXPosNrmMtx;


#undef GXLoadLightObjImm
#define GXLoadLightObjImm GX_LoadLightObj

#undef GXInvalidateVtxCache
#define GXInvalidateVtxCache GX_InvVtxCache
#undef GXSetIndTexMtx
#define GXSetIndTexMtx GX_SetIndTexMatrix

#undef GXSetProjection
#define GXSetProjection GX_LoadProjectionMtx
#undef GXEnd
#define GXEnd() ((void)0)

#define GXMatrixIndex1u8 GX_MatrixIndex1x8
#define GXBeginDisplayList GX_BeginDispList
#define GXEndDisplayList GX_EndDispList
#define GXCallDisplayList GX_CallDispList
#define GXReadDrawSync GX_GetDrawSync
#define GXInitTexPreLoadRegion GX_InitTexPreloadRegion
#define GXPreLoadEntireTexture GX_PreloadEntireTexture
#define GXLoadTexObjPreLoaded GX_LoadTexObjPreloaded
#define GXInitTexObjFilter GX_InitTexObjFilterMode
#define GX_VA_PNMTXIDX GX_VA_PTNMTXIDX

#define GX_TEXCOORD_NULL GX_TEXCOORDNULL
#define GX_COLOR_NULL GX_COLORNULL
#define GX_LIGHT_NULL GX_LIGHTNULL
#define GX_DF_SIGN GX_DF_SIGNED
#define GX_COLOR_ZERO GX_COLORZERO
#define GX_PTIDENTITY GX_DTTIDENTITY
#define GX_PTTEXMTX0 GX_DTTMTX0
#define GX_PTTEXMTX1 GX_DTTMTX1
#define GX_TF_C4 GX_TF_CI4
#define GX_TF_C8 GX_TF_CI8

#endif
