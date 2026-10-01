#include "rainfall/render/gx_internal/device.hpp"
#include "rainfall/render/gx_internal/texture.h"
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
        rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_VTX_DESC);
        rfGXCmdWriteU8((u8)attr);
        rfGXCmdWriteU8((u8)type);
        if (m_submitState.vtxDesc[attr] == type)
            return;
        m_submitState.vtxDesc[attr] = type;
        state::setDirty(&m_submitState, RF_DIRTY_VERTEX);
    }
}

void Device::GXSetVtxDescv(const GXVtxDescList* attrPtr) {
    if (!attrPtr) return;
    u8 count = 0;
    for (const GXVtxDescList* it = attrPtr; it->attr != GX_VA_NULL; ++it) count++;
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_VTX_DESCV);
    rfGXCmdWriteU8(count);
    bool changed = false;
    for (; attrPtr->attr != GX_VA_NULL; attrPtr++) {
        GXAttr attr = attrPtr->attr;
        GXAttrType type = attrPtr->type;
        if (attr == GX_VA_NRM || attr == GX_VA_NBT) {
            type = ResolveNrmDesc(attr, type);
            attr = GX_VA_NRM;
        }
        rfGXCmdWriteU8((u8)attr);
        rfGXCmdWriteU8((u8)type);
        if (attr < GX_VA_MAX_ATTR && m_submitState.vtxDesc[attr] != type) {
            m_submitState.vtxDesc[attr] = type;
            changed = true;
        }
    }
    if (changed)
        state::setDirty(&m_submitState, RF_DIRTY_VERTEX);
}

void Device::GXClearVtxDesc(void) {
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_CLEAR_VTX_DESC);
    m_hasNrms = 0;
    m_hasBiNrms = 0;
    m_nrmType = GX_NONE;
    bool changed = false;
    for (int i = 0; i < GX_VA_MAX_ATTR; i++) {
        if (m_submitState.vtxDesc[i] != GX_NONE) {
            m_submitState.vtxDesc[i] = GX_NONE;
            changed = true;
        }
    }
    if (changed)
        state::setDirty(&m_submitState, RF_DIRTY_VERTEX);
}

void Device::GXSetVtxAttrFmt(GXVtxFmt vtxfmt, GXAttr attr, GXCompCnt cnt, GXCompType type, u8 frac) {
    if (attr == GX_VA_NBT) attr = GX_VA_NRM;
    if (vtxfmt < GX_MAX_VTXFMT && attr < GX_VA_MAX_ATTR) {
        rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_VTX_ATTR_FMT);
        rfGXCmdWriteU8((u8)vtxfmt);
        rfGXCmdWriteU8((u8)attr);
        rfGXCmdWriteU8((u8)cnt);
        rfGXCmdWriteU8((u8)type);
        rfGXCmdWriteU8(frac);
        RFVtxAttrFmt& fmt = m_submitState.vtxFmts[vtxfmt].attrs[attr];
        if (fmt.cnt == cnt && fmt.type == type && fmt.frac == frac)
            return;
        fmt.cnt = cnt;
        fmt.type = type;
        fmt.frac = frac;
        state::setDirty(&m_submitState, RF_DIRTY_VERTEX);
    }
}

void Device::GXSetVtxAttrFmtv(GXVtxFmt vtxfmt, const GXVtxAttrFmtList* list) {
    if (vtxfmt >= GX_MAX_VTXFMT || !list) return;
    u8 count = 0;
    for (const GXVtxAttrFmtList* it = list; it->attr != GX_VA_NULL; ++it) count++;
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_VTX_ATTR_FMTV);
    rfGXCmdWriteU8((u8)vtxfmt);
    rfGXCmdWriteU8(count);
    bool changed = false;
    for (; list->attr != GX_VA_NULL; list++) {
        GXAttr attr = (list->attr == GX_VA_NBT) ? GX_VA_NRM : list->attr;
        rfGXCmdWriteU8((u8)attr);
        rfGXCmdWriteU8((u8)list->cnt);
        rfGXCmdWriteU8((u8)list->type);
        rfGXCmdWriteU8(list->frac);
        if (attr < GX_VA_MAX_ATTR) {
            RFVtxAttrFmt& fmt = m_submitState.vtxFmts[vtxfmt].attrs[attr];
            if (fmt.cnt != list->cnt || fmt.type != list->type || fmt.frac != list->frac) {
                fmt.cnt = list->cnt;
                fmt.type = list->type;
                fmt.frac = list->frac;
                changed = true;
            }
        }
    }
    if (changed)
        state::setDirty(&m_submitState, RF_DIRTY_VERTEX);
}

void Device::GXSetArray(GXAttr attr, const void* data, u8 stride) {
    if (attr == GX_VA_NBT) attr = GX_VA_NRM;
    if (attr < GX_VA_MAX_ATTR) {
        rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_ARRAY);
        rfGXCmdWriteU8((u8)attr);
        rfGXCmdWriteData(&data, sizeof(data));
        rfGXCmdWriteU8(stride);
        RFVtxArray& array = m_submitState.vtxArrays[attr];
        const u8 nativeEndian = m_nativeEndianArrays ? 1 : 0;
        const u8 immutable = m_immutableArrays ? 1 : 0;
        if (array.data == data && array.stride == stride && array.nativeEndian == nativeEndian &&
            array.immutable == immutable)
            return;
        array.data = data;
        array.stride = stride;
        array.nativeEndian = nativeEndian;
        array.immutable = immutable;
        state::setDirty(&m_submitState, RF_DIRTY_VERTEX);
    }
}

void Device::GXSetArrayNativeEndian_PC(GXBool native) {
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_ARRAY_NATIVE_ENDIAN);
    rfGXCmdWriteU8((u8)native);
    m_nativeEndianArrays = native;
}

void Device::GXSetArrayImmutable_PC(GXBool immutable) {
    m_immutableArrays = immutable;
}

void Device::GXInvalidateVtxCache(void) {}  // stub

void Device::GXSetTexCoordGen2(GXTexCoordID dst_coord, GXTexGenType func, GXTexGenSrc src_param, u32 mtx, GXBool normalize, u32 pt_texmtx) {
    if (dst_coord < GX_TEXCOORD0 || dst_coord > GX_TEXCOORD7) return;
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_TEX_COORD_GEN2);
    rfGXCmdWriteU8((u8)dst_coord);
    rfGXCmdWriteU8((u8)func);
    rfGXCmdWriteU8((u8)src_param);
    rfGXCmdWriteU32(mtx);
    rfGXCmdWriteU8((u8)normalize);
    rfGXCmdWriteU32(pt_texmtx);
    u32 idx = (u32)(dst_coord - GX_TEXCOORD0);
    RFTexCoordGen& gen = m_submitState.texCoordGens[idx];
    if (gen.type == func && gen.src == src_param && gen.mtx == (GXTexMtx)mtx &&
        gen.normalize == normalize && gen.postMtx == (GXPTTexMtx)pt_texmtx)
        return;
    gen.type = func;
    gen.src = src_param;
    gen.mtx = (GXTexMtx)mtx;
    gen.normalize = normalize;
    gen.postMtx = (GXPTTexMtx)pt_texmtx;
    state::setDirty(&m_submitState, RF_DIRTY_TEXGEN);
}

void Device::GXSetNumTexGens(u8 nTexGens) {
    rfGXCmdWriteOpcode(RF_GPU_CMD_GX_SET_NUM_TEX_GENS);
    rfGXCmdWriteU8(nTexGens);
    bool changed = m_submitState.numTexGens != nTexGens;
    m_submitState.numTexGens = nTexGens;
    for (int i = nTexGens; i < 8; i++) {
        if (m_submitState.texCoordGens[i].type != GX_TG_MTX2x4) {
            m_submitState.texCoordGens[i].type = GX_TG_MTX2x4;
            changed = true;
        }
    }
    if (changed)
        state::setDirty(&m_submitState, RF_DIRTY_TEXGEN);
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
    (void)coord;
    (void)line_enable;
    (void)point_enable;
}

u32 Device::GXGetTexBufferSize(u16 width, u16 height, u32 format, u8 mipmap, u8 max_lod) {
    if (width == 0 || height == 0) return 0;
    u32 totalSize = 0;
    u32 numLevels = mipmap ? ((u32)max_lod + 1) : 1;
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
