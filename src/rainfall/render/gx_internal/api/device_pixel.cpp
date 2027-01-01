#include "rainfall/render/gx_internal/device.hpp"
#include "rainfall/log.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/gpu/rf_overflow_log.h"
#include "rainfall/render/rf/render.hpp"
#include "rainfall/render/rf/renderer.h"

namespace rainfall::gx {

static inline void emitBpReg(u8 reg, u32 data) {
    GXCmd1u8(GX_LOAD_BP_REG);
    GXCmd1u32(((u32)reg << 24) | (data & 0x00FFFFFFu));
}

static u32 calcTexCopyStride(GXTexFmt fmt, u16 wd) {
    u32 rowShift = 2;
    switch (fmt) {
    case GX_TF_I4:
    case GX_TF_CMPR:
    case GX_CTF_R4:
    case GX_CTF_Z4:
    case GX_TF_I8:
    case GX_TF_IA4:
    case GX_TF_Z8:
    case GX_CTF_RA4:
    case GX_CTF_A8:
    case GX_CTF_R8:
    case GX_CTF_G8:
    case GX_CTF_B8:
    case GX_CTF_Z8M:
    case GX_CTF_Z8L:
        rowShift = 3;
        break;
    default:
        rowShift = 2;
        break;
    }
    const u32 w = wd ? (u32)wd : 1u;
    const u32 rowTiles = (w + (1u << rowShift) - 1u) >> rowShift;
    const u32 cmpTiles = (fmt == GX_TF_RGBA8 || fmt == GX_TF_Z24X8 || fmt == GX_CTF_YUVA8) ? 2u : 1u;
    return (rowTiles * cmpTiles) & 0x3FFu;
}

void Device::GXSetZMode(GXBool compare_enable, GXCompare func, GXBool update_enable) {
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetZmode);
    rainfall::gx::cmdWriteU8((u8)compare_enable);
    rainfall::gx::cmdWriteU8((u8)func);
    rainfall::gx::cmdWriteU8((u8)update_enable);
    m_submitState.zMode.enable = compare_enable;
    m_submitState.zMode.func = func;
    m_submitState.zMode.updateEnable = update_enable;
    state::setDirty(&m_submitState, gx::dirty::Zmode);
}

void Device::GXSetZCompLoc(GXBool before_tex) {
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetZcomploc);
    rainfall::gx::cmdWriteU8((u8)before_tex);
    m_submitState.zCompLoc = before_tex;
    state::setDirty(&m_submitState, gx::dirty::Ztex);
}

void Device::GXSetBlendMode(GXBlendMode type, GXBlendFactor src_factor, GXBlendFactor dst_factor, GXLogicOp op) {
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetBlendMode);
    rainfall::gx::cmdWriteU8((u8)type);
    rainfall::gx::cmdWriteU8((u8)src_factor);
    rainfall::gx::cmdWriteU8((u8)dst_factor);
    rainfall::gx::cmdWriteU8((u8)op);
    m_submitState.blend.mode = type;
    m_submitState.blend.srcFactor = src_factor;
    m_submitState.blend.dstFactor = dst_factor;
    m_submitState.blend.logicOp = op;
    state::setDirty(&m_submitState, gx::dirty::Blend);
}

void Device::GXSetColorUpdate(GXBool update_enable) {
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetColorUpdate);
    rainfall::gx::cmdWriteU8((u8)update_enable);
    m_submitState.colorUpdate = update_enable;
    state::setDirty(&m_submitState, gx::dirty::Blend);
}

void Device::GXSetAlphaUpdate(GXBool update_enable) {
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetAlphaUpdate);
    rainfall::gx::cmdWriteU8((u8)update_enable);
    m_submitState.alphaUpdate = update_enable;
    state::setDirty(&m_submitState, gx::dirty::Blend);
}

void Device::GXSetDstAlpha(GXBool enable, u8 alpha) {
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetDstAlpha);
    rainfall::gx::cmdWriteU8((u8)enable);
    rainfall::gx::cmdWriteU8(alpha);
    m_submitState.dstAlphaEnabled = enable;
    m_submitState.dstAlpha = alpha;
    state::setDirty(&m_submitState, gx::dirty::Tev | gx::dirty::Blend);
}

void Device::GXSetDither(GXBool enable) {
    m_submitState.pixel.dither = enable;
}

void Device::GXSetPixelFmt(GXPixelFmt pix_fmt, GXZFmt16 z_fmt) {
    m_submitState.pixel.fmt = (u8)pix_fmt;
    m_submitState.pixel.zFmt = (u8)z_fmt;
    state::setDirty(&m_submitState, gx::dirty::Pixelfmt);
}
void Device::GXSetFieldMask(GXBool odd_mask, GXBool even_mask) { (void)odd_mask; (void)even_mask; }
void Device::GXSetFieldMode(GXBool field_mode, GXBool half_aspect_ratio) { (void)field_mode; (void)half_aspect_ratio; }
void Device::GXSetCoPlanar(GXBool enable) { (void)enable; }

void Device::GXSetCullMode(GXCullMode mode) {
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetCullMode);
    rainfall::gx::cmdWriteU8((u8)mode);
    m_submitState.cullMode = mode;
    state::setDirty(&m_submitState, gx::dirty::Cull);
}

GXCullMode Device::GXGetCullMode() {
    return m_submitState.cullMode;
}

void Device::GXSetCopyFilter(GXBool aa, const u8 sample_pattern[12][2], GXBool vf, const u8 vfilter[7]) {
    if (GXIsDLRecording()) {
        if (aa && sample_pattern) {
            for (u8 reg = 0; reg < 4; ++reg) {
                const u32 base = (u32)reg * 3u;
                const u32 data = ((u32)(sample_pattern[base + 0][0] & 0xFu) << 0) |
                                 ((u32)(sample_pattern[base + 0][1] & 0xFu) << 4) |
                                 ((u32)(sample_pattern[base + 1][0] & 0xFu) << 8) |
                                 ((u32)(sample_pattern[base + 1][1] & 0xFu) << 12) |
                                 ((u32)(sample_pattern[base + 2][0] & 0xFu) << 16) |
                                 ((u32)(sample_pattern[base + 2][1] & 0xFu) << 20);
                emitBpReg((u8)(1u + reg), data);
            }
        } else {
            emitBpReg(0x01, 0x666666u);
            emitBpReg(0x02, 0x666666u);
            emitBpReg(0x03, 0x666666u);
            emitBpReg(0x04, 0x666666u);
        }
        if (vf && vfilter) {
            const u32 coeff0 = ((u32)(vfilter[0] & 0x3Fu) << 0) |
                               ((u32)(vfilter[1] & 0x3Fu) << 6) |
                               ((u32)(vfilter[2] & 0x3Fu) << 12) |
                               ((u32)(vfilter[3] & 0x3Fu) << 18);
            const u32 coeff1 = ((u32)(vfilter[4] & 0x3Fu) << 0) |
                               ((u32)(vfilter[5] & 0x3Fu) << 6) |
                               ((u32)(vfilter[6] & 0x3Fu) << 12);
            emitBpReg(0x53, coeff0);
            emitBpReg(0x54, coeff1);
        } else {
            emitBpReg(0x53, 0x595000u);
            emitBpReg(0x54, 0x000015u);
        }
        return;
    }
    m_copyFilterDisabled = (!aa && !vf) ? 1 : 0;
}

void Device::GXSetTexCopySrc(u16 left, u16 top, u16 wd, u16 ht) {
    m_efbCopyParams.srcLeft = left;
    m_efbCopyParams.srcTop = top;
    m_efbCopyParams.srcWd = wd;
    m_efbCopyParams.srcHt = ht;
    if (GXIsDLRecording()) return;
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetTexCopySrc);
    rainfall::gx::cmdWriteU16(left);
    rainfall::gx::cmdWriteU16(top);
    rainfall::gx::cmdWriteU16(wd);
    rainfall::gx::cmdWriteU16(ht);
}

void Device::GXSetTexCopyDst(u16 wd, u16 ht, GXTexFmt fmt, GXBool mipmap) {
    m_efbCopyParams.dstWd = wd;
    m_efbCopyParams.dstHt = ht;
    m_efbCopyParams.dstFmt = fmt;
    m_efbCopyParams.mipmap = mipmap ? 1 : 0;
    if (GXIsDLRecording()) return;
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetTexCopyDst);
    rainfall::gx::cmdWriteU16(wd);
    rainfall::gx::cmdWriteU16(ht);
    rainfall::gx::cmdWriteU8((u8)fmt);
}

void Device::GXSetDispCopySrc(u16 left, u16 top, u16 wd, u16 ht) {
    rainfall::logging::stub();
    (void)left; (void)top; (void)wd; (void)ht;
}
void Device::GXSetDispCopyDst(u16 wd, u16 ht) { rainfall::logging::stub(); (void)wd; (void)ht; }
void Device::GXSetDispCopyFrame2Field(GXCopyMode mode) { rainfall::logging::stub(); (void)mode; }
void Device::GXSetCopyClamp(GXClamp clamp) { rainfall::logging::stub(); (void)clamp; }
void Device::GXSetDispCopyYScale(f32 vscale) { rainfall::logging::stub(); (void)vscale; }

void Device::GXSetCopyClear(GXColor clear_clr, u32 clear_z) {
    if (GXIsDLRecording()) {
        emitBpReg(0x4F, ((u32)clear_clr.a << 8) | (u32)clear_clr.r);
        emitBpReg(0x50, ((u32)clear_clr.g << 8) | (u32)clear_clr.b);
        emitBpReg(0x51, clear_z & 0x00FFFFFFu);
        return;
    }
    m_copyClearParams.color = clear_clr;
    m_copyClearParams.z = clear_z;
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetCopyClear);
    rainfall::gx::cmdWriteData(&clear_clr, sizeof(clear_clr));
    rainfall::gx::cmdWriteU32(clear_z);
    m_submitState.clearColor = clear_clr;
    m_submitState.clearZ = clear_z;
}

void Device::GXSetDispCopyGamma(GXGamma gamma) { rainfall::logging::stub(); (void)gamma; }
void Device::GXCopyDisp(void* dest, GXBool clear) { rainfall::logging::stub(); (void)dest; (void)clear; }

#ifndef _GX_TF_ZTF
#define _GX_TF_ZTF 0x10
#endif
void Device::GXCopyTex(void* dest, GXBool clear) {
    if (GXIsDLRecording()) {
        if (!dest || m_efbCopyParams.srcWd == 0 || m_efbCopyParams.srcHt == 0 ||
            m_efbCopyParams.dstWd == 0 || m_efbCopyParams.dstHt == 0) {
            return;
        }
        const GXTexFmt fmt = m_efbCopyParams.dstFmt;
        const bool isDepth = (fmt & _GX_TF_ZTF) == _GX_TF_ZTF;
        u32 peTexFmt = (u32)fmt & 0xFu;
        if (fmt == GX_TF_Z16) {
            peTexFmt = 0xBu;
        }
        u32 intensity = 2u;
        switch (fmt) {
        case GX_TF_I4:
        case GX_TF_I8:
        case GX_TF_IA4:
        case GX_TF_IA8:
        case GX_CTF_YUVA8:
            intensity = 3u;
            break;
        default:
            intensity = 2u;
            break;
        }
        const u32 origPeCtrl = ((u32)(m_submitState.pixel.fmt & 7u)) |
                               (((u32)(m_submitState.pixel.zFmt & 7u)) << 3) |
                               ((m_submitState.zCompLoc ? 1u : 0u) << 6);
        const bool changePeCtrl = isDepth && ((origPeCtrl & 7u) != 3u);
        if (changePeCtrl) {
            emitBpReg(0x43, (origPeCtrl & ~7u) | 3u);
        }
        emitBpReg(0x49, ((u32)(m_efbCopyParams.srcLeft & 0x3FFu)) |
                        (((u32)(m_efbCopyParams.srcTop & 0x3FFu)) << 10));
        emitBpReg(0x4A, ((u32)((m_efbCopyParams.srcWd - 1u) & 0x3FFu)) |
                        (((u32)((m_efbCopyParams.srcHt - 1u) & 0x3FFu)) << 10));
        emitBpReg(0x4D, calcTexCopyStride(fmt, m_efbCopyParams.dstWd));
        emitBpReg(0x4B, rainfall::gx::registerDisplayListTexture(dest));
        const u32 cpTex = (((peTexFmt >> 3) & 1u) << 3) |
                          ((peTexFmt & 7u) << 4) |
                          ((m_efbCopyParams.mipmap ? 1u : 0u) << 9) |
                          ((clear ? 1u : 0u) << 11) |
                          (intensity << 15);
        emitBpReg(0x52, cpTex);
        if (changePeCtrl) {
            emitBpReg(0x43, origPeCtrl);
        }
        return;
    }
    ExecuteDisplayListEfbCopy(dest, m_efbCopyParams.srcLeft, m_efbCopyParams.srcTop,
                              m_efbCopyParams.srcWd, m_efbCopyParams.srcHt,
                              m_efbCopyParams.dstWd, m_efbCopyParams.dstHt,
                              (m_efbCopyParams.dstFmt & _GX_TF_ZTF) ? 1 : 0,
                              (m_efbCopyParams.dstFmt & 0x20) ? 1 : 0, clear);
}

void Device::ExecuteDisplayListEfbCopy(void* dest, u16 srcX, u16 srcY, u16 srcW, u16 srcH,
                                       u16 dstW, u16 dstH, u8 isDepth, u8 isCtf, GXBool clear) {
    if (!dest || !m_gpuFrameData) return;
    if (dstW == 0 || dstH == 0) return;
    if (m_gpuFrameData->efbCopyCount >= gpu::kMaxEfbCopies) {
        g_rfOverflowStats.efbCopyArrayFull++;
        RF_OVERFLOW_WARN("EFB copy array full: cap=%d (copy dropped, dest texture stale)",
                         gpu::kMaxEfbCopies);
        return;
    }
    if (g_rfBackend) {
        g_rfBackend->efbGetOrCreate(dest, dstW, dstH, isDepth);
    }
    gpu::EFBCopyCmd& cmd = m_gpuFrameData->efbCopies[m_gpuFrameData->efbCopyCount++];
    cmd.afterCommandIndex = m_gpuFrameData->commandCount;
    cmd.srcX = srcX;
    cmd.srcY = srcY;
    cmd.srcW = srcW;
    cmd.srcH = srcH;
    cmd.dstW = dstW;
    cmd.dstH = dstH;
    cmd.destPtr = dest;
    cmd.clear = clear ? 1 : 0;
    cmd.isDepth = isDepth;
    cmd.nearestFilter = m_copyFilterDisabled;
    cmd.isCtf = isCtf;
    cmd.clearR = m_copyClearParams.color.r;
    cmd.clearG = m_copyClearParams.color.g;
    cmd.clearB = m_copyClearParams.color.b;
    cmd.clearA = m_copyClearParams.color.a;
    cmd.kind = efb::kCopyKindTexture;
}

void Device::EfbColorSnapshot(u8 kind) {
    if (!m_gpuFrameData || !rainfall::render::supportsDepthAwareRefraction()) return;
    if (m_gpuFrameData->efbCopyCount >= gpu::kMaxEfbCopies) {
        g_rfOverflowStats.efbCopyArrayFull++;
        return;
    }
    gpu::EFBCopyCmd& cmd = m_gpuFrameData->efbCopies[m_gpuFrameData->efbCopyCount++];
    cmd = gpu::EFBCopyCmd{};
    cmd.afterCommandIndex = m_gpuFrameData->commandCount;
    cmd.kind = kind;
}

void Device::EndScene() {
    if (!m_gpuFrameData) return;
    if (m_gpuFrameData->efbCopyCount >= gpu::kMaxEfbCopies) {
        g_rfOverflowStats.efbCopyArrayFull++;
        return;
    }
    gpu::EFBCopyCmd& cmd = m_gpuFrameData->efbCopies[m_gpuFrameData->efbCopyCount++];
    cmd = gpu::EFBCopyCmd{};
    cmd.afterCommandIndex = m_gpuFrameData->commandCount;
    cmd.kind = efb::kCopyKindSceneEnd;
}

void Device::SetForceNoDepthWrite(bool enable) {
    const u8 value = enable ? 1 : 0;
    if (m_forceNoDepthWrite == value) return;
    m_forceNoDepthWrite = value;
    state::setDirty(&m_submitState, gx::dirty::Zmode);
}

void Device::GXClearBoundingBox() { rainfall::logging::stub(); }
void Device::GXReadBoundingBox(u16* left, u16* top, u16* right, u16* bottom) {
    if (left) *left = 0; if (top) *top = 0;
    if (right) *right = (u16)g_rfRenderState.gameWidth;
    if (bottom) *bottom = (u16)g_rfRenderState.gameHeight;
}

u16 Device::GXGetNumXfbLines(u16 efbHeight, f32 yScale) { (void)yScale; return efbHeight; }
f32 Device::GXGetYScaleFactor(u16 efbHeight, u16 xfbHeight) { return efbHeight == 0 ? 1.0f : (f32)xfbHeight / (f32)efbHeight; }
void Device::GXAdjustForOverscan(const GXRenderModeObj* rmin, GXRenderModeObj* rmout, u16 hor, u16 ver) { rainfall::logging::stub(); (void)rmin; (void)rmout; (void)hor; (void)ver; }

} // namespace rainfall::gx
