#include "rainfall/render/gx_internal/device.hpp"
#include "rainfall/render/rf/renderer.h"
#include "rainfall/render/rf/widescreen.h"

namespace rainfall::gx {

void Device::GXSetProjection(const f32 mtx[4][4], GXProjectionType type) {
    if (!mtx)
        return;

    f32 canonical[4][4] = {};
    canonical[0][0] = mtx[0][0];
    canonical[1][1] = mtx[1][1];
    canonical[2][2] = mtx[2][2];
    canonical[2][3] = mtx[2][3];
    if (type == GX_ORTHOGRAPHIC) {
        canonical[0][3] = mtx[0][3];
        canonical[1][3] = mtx[1][3];
        canonical[3][3] = 1.0f;
    } else {
        canonical[0][2] = mtx[0][2];
        canonical[1][2] = mtx[1][2];
        canonical[3][2] = -1.0f;
    }

    const bool mirror = rainfall::renderer::isMirrorModeEnabled() && type == GX_ORTHOGRAPHIC;
    const bool wide   = rainfall::widescreen::isEnabled() && type == GX_ORTHOGRAPHIC;
    if (mirror || wide) {
        f32 adjusted[4][4];
        memcpy(adjusted, canonical, sizeof(adjusted));
        if (wide) {
            rainfall::widescreen::applyOrtho(adjusted);
        }
        if (mirror) {
            adjusted[0][0] = -adjusted[0][0];
            adjusted[0][3] = -adjusted[0][3];
        }
        rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetProjection);
        rainfall::gx::cmdWriteU8((u8)type);
        rainfall::gx::cmdWriteData(adjusted, sizeof(Mtx44));
        if (wide) {
            memcpy(m_submitState.projection, adjusted, sizeof(Mtx44));
            if (mirror) {
                m_submitState.projection[0][0] = -m_submitState.projection[0][0];
                m_submitState.projection[0][3] = -m_submitState.projection[0][3];
            }
        } else {
            memcpy(m_submitState.projection, canonical, sizeof(Mtx44));
        }
        m_submitState.projType = type;
        state::setDirty(&m_submitState, gx::dirty::Matrix);
        return;
    }
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetProjection);
    rainfall::gx::cmdWriteU8((u8)type);
    rainfall::gx::cmdWriteData(canonical, sizeof(Mtx44));
    memcpy(m_submitState.projection, canonical, sizeof(Mtx44));
    m_submitState.projType = type;
    state::setDirty(&m_submitState, gx::dirty::Matrix);
}

void Device::GXSetProjectionv(const f32* ptr) {
    if (!ptr)
        return;
    GXProjectionType type = (ptr[0] == 0.0f) ? GX_PERSPECTIVE : GX_ORTHOGRAPHIC;
    f32 mtx[4][4] = {};
    mtx[0][0] = ptr[1];
    mtx[1][1] = ptr[3];
    mtx[2][2] = ptr[5];
    mtx[2][3] = ptr[6];
    if (type == GX_ORTHOGRAPHIC) {
        mtx[0][3] = ptr[2];
        mtx[1][3] = ptr[4];
        mtx[3][3] = 1.0f;
    } else {
        mtx[0][2] = ptr[2];
        mtx[1][2] = ptr[4];
        mtx[3][2] = -1.0f;
    }
    GXSetProjection(mtx, type);
}

void Device::GXGetProjectionv(f32* proj) {
    if (!proj)
        return;
    proj[0] = (m_submitState.projType != GX_PERSPECTIVE) ? 1.0f : 0.0f;
    proj[1] = m_submitState.projection[0][0];
    if (m_submitState.projType == GX_ORTHOGRAPHIC) {
        proj[2] = m_submitState.projection[0][3];
        proj[4] = m_submitState.projection[1][3];
    } else {
        proj[2] = m_submitState.projection[0][2];
        proj[4] = m_submitState.projection[1][2];
    }
    proj[3] = m_submitState.projection[1][1];
    proj[5] = m_submitState.projection[2][2];
    proj[6] = m_submitState.projection[2][3];
}

void Device::GXLoadPosMtxImm(const f32 mtx[3][4], u32 id) {
    u32 idx = id / 3;
    if (idx >= kPnmtx)
        return;
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxLoadPosMtxImm);
    rainfall::gx::cmdWriteU32(id);
    rainfall::gx::cmdWriteData(mtx, sizeof(Mtx34));
    memcpy(m_submitState.pnMtx[idx].pos, mtx, sizeof(Mtx34));
    state::setDirty(&m_submitState, gx::dirty::Posmtx);
}

void Device::GXLoadPosMtxIndx(u16 mtx_indx, u32 id) {
    const VtxArray& array = m_submitState.vtxArrays[GX_POS_MTX_ARRAY];
    if (array.data == nullptr) return;
    const f32(*mtx)[4] = (const f32(*)[4])((const u8*)array.data + (size_t)mtx_indx * array.stride);
    GXLoadPosMtxImm(mtx, id);
}

void Device::GXLoadNrmMtxImm(const f32 mtx[3][4], u32 id) {
    u32 idx = id / 3;
    if (idx >= kPnmtx)
        return;
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxLoadNrmMtxImm);
    rainfall::gx::cmdWriteU32(id);
    rainfall::gx::cmdWriteData(mtx, sizeof(Mtx34));
    for (u32 r = 0; r < 3; r++) {
        for (u32 c = 0; c < 3; c++)
            m_submitState.pnMtx[idx].nrm[r][c] = mtx[r][c];
        m_submitState.pnMtx[idx].nrm[r][3] = 0.0f;
    }
    state::setDirty(&m_submitState, gx::dirty::Posmtx);
}

void Device::GXLoadNrmMtxImm3x3(const f32 mtx[3][3], u32 id) {
    u32 idx = id / 3;
    if (idx >= kPnmtx)
        return;
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxLoadNrmMtxImm3x3);
    rainfall::gx::cmdWriteU32(id);
    rainfall::gx::cmdWriteData(mtx, sizeof(f32) * 9);
    for (u32 r = 0; r < 3; r++) {
        for (u32 c = 0; c < 3; c++)
            m_submitState.pnMtx[idx].nrm[r][c] = mtx[r][c];
        m_submitState.pnMtx[idx].nrm[r][3] = 0.0f;
    }
    state::setDirty(&m_submitState, gx::dirty::Posmtx);
}

void Device::GXLoadNrmMtxIndx3x3(u16 mtx_indx, u32 id) {
    const VtxArray& array = m_submitState.vtxArrays[GX_NRM_MTX_ARRAY];
    if (array.data == nullptr) return;
    const f32(*mtx)[3] = (const f32(*)[3])((const u8*)array.data + (size_t)mtx_indx * array.stride);
    GXLoadNrmMtxImm3x3(mtx, id);
}

void Device::GXSetCurrentMtx(u32 id) {
    u32 idx = id / 3;
    if (idx < kPnmtx) {
        rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetCurrentMtx);
        rainfall::gx::cmdWriteU32(id);
        m_submitState.currentPnMtx = idx;
        state::setDirty(&m_submitState, gx::dirty::Posmtx | gx::dirty::Texgen);
    }
}

void Device::GXLoadTexMtxImm(const f32 mtx[][4], u32 id, GXTexMtxType type) {
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxLoadTexMtxImm);
    rainfall::gx::cmdWriteU32(id);
    rainfall::gx::cmdWriteU8((u8)type);
    if (type == GX_MTX3x4)
        rainfall::gx::cmdWriteData(mtx, sizeof(Mtx34));
    else
        rainfall::gx::cmdWriteData(mtx, sizeof(f32) * 8);
    if (id >= GX_TEXMTX0 && id <= GX_TEXMTX9) {
        u32 idx = (id - GX_TEXMTX0) / 3;
        if (idx < kTexmtx) {
            if (type == GX_MTX3x4)
                memcpy(m_submitState.texMtx[idx], mtx, sizeof(Mtx34));
            else {
                memcpy(m_submitState.texMtx[idx], mtx, sizeof(f32) * 8);
                m_submitState.texMtx[idx][2][0] = 0.0f;
                m_submitState.texMtx[idx][2][1] = 0.0f;
                m_submitState.texMtx[idx][2][2] = 1.0f;
                m_submitState.texMtx[idx][2][3] = 0.0f;
            }
            m_submitState.texMtxValid[idx] = GX_TRUE;
        }
    } else if (id >= GX_PTTEXMTX0 && id <= GX_PTTEXMTX19) {
        u32 idx = (id - GX_PTTEXMTX0) / 3;
        if (idx < kPttexmtx) {
            if (type == GX_MTX3x4)
                memcpy(m_submitState.ptTexMtx[idx], mtx, sizeof(Mtx34));
            else {
                memcpy(m_submitState.ptTexMtx[idx], mtx, sizeof(f32) * 8);
                m_submitState.ptTexMtx[idx][2][0] = 0.0f;
                m_submitState.ptTexMtx[idx][2][1] = 0.0f;
                m_submitState.ptTexMtx[idx][2][2] = 1.0f;
                m_submitState.ptTexMtx[idx][2][3] = 0.0f;
            }
            m_submitState.ptTexMtxValid[idx] = GX_TRUE;
        }
    }
    state::setDirty(&m_submitState, gx::dirty::Matrix);
}

void Device::GXLoadTexMtxIndx(u16 mtx_indx, u32 id, GXTexMtxType type) {
    const VtxArray& array = m_submitState.vtxArrays[GX_TEX_MTX_ARRAY];
    if (array.data == nullptr) return;
    const f32(*mtx)[4] = (const f32(*)[4])((const u8*)array.data + (size_t)mtx_indx * array.stride);
    GXLoadTexMtxImm(mtx, id, type);
}

void Device::GXSetViewport(f32 left, f32 top, f32 wd, f32 ht, f32 nearz, f32 farz) {
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetViewport);
    rainfall::gx::cmdWriteF32(left);
    rainfall::gx::cmdWriteF32(top);
    rainfall::gx::cmdWriteF32(wd);
    rainfall::gx::cmdWriteF32(ht);
    rainfall::gx::cmdWriteF32(nearz);
    rainfall::gx::cmdWriteF32(farz);
    m_submitState.vpLeft = left;
    m_submitState.vpTop = top;
    m_submitState.vpWidth = wd;
    m_submitState.vpHeight = ht;
    m_submitState.vpNearZ = nearz;
    m_submitState.vpFarZ = farz;
    state::setDirty(&m_submitState, gx::dirty::Viewport);
}

void Device::GXSetViewportJitter(f32 left, f32 top, f32 wd, f32 ht, f32 nearz, f32 farz, u32 field) {
    if (field == 0) {
        top -= 0.5f;
    }
    GXSetViewport(left, top, wd, ht, nearz, farz);
}

void Device::GXGetViewportv(f32* viewport) {
    if (!viewport)
        return;
    viewport[0] = m_submitState.vpLeft;
    viewport[1] = m_submitState.vpTop;
    viewport[2] = m_submitState.vpWidth;
    viewport[3] = m_submitState.vpHeight;
    viewport[4] = m_submitState.vpNearZ;
    viewport[5] = m_submitState.vpFarZ;
}

void Device::ApplyScissor() {
    s32 effLeft = (s32)m_rawScissorLeft - m_scissorBoxOffsetX;
    s32 effTop = (s32)m_rawScissorTop - m_scissorBoxOffsetY;
    s32 effWd = (s32)m_rawScissorWidth;
    s32 effHt = (s32)m_rawScissorHeight;
    if (effLeft < 0) {
        effWd += effLeft;
        effLeft = 0;
    }
    if (effTop < 0) {
        effHt += effTop;
        effTop = 0;
    }
    if (effWd < 0) effWd = 0;
    if (effHt < 0) effHt = 0;
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetScissor);
    rainfall::gx::cmdWriteU32((u32)effLeft);
    rainfall::gx::cmdWriteU32((u32)effTop);
    rainfall::gx::cmdWriteU32((u32)effWd);
    rainfall::gx::cmdWriteU32((u32)effHt);
    m_submitState.scissorLeft = (u32)effLeft;
    m_submitState.scissorTop = (u32)effTop;
    m_submitState.scissorWidth = (u32)effWd;
    m_submitState.scissorHeight = (u32)effHt;
    state::setDirty(&m_submitState, gx::dirty::Viewport);
}

void Device::GXSetScissor(u32 left, u32 top, u32 wd, u32 ht) {
    m_rawScissorLeft = left;
    m_rawScissorTop = top;
    m_rawScissorWidth = wd;
    m_rawScissorHeight = ht;
    ApplyScissor();
}

void Device::GXGetScissor(u32* left, u32* top, u32* width, u32* height) {
    if (left)
        *left = m_rawScissorLeft;
    if (top)
        *top = m_rawScissorTop;
    if (width)
        *width = m_rawScissorWidth;
    if (height)
        *height = m_rawScissorHeight;
}

void Device::GXSetScissorBoxOffset(s32 x_off, s32 y_off) {
    m_scissorBoxOffsetX = x_off;
    m_scissorBoxOffsetY = y_off;
    ApplyScissor();
}

void Device::GXSetClipMode(GXClipMode mode) {
    if (m_submitState.clipMode == mode)
        return;

    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetClipMode);
    rainfall::gx::cmdWriteU8((u8)mode);
    m_submitState.clipMode = mode;
    state::setDirty(&m_submitState, gx::dirty::Blend);
}

void Device::GXSetZScaleOffset(f32 scale, f32 offset) {
    (void)scale;
    (void)offset;
}

void Device::GXProject(f32 x, f32 y, f32 z, const f32 mtx[3][4], const f32* pm, const f32* vp, f32* sx,
               f32* sy, f32* sz) {
    if (!pm || !vp || !sx || !sy || !sz)
        return;
    f32 peye_x = mtx[0][3] + ((mtx[0][2] * z) + ((mtx[0][0] * x) + (mtx[0][1] * y)));
    f32 peye_y = mtx[1][3] + ((mtx[1][2] * z) + ((mtx[1][0] * x) + (mtx[1][1] * y)));
    f32 peye_z = mtx[2][3] + ((mtx[2][2] * z) + ((mtx[2][0] * x) + (mtx[2][1] * y)));
    f32 xc, yc, zc, wc;
    if (pm[0] == 0.0f) {
        xc = (peye_x * pm[1]) + (peye_z * pm[2]);
        yc = (peye_y * pm[3]) + (peye_z * pm[4]);
        zc = pm[6] + (peye_z * pm[5]);
        wc = (peye_z != 0.0f) ? (1.0f / -peye_z) : 1.0f;
    } else {
        xc = pm[2] + (peye_x * pm[1]);
        yc = pm[4] + (peye_y * pm[3]);
        zc = pm[6] + (peye_z * pm[5]);
        wc = 1.0f;
    }
    *sx = (vp[2] / 2.0f) + (vp[0] + (wc * (xc * vp[2] / 2.0f)));
    *sy = (vp[3] / 2.0f) + (vp[1] + (wc * (-yc * vp[3] / 2.0f)));
    *sz = vp[5] + (wc * (zc * (vp[5] - vp[4])));
}

} // namespace rainfall::gx
