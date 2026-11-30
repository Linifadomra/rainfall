#define TP_NO_MATH_OVERRIDE
#include "rainfall/render/gx_internal/device.hpp"
#include "dolphin/gx/GXVert.h"
#include "../../common/cpu_track.h"
#include "../../common/wide_prim.h"
#include "rainfall/render/common/vtx_decode.h"

namespace rainfall::gx {
namespace vtx = rainfall::render::vtx;

Device::~Device() {
    free(m_imm.buffer);
}

f32 Device::ImmTexScale() {
    u8 ch = m_imm.curTexCoordChannel;
    return (ch < 8) ? m_imm.texScale[ch] : 1.0f;
}

u8* Device::ImmCurVtx() {
    if (!m_imm.inBegin || !m_imm.buffer || m_imm.currentVertex >= m_imm.vertexCount) return nullptr;
    if ((m_imm.currentVertex + 1) * rainfall::gpu::kFixedVertexStride > m_imm.capacity) return nullptr;
    return m_imm.buffer + m_imm.currentVertex * rainfall::gpu::kFixedVertexStride;
}

u8 Device::ImmCalcAttrsPerVertex() {
    rainfall::gx::State* st = &m_submitState;
    u8 count = 0;
    if (st->vtxDesc[GX_VA_PNMTXIDX] != GX_NONE) count++;
    if (st->vtxDesc[GX_VA_POS] != GX_NONE) count++;
    if (st->vtxDesc[GX_VA_NRM] != GX_NONE) count++;
    if (st->vtxDesc[GX_VA_CLR0] != GX_NONE) count++;
    if (st->vtxDesc[GX_VA_CLR1] != GX_NONE) count++;
    for (int i = 0; i < 8; i++) {
        if (st->vtxDesc[GX_VA_TEX0 + i] != GX_NONE) count++;
    }
    if (count == 0) count = 1;
    return count;
}

static void submitPreTransformed(rainfall::gx::State& state, u32 offset, u32 count) {
    state.usePreTransformedPos = 1;
    state::setDirty(&state, rainfall::gx::dirty::Tev);
    rainfall::draw::submitDraw(offset, count, 0);
    state.usePreTransformedPos = 0;
    state::setDirty(&state, rainfall::gx::dirty::Tev);
}

void Device::ImmFlushWideLines(u32 srcCount, float widthPx) {
    const bool isList = (m_imm.primitive == GX_LINES);
    const u32 outCount = rainfall::widenLineOutCount(srcCount, isList);
    if (outCount == 0) return;

    u32 offset = 0;
    u8* dst = rainfall::frame::allocVertices(m_gpuFrameData, outCount, &offset);
    if (!dst) return;

    const u32 emitted =
        rainfall::widenLines(m_submitState, m_imm.buffer, srcCount, isList, widthPx, dst);
    if (emitted == 0) {
        rainfall::frame::trimVertices(m_gpuFrameData, outCount, 0);
        return;
    }
    if (emitted < outCount)
        rainfall::frame::trimVertices(m_gpuFrameData, outCount, emitted);

    submitPreTransformed(m_submitState, offset, emitted);
}

void Device::ImmFlushWidePoints(u32 srcCount, float widthPx) {
    const u32 outCount = rainfall::widenPointOutCount(srcCount);
    if (outCount == 0) return;

    u32 offset = 0;
    u8* dst = rainfall::frame::allocVertices(m_gpuFrameData, outCount, &offset);
    if (!dst) return;

    const u32 emitted = rainfall::widenPoints(m_submitState, m_imm.buffer, srcCount, widthPx, dst);
    if (emitted == 0) {
        rainfall::frame::trimVertices(m_gpuFrameData, outCount, 0);
        return;
    }
    if (emitted < outCount)
        rainfall::frame::trimVertices(m_gpuFrameData, outCount, emitted);

    submitPreTransformed(m_submitState, offset, emitted);
}

void Device::ImmFlush() {
    if (m_imm.currentVertex == 0 || !m_gpuFrameData) return;

    u32 srcCount = m_imm.currentVertex;

    const bool isLine  = (m_imm.primitive == GX_LINES || m_imm.primitive == GX_LINESTRIP);
    const bool isPoint = (m_imm.primitive == GX_POINTS);
    if (isLine && (m_submitState.lineWidth6 >= 6 || (m_submitState.lineTexOffsetEnable & 1))) {
        ImmFlushWideLines(srcCount, m_submitState.lineWidth6 / 6.0f);
        return;
    }
    if (isPoint && (m_submitState.pointSize6 >= 6 || (m_submitState.pointTexOffsetEnable & 1))) {
        ImmFlushWidePoints(srcCount, m_submitState.pointSize6 / 6.0f);
        return;
    }
    u32 outCount;
    if (m_imm.needsQuadConvert) outCount = (srcCount / 4) * 6;
    else if (m_imm.needsFanConvert) outCount = (srcCount >= 3) ? (srcCount - 2) * 3 : 0;
    else outCount = srcCount;

    if (outCount == 0) return;

    u32 offset = 0;
    u8* dst = rainfall::frame::allocVertices(m_gpuFrameData, outCount, &offset);
    if (!dst) return;

    if (m_imm.needsQuadConvert) {
        u32 quadCount = srcCount / 4;
        u32 dv = 0;
        for (u32 q = 0; q < quadCount; q++) {
            u32 v0 = q * 4, v1 = q * 4 + 1, v2 = q * 4 + 2, v3 = q * 4 + 3;
            memcpy(dst + (dv++) * rainfall::gpu::kFixedVertexStride, m_imm.buffer + v0 * rainfall::gpu::kFixedVertexStride, rainfall::gpu::kFixedVertexStride);
            memcpy(dst + (dv++) * rainfall::gpu::kFixedVertexStride, m_imm.buffer + v1 * rainfall::gpu::kFixedVertexStride, rainfall::gpu::kFixedVertexStride);
            memcpy(dst + (dv++) * rainfall::gpu::kFixedVertexStride, m_imm.buffer + v2 * rainfall::gpu::kFixedVertexStride, rainfall::gpu::kFixedVertexStride);
            memcpy(dst + (dv++) * rainfall::gpu::kFixedVertexStride, m_imm.buffer + v0 * rainfall::gpu::kFixedVertexStride, rainfall::gpu::kFixedVertexStride);
            memcpy(dst + (dv++) * rainfall::gpu::kFixedVertexStride, m_imm.buffer + v2 * rainfall::gpu::kFixedVertexStride, rainfall::gpu::kFixedVertexStride);
            memcpy(dst + (dv++) * rainfall::gpu::kFixedVertexStride, m_imm.buffer + v3 * rainfall::gpu::kFixedVertexStride, rainfall::gpu::kFixedVertexStride);
        }
    } else if (m_imm.needsFanConvert) {
        u32 dv = 0;
        for (u32 i = 2; i < srcCount; i++) {
            memcpy(dst + (dv++) * rainfall::gpu::kFixedVertexStride, m_imm.buffer, rainfall::gpu::kFixedVertexStride);
            memcpy(dst + (dv++) * rainfall::gpu::kFixedVertexStride, m_imm.buffer + (i - 1) * rainfall::gpu::kFixedVertexStride, rainfall::gpu::kFixedVertexStride);
            memcpy(dst + (dv++) * rainfall::gpu::kFixedVertexStride, m_imm.buffer + i * rainfall::gpu::kFixedVertexStride, rainfall::gpu::kFixedVertexStride);
        }
    } else {
        memcpy(dst, m_imm.buffer, srcCount * rainfall::gpu::kFixedVertexStride);
    }

    rainfall::draw::submitDraw(offset, outCount, m_imm.sdlPrim);
}

void Device::ImmAttrWritten() {
    m_imm.attrsSoFar++;
    if (m_imm.attrsSoFar >= m_imm.attrsPerVertex) {
        m_imm.currentVertex++;
        m_imm.curTexCoordChannel = 0;
        m_imm.curColorChannel = 0;
        m_imm.attrsSoFar = 0;
        if (m_imm.currentVertex >= m_imm.vertexCount) {
            m_imm.inBegin = false;
            m_inBegin = GX_FALSE;
            ImmFlush();
        }
    }
}

void Device::GXBegin(GXPrimitive type, GXVtxFmt vtxfmt, u16 nverts) {
    if (GXIsDLRecording()) {
        u8 cmd = (u8)(type | vtxfmt);
        GXCmd1u8(cmd);
        GXParam1u16(nverts);
        return;
    }
    if ((u32)vtxfmt >= GX_MAX_VTXFMT) {
        m_imm.inBegin = false;
        return;
    }
    u32 needed = (u32)nverts * rainfall::gpu::kFixedVertexStride;
    if (needed > m_imm.capacity) {
        u32 newCap = m_imm.capacity ? m_imm.capacity : 8192;
        while (newCap < needed) newCap *= 2;
        u8* newBuf = (u8*)realloc(m_imm.buffer, newCap);
        if (!newBuf) {
            m_imm.inBegin = false;
            m_imm.currentVertex = 0;
            m_imm.vertexCount = 0;
            return;
        }
        memset(newBuf + m_imm.capacity, 0, newCap - m_imm.capacity);
        m_imm.buffer = newBuf;
        m_imm.capacity = newCap;
    }
    m_imm.currentVertex = 0;
    m_imm.vertexCount = nverts;
    m_imm.primitive = (u8)type;
    m_imm.vtxFmt = (u8)vtxfmt;
    m_imm.inBegin = true;
    m_imm.curTexCoordChannel = 0;
    m_imm.curColorChannel = 0;
    m_imm.curMatrixIndex = (u8)m_submitState.currentPnMtx;
    m_imm.attrsPerVertex = ImmCalcAttrsPerVertex();
    m_imm.attrsSoFar = 0;
    for (int i = 0; i < 8; i++) {
        u8 frac = m_submitState.vtxFmts[vtxfmt].attrs[GX_VA_TEX0 + i].frac;
        m_imm.texScale[i] = (frac > 0) ? (f32)(1 << frac) : 1.0f;
    }

    m_imm.needsQuadConvert = false;
    m_imm.needsFanConvert = false;
    m_imm.sdlPrim = 0;
    m_imm.outVertCount = nverts;
    switch (type) {
        case GX_TRIANGLES:     m_imm.sdlPrim = 0; break;
        case GX_TRIANGLESTRIP:
            m_imm.sdlPrim = 1;
            m_imm.outVertCount = nverts;
            break;
        case GX_LINES:         m_imm.sdlPrim = 2; break;
        case GX_LINESTRIP:     m_imm.sdlPrim = 3; break;
        case GX_POINTS:        m_imm.sdlPrim = 4; break;
        case GX_QUADS:
            m_imm.sdlPrim = 0;
            m_imm.needsQuadConvert = true;
            m_imm.outVertCount = (nverts / 4) * 6;
            break;
        case GX_TRIANGLEFAN:
            m_imm.sdlPrim = 0;
            m_imm.needsFanConvert = true;
            m_imm.outVertCount = (nverts >= 3) ? (nverts - 2) * 3 : 0;
            break;
        default: break;
    }
    m_inBegin = GX_TRUE;
}

void Device::GXEnd() {
    if (!m_imm.inBegin) return;
    m_imm.inBegin = false;
    m_inBegin = GX_FALSE;
    ImmFlush();
}

namespace {

f32 immPosFracScale(const rainfall::gx::State& state, u8 vtxFmt) {
    if (vtxFmt >= GX_MAX_VTXFMT)
        return 1.0f;
    const u8 frac = state.vtxFmts[vtxFmt].attrs[GX_VA_POS].frac;
    return frac > 0 ? ldexpf(1.0f, -(int)frac) : 1.0f;
}

} // anonymous namespace

void Device::GXPosition3f32(f32 x, f32 y, f32 z) {
    if (GXIsDLRecording()) { GXParam3f32(x, y, z); return; }
    u8* v = ImmCurVtx();
    if (!v) return;
    float* fp = (float*)v;
    fp[0] = x; fp[1] = y; fp[2] = z;
    v[24] = 255; v[25] = 255; v[26] = 255; v[27] = 255;
    v[28] = 255; v[29] = 255; v[30] = 255; v[31] = 255;
    u32 boneIdx = (u32)m_imm.curMatrixIndex | 0xFFFFFF00u;
    memcpy(v + 48, &boneIdx, sizeof(u32));
    ImmAttrWritten();
}
void Device::GXPosition3u8(u8 x, u8 y, u8 z) {
    if (GXIsDLRecording()) { GXParam1u8(x); GXParam1u8(y); GXParam1u8(z); return; }
    const f32 s = immPosFracScale(m_submitState, m_imm.vtxFmt);
    GXPosition3f32((f32)x * s, (f32)y * s, (f32)z * s);
}
void Device::GXPosition3s8(s8 x, s8 y, s8 z) {
    if (GXIsDLRecording()) { GXParam1s8(x); GXParam1s8(y); GXParam1s8(z); return; }
    const f32 s = immPosFracScale(m_submitState, m_imm.vtxFmt);
    GXPosition3f32((f32)x * s, (f32)y * s, (f32)z * s);
}
void Device::GXPosition3u16(u16 x, u16 y, u16 z) {
    if (GXIsDLRecording()) { GXParam1u16(x); GXParam1u16(y); GXParam1u16(z); return; }
    const f32 s = immPosFracScale(m_submitState, m_imm.vtxFmt);
    GXPosition3f32((f32)x * s, (f32)y * s, (f32)z * s);
}
void Device::GXPosition3s16(s16 x, s16 y, s16 z) {
    if (GXIsDLRecording()) { GXParam1s16(x); GXParam1s16(y); GXParam1s16(z); return; }
    const f32 s = immPosFracScale(m_submitState, m_imm.vtxFmt);
    GXPosition3f32((f32)x * s, (f32)y * s, (f32)z * s);
}
void Device::GXPosition2f32(f32 x, f32 y) { GXPosition3f32(x, y, 0.0f); }
void Device::GXPosition2u8(u8 x, u8 y) {
    if (GXIsDLRecording()) { GXParam1u8(x); GXParam1u8(y); return; }
    const f32 s = immPosFracScale(m_submitState, m_imm.vtxFmt);
    GXPosition3f32((f32)x * s, (f32)y * s, 0.0f);
}
void Device::GXPosition2s8(s8 x, s8 y) {
    if (GXIsDLRecording()) { GXParam1s8(x); GXParam1s8(y); return; }
    const f32 s = immPosFracScale(m_submitState, m_imm.vtxFmt);
    GXPosition3f32((f32)x * s, (f32)y * s, 0.0f);
}
void Device::GXPosition2u16(u16 x, u16 y) {
    if (GXIsDLRecording()) { GXParam1u16(x); GXParam1u16(y); return; }
    const f32 s = immPosFracScale(m_submitState, m_imm.vtxFmt);
    GXPosition3f32((f32)x * s, (f32)y * s, 0.0f);
}
void Device::GXPosition2s16(s16 x, s16 y) {
    if (GXIsDLRecording()) { GXParam1s16(x); GXParam1s16(y); return; }
    const f32 s = immPosFracScale(m_submitState, m_imm.vtxFmt);
    GXPosition3f32((f32)x * s, (f32)y * s, 0.0f);
}

void Device::GXPosition1x8(u8 idx) {
    if (GXIsDLRecording()) { GXParam1u8(idx); return; }
    const u8* arr = (const u8*)m_submitState.vtxArrays[GX_VA_POS].data;
    u8 stride = m_submitState.vtxArrays[GX_VA_POS].stride;
    if (!arr || stride == 0) return;
    const u8* p = arr + (u32)idx * stride;
    GXCompType ct = m_submitState.vtxFmts[m_imm.vtxFmt].attrs[GX_VA_POS].type;
    u8 frac = m_submitState.vtxFmts[m_imm.vtxFmt].attrs[GX_VA_POS].frac;
    GXCompCnt cnt = m_submitState.vtxFmts[m_imm.vtxFmt].attrs[GX_VA_POS].cnt;
    f32 x = 0, y = 0, z = 0;
    if (ct == GX_F32) {
        x = rainfall::endian::readF32(p, m_submitState.vtxArrays[GX_VA_POS].nativeEndian); y = rainfall::endian::readF32(p+4, m_submitState.vtxArrays[GX_VA_POS].nativeEndian);
        if (cnt == GX_POS_XYZ) z = rainfall::endian::readF32(p+8, m_submitState.vtxArrays[GX_VA_POS].nativeEndian);
    } else if (ct == GX_S16) {
        f32 scale = (f32)(1 << frac);
        x = (f32)rainfall::endian::readS16(p, m_submitState.vtxArrays[GX_VA_POS].nativeEndian) / scale; y = (f32)rainfall::endian::readS16(p+2, m_submitState.vtxArrays[GX_VA_POS].nativeEndian) / scale;
        if (cnt == GX_POS_XYZ) z = (f32)rainfall::endian::readS16(p+4, m_submitState.vtxArrays[GX_VA_POS].nativeEndian) / scale;
    } else if (ct == GX_S8) {
        f32 scale = (frac > 0) ? (f32)(1 << frac) : 1.0f;
        x = (f32)(s8)p[0] / scale; y = (f32)(s8)p[1] / scale;
        if (cnt == GX_POS_XYZ) z = (f32)(s8)p[2] / scale;
    }
    GXPosition3f32(x, y, z);
}
void Device::GXPosition1x16(u16 idx) {
    if (GXIsDLRecording()) { GXParam1u16(idx); return; }
    const u8* arr = (const u8*)m_submitState.vtxArrays[GX_VA_POS].data;
    u8 stride = m_submitState.vtxArrays[GX_VA_POS].stride;
    if (!arr || stride == 0) return;
    const u8* p = arr + (u32)idx * stride;
    GXCompType ct = m_submitState.vtxFmts[m_imm.vtxFmt].attrs[GX_VA_POS].type;
    u8 frac = m_submitState.vtxFmts[m_imm.vtxFmt].attrs[GX_VA_POS].frac;
    GXCompCnt cnt = m_submitState.vtxFmts[m_imm.vtxFmt].attrs[GX_VA_POS].cnt;
    f32 x = 0, y = 0, z = 0;
    if (ct == GX_F32) {
        x = rainfall::endian::readF32(p, m_submitState.vtxArrays[GX_VA_POS].nativeEndian); y = rainfall::endian::readF32(p+4, m_submitState.vtxArrays[GX_VA_POS].nativeEndian);
        if (cnt == GX_POS_XYZ) z = rainfall::endian::readF32(p+8, m_submitState.vtxArrays[GX_VA_POS].nativeEndian);
    } else if (ct == GX_S16) {
        f32 scale = (f32)(1 << frac);
        x = (f32)rainfall::endian::readS16(p, m_submitState.vtxArrays[GX_VA_POS].nativeEndian) / scale; y = (f32)rainfall::endian::readS16(p+2, m_submitState.vtxArrays[GX_VA_POS].nativeEndian) / scale;
        if (cnt == GX_POS_XYZ) z = (f32)rainfall::endian::readS16(p+4, m_submitState.vtxArrays[GX_VA_POS].nativeEndian) / scale;
    } else if (ct == GX_S8) {
        f32 scale = (frac > 0) ? (f32)(1 << frac) : 1.0f;
        x = (f32)(s8)p[0] / scale; y = (f32)(s8)p[1] / scale;
        if (cnt == GX_POS_XYZ) z = (f32)(s8)p[2] / scale;
    }
    GXPosition3f32(x, y, z);
}

namespace {

void immReadNrmFromPtr(const u8* p, GXCompType ct, u8 nf, GXBool nativeEndian, f32* ox, f32* oy, f32* oz) {
    if (ct == GX_S8) { *ox = (f32)(s8)p[0]/64.0f; *oy = (f32)(s8)p[1]/64.0f; *oz = (f32)(s8)p[2]/64.0f; }
    else if (ct == GX_S16) {
        f32 scale = (nf > 0) ? (f32)(1 << nf) : 16384.0f;
        *ox = (f32)rainfall::endian::readS16(p, nativeEndian)/scale; *oy = (f32)rainfall::endian::readS16(p+2, nativeEndian)/scale; *oz = (f32)rainfall::endian::readS16(p+4, nativeEndian)/scale;
    } else {
        *ox = rainfall::endian::readF32(p, nativeEndian); *oy = rainfall::endian::readF32(p+4, nativeEndian); *oz = rainfall::endian::readF32(p+8, nativeEndian);
    }
}

} // anonymous namespace

void Device::GXNormal3f32(f32 x, f32 y, f32 z) {
    if (GXIsDLRecording()) { GXParam3f32(x, y, z); return; }
    u8* v = ImmCurVtx();
    if (!v) return;
    float* nfp = (float*)(v + 12);
    nfp[0] = x; nfp[1] = y; nfp[2] = z;
    ImmAttrWritten();
}
void Device::GXNormal3s16(s16 x, s16 y, s16 z) {
    if (GXIsDLRecording()) { GXParam1s16(x); GXParam1s16(y); GXParam1s16(z); return; }
    GXNormal3f32(x/16384.0f, y/16384.0f, z/16384.0f);
}
void Device::GXNormal3s8(s8 x, s8 y, s8 z) {
    if (GXIsDLRecording()) { GXParam1s8(x); GXParam1s8(y); GXParam1s8(z); return; }
    GXNormal3f32(x/64.0f, y/64.0f, z/64.0f);
}
void Device::GXNormal1x8(u8 idx) {
    if (GXIsDLRecording()) { GXParam1u8(idx); return; }
    const u8* arr = (const u8*)m_submitState.vtxArrays[GX_VA_NRM].data;
    u8 stride = m_submitState.vtxArrays[GX_VA_NRM].stride;
    if (!arr || stride == 0) return;
    const u8* p = arr + (u32)idx * stride;
    GXCompType ct = m_submitState.vtxFmts[m_imm.vtxFmt].attrs[GX_VA_NRM].type;
    u8 nf = m_submitState.vtxFmts[m_imm.vtxFmt].attrs[GX_VA_NRM].frac;
    f32 x = 0, y = 0, z = 0;
    immReadNrmFromPtr(p, ct, nf, m_submitState.vtxArrays[GX_VA_NRM].nativeEndian, &x, &y, &z);
    u8* v = ImmCurVtx();
    if (v) {
        float* nfp = (float*)(v + 12);
        nfp[0] = x; nfp[1] = y; nfp[2] = z;
    }
    ImmAttrWritten();
}
void Device::GXNormal1x16(u16 idx) {
    if (GXIsDLRecording()) { GXParam1u16(idx); return; }
    const u8* arr = (const u8*)m_submitState.vtxArrays[GX_VA_NRM].data;
    u8 stride = m_submitState.vtxArrays[GX_VA_NRM].stride;
    if (!arr || stride == 0) return;
    const u8* p = arr + (u32)idx * stride;
    GXCompType ct = m_submitState.vtxFmts[m_imm.vtxFmt].attrs[GX_VA_NRM].type;
    u8 nf = m_submitState.vtxFmts[m_imm.vtxFmt].attrs[GX_VA_NRM].frac;
    f32 x = 0, y = 0, z = 0;
    immReadNrmFromPtr(p, ct, nf, m_submitState.vtxArrays[GX_VA_NRM].nativeEndian, &x, &y, &z);
    u8* v = ImmCurVtx();
    if (v) {
        float* nfp = (float*)(v + 12);
        nfp[0] = x; nfp[1] = y; nfp[2] = z;
    }
    ImmAttrWritten();
}

static bool immColorOpaqueAlpha(const rainfall::gx::State& st, u8 vtxFmt, u8 ch) {
    if (vtxFmt >= GX_MAX_VTXFMT) return false;
    const auto& attr = st.vtxFmts[vtxFmt].attrs[GX_VA_CLR0 + ch];
    return attr.cnt == GX_CLR_RGB || attr.type == GX_RGBX8;
}

void Device::GXColor4u8(u8 r, u8 g, u8 b, u8 a) {
    if (GXIsDLRecording()) { GXParam1u8(r); GXParam1u8(g); GXParam1u8(b); GXParam1u8(a); return; }
    u8* v = ImmCurVtx();
    if (!v) return;
    u8 ch = m_imm.curColorChannel;
    if (ch > 1) ch = 1;
    if (immColorOpaqueAlpha(m_submitState, m_imm.vtxFmt, ch))
        a = 255;
    u32 off = (ch == 0) ? 24 : 28;
    v[off] = r; v[off+1] = g; v[off+2] = b; v[off+3] = a;
    m_imm.curColorChannel++;
    ImmAttrWritten();
}
void Device::GXColor1u32(u32 c) { GXColor4u8((c>>24)&0xFF, (c>>16)&0xFF, (c>>8)&0xFF, c&0xFF); }
void Device::GXColor3u8(u8 r, u8 g, u8 b) { GXColor4u8(r, g, b, 255); }
void Device::GXColor1u16(u16 c) {
    if (GXIsDLRecording()) { GXParam1u16(c); return; }
    u8 ch = m_imm.curColorChannel;
    if (ch > 1) ch = 1;
    GXCompType type = GX_RGB565;
    if (m_imm.vtxFmt < GX_MAX_VTXFMT)
        type = m_submitState.vtxFmts[m_imm.vtxFmt].attrs[GX_VA_CLR0 + ch].type;
    if (type == GX_RGBA4) {
        GXColor4u8(((c >> 12) & 0xF) * 17, ((c >> 8) & 0xF) * 17, ((c >> 4) & 0xF) * 17, (c & 0xF) * 17);
        return;
    }
    const u8 r5 = (c >> 11) & 0x1F, g6 = (c >> 5) & 0x3F, b5 = c & 0x1F;
    GXColor4u8(vtx::expand5to8(r5), vtx::expand6to8(g6), vtx::expand5to8(b5), 255);
}
void Device::GXColor1x8(u8 idx) {
    if (GXIsDLRecording()) { GXParam1u8(idx); return; }
    u8 ch = m_imm.curColorChannel;
    if (ch > 1) ch = 1;
    const u8* arr = (const u8*)m_submitState.vtxArrays[GX_VA_CLR0 + ch].data;
    u8 stride = m_submitState.vtxArrays[GX_VA_CLR0 + ch].stride;
    if (!arr || stride == 0) { GXColor4u8(255, 255, 255, 255); return; }
    const u8* p = arr + (u32)idx * stride;
    GXColor4u8(p[0], p[1], p[2], (stride >= 4) ? p[3] : 255);
}
void Device::GXColor1x16(u16 idx) {
    if (GXIsDLRecording()) { GXParam1u16(idx); return; }
    u8 ch = m_imm.curColorChannel;
    if (ch > 1) ch = 1;
    const u8* arr = (const u8*)m_submitState.vtxArrays[GX_VA_CLR0 + ch].data;
    u8 stride = m_submitState.vtxArrays[GX_VA_CLR0 + ch].stride;
    if (!arr || stride == 0) { GXColor4u8(255, 255, 255, 255); return; }
    const u8* p = arr + (u32)idx * stride;
    GXColor4u8(p[0], p[1], p[2], (stride >= 4) ? p[3] : 255);
}

void Device::GXTexCoord2f32(f32 s, f32 t) {
    if (GXIsDLRecording()) { GXParam1f32(s); GXParam1f32(t); return; }
    u8* v = ImmCurVtx();
    if (!v) return;
    u8 ch = m_imm.curTexCoordChannel;
    if (ch >= 8) return;
    if (ch >= 2) { m_imm.curTexCoordChannel++; ImmAttrWritten(); return; }
    float* tfp = (float*)(v + 32 + ch * 8);
    tfp[0] = s; tfp[1] = t;
    m_imm.curTexCoordChannel++;
    ImmAttrWritten();
}
void Device::GXTexCoord2s16(s16 s, s16 t) {
    f32 scale = ImmTexScale();
    GXTexCoord2f32((f32)s / scale, (f32)t / scale);
}
void Device::GXTexCoord2u16(u16 s, u16 t) {
    f32 scale = ImmTexScale();
    GXTexCoord2f32((f32)s / scale, (f32)t / scale);
}
void Device::GXTexCoord2s8(s8 s, s8 t) {
    f32 scale = ImmTexScale();
    GXTexCoord2f32((f32)s / scale, (f32)t / scale);
}
void Device::GXTexCoord2u8(u8 s, u8 t) {
    f32 scale = ImmTexScale();
    GXTexCoord2f32((f32)s / scale, (f32)t / scale);
}
void Device::GXTexCoord1f32(f32 s) { GXTexCoord2f32(s, 0.0f); }
void Device::GXTexCoord1s16(s16 s) {
    f32 scale = ImmTexScale();
    GXTexCoord2f32((f32)s / scale, 0.0f);
}
void Device::GXTexCoord1u16(u16 s) {
    f32 scale = ImmTexScale();
    GXTexCoord2f32((f32)s / scale, 0.0f);
}
void Device::GXTexCoord1s8(s8 s) {
    f32 scale = ImmTexScale();
    GXTexCoord2f32((f32)s / scale, 0.0f);
}
void Device::GXTexCoord1u8(u8 s) {
    f32 scale = ImmTexScale();
    GXTexCoord2f32((f32)s / scale, 0.0f);
}
void Device::GXTexCoord1x8(u8 idx) {
    if (GXIsDLRecording()) { GXParam1u8(idx); return; }
    u8 ch = m_imm.curTexCoordChannel;
    if (ch >= 8) return;
    const u8* arr = (const u8*)m_submitState.vtxArrays[GX_VA_TEX0 + ch].data;
    u8 stride = m_submitState.vtxArrays[GX_VA_TEX0 + ch].stride;
    if (!arr || stride == 0) { GXTexCoord2f32(0.0f, 0.0f); return; }
    const u8* p = arr + (u32)idx * stride;
    GXCompType ct = m_submitState.vtxFmts[m_imm.vtxFmt].attrs[GX_VA_TEX0 + ch].type;
    u8 frac = m_submitState.vtxFmts[m_imm.vtxFmt].attrs[GX_VA_TEX0 + ch].frac;
    GXCompCnt cnt = m_submitState.vtxFmts[m_imm.vtxFmt].attrs[GX_VA_TEX0 + ch].cnt;
    f32 scale = (frac > 0) ? (f32)(1 << frac) : 1.0f;
    f32 u = 0, v = 0;
    if (ct == GX_F32) {
        u = rainfall::endian::readF32(p, m_submitState.vtxArrays[GX_VA_TEX0 + ch].nativeEndian);
        if (cnt == GX_TEX_ST) v = rainfall::endian::readF32(p+4, m_submitState.vtxArrays[GX_VA_TEX0 + ch].nativeEndian);
    } else if (ct == GX_S16 || ct == GX_U16) {
        u = (f32)rainfall::endian::readS16(p, m_submitState.vtxArrays[GX_VA_TEX0 + ch].nativeEndian) / scale;
        if (cnt == GX_TEX_ST) v = (f32)rainfall::endian::readS16(p+2, m_submitState.vtxArrays[GX_VA_TEX0 + ch].nativeEndian) / scale;
    } else {
        u = (f32)(s8)p[0] / scale;
        if (cnt == GX_TEX_ST) v = (f32)(s8)p[1] / scale;
    }
    GXTexCoord2f32(u, v);
}
void Device::GXTexCoord1x16(u16 idx) {
    if (GXIsDLRecording()) { GXParam1u16(idx); return; }
    u8 ch = m_imm.curTexCoordChannel;
    if (ch >= 8) return;
    const u8* arr = (const u8*)m_submitState.vtxArrays[GX_VA_TEX0 + ch].data;
    u8 stride = m_submitState.vtxArrays[GX_VA_TEX0 + ch].stride;
    if (!arr || stride == 0) { GXTexCoord2f32(0.0f, 0.0f); return; }
    const u8* p = arr + (u32)idx * stride;
    GXCompType ct = m_submitState.vtxFmts[m_imm.vtxFmt].attrs[GX_VA_TEX0 + ch].type;
    u8 frac = m_submitState.vtxFmts[m_imm.vtxFmt].attrs[GX_VA_TEX0 + ch].frac;
    GXCompCnt cnt = m_submitState.vtxFmts[m_imm.vtxFmt].attrs[GX_VA_TEX0 + ch].cnt;
    f32 scale = (frac > 0) ? (f32)(1 << frac) : 1.0f;
    f32 u = 0, v = 0;
    if (ct == GX_F32) {
        u = rainfall::endian::readF32(p, m_submitState.vtxArrays[GX_VA_TEX0 + ch].nativeEndian);
        if (cnt == GX_TEX_ST) v = rainfall::endian::readF32(p+4, m_submitState.vtxArrays[GX_VA_TEX0 + ch].nativeEndian);
    } else if (ct == GX_S16 || ct == GX_U16) {
        u = (f32)rainfall::endian::readS16(p, m_submitState.vtxArrays[GX_VA_TEX0 + ch].nativeEndian) / scale;
        if (cnt == GX_TEX_ST) v = (f32)rainfall::endian::readS16(p+2, m_submitState.vtxArrays[GX_VA_TEX0 + ch].nativeEndian) / scale;
    } else {
        u = (f32)(s8)p[0] / scale;
        if (cnt == GX_TEX_ST) v = (f32)(s8)p[1] / scale;
    }
    GXTexCoord2f32(u, v);
}

void Device::GXMatrixIndex1u8(u8 x) {
    if (GXIsDLRecording()) { GXParam1u8(x); return; }
    u8 slot = x / 3;
    if (x % 3 != 0 || slot >= rainfall::gx::kPnmtx)
        slot = 0;
    m_imm.curMatrixIndex = slot;
    u8* v = ImmCurVtx();
    if (v) {
        u32 boneIdx = (u32)slot | 0xFFFFFF00u;
        memcpy(v + 48, &boneIdx, sizeof(u32));
    }
    if (m_submitState.vtxDesc[GX_VA_PNMTXIDX] != GX_NONE)
        ImmAttrWritten();
}

} // namespace rainfall::gx
