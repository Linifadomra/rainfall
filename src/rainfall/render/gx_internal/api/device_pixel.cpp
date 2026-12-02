#include "rainfall/render/gx_internal/device.hpp"
#include "rainfall/log.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/common/efb_copy_policy.h"
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/gpu/rf_overflow_log.h"
#include "rainfall/render/rf/render.hpp"
#include "rainfall/render/rf/renderer.h"

namespace rainfall::gx {

void Device::GXSetZMode(GXBool compare_enable, GXCompare func, GXBool update_enable) {
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_ZMODE);
    rfGXCmdWriteU8((u8)compare_enable);
    rfGXCmdWriteU8((u8)func);
    rfGXCmdWriteU8((u8)update_enable);
    m_submitState.zMode.enable = compare_enable;
    m_submitState.zMode.func = func;
    m_submitState.zMode.updateEnable = update_enable;
    state::setDirty(&m_submitState, RF_DIRTY_ZMODE);
}

void Device::GXSetZCompLoc(GXBool before_tex) {
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_ZCOMPLOC);
    rfGXCmdWriteU8((u8)before_tex);
    m_submitState.zCompLoc = before_tex;
    state::setDirty(&m_submitState, RF_DIRTY_ZTEX);
}

void Device::GXSetBlendMode(GXBlendMode type, GXBlendFactor src_factor, GXBlendFactor dst_factor, GXLogicOp op) {
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_BLEND_MODE);
    rfGXCmdWriteU8((u8)type);
    rfGXCmdWriteU8((u8)src_factor);
    rfGXCmdWriteU8((u8)dst_factor);
    rfGXCmdWriteU8((u8)op);
    m_submitState.blend.mode = type;
    m_submitState.blend.srcFactor = src_factor;
    m_submitState.blend.dstFactor = dst_factor;
    m_submitState.blend.logicOp = op;
    state::setDirty(&m_submitState, RF_DIRTY_BLEND);
}

void Device::GXSetColorUpdate(GXBool update_enable) {
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_COLOR_UPDATE);
    rfGXCmdWriteU8((u8)update_enable);
    m_submitState.colorUpdate = update_enable;
    state::setDirty(&m_submitState, RF_DIRTY_BLEND);
}

void Device::GXSetAlphaUpdate(GXBool update_enable) {
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_ALPHA_UPDATE);
    rfGXCmdWriteU8((u8)update_enable);
    m_submitState.alphaUpdate = update_enable;
    state::setDirty(&m_submitState, RF_DIRTY_BLEND);
}

void Device::GXSetDstAlpha(GXBool enable, u8 alpha) {
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_DST_ALPHA);
    rfGXCmdWriteU8((u8)enable);
    rfGXCmdWriteU8(alpha);
    m_submitState.dstAlphaEnabled = enable;
    m_submitState.dstAlpha = alpha;
    state::setDirty(&m_submitState, RF_DIRTY_TEV | RF_DIRTY_BLEND);
}

void Device::GXSetDither(GXBool enable) {
    m_submitState.pixel.dither = enable;
}

void Device::GXSetPixelFmt(GXPixelFmt pix_fmt, GXZFmt16 z_fmt) {
    m_submitState.pixel.fmt = (u8)pix_fmt;
    m_submitState.pixel.zFmt = (u8)z_fmt;
    state::setDirty(&m_submitState, RF_DIRTY_PIXELFMT);
}
void Device::GXSetFieldMask(GXBool odd_mask, GXBool even_mask) { (void)odd_mask; (void)even_mask; }
void Device::GXSetFieldMode(GXBool field_mode, GXBool half_aspect_ratio) { (void)field_mode; (void)half_aspect_ratio; }
void Device::GXSetCoPlanar(GXBool enable) { (void)enable; }

void Device::GXSetCullMode(GXCullMode mode) {
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_CULL_MODE);
    rfGXCmdWriteU8((u8)mode);
    m_submitState.cullMode = mode;
    state::setDirty(&m_submitState, RF_DIRTY_CULL);
}

GXCullMode Device::GXGetCullMode() {
    return m_submitState.cullMode;
}

void Device::GXSetCopyFilter(GXBool aa, const u8 sample_pattern[12][2], GXBool vf, const u8 vfilter[7]) {
    (void)sample_pattern; (void)vfilter;
    m_copyFilterDisabled = (!aa && !vf) ? 1 : 0;
}

void Device::GXSetTexCopySrc(u16 left, u16 top, u16 wd, u16 ht) {
    m_efbCopyParams.srcLeft = left;
    m_efbCopyParams.srcTop = top;
    m_efbCopyParams.srcWd = wd;
    m_efbCopyParams.srcHt = ht;
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_TEX_COPY_SRC);
    rfGXCmdWriteU16(left);
    rfGXCmdWriteU16(top);
    rfGXCmdWriteU16(wd);
    rfGXCmdWriteU16(ht);
}

void Device::GXSetTexCopyDst(u16 wd, u16 ht, GXTexFmt fmt, GXBool mipmap) {
    m_efbCopyParams.dstWd = wd;
    m_efbCopyParams.dstHt = ht;
    m_efbCopyParams.dstFmt = fmt;
    m_efbCopyParams.halfScale = mipmap ? 1 : 0;
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_TEX_COPY_DST);
    rfGXCmdWriteU16(wd);
    rfGXCmdWriteU16(ht);
    rfGXCmdWriteU8((u8)fmt);
    rfGXCmdWriteU8(m_efbCopyParams.halfScale);
}

void Device::GXSetDispCopySrc(u16 left, u16 top, u16 wd, u16 ht) {
    RF_STUB();
    (void)left; (void)top; (void)wd; (void)ht;
}
void Device::GXSetDispCopyDst(u16 wd, u16 ht) { RF_STUB(); (void)wd; (void)ht; }
void Device::GXSetDispCopyFrame2Field(GXCopyMode mode) { RF_STUB(); (void)mode; }
void Device::GXSetCopyClamp(GXClamp clamp) { RF_STUB(); (void)clamp; }
void Device::GXSetDispCopyYScale(f32 vscale) { RF_STUB(); (void)vscale; }

void Device::GXSetCopyClear(GXColor clear_clr, u32 clear_z) {
    m_copyClearParams.color = clear_clr;
    m_copyClearParams.z = clear_z;
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_COPY_CLEAR);
    rfGXCmdWriteData(&clear_clr, sizeof(clear_clr));
    rfGXCmdWriteU32(clear_z);
    m_submitState.clearColor = clear_clr;
    m_submitState.clearZ = clear_z;
}

void Device::GXSetDispCopyGamma(GXGamma gamma) { RF_STUB(); (void)gamma; }
void Device::GXCopyDisp(void* dest, GXBool clear) { RF_STUB(); (void)dest; (void)clear; }

#ifndef _GX_TF_ZTF
#define _GX_TF_ZTF 0x10
#endif
void Device::GXCopyTex(void* dest, GXBool clear) {
    if (!dest || !m_gpuFrameData) return;
    u16 dstWd = m_efbCopyParams.dstWd;
    u16 dstHt = m_efbCopyParams.dstHt;
    if (dstWd == 0 || dstHt == 0) return;
    u8 isDepth = (m_efbCopyParams.dstFmt & _GX_TF_ZTF) ? 1 : 0;
    u8 isCtf = (m_efbCopyParams.dstFmt & 0x20) ? 1 : 0;
    if (m_gpuFrameData->efbCopyCount >= RF_GPU_MAX_EFB_COPIES) {
        g_rfOverflowStats.efbCopyArrayFull++;
        RF_OVERFLOW_WARN("EFB copy array full: cap=%d (copy dropped, dest texture stale)",
                         RF_GPU_MAX_EFB_COPIES);
        return;
    }
    if (g_rfBackend) {
        namespace efb = rainfall::render::efb;
        if (m_efbCopyParams.halfScale)
            g_rfBackend->efbSetCreateMipLevels(efb::mipLevels(dstWd, dstHt));
        g_rfBackend->efbGetOrCreate(dest, dstWd, dstHt, isDepth);
        if (m_efbCopyParams.halfScale)
            g_rfBackend->efbSetCreateMipLevels(1);
    }
    RFGPUEFBCopyCmd& cmd = m_gpuFrameData->efbCopies[m_gpuFrameData->efbCopyCount++];
    cmd.afterCommandIndex = m_gpuFrameData->commandCount;
    cmd.srcX = m_efbCopyParams.srcLeft;
    cmd.srcY = m_efbCopyParams.srcTop;
    cmd.srcW = m_efbCopyParams.srcWd;
    cmd.srcH = m_efbCopyParams.srcHt;
    cmd.dstW = dstWd;
    cmd.dstH = dstHt;
    cmd.destPtr = dest;
    cmd.clear = clear ? 1 : 0;
    cmd.isDepth = isDepth;
    cmd.nearestFilter = m_copyFilterDisabled;
    cmd.isCtf = isCtf;
    cmd.halfScale = m_efbCopyParams.halfScale;
    cmd.clearR = m_copyClearParams.color.r;
    cmd.clearG = m_copyClearParams.color.g;
    cmd.clearB = m_copyClearParams.color.b;
    cmd.clearA = m_copyClearParams.color.a;
    cmd.kind = RF_EFB_COPY_KIND_TEXTURE;
}

void Device::EfbColorSnapshot(u8 kind) {
    if (!m_gpuFrameData || !rainfall::render::supportsDepthAwareRefraction()) return;
    if (m_gpuFrameData->efbCopyCount >= RF_GPU_MAX_EFB_COPIES) {
        g_rfOverflowStats.efbCopyArrayFull++;
        return;
    }
    RFGPUEFBCopyCmd& cmd = m_gpuFrameData->efbCopies[m_gpuFrameData->efbCopyCount++];
    cmd = RFGPUEFBCopyCmd{};
    cmd.afterCommandIndex = m_gpuFrameData->commandCount;
    cmd.kind = kind;
}

void Device::SetForceNoDepthWrite(bool enable) {
    const u8 value = enable ? 1 : 0;
    if (m_forceNoDepthWrite == value) return;
    m_forceNoDepthWrite = value;
    state::setDirty(&m_submitState, RF_DIRTY_ZMODE);
}

void Device::GXClearBoundingBox(void) { RF_STUB(); }
void Device::GXReadBoundingBox(u16* left, u16* top, u16* right, u16* bottom) {
    if (left) *left = 0; if (top) *top = 0;
    if (right) *right = (u16)g_rfRenderState.gameWidth;
    if (bottom) *bottom = (u16)g_rfRenderState.gameHeight;
}

u16 Device::GXGetNumXfbLines(u16 efbHeight, f32 yScale) { (void)yScale; return efbHeight; }
f32 Device::GXGetYScaleFactor(u16 efbHeight, u16 xfbHeight) { return efbHeight == 0 ? 1.0f : (f32)xfbHeight / (f32)efbHeight; }
void Device::GXAdjustForOverscan(const GXRenderModeObj* rmin, GXRenderModeObj* rmout, u16 hor, u16 ver) { RF_STUB(); (void)rmin; (void)rmout; (void)hor; (void)ver; }

} // namespace rainfall::gx
