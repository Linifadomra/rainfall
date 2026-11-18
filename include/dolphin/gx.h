#ifndef PC_DOLPHIN_GX_H
#define PC_DOLPHIN_GX_H

#ifndef _DOLPHIN_GX_H_
#define _DOLPHIN_GX_H_
#endif

#include "rainfall/render/gx_internal/export.h"

// Ensure mtx.h is included for Mtx type used in GX functions
#include "dolphin/mtx.h"

#include "dolphin/gx/GXEnum.h"
#include "dolphin/gx/GXStruct.h"
#include "dolphin/gx/GXCommandList.h"
#include "dolphin/gx/GXPixel.h"
#include "dolphin/gx/GXFifo.h"
#include "dolphin/gx/GXVert.h"
#include "dolphin/gx/GXFrameBuffer.h"
#include "dolphin/gx/GXDispList.h"
#include "dolphin/gx/GXGeometry.h"
#include "dolphin/gx/GXPriv.h"
#include "dolphin/gx/GXPerf.h"
#include "dolphin/gx/GXBump.h"

#include <stdarg.h>

#ifdef __cplusplus
extern "C" {
#endif

extern GXRenderModeObj GXNtsc480Int;
GXLIB_API extern GXRenderModeObj GXNtsc480IntDf;
GXLIB_API extern GXRenderModeObj GXNtsc480Prog;
extern GXRenderModeObj GXPal528Int;
extern GXRenderModeObj GXPal528IntDf;
extern GXRenderModeObj GXMpal480Int;
extern GXRenderModeObj GXMpal480IntDf;

GXFifoObj* GXInit(void* base, u32 size);
void GXAbortFrame(void);

void GXSetProjection(const Mtx44 proj, GXProjectionType type);
void GXSetProjectionv(const f32* proj);
void GXLoadPosMtxImm(const Mtx mtx, u32 id);
void GXLoadNrmMtxImm(const Mtx mtx, u32 id);
void GXLoadTexMtxImm(const Mtx mtx, u32 id, GXTexMtxType type);
void GXSetCurrentMtx(u32 id);
void GXSetViewport(f32 left, f32 top, f32 width, f32 height, f32 near, f32 far);
void GXSetViewportJitter(f32 left, f32 top, f32 width, f32 height, f32 near, f32 far, u32 field);
void GXGetViewportv(f32* viewport);
void GXGetProjectionv(f32* proj);
void GXProject(f32 x, f32 y, f32 z, const f32 mtx[3][4], const f32* pm, const f32* vp, f32* sx, f32* sy, f32* sz);
void GXSetScissor(u32 left, u32 top, u32 width, u32 height);
void GXGetScissor(u32* left, u32* top, u32* width, u32* height);
void GXSetScissorBoxOffset(s32 x, s32 y);
void GXSetClipMode(GXClipMode mode);

void GXSetNumTevStages(u8 num);
void GXSetTevOrder(GXTevStageID stage, GXTexCoordID coord, GXTexMapID map, GXChannelID color);
void GXSetTevOp(GXTevStageID stage, GXTevMode mode);
void GXSetTevColorIn(GXTevStageID stage, GXTevColorArg a, GXTevColorArg b, GXTevColorArg c, GXTevColorArg d);
void GXSetTevAlphaIn(GXTevStageID stage, GXTevAlphaArg a, GXTevAlphaArg b, GXTevAlphaArg c, GXTevAlphaArg d);
void GXSetTevColorOp(GXTevStageID stage, GXTevOp op, GXTevBias bias, GXTevScale scale, GXBool clamp, GXTevRegID out);
void GXSetTevAlphaOp(GXTevStageID stage, GXTevOp op, GXTevBias bias, GXTevScale scale, GXBool clamp, GXTevRegID out);
void GXSetTevColor(GXTevRegID reg, GXColor color);
void GXSetTevColorS10(GXTevRegID reg, GXColorS10 color);
void GXSetTevKColor(GXTevKColorID reg, GXColor color);
void GXSetTevKColorSel(GXTevStageID stage, GXTevKColorSel sel);
void GXSetTevKAlphaSel(GXTevStageID stage, GXTevKAlphaSel sel);
void GXSetTevSwapMode(GXTevStageID stage, GXTevSwapSel ras, GXTevSwapSel tex);
void GXSetTevSwapModeTable(GXTevSwapSel id, GXTevColorChan r, GXTevColorChan g, GXTevColorChan b, GXTevColorChan a);
void GXSetAlphaCompare(GXCompare comp0, u8 ref0, GXAlphaOp op, GXCompare comp1, u8 ref1);
void GXSetZCompLoc(GXBool before);

void GXSetBlendMode(GXBlendMode type, GXBlendFactor src, GXBlendFactor dst, GXLogicOp op);
void GXSetColorUpdate(GXBool update);
void GXSetAlphaUpdate(GXBool update);
void GXSetZMode(GXBool enable, GXCompare func, GXBool update);
void GXPeekZ(u16 x, u16 y, u32* z);
void GXPokeZ(u16 x, u16 y, u32 z);
// TODO: stub, no GXPeekARGB implementation yet
void GXPeekARGB(u16 x, u16 y, u32* color);
void GXSetDither(GXBool enable);
void GXSetDstAlpha(GXBool enable, u8 alpha);
void GXSetPixelFmt(GXPixelFmt fmt, GXZFmt16 z16);
void GXSetFieldMask(GXBool odd, GXBool even);
void GXSetFieldMode(GXBool field, GXBool halfAspect);
void GXSetCopyClear(GXColor color, u32 z);

void GXSetCullMode(GXCullMode mode);
void GXGetCullMode(GXCullMode* mode);
void GXSetCoPlanar(GXBool enable);

void GXSetMisc(GXMiscToken token, u32 val);

void GXClearVtxDesc(void);
void GXSetVtxAttrFmt(GXVtxFmt fmt, GXAttr attr, GXCompCnt cnt, GXCompType type, u8 frac);
void GXSetVtxAttrFmtv(GXVtxFmt vtxfmt, const GXVtxAttrFmtList* list);
void GXSetNumChans(u8 num);
void GXSetChanCtrl(GXChannelID channel, GXBool enable, GXColorSrc amb, GXColorSrc mat, u32 lights, GXDiffuseFn diff, GXAttnFn attn);
void GXSetChanAmbColor(GXChannelID channel, GXColor color);
void GXSetChanMatColor(GXChannelID channel, GXColor color);
void GXSetNumTexGens(u8 num);
void GXInvalidateVtxCache(void);
void GXSetLineWidth(u8 width, GXTexOffset offset);
void GXSetPointSize(u8 size, GXTexOffset offset);

void GXInitTexObj(GXTexObj* obj, const void* data, u16 width, u16 height, GXTexFmt fmt, GXTexWrapMode wrapS, GXTexWrapMode wrapT, GXBool mipmap);
void GXInitTexObjCI(GXTexObj* obj, const void* data, u16 width, u16 height, GXCITexFmt fmt, GXTexWrapMode wrapS, GXTexWrapMode wrapT, GXBool mipmap, u32 tlut);
void GXInitTexObjLOD(GXTexObj* obj, GXTexFilter minFilt, GXTexFilter magFilt, f32 minLod, f32 maxLod, f32 lodBias, GXBool biasClamp, GXBool edgeLod, GXAnisotropy maxAniso);
void GXInitTexObjFilterMode(GXTexObj* obj, GXTexFilter minFilt, GXTexFilter magFilt);
void GXLoadTexObj(const GXTexObj* obj, GXTexMapID id);
void GXInitTlutObj(GXTlutObj* obj, const void* data, GXTlutFmt fmt, u16 entries);
void GXLoadTlut(const GXTlutObj* obj, u32 id);
void GXInvalidateTexAll(void);
u32 GXGetTexBufferSize(u16 width, u16 height, u32 fmt, GXBool mipmap, u8 maxLod);
u16 GXGetTexObjWidth(const GXTexObj* obj);
u16 GXGetTexObjHeight(const GXTexObj* obj);
GXTexWrapMode GXGetTexObjWrapS(const GXTexObj* obj);
GXTexWrapMode GXGetTexObjWrapT(const GXTexObj* obj);
u32 GXGetTexObjTlut(const GXTexObj* obj);
GXTexFmt GXGetTexObjFmt(const GXTexObj* obj);
GXBool GXGetTexObjMipMap(const GXTexObj* obj);
void GXGetTexObjAll(const GXTexObj* obj, void** image_ptr, u16* width, u16* height, GXTexFmt* format, GXTexWrapMode* wrap_s, GXTexWrapMode* wrap_t, GXBool* mipmap);
void GXGetTexObjLODAll(const GXTexObj* obj, GXTexFilter* min_filt, GXTexFilter* mag_filt, f32* min_lod, f32* max_lod, f32* lod_bias, GXBool* bias_clamp, GXBool* do_edge_lod, GXAnisotropy* max_aniso);
void GXSetTexCoordScaleManually(GXTexCoordID texCoordID, GXBool enable, u16 s, u16 t);
void GXSetTexCopySrc(u16 left, u16 top, u16 width, u16 height);
void GXSetTexCopyDst(u16 width, u16 height, GXTexFmt fmt, GXBool mipmap);
void rfGXSetTexCopySoftBlur(GXBool enable);
void GXCopyTex(void* dest, GXBool clear);

void GXInitLightAttn(GXLightObj* obj, f32 aa, f32 ab, f32 ac, f32 ka, f32 kb, f32 kc);
void GXInitLightAttnA(GXLightObj* obj, f32 a0, f32 a1, f32 a2);
void GXInitLightAttnK(GXLightObj* obj, f32 k0, f32 k1, f32 k2);
void GXInitLightSpot(GXLightObj* obj, f32 angle, GXSpotFn fn);
void GXInitLightDistAttn(GXLightObj* obj, f32 dist, f32 brightness, GXDistAttnFn fn);
void GXInitLightPos(GXLightObj* obj, f32 x, f32 y, f32 z);
void GXInitLightDir(GXLightObj* obj, f32 x, f32 y, f32 z);
void GXInitLightColor(GXLightObj* obj, GXColor color);
void GXLoadLightObjImm(const GXLightObj* obj, GXLightID id);

void GXBeginDisplayList(void* list, u32 size);
u32 GXEndDisplayList(void);
void GXCallDisplayList(const void* list, u32 size);
void GXCallDisplayListFast(const void* list, u32 nbytes, void** cachePtr, u32* cacheGen);

void GXSetCopyFilter(GXBool aa, const u8 sample[12][2], GXBool vf, const u8 vfilter[7]);
void GXSetDispCopyGamma(GXGamma gamma);
void GXSetDispCopyFrame2Field(GXCopyMode mode);
void GXSetDispCopySrc(u16 left, u16 top, u16 width, u16 height);
void GXSetDispCopyDst(u16 width, u16 height);
void GXSetDispCopyYScale(f32 scale);
void GXCopyDisp(void* dest, GXBool clear);
void GXSetFog(GXFogType type, f32 startZ, f32 endZ, f32 nearZ, f32 farZ, GXColor color);
void GXSetFogRangeAdj(GXBool enable, u16 center, const GXFogAdjTable* table);
void GXInitFogAdjTable(GXFogAdjTable* table, u16 width, const Mtx44 proj);
void GXSetFogColor(GXColor color);

// Performance/Timing
void GXDrawDone(void);
void GXSetDrawDone(void);
void GXWaitDrawDone(void);
void GXPixModeSync(void);
void GXTexModeSync(void);
void GXPokeAlphaMode(GXCompare comp, u8 ref);
void GXPokeAlphaRead(GXAlphaReadMode mode);
void GXPokeAlphaUpdate(GXBool enable);
void GXPokeBlendMode(GXBlendMode mode, GXBlendFactor src, GXBlendFactor dst, GXLogicOp op);
void GXPokeColorUpdate(GXBool enable);
void GXPokeDstAlpha(GXBool enable, u8 alpha);
void GXPokeDither(GXBool enable);
void GXPokeZMode(GXBool enable, GXCompare comp, GXBool update);

void (*GXSetDrawSyncCallback(void (*cb)(u16)))(u16);
typedef void (*GXDrawDoneCallback)(void);
GXDrawDoneCallback GXSetDrawDoneCallback(GXDrawDoneCallback cb);
void GXSetDrawSync(u16 token);
u16 GXGetDrawSync(void);
void GXFlush(void);
GXFifoObj* GXGetCPUFifo(void);
GXFifoObj* GXGetGPFifo(void);
void GXSetCPUFifo(GXFifoObj* fifo);
void GXSetGPFifo(GXFifoObj* fifo);
void GXInitFifoBase(GXFifoObj* fifo, void* base, u32 size);
void GXInitFifoPtrs(GXFifoObj* fifo, void* read, void* write);
void GXGetFifoPtrs(GXFifoObj* fifo, void** read, void** write);
void GXSaveCPUFifo(GXFifoObj* fifo);
void __GXAbortWaitPECopyDone(void);

void GXBegin(GXPrimitive prim, GXVtxFmt fmt, u16 nverts);
void GXEnd(void);

void GXSetGPMetric(GXPerf0 p0, GXPerf1 p1);
void GXClearGPMetric(void);
void GXReadGPMetric(u32* cnt0, u32* cnt1);
void GXReadXfRasMetric(u32* xfWait, u32* xfRas, u32* xfClk, u32* rasClk);

f32 GXGetYScaleFactor(u16 efbHeight, u16 xfbHeight);
u16 GXGetNumXfbLines(u16 efbHeight, f32 yScale);
void GXSetCopyClamp(GXClamp clamp);
void GXSetZTexture(GXZTexOp op, GXTexFmt fmt, u32 bias);

void GXClearBoundingBox(void);
void GXDrawCube(void);
void GXDrawCylinder(u8 numEdges);
void GXDrawDodeca(void);
void GXDrawIcosahedron(void);
void GXDrawOctahedron(void);
void GXDrawSphere(u8 numMajor, u8 numMinor);
void GXDrawSphere1(u8 depth);
void GXDrawTorus(f32 rc, u8 numc, u8 numt);
u32  GXGenNormalTable(u8 depth, f32* table);
void* GXGetTexObjUserData(const GXTexObj* obj);
void GXInitSpecularDir(GXLightObj* lt_obj, f32 nx, f32 ny, f32 nz);
void GXInitSpecularDirHA(GXLightObj* lt_obj, f32 nx, f32 ny, f32 nz, f32 hx, f32 hy, f32 hz);
void GXInitTexCacheRegion(GXTexRegion* region, u8 is_32b_mipmap, u32 tmem_even, GXTexCacheSize size_even, u32 tmem_odd, GXTexCacheSize size_odd);
void GXInitTexObjBiasClamp(GXTexObj* obj, u8 bias_clamp);
void GXInitTexObjData(GXTexObj* obj, void* image_ptr);
void GXInitTexObjEdgeLOD(GXTexObj* obj, u8 do_edge_lod);
void GXInitTexObjFilter(GXTexObj* obj, GXTexFilter min_filt, GXTexFilter mag_filt);
void GXInitTexObjLODBias(GXTexObj* obj, f32 lod_bias);
void GXInitTexObjMaxAniso(GXTexObj* obj, GXAnisotropy max_aniso);
void GXInitTexObjMaxLOD(GXTexObj* obj, f32 max_lod);
void GXInitTexObjMinLOD(GXTexObj* obj, f32 min_lod);
void GXInitTexObjTlut(GXTexObj* obj, u32 tlut_name);
void GXInitTexObjUserData(GXTexObj* obj, void* user_data);
void GXInitTexObjWrapMode(GXTexObj* obj, GXTexWrapMode s, GXTexWrapMode t);
void GXInitTexPreLoadRegion(GXTexRegion* region, u32 tmem_even, u32 size_even, u32 tmem_odd, u32 size_odd);
void GXInitTlutRegion(GXTlutRegion* region, u32 tmem_addr, GXTlutSize tlut_size);
void GXInvalidateTexRegion(GXTexRegion* region);
void GXLoadLightObjIndx(u32 lt_obj_indx, GXLightID light);
void GXLoadNrmMtxImm3x3(const f32 mtx[3][3], u32 id);
void GXLoadNrmMtxIndx3x3(u16 mtx_indx, u32 id);
void GXLoadPosMtxIndx(u16 mtx_indx, u32 id);
void GXLoadTexMtxIndx(u16 mtx_indx, u32 id, GXTexMtxType type);
void GXLoadTexObjPreLoaded(GXTexObj* obj, GXTexRegion* region, GXTexMapID id);
void GXPreLoadEntireTexture(GXTexObj* tex_obj, GXTexRegion* region);
void GXReadBoundingBox(u16* left, u16* top, u16* right, u16* bottom);
u16  GXReadDrawSync(void);
void GXResetWriteGatherPipe(void);
void GXSetAlphaReadMode(GXAlphaReadMode mode);
void GXSetArrayImmutable_PC(GXBool immutable);
void GXSetArrayNativeEndian_PC(GXBool native);
void GXSetTevClampMode(void);
void GXSetTevIndBumpST(GXTevStageID tev_stage, GXIndTexStageID ind_stage, GXIndTexMtxID matrix_sel);
void GXSetTevIndBumpXYZ(GXTevStageID tev_stage, GXIndTexStageID ind_stage, GXIndTexMtxID matrix_sel);
void GXSetTevIndRepeat(GXTevStageID tev_stage);
void GXSetTexCoordBias(GXTexCoordID coord, u8 s_enable, u8 t_enable);
void GXSetTexCoordCylWrap(GXTexCoordID coord, u8 s_enable, u8 t_enable);
void GXSetZScaleOffset(f32 scale, f32 offset);

#ifdef __cplusplus
}
#endif

#endif
