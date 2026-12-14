#include "rainfall/render/gx_internal/device.hpp"

using rainfall::gx::getDevice;

extern "C" {

void GXSetZMode(GXBool compare_enable, GXCompare func, GXBool update_enable) {
    getDevice().GXSetZMode(compare_enable, func, update_enable);
}

void GXSetZCompLoc(GXBool before_tex) {
    getDevice().GXSetZCompLoc(before_tex);
}

void GXSetBlendMode(GXBlendMode type, GXBlendFactor src_factor, GXBlendFactor dst_factor, GXLogicOp op) {
    getDevice().GXSetBlendMode(type, src_factor, dst_factor, op);
}

void GXSetColorUpdate(GXBool update_enable) {
    getDevice().GXSetColorUpdate(update_enable);
}

void GXSetAlphaUpdate(GXBool update_enable) {
    getDevice().GXSetAlphaUpdate(update_enable);
}

void GXSetDstAlpha(GXBool enable, u8 alpha) {
    getDevice().GXSetDstAlpha(enable, alpha);
}

void GXSetDither(GXBool dither) {
    getDevice().GXSetDither(dither);
}

void GXSetPixelFmt(GXPixelFmt pix_fmt, GXZFmt16 z_fmt) {
    getDevice().GXSetPixelFmt(pix_fmt, z_fmt);
}

void GXSetFieldMask(GXBool odd_mask, GXBool even_mask) {
    getDevice().GXSetFieldMask(odd_mask, even_mask);
}

void GXSetFieldMode(GXBool field_mode, GXBool half_aspect_ratio) {
    getDevice().GXSetFieldMode(field_mode, half_aspect_ratio);
}

void GXSetCoPlanar(GXBool enable) {
    getDevice().GXSetCoPlanar(enable);
}

void GXSetCullMode(GXCullMode mode) {
    getDevice().GXSetCullMode(mode);
}

void GXGetCullMode(GXCullMode* mode) {
    if (mode) {
        *mode = getDevice().GXGetCullMode();
    }
}

void GXSetCopyFilter(GXBool aa, const u8 sample_pattern[12][2], GXBool vf, const u8 vfilter[7]) {
    getDevice().GXSetCopyFilter(aa, sample_pattern, vf, vfilter);
}

void GXSetTexCopySrc(u16 left, u16 top, u16 wd, u16 ht) {
    getDevice().GXSetTexCopySrc(left, top, wd, ht);
}

void GXSetTexCopyDst(u16 wd, u16 ht, GXTexFmt fmt, GXBool mipmap) {
    getDevice().GXSetTexCopyDst(wd, ht, fmt, mipmap);
}

void GXSetDispCopySrc(u16 left, u16 top, u16 wd, u16 ht) {
    getDevice().GXSetDispCopySrc(left, top, wd, ht);
}

void GXSetDispCopyDst(u16 wd, u16 ht) {
    getDevice().GXSetDispCopyDst(wd, ht);
}

void GXSetDispCopyFrame2Field(GXCopyMode mode) {
    getDevice().GXSetDispCopyFrame2Field(mode);
}

void GXSetCopyClamp(GXClamp clamp) {
    getDevice().GXSetCopyClamp(clamp);
}

void GXSetDispCopyYScale(f32 vscale) {
    getDevice().GXSetDispCopyYScale(vscale);
}

void GXSetCopyClear(GXColor clear_clr, u32 clear_z) {
    getDevice().GXSetCopyClear(clear_clr, clear_z);
}

void GXSetDispCopyGamma(GXGamma gamma) {
    getDevice().GXSetDispCopyGamma(gamma);
}

void GXCopyDisp(void* dest, GXBool clear) {
    getDevice().GXCopyDisp(dest, clear);
}

void GXCopyTex(void* dest, GXBool clear) {
    getDevice().GXCopyTex(dest, clear);
}

void GXClearBoundingBox(void) {
    getDevice().GXClearBoundingBox();
}

void GXReadBoundingBox(u16* left, u16* top, u16* right, u16* bottom) {
    getDevice().GXReadBoundingBox(left, top, right, bottom);
}

u16 GXGetNumXfbLines(u16 efbHeight, f32 yScale) {
    return getDevice().GXGetNumXfbLines(efbHeight, yScale);
}

f32 GXGetYScaleFactor(u16 efbHeight, u16 xfbHeight) {
    return getDevice().GXGetYScaleFactor(efbHeight, xfbHeight);
}

void GXAdjustForOverscan(const GXRenderModeObj* rmin, GXRenderModeObj* rmout, u16 hor, u16 ver) {
    getDevice().GXAdjustForOverscan(rmin, rmout, hor, ver);
}

void GXSetVtxDesc(GXAttr attr, GXAttrType type) {
    getDevice().GXSetVtxDesc(attr, type);
}

void GXSetVtxDescv(const GXVtxDescList* attrPtr) {
    getDevice().GXSetVtxDescv(attrPtr);
}

void GXClearVtxDesc(void) {
    getDevice().GXClearVtxDesc();
}

void GXSetVtxAttrFmt(GXVtxFmt vtxfmt, GXAttr attr, GXCompCnt cnt, GXCompType type, u8 frac) {
    getDevice().GXSetVtxAttrFmt(vtxfmt, attr, cnt, type, frac);
}

void GXSetVtxAttrFmtv(GXVtxFmt vtxfmt, const GXVtxAttrFmtList* list) {
    getDevice().GXSetVtxAttrFmtv(vtxfmt, list);
}

void GXSetArray(GXAttr attr, const void* data, u8 stride) {
    getDevice().GXSetArray(attr, data, stride);
}

void GXSetArrayNativeEndian_PC(GXBool native) {
    getDevice().GXSetArrayNativeEndian_PC(native);
}

void GXSetArrayImmutable_PC(GXBool immutable) {
    getDevice().GXSetArrayImmutable_PC(immutable);
}

void GXInvalidateVtxCache(void) {
    getDevice().GXInvalidateVtxCache();
}

void GXSetTexCoordGen2(GXTexCoordID dst_coord, GXTexGenType func, GXTexGenSrc src_param, u32 mtx, GXBool normalize, u32 pt_texmtx) {
    getDevice().GXSetTexCoordGen2(dst_coord, func, src_param, mtx, normalize, pt_texmtx);
}

void GXSetNumTexGens(u8 nTexGens) {
    getDevice().GXSetNumTexGens(nTexGens);
}

void GXSetLineWidth(u8 width, GXTexOffset texOffsets) {
    getDevice().GXSetLineWidth(width, texOffsets);
}

void GXSetPointSize(u8 pointSize, GXTexOffset texOffsets) {
    getDevice().GXSetPointSize(pointSize, texOffsets);
}

void GXEnableTexOffsets(GXTexCoordID coord, u8 line_enable, u8 point_enable) {
    getDevice().GXEnableTexOffsets(coord, line_enable, point_enable);
}

u32 GXGetTexBufferSize(u16 width, u16 height, u32 format, u8 mipmap, u8 max_lod) {
    return getDevice().GXGetTexBufferSize(width, height, format, mipmap, max_lod);
}

void GXSetProjection(const f32 mtx[4][4], GXProjectionType type) {
    getDevice().GXSetProjection(mtx, type);
}

void GXSetProjectionv(const f32* ptr) {
    getDevice().GXSetProjectionv(ptr);
}

void GXGetProjectionv(f32* proj) {
    getDevice().GXGetProjectionv(proj);
}

void GXLoadPosMtxImm(const f32 mtx[3][4], u32 id) {
    getDevice().GXLoadPosMtxImm(mtx, id);
}

void GXLoadPosMtxIndx(u16 mtx_indx, u32 id) {
    getDevice().GXLoadPosMtxIndx(mtx_indx, id);
}

void GXLoadNrmMtxImm(const f32 mtx[3][4], u32 id) {
    getDevice().GXLoadNrmMtxImm(mtx, id);
}

void GXLoadNrmMtxImm3x3(const f32 mtx[3][3], u32 id) {
    getDevice().GXLoadNrmMtxImm3x3(mtx, id);
}

void GXLoadNrmMtxIndx3x3(u16 mtx_indx, u32 id) {
    getDevice().GXLoadNrmMtxIndx3x3(mtx_indx, id);
}

void GXSetCurrentMtx(u32 id) {
    getDevice().GXSetCurrentMtx(id);
}

void GXLoadTexMtxImm(const f32 mtx[][4], u32 id, GXTexMtxType type) {
    getDevice().GXLoadTexMtxImm(mtx, id, type);
}

void GXLoadTexMtxIndx(u16 mtx_indx, u32 id, GXTexMtxType type) {
    getDevice().GXLoadTexMtxIndx(mtx_indx, id, type);
}

void GXSetViewport(f32 left, f32 top, f32 wd, f32 ht, f32 nearz, f32 farz) {
    getDevice().GXSetViewport(left, top, wd, ht, nearz, farz);
}

void GXSetViewportJitter(f32 left, f32 top, f32 wd, f32 ht, f32 nearz, f32 farz, u32 field) {
    getDevice().GXSetViewportJitter(left, top, wd, ht, nearz, farz, field);
}

void GXGetViewportv(f32* viewport) {
    getDevice().GXGetViewportv(viewport);
}

void GXSetScissor(u32 left, u32 top, u32 wd, u32 ht) {
    getDevice().GXSetScissor(left, top, wd, ht);
}

void GXGetScissor(u32* left, u32* top, u32* width, u32* height) {
    getDevice().GXGetScissor(left, top, width, height);
}

void GXSetScissorBoxOffset(s32 x_off, s32 y_off) {
    getDevice().GXSetScissorBoxOffset(x_off, y_off);
}

void GXSetClipMode(GXClipMode mode) {
    getDevice().GXSetClipMode(mode);
}

void GXSetZScaleOffset(f32 scale, f32 offset) {
    getDevice().GXSetZScaleOffset(scale, offset);
}

void GXProject(f32 x, f32 y, f32 z, const f32 mtx[3][4], const f32* pm, const f32* vp, f32* sx, f32* sy, f32* sz) {
    getDevice().GXProject(x, y, z, mtx, pm, vp, sx, sy, sz);
}

void GXSetNumChans(u8 nChans) {
    getDevice().GXSetNumChans(nChans);
}

void GXSetChanCtrl(GXChannelID chan, GXBool enable, GXColorSrc amb_src, GXColorSrc mat_src, u32 light_mask, GXDiffuseFn diff_fn, GXAttnFn attn_fn) {
    getDevice().GXSetChanCtrl(chan, enable, amb_src, mat_src, light_mask, diff_fn, attn_fn);
}

void GXSetChanAmbColor(GXChannelID chan, GXColor amb_color) {
    getDevice().GXSetChanAmbColor(chan, amb_color);
}

void GXSetChanMatColor(GXChannelID chan, GXColor mat_color) {
    getDevice().GXSetChanMatColor(chan, mat_color);
}

void GXInitLightAttn(GXLightObj* lt_obj, f32 a0, f32 a1, f32 a2, f32 k0, f32 k1, f32 k2) {
    getDevice().GXInitLightAttn(lt_obj, a0, a1, a2, k0, k1, k2);
}

void GXInitLightAttnA(GXLightObj* lt_obj, f32 a0, f32 a1, f32 a2) {
    getDevice().GXInitLightAttnA(lt_obj, a0, a1, a2);
}

void GXInitLightAttnK(GXLightObj* lt_obj, f32 k0, f32 k1, f32 k2) {
    getDevice().GXInitLightAttnK(lt_obj, k0, k1, k2);
}

void GXInitLightSpot(GXLightObj* lt_obj, f32 cutoff, GXSpotFn spot_func) {
    getDevice().GXInitLightSpot(lt_obj, cutoff, spot_func);
}

void GXInitLightDistAttn(GXLightObj* lt_obj, f32 ref_dist, f32 ref_br, GXDistAttnFn dist_func) {
    getDevice().GXInitLightDistAttn(lt_obj, ref_dist, ref_br, dist_func);
}

void GXInitLightPos(GXLightObj* lt_obj, f32 x, f32 y, f32 z) {
    getDevice().GXInitLightPos(lt_obj, x, y, z);
}

void GXInitLightDir(GXLightObj* lt_obj, f32 nx, f32 ny, f32 nz) {
    getDevice().GXInitLightDir(lt_obj, nx, ny, nz);
}

void GXInitSpecularDir(GXLightObj* lt_obj, f32 nx, f32 ny, f32 nz) {
    getDevice().GXInitSpecularDir(lt_obj, nx, ny, nz);
}

void GXInitSpecularDirHA(GXLightObj* lt_obj, f32 nx, f32 ny, f32 nz, f32 hx, f32 hy, f32 hz) {
    getDevice().GXInitSpecularDirHA(lt_obj, nx, ny, nz, hx, hy, hz);
}

void GXInitLightColor(GXLightObj* lt_obj, GXColor color) {
    getDevice().GXInitLightColor(lt_obj, color);
}

void GXLoadLightObjImm(const GXLightObj* lt_obj, GXLightID light) {
    getDevice().GXLoadLightObjImm(lt_obj, light);
}

void GXLoadLightObjIndx(u32 lt_obj_indx, GXLightID light) {
    getDevice().GXLoadLightObjIndx(lt_obj_indx, light);
}

void GXSetFog(GXFogType type, f32 startz, f32 endz, f32 nearz, f32 farz, GXColor color) {
    getDevice().GXSetFog(type, startz, endz, nearz, farz, color);
}

void GXSetFogColor(GXColor color) {
    getDevice().GXSetFogColor(color);
}

void GXInitFogAdjTable(GXFogAdjTable* table, u16 width, const f32 projmtx[4][4]) {
    getDevice().GXInitFogAdjTable(table, width, projmtx);
}

void GXSetFogRangeAdj(GXBool enable, u16 center, const GXFogAdjTable* table) {
    getDevice().GXSetFogRangeAdj(enable, center, table);
}

void GXSetTevOp(GXTevStageID id, GXTevMode mode) {
    getDevice().GXSetTevOp(id, mode);
}

void GXSetTevColorIn(GXTevStageID stage, GXTevColorArg a, GXTevColorArg b, GXTevColorArg c, GXTevColorArg d) {
    getDevice().GXSetTevColorIn(stage, a, b, c, d);
}

void GXSetTevAlphaIn(GXTevStageID stage, GXTevAlphaArg a, GXTevAlphaArg b, GXTevAlphaArg c, GXTevAlphaArg d) {
    getDevice().GXSetTevAlphaIn(stage, a, b, c, d);
}

void GXSetTevColorOp(GXTevStageID stage, GXTevOp op, GXTevBias bias, GXTevScale scale, GXBool clamp, GXTevRegID out_reg) {
    getDevice().GXSetTevColorOp(stage, op, bias, scale, clamp, out_reg);
}

void GXSetTevAlphaOp(GXTevStageID stage, GXTevOp op, GXTevBias bias, GXTevScale scale, GXBool clamp, GXTevRegID out_reg) {
    getDevice().GXSetTevAlphaOp(stage, op, bias, scale, clamp, out_reg);
}

void GXSetTevColor(GXTevRegID id, GXColor color) {
    getDevice().GXSetTevColor(id, color);
}

void GXSetTevColorS10(GXTevRegID id, GXColorS10 color) {
    getDevice().GXSetTevColorS10(id, color);
}

void GXSetTevKColor(GXTevKColorID id, GXColor color) {
    getDevice().GXSetTevKColor(id, color);
}

void GXSetTevKColorSel(GXTevStageID stage, GXTevKColorSel sel) {
    getDevice().GXSetTevKColorSel(stage, sel);
}

void GXSetTevKAlphaSel(GXTevStageID stage, GXTevKAlphaSel sel) {
    getDevice().GXSetTevKAlphaSel(stage, sel);
}

void GXSetTevSwapMode(GXTevStageID stage, GXTevSwapSel ras_sel, GXTevSwapSel tex_sel) {
    getDevice().GXSetTevSwapMode(stage, ras_sel, tex_sel);
}

void GXSetTevSwapModeTable(GXTevSwapSel table, GXTevColorChan red, GXTevColorChan green, GXTevColorChan blue, GXTevColorChan alpha) {
    getDevice().GXSetTevSwapModeTable(table, red, green, blue, alpha);
}

void GXSetTevClampMode(void) {
    getDevice().GXSetTevClampMode();
}

void GXSetTevOrder(GXTevStageID stage, GXTexCoordID coord, GXTexMapID map, GXChannelID color) {
    getDevice().GXSetTevOrder(stage, coord, map, color);
}

void GXSetNumTevStages(u8 nStages) {
    getDevice().GXSetNumTevStages(nStages);
}

void GXSetAlphaCompare(GXCompare comp0, u8 ref0, GXAlphaOp op, GXCompare comp1, u8 ref1) {
    getDevice().GXSetAlphaCompare(comp0, ref0, op, comp1, ref1);
}

void GXSetZTexture(GXZTexOp op, GXTexFmt fmt, u32 bias) {
    getDevice().GXSetZTexture(op, fmt, bias);
}

void GXSetNumIndStages(u8 nIndStages) {
    getDevice().GXSetNumIndStages(nIndStages);
}

void GXSetIndTexOrder(GXIndTexStageID ind_stage, GXTexCoordID tex_coord, GXTexMapID tex_map) {
    getDevice().GXSetIndTexOrder(ind_stage, tex_coord, tex_map);
}

void GXSetIndTexCoordScale(GXIndTexStageID ind_stage, GXIndTexScale scale_s, GXIndTexScale scale_t) {
    getDevice().GXSetIndTexCoordScale(ind_stage, scale_s, scale_t);
}

void GXSetIndTexMtx(GXIndTexMtxID mtx_id, f32 offset[2][3], s8 scale_exp) {
    getDevice().GXSetIndTexMtx(mtx_id, offset, scale_exp);
}

void GXSetTevDirect(GXTevStageID tev_stage) {
    getDevice().GXSetTevDirect(tev_stage);
}

void GXSetTevIndirect(GXTevStageID tev_stage, GXIndTexStageID ind_stage, GXIndTexFormat format, GXIndTexBiasSel bias_sel, GXIndTexMtxID matrix_sel, GXIndTexWrap wrap_s, GXIndTexWrap wrap_t, GXBool add_prev, GXBool utc_lod, GXIndTexAlphaSel alpha_sel) {
    getDevice().GXSetTevIndirect(tev_stage, ind_stage, format, bias_sel, matrix_sel, wrap_s, wrap_t, add_prev, utc_lod, alpha_sel);
}

void GXSetTevIndWarp(GXTevStageID tev_stage, GXIndTexStageID ind_stage, u8 signed_offset, u8 replace_mode, GXIndTexMtxID matrix_sel) {
    getDevice().GXSetTevIndWarp(tev_stage, ind_stage, signed_offset, replace_mode, matrix_sel);
}

void GXSetTevIndTile(GXTevStageID tev_stage, GXIndTexStageID ind_stage, u16 tilesize_s, u16 tilesize_t, u16 tilespacing_s, u16 tilespacing_t, GXIndTexFormat format, GXIndTexMtxID matrix_sel, GXIndTexBiasSel bias_sel, GXIndTexAlphaSel alpha_sel) {
    getDevice().GXSetTevIndTile(tev_stage, ind_stage, tilesize_s, tilesize_t, tilespacing_s, tilespacing_t, format, matrix_sel, bias_sel, alpha_sel);
}

void GXSetTevIndBumpST(GXTevStageID tev_stage, GXIndTexStageID ind_stage, GXIndTexMtxID matrix_sel) {
    getDevice().GXSetTevIndBumpST(tev_stage, ind_stage, matrix_sel);
}

void GXSetTevIndBumpXYZ(GXTevStageID tev_stage, GXIndTexStageID ind_stage, GXIndTexMtxID matrix_sel) {
    getDevice().GXSetTevIndBumpXYZ(tev_stage, ind_stage, matrix_sel);
}

void GXSetTevIndRepeat(GXTevStageID tev_stage) {
    getDevice().GXSetTevIndRepeat(tev_stage);
}

void __GXSetIndirectMask(u32 mask) {
    getDevice().__GXSetIndirectMask(mask);
}

void GXInitTexObj(GXTexObj* obj, const void* data, u16 width, u16 height, GXTexFmt format, GXTexWrapMode wrap_s, GXTexWrapMode wrap_t, GXBool mipmap) {
    getDevice().GXInitTexObj(obj, data, width, height, format, wrap_s, wrap_t, mipmap);
}

void GXInitTexObjCI(GXTexObj* obj, const void* data, u16 width, u16 height, GXCITexFmt format, GXTexWrapMode wrap_s, GXTexWrapMode wrap_t, GXBool mipmap, u32 tlut) {
    getDevice().GXInitTexObjCI(obj, data, width, height, format, wrap_s, wrap_t, mipmap, tlut);
}

void GXInitTexObjLOD(GXTexObj* obj, GXTexFilter min_filt, GXTexFilter mag_filt, f32 min_lod, f32 max_lod, f32 lod_bias, GXBool bias_clamp, GXBool do_edge_lod, GXAnisotropy max_aniso) {
    getDevice().GXInitTexObjLOD(obj, min_filt, mag_filt, min_lod, max_lod, lod_bias, bias_clamp, do_edge_lod, max_aniso);
}

void GXInitTexObjData(GXTexObj* obj, void* image_ptr) {
    getDevice().GXInitTexObjData(obj, image_ptr);
}

void GXInitTexObjWrapMode(GXTexObj* obj, GXTexWrapMode s, GXTexWrapMode t) {
    getDevice().GXInitTexObjWrapMode(obj, s, t);
}

void GXInitTexObjTlut(GXTexObj* obj, u32 tlut_name) {
    getDevice().GXInitTexObjTlut(obj, tlut_name);
}

void GXInitTexObjUserData(GXTexObj* obj, void* user_data) {
    getDevice().GXInitTexObjUserData(obj, user_data);
}

void* GXGetTexObjUserData(const GXTexObj* obj) {
    return getDevice().GXGetTexObjUserData(obj);
}

u16 GXGetTexObjWidth(const GXTexObj* obj) {
    return getDevice().GXGetTexObjWidth(obj);
}

u16 GXGetTexObjHeight(const GXTexObj* obj) {
    return getDevice().GXGetTexObjHeight(obj);
}

GXTexWrapMode GXGetTexObjWrapS(const GXTexObj* obj) {
    return getDevice().GXGetTexObjWrapS(obj);
}

GXTexWrapMode GXGetTexObjWrapT(const GXTexObj* obj) {
    return getDevice().GXGetTexObjWrapT(obj);
}

u32 GXGetTexObjTlut(const GXTexObj* obj) {
    return getDevice().GXGetTexObjTlut(obj);
}

GXTexFmt GXGetTexObjFmt(const GXTexObj* obj) {
    return getDevice().GXGetTexObjFmt(obj);
}

GXBool GXGetTexObjMipMap(const GXTexObj* obj) {
    return getDevice().GXGetTexObjMipMap(obj);
}

void GXGetTexObjAll(const GXTexObj* obj, void** image_ptr, u16* width, u16* height, GXTexFmt* format, GXTexWrapMode* wrap_s, GXTexWrapMode* wrap_t, GXBool* mipmap) {
    getDevice().GXGetTexObjAll(obj, image_ptr, width, height, format, wrap_s, wrap_t, mipmap);
}

void GXGetTexObjLODAll(const GXTexObj* obj, GXTexFilter* min_filt, GXTexFilter* mag_filt, f32* min_lod, f32* max_lod, f32* lod_bias, GXBool* bias_clamp, GXBool* do_edge_lod, GXAnisotropy* max_aniso) {
    getDevice().GXGetTexObjLODAll(obj, min_filt, mag_filt, min_lod, max_lod, lod_bias, bias_clamp, do_edge_lod, max_aniso);
}

void GXInitTexObjFilter(GXTexObj* obj, GXTexFilter min_filt, GXTexFilter mag_filt) {
    getDevice().GXInitTexObjFilter(obj, min_filt, mag_filt);
}

void GXInitTexObjFilterMode(GXTexObj* obj, GXTexFilter min_filt, GXTexFilter mag_filt) {
    getDevice().GXInitTexObjFilter(obj, min_filt, mag_filt);
}

void GXInitTexObjMaxLOD(GXTexObj* obj, f32 max_lod) {
    getDevice().GXInitTexObjMaxLOD(obj, max_lod);
}

void GXInitTexObjMinLOD(GXTexObj* obj, f32 min_lod) {
    getDevice().GXInitTexObjMinLOD(obj, min_lod);
}

void GXInitTexObjLODBias(GXTexObj* obj, f32 lod_bias) {
    getDevice().GXInitTexObjLODBias(obj, lod_bias);
}

void GXInitTexObjBiasClamp(GXTexObj* obj, u8 bias_clamp) {
    getDevice().GXInitTexObjBiasClamp(obj, bias_clamp);
}

void GXInitTexObjEdgeLOD(GXTexObj* obj, u8 do_edge_lod) {
    getDevice().GXInitTexObjEdgeLOD(obj, do_edge_lod);
}

void GXInitTexObjMaxAniso(GXTexObj* obj, GXAnisotropy max_aniso) {
    getDevice().GXInitTexObjMaxAniso(obj, max_aniso);
}

void GXLoadTexObj(const GXTexObj* obj, GXTexMapID id) {
    getDevice().GXLoadTexObj(obj, id);
}

void GXLoadTexObjPreLoaded(GXTexObj* obj, GXTexRegion* region, GXTexMapID id) {
    getDevice().GXLoadTexObjPreLoaded(obj, region, id);
}

void GXInitTlutObj(GXTlutObj* tlut_obj, const void* data, GXTlutFmt fmt, u16 entries) {
    getDevice().GXInitTlutObj(tlut_obj, data, fmt, entries);
}

void GXLoadTlut(const GXTlutObj* obj, u32 id) {
    getDevice().GXLoadTlut(obj, id);
}

void GXInitTexCacheRegion(GXTexRegion* region, u8 is_32b_mipmap, u32 tmem_even, GXTexCacheSize size_even, u32 tmem_odd, GXTexCacheSize size_odd) {
    getDevice().GXInitTexCacheRegion(region, is_32b_mipmap, tmem_even, size_even, tmem_odd, size_odd);
}

void GXInitTexPreLoadRegion(GXTexRegion* region, u32 tmem_even, u32 size_even, u32 tmem_odd, u32 size_odd) {
    getDevice().GXInitTexPreLoadRegion(region, tmem_even, size_even, tmem_odd, size_odd);
}

void GXInitTlutRegion(GXTlutRegion* region, u32 tmem_addr, GXTlutSize tlut_size) {
    getDevice().GXInitTlutRegion(region, tmem_addr, tlut_size);
}

void GXInvalidateTexRegion(GXTexRegion* region) {
    getDevice().GXInvalidateTexRegion(region);
}

void GXInvalidateTexAll(void) {
    getDevice().GXInvalidateTexAll();
}

GXTexRegionCallback GXSetTexRegionCallback(GXTexRegionCallback f) {
    return getDevice().GXSetTexRegionCallback(f);
}

GXTlutRegionCallback GXSetTlutRegionCallback(GXTlutRegionCallback f) {
    return getDevice().GXSetTlutRegionCallback(f);
}

void GXPreLoadEntireTexture(GXTexObj* tex_obj, GXTexRegion* region) {
    getDevice().GXPreLoadEntireTexture(tex_obj, region);
}

void GXSetTexCoordScaleManually(GXTexCoordID coord, u8 enable, u16 ss, u16 ts) {
    getDevice().GXSetTexCoordScaleManually(coord, enable, ss, ts);
}

void GXSetTexCoordCylWrap(GXTexCoordID coord, u8 s_enable, u8 t_enable) {
    getDevice().GXSetTexCoordCylWrap(coord, s_enable, t_enable);
}

void GXSetTexCoordBias(GXTexCoordID coord, u8 s_enable, u8 t_enable) {
    getDevice().GXSetTexCoordBias(coord, s_enable, t_enable);
}

void GXBegin(GXPrimitive type, GXVtxFmt vtxfmt, u16 nverts) {
    getDevice().GXBegin(type, vtxfmt, nverts);
}

void GXEnd(void) {
    getDevice().GXEnd();
}

void GXPosition3f32(f32 x, f32 y, f32 z) {
    getDevice().GXPosition3f32(x, y, z);
}

void GXPosition3u8(u8 x, u8 y, u8 z) {
    getDevice().GXPosition3u8(x, y, z);
}

void GXPosition3s8(s8 x, s8 y, s8 z) {
    getDevice().GXPosition3s8(x, y, z);
}

void GXPosition3u16(u16 x, u16 y, u16 z) {
    getDevice().GXPosition3u16(x, y, z);
}

void GXPosition3s16(s16 x, s16 y, s16 z) {
    getDevice().GXPosition3s16(x, y, z);
}

void GXPosition2f32(f32 x, f32 y) {
    getDevice().GXPosition2f32(x, y);
}

void GXPosition2u8(u8 x, u8 y) {
    getDevice().GXPosition2u8(x, y);
}

void GXPosition2s8(s8 x, s8 y) {
    getDevice().GXPosition2s8(x, y);
}

void GXPosition2u16(u16 x, u16 y) {
    getDevice().GXPosition2u16(x, y);
}

void GXPosition2s16(s16 x, s16 y) {
    getDevice().GXPosition2s16(x, y);
}

void GXPosition1x8(u8 idx) {
    getDevice().GXPosition1x8(idx);
}

void GXPosition1x16(u16 idx) {
    getDevice().GXPosition1x16(idx);
}

void GXNormal3f32(f32 x, f32 y, f32 z) {
    getDevice().GXNormal3f32(x, y, z);
}

void GXNormal3s16(s16 x, s16 y, s16 z) {
    getDevice().GXNormal3s16(x, y, z);
}

void GXNormal3s8(s8 x, s8 y, s8 z) {
    getDevice().GXNormal3s8(x, y, z);
}

void GXNormal1x8(u8 idx) {
    getDevice().GXNormal1x8(idx);
}

void GXNormal1x16(u16 idx) {
    getDevice().GXNormal1x16(idx);
}

void GXColor4u8(u8 r, u8 g, u8 b, u8 a) {
    getDevice().GXColor4u8(r, g, b, a);
}

void GXColor1u32(u32 c) {
    getDevice().GXColor1u32(c);
}

void GXColor3u8(u8 r, u8 g, u8 b) {
    getDevice().GXColor3u8(r, g, b);
}

void GXColor1u16(u16 c) {
    getDevice().GXColor1u16(c);
}

void GXColor1x8(u8 idx) {
    getDevice().GXColor1x8(idx);
}

void GXColor1x16(u16 idx) {
    getDevice().GXColor1x16(idx);
}

void GXTexCoord2f32(f32 s, f32 t) {
    getDevice().GXTexCoord2f32(s, t);
}

void GXTexCoord2s16(s16 s, s16 t) {
    getDevice().GXTexCoord2s16(s, t);
}

void GXTexCoord2u16(u16 s, u16 t) {
    getDevice().GXTexCoord2u16(s, t);
}

void GXTexCoord2s8(s8 s, s8 t) {
    getDevice().GXTexCoord2s8(s, t);
}

void GXTexCoord2u8(u8 s, u8 t) {
    getDevice().GXTexCoord2u8(s, t);
}

void GXTexCoord1f32(f32 s) {
    getDevice().GXTexCoord1f32(s);
}

void GXTexCoord1s16(s16 s) {
    getDevice().GXTexCoord1s16(s);
}

void GXTexCoord1u16(u16 s) {
    getDevice().GXTexCoord1u16(s);
}

void GXTexCoord1s8(s8 s) {
    getDevice().GXTexCoord1s8(s);
}

void GXTexCoord1u8(u8 s) {
    getDevice().GXTexCoord1u8(s);
}

void GXTexCoord1x8(u8 idx) {
    getDevice().GXTexCoord1x8(idx);
}

void GXTexCoord1x16(u16 idx) {
    getDevice().GXTexCoord1x16(idx);
}

void GXMatrixIndex1u8(u8 x) {
    getDevice().GXMatrixIndex1u8(x);
}

void GXSetMisc(GXMiscToken token, u32 val) {
    getDevice().GXSetMisc(token, val);
}

void GXFlush(void) {
    getDevice().GXFlush();
}

void GXResetWriteGatherPipe(void) {
    getDevice().GXResetWriteGatherPipe();
}

void GXAbortFrame(void) {
    getDevice().GXAbortFrame();
}

void GXSetDrawSync(u16 token) {
    getDevice().GXSetDrawSync(token);
}

u16 GXReadDrawSync(void) {
    return getDevice().GXReadDrawSync();
}

u16 GXGetDrawSync(void) {
    return getDevice().GXReadDrawSync();
}

void GXSetDrawDone(void) {
    getDevice().GXSetDrawDone();
}

void GXWaitDrawDone(void) {
    getDevice().GXWaitDrawDone();
}

void GXDrawDone(void) {
    getDevice().GXDrawDone();
}

void GXPixModeSync(void) {
    getDevice().GXPixModeSync();
}

void GXTexModeSync(void) {
    getDevice().GXTexModeSync();
}

void __GXAbortWaitPECopyDone(void) {
    getDevice().__GXAbortWaitPECopyDone();
}

GXDrawSyncCallback GXSetDrawSyncCallback(GXDrawSyncCallback cb) {
    return getDevice().GXSetDrawSyncCallback(cb);
}

GXDrawDoneCallback GXSetDrawDoneCallback(GXDrawDoneCallback cb) {
    return getDevice().GXSetDrawDoneCallback(cb);
}

void GXInitFifoBase(GXFifoObj* fifo, void* base, u32 size) {
    getDevice().GXInitFifoBase(fifo, base, size);
}

void GXInitFifoPtrs(GXFifoObj* fifo, void* readPtr, void* writePtr) {
    getDevice().GXInitFifoPtrs(fifo, readPtr, writePtr);
}

void GXInitFifoLimits(GXFifoObj* fifo, u32 hiWatermark, u32 loWatermark) {
    getDevice().GXInitFifoLimits(fifo, hiWatermark, loWatermark);
}

void GXSetCPUFifo(GXFifoObj* fifo) {
    getDevice().GXSetCPUFifo(fifo);
}

void GXSetGPFifo(GXFifoObj* fifo) {
    getDevice().GXSetGPFifo(fifo);
}

void GXSaveCPUFifo(GXFifoObj* fifo) {
    getDevice().GXSaveCPUFifo(fifo);
}

void GXSaveGPFifo(GXFifoObj* fifo) {
    getDevice().GXSaveGPFifo(fifo);
}

void GXGetGPStatus(GXBool* overhi, GXBool* underlow, GXBool* readIdle, GXBool* cmdIdle, GXBool* brkpt) {
    getDevice().GXGetGPStatus(overhi, underlow, readIdle, cmdIdle, brkpt);
}

void GXGetFifoStatus(GXFifoObj* fifo, GXBool* overhi, GXBool* underflow, u32* fifoCount, GXBool* cpuWrite, GXBool* gpRead, GXBool* fifowrap) {
    getDevice().GXGetFifoStatus(fifo, overhi, underflow, fifoCount, cpuWrite, gpRead, fifowrap);
}

void GXGetFifoPtrs(GXFifoObj* fifo, void** readPtr, void** writePtr) {
    getDevice().GXGetFifoPtrs(fifo, readPtr, writePtr);
}

void* GXGetFifoBase(const GXFifoObj* fifo) {
    return getDevice().GXGetFifoBase(fifo);
}

u32 GXGetFifoSize(const GXFifoObj* fifo) {
    return getDevice().GXGetFifoSize(fifo);
}

void GXGetFifoLimits(const GXFifoObj* fifo, u32* hi, u32* lo) {
    getDevice().GXGetFifoLimits(fifo, hi, lo);
}

GXBreakPtCallback GXSetBreakPtCallback(GXBreakPtCallback cb) {
    return getDevice().GXSetBreakPtCallback(cb);
}

void GXEnableBreakPt(void* break_pt) {
    getDevice().GXEnableBreakPt(break_pt);
}

void GXDisableBreakPt(void) {
    getDevice().GXDisableBreakPt();
}

OSThread* GXSetCurrentGXThread(void) {
    return getDevice().GXSetCurrentGXThread();
}

OSThread* GXGetCurrentGXThread(void) {
    return getDevice().GXGetCurrentGXThread();
}

u32 GXGetOverflowCount(void) {
    return getDevice().GXGetOverflowCount();
}

u32 GXResetOverflowCount(void) {
    return getDevice().GXResetOverflowCount();
}

volatile void* GXRedirectWriteGatherPipe(void* ptr) {
    return getDevice().GXRedirectWriteGatherPipe(ptr);
}

void GXRestoreWriteGatherPipe(void) {
    getDevice().GXRestoreWriteGatherPipe();
}

void __GXCalculateVLim(void) {
    getDevice().__GXCalculateVLim();
}

void GXPeekZ(u16 x, u16 y, u32* z) {
    getDevice().GXPeekZ(x, y, z);
}

// TODO: stub, no GXPeekARGB implementation yet
void GXPeekARGB(u16 x, u16 y, u32* color) {
    if (color != nullptr) {
        *color = 0;
    }
}

void GXPokeZ(u16 x, u16 y, u32 z) {
    getDevice().GXPokeZ(x, y, z);
}

void GXSetAlphaReadMode(GXAlphaReadMode mode) {
    getDevice().GXSetAlphaReadMode(mode);
}

void GXPokeAlphaMode(GXCompare func, u8 threshold) {
    getDevice().GXPokeAlphaMode(func, threshold);
}

void GXPokeAlphaRead(GXAlphaReadMode mode) {
    getDevice().GXPokeAlphaRead(mode);
}

void GXPokeAlphaUpdate(GXBool update_enable) {
    getDevice().GXPokeAlphaUpdate(update_enable);
}

void GXPokeBlendMode(GXBlendMode type, GXBlendFactor src_factor, GXBlendFactor dst_factor, GXLogicOp op) {
    getDevice().GXPokeBlendMode(type, src_factor, dst_factor, op);
}

void GXPokeColorUpdate(GXBool update_enable) {
    getDevice().GXPokeColorUpdate(update_enable);
}

void GXPokeDstAlpha(GXBool enable, u8 alpha) {
    getDevice().GXPokeDstAlpha(enable, alpha);
}

void GXPokeDither(GXBool dither) {
    getDevice().GXPokeDither(dither);
}

void GXPokeZMode(GXBool compare_enable, GXCompare func, GXBool update_enable) {
    getDevice().GXPokeZMode(compare_enable, func, update_enable);
}

void GXSetGPMetric(GXPerf0 perf0, GXPerf1 perf1) {
    getDevice().GXSetGPMetric(perf0, perf1);
}

void GXReadGPMetric(u32* cnt0, u32* cnt1) {
    getDevice().GXReadGPMetric(cnt0, cnt1);
}

void GXClearGPMetric(void) {
    getDevice().GXClearGPMetric();
}

u32 GXReadGP0Metric(void) {
    return getDevice().GXReadGP0Metric();
}

u32 GXReadGP1Metric(void) {
    return getDevice().GXReadGP1Metric();
}

void GXReadMemMetric(u32* cp_req, u32* tc_req, u32* cpu_rd_req, u32* cpu_wr_req, u32* dsp_req, u32* io_req, u32* vi_req, u32* pe_req, u32* rf_req, u32* fi_req) {
    getDevice().GXReadMemMetric(cp_req, tc_req, cpu_rd_req, cpu_wr_req, dsp_req, io_req, vi_req, pe_req, rf_req, fi_req);
}

void GXClearMemMetric(void) {
    getDevice().GXClearMemMetric();
}

void GXReadPixMetric(u32* top_pixels_in, u32* top_pixels_out, u32* bot_pixels_in, u32* bot_pixels_out, u32* clr_pixels_in, u32* copy_clks) {
    getDevice().GXReadPixMetric(top_pixels_in, top_pixels_out, bot_pixels_in, bot_pixels_out, clr_pixels_in, copy_clks);
}

void GXClearPixMetric(void) {
    getDevice().GXClearPixMetric();
}

void GXSetVCacheMetric(GXVCachePerf attr) {
    getDevice().GXSetVCacheMetric(attr);
}

void GXReadVCacheMetric(u32* check, u32* miss, u32* stall) {
    getDevice().GXReadVCacheMetric(check, miss, stall);
}

void GXClearVCacheMetric(void) {
    getDevice().GXClearVCacheMetric();
}

void GXInitXfRasMetric(void) {
    getDevice().GXInitXfRasMetric();
}

void GXReadXfRasMetric(u32* xf_wait_in, u32* xf_wait_out, u32* ras_busy, u32* clocks) {
    getDevice().GXReadXfRasMetric(xf_wait_in, xf_wait_out, ras_busy, clocks);
}

u32 GXReadClksPerVtx(void) {
    return getDevice().GXReadClksPerVtx();
}

void GXDrawCylinder(u8 numEdges) {
    getDevice().GXDrawCylinder(numEdges);
}

void GXDrawTorus(f32 rc, u8 numc, u8 numt) {
    getDevice().GXDrawTorus(rc, numc, numt);
}

void GXDrawSphere(u8 numMajor, u8 numMinor) {
    getDevice().GXDrawSphere(numMajor, numMinor);
}

void GXDrawCube(void) {
    getDevice().GXDrawCube();
}

void GXDrawDodeca(void) {
    getDevice().GXDrawDodeca();
}

void GXDrawOctahedron(void) {
    getDevice().GXDrawOctahedron();
}

void GXDrawIcosahedron(void) {
    getDevice().GXDrawIcosahedron();
}

void GXDrawSphere1(u8 depth) {
    getDevice().GXDrawSphere1(depth);
}

u32 GXGenNormalTable(u8 depth, f32* table) {
    return getDevice().GXGenNormalTable(depth, table);
}

} // extern "C"
