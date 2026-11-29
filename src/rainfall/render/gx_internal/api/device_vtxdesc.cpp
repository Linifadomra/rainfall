#include "rainfall/render/gx_internal/device.hpp"
#include "rainfall/log.h"
#include "rainfall/render/gx_internal/texture.h"
#include "rainfall/heap_diag.h"
#include "dolphin/gx.h"

namespace rainfall::gx {

GXAttrType Device::ResolveNrmDesc(GXAttr attr, GXAttrType type) {
    if (attr == GX_VA_NRM) {
        if (type != GX_NONE) {
            m_hasNrms = 1;
            m_hasBiNrms = 0;
            m_nrmType = type;
        } else {
            m_hasNrms = 0;
        }
    } else {
        if (type != GX_NONE) {
            m_hasBiNrms = 1;
            m_hasNrms = 0;
            m_nrmType = type;
        } else {
            m_hasBiNrms = 0;
        }
    }
    return (m_hasNrms || m_hasBiNrms) ? m_nrmType : GX_NONE;
}

void Device::GXSetVtxDesc(GXAttr attr, GXAttrType type) {
    if (attr == GX_VA_NRM || attr == GX_VA_NBT) {
        type = ResolveNrmDesc(attr, type);
        attr = GX_VA_NRM;
    }
    if (attr < GX_VA_MAX_ATTR) {
        rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetVtxDesc);
        rainfall::gx::cmdWriteU8((u8)attr);
        rainfall::gx::cmdWriteU8((u8)type);
        m_submitState.vtxDesc[attr] = type;
        state::setDirty(&m_submitState, gx::dirty::Vertex);
    }
}

void Device::GXSetVtxDescv(const GXVtxDescList* attrPtr) {
    if (!attrPtr) return;
    u8 count = 0;
    for (const GXVtxDescList* it = attrPtr; it->attr != GX_VA_NULL; ++it) count++;
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetVtxDescv);
    rainfall::gx::cmdWriteU8(count);
    for (; attrPtr->attr != GX_VA_NULL; attrPtr++) {
        GXAttr attr = attrPtr->attr;
        GXAttrType type = attrPtr->type;
        if (attr == GX_VA_NRM || attr == GX_VA_NBT) {
            type = ResolveNrmDesc(attr, type);
            attr = GX_VA_NRM;
        }
        rainfall::gx::cmdWriteU8((u8)attr);
        rainfall::gx::cmdWriteU8((u8)type);
        if (attr < GX_VA_MAX_ATTR) {
            m_submitState.vtxDesc[attr] = type;
        }
    }
    state::setDirty(&m_submitState, gx::dirty::Vertex);
}

void Device::GXClearVtxDesc(void) {
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxClearVtxDesc);
    m_hasNrms = 0;
    m_hasBiNrms = 0;
    m_nrmType = GX_NONE;
    for (int i = 0; i < GX_VA_MAX_ATTR; i++) m_submitState.vtxDesc[i] = GX_NONE;
    state::setDirty(&m_submitState, gx::dirty::Vertex);
}

void Device::GXSetVtxAttrFmt(GXVtxFmt vtxfmt, GXAttr attr, GXCompCnt cnt, GXCompType type, u8 frac) {
    if (attr == GX_VA_NBT) attr = GX_VA_NRM;
    if (vtxfmt < GX_MAX_VTXFMT && attr < GX_VA_MAX_ATTR) {
        rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetVtxAttrFmt);
        rainfall::gx::cmdWriteU8((u8)vtxfmt);
        rainfall::gx::cmdWriteU8((u8)attr);
        rainfall::gx::cmdWriteU8((u8)cnt);
        rainfall::gx::cmdWriteU8((u8)type);
        rainfall::gx::cmdWriteU8(frac);
        m_submitState.vtxFmts[vtxfmt].attrs[attr].cnt = cnt;
        m_submitState.vtxFmts[vtxfmt].attrs[attr].type = type;
        m_submitState.vtxFmts[vtxfmt].attrs[attr].frac = frac;
        state::setDirty(&m_submitState, gx::dirty::Vertex);
    }
}

void Device::GXSetVtxAttrFmtv(GXVtxFmt vtxfmt, const GXVtxAttrFmtList* list) {
    if (vtxfmt >= GX_MAX_VTXFMT || !list) return;
    u8 count = 0;
    for (const GXVtxAttrFmtList* it = list; it->attr != GX_VA_NULL; ++it) count++;
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetVtxAttrFmtv);
    rainfall::gx::cmdWriteU8((u8)vtxfmt);
    rainfall::gx::cmdWriteU8(count);
    for (; list->attr != GX_VA_NULL; list++) {
        GXAttr attr = (list->attr == GX_VA_NBT) ? GX_VA_NRM : list->attr;
        rainfall::gx::cmdWriteU8((u8)attr);
        rainfall::gx::cmdWriteU8((u8)list->cnt);
        rainfall::gx::cmdWriteU8((u8)list->type);
        rainfall::gx::cmdWriteU8(list->frac);
        if (attr < GX_VA_MAX_ATTR) {
            m_submitState.vtxFmts[vtxfmt].attrs[attr].cnt = list->cnt;
            m_submitState.vtxFmts[vtxfmt].attrs[attr].type = list->type;
            m_submitState.vtxFmts[vtxfmt].attrs[attr].frac = list->frac;
        }
    }
    state::setDirty(&m_submitState, gx::dirty::Vertex);
}

void Device::GXSetArray(GXAttr attr, const void* data, u8 stride) {
    if (attr == GX_VA_NBT) attr = GX_VA_NRM;
    if (attr < GX_VA_MAX_ATTR) {
        rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetArray);
        rainfall::gx::cmdWriteU8((u8)attr);
        rainfall::gx::cmdWriteData(&data, sizeof(data));
        rainfall::gx::cmdWriteU8(stride);
        m_submitState.vtxArrays[attr].data = data;
        m_submitState.vtxArrays[attr].stride = stride;
        m_submitState.vtxArrays[attr].nativeEndian = m_nativeEndianArrays ? 1 : 0;
        m_submitState.vtxArrays[attr].immutable = m_immutableArrays ? 1 : 0;
        state::setDirty(&m_submitState, gx::dirty::Vertex);
    }
}

void Device::GXSetArrayNativeEndian_PC(GXBool native) {
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetArrayNativeEndian);
    rainfall::gx::cmdWriteU8((u8)native);
    m_nativeEndianArrays = native;
}

void Device::GXSetArrayImmutable_PC(GXBool immutable) {
    m_immutableArrays = immutable;
}

void Device::GXInvalidateVtxCache(void) {
    for (int attr = GX_VA_POS; attr <= GX_VA_TEX7; ++attr) {
        if (m_submitState.vtxArrays[attr].data != nullptr) {
            rainfall::dl::cacheNoteCpuWrite(m_submitState.vtxArrays[attr].data, 32);
        }
    }
}

void Device::GXSetTexCoordGen2(GXTexCoordID dst_coord, GXTexGenType func, GXTexGenSrc src_param, u32 mtx, GXBool normalize, u32 pt_texmtx) {
    if (dst_coord < GX_TEXCOORD0 || dst_coord > GX_TEXCOORD7) return;
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetTexCoordGen2);
    rainfall::gx::cmdWriteU8((u8)dst_coord);
    rainfall::gx::cmdWriteU8((u8)func);
    rainfall::gx::cmdWriteU8((u8)src_param);
    rainfall::gx::cmdWriteU32(mtx);
    rainfall::gx::cmdWriteU8((u8)normalize);
    rainfall::gx::cmdWriteU32(pt_texmtx);
    u32 idx = (u32)(dst_coord - GX_TEXCOORD0);
    m_submitState.texCoordGens[idx].type = func;
    m_submitState.texCoordGens[idx].src = src_param;
    m_submitState.texCoordGens[idx].mtx = (GXTexMtx)mtx;
    m_submitState.texCoordGens[idx].normalize = normalize;
    m_submitState.texCoordGens[idx].postMtx = (GXPTTexMtx)pt_texmtx;
    state::setDirty(&m_submitState, gx::dirty::Texgen);
}

void Device::GXSetNumTexGens(u8 nTexGens) {
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxSetNumTexGens);
    rainfall::gx::cmdWriteU8(nTexGens);
    m_submitState.numTexGens = nTexGens;
    for (int i = nTexGens; i < 8; i++)
        m_submitState.texCoordGens[i].type = GX_TG_MTX2x4;
    state::setDirty(&m_submitState, gx::dirty::Texgen);
}

void Device::GXSetLineWidth(u8 width, GXTexOffset texOffsets) {
    m_submitState.lineWidth6 = width;
    m_submitState.lineTexOffset = (u8)texOffsets;
}

void Device::GXSetPointSize(u8 pointSize, GXTexOffset texOffsets) {
    m_submitState.pointSize6 = pointSize;
    m_submitState.pointTexOffset = (u8)texOffsets;
}

void Device::GXEnableTexOffsets(GXTexCoordID coord, u8 line_enable, u8 point_enable) {
    if (coord >= GX_MAX_TEXCOORD) return;
    const u8 bit = (u8)(1u << (u8)coord);
    if (line_enable) m_submitState.lineTexOffsetEnable |= bit;
    else             m_submitState.lineTexOffsetEnable &= (u8)~bit;
    if (point_enable) m_submitState.pointTexOffsetEnable |= bit;
    else              m_submitState.pointTexOffsetEnable &= (u8)~bit;
}

u32 Device::GXGetTexBufferSize(u16 width, u16 height, u32 format, u8 mipmap, u8 max_lod) {
    if (width == 0 || height == 0) return 0;
    u32 totalSize = 0;
    u32 numLevels = mipmap ? (u32)max_lod : 1;
    u16 w = width;
    u16 h = height;
    for (u32 i = 0; i < numLevels; i++) {
        totalSize += Rainfall::getMipByteSize((u8)format, w, h);
        if (w == 1 && h == 1) break;
        if (w > 1) w >>= 1;
        if (h > 1) h >>= 1;
    }
    return totalSize;
}

} // namespace rainfall::gx
