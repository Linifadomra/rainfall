#define TP_NO_MATH_OVERRIDE
#include "rainfall/render/gx_internal/device.hpp"
#include "dolphin/gx/GXVert.h"
#include <math.h>
#include "../../common/cpu_track.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/rf/renderer.h"

namespace rainfall::gx {

Device::~Device() {
    free(m_imm.buffer);
}

f32 Device::ImmTexScale() {
    u8 ch = m_imm.curTexCoordChannel;
    return (ch < 8) ? m_imm.texScale[ch] : 1.0f;
}

u8* Device::ImmCurVtx() {
    if (!m_imm.inBegin || !m_imm.buffer || m_imm.currentVertex >= m_imm.vertexCount) return NULL;
    if ((m_imm.currentVertex + 1) * RF_GPU_FIXED_VERTEX_STRIDE > m_imm.capacity) return NULL;
    return m_imm.buffer + m_imm.currentVertex * RF_GPU_FIXED_VERTEX_STRIDE;
}

u8 Device::ImmCalcAttrsPerVertex() {
    RFGXState* st = &m_submitState;
    u8 count = 0;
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

namespace {

void ImmMul34(const float m[3][4], const float in[3], float out[3]) {
    out[0] = m[0][0]*in[0] + m[0][1]*in[1] + m[0][2]*in[2] + m[0][3];
    out[1] = m[1][0]*in[0] + m[1][1]*in[1] + m[1][2]*in[2] + m[1][3];
    out[2] = m[2][0]*in[0] + m[2][1]*in[1] + m[2][2]*in[2] + m[2][3];
}

void ImmMul44v3(const float m[4][4], const float view[3], float out[4]) {
    out[0] = m[0][0]*view[0] + m[0][1]*view[1] + m[0][2]*view[2] + m[0][3];
    out[1] = m[1][0]*view[0] + m[1][1]*view[1] + m[1][2]*view[2] + m[1][3];
    out[2] = m[2][0]*view[0] + m[2][1]*view[1] + m[2][2]*view[2] + m[2][3];
    out[3] = m[3][0]*view[0] + m[3][1]*view[1] + m[3][2]*view[2] + m[3][3];
}

bool ImmProjectVertex(const RFGXState& state, const u8* srcVtx, float ndc[3]) {
    const float* obj = (const float*)srcVtx;
    float view[3];
    ImmMul34(state.pnMtx[state.currentPnMtx].pos, obj, view);
    float clip[4];
    ImmMul44v3(state.projection, view, clip);
    float w = clip[3];
    if (!(w > 1e-6f)) return false;
    if (rfRendererClipDepthRemapEnabled()) {
        const bool glClipDepth = (g_rfBackend != nullptr &&
                                  g_rfBackend->kind == RF_BACKEND_KIND_OPENGL &&
                                  !g_rfBackend->reversedDepth);
        clip[2] = glClipDepth ? 2.0f * clip[2] + clip[3] : clip[2] + clip[3];
    }
    float inv = 1.0f / w;
    ndc[0] = clip[0] * inv;
    ndc[1] = clip[1] * inv;
    ndc[2] = clip[2] * inv;
    return true;
}

void ImmEmitProjected(u8* dst, const u8* srcVtx, float x, float y, float z) {
    memcpy(dst, srcVtx, RF_GPU_FIXED_VERTEX_STRIDE);
    float* fp = (float*)dst;
    fp[0] = x;
    fp[1] = y;
    fp[2] = z;
}

void ImmEmitProjectedTex(u8* dst, const u8* srcVtx,
                         float x, float y, float z,
                         float texDS, float texDT) {
    memcpy(dst, srcVtx, RF_GPU_FIXED_VERTEX_STRIDE);
    float* fp = (float*)dst;
    fp[0] = x;
    fp[1] = y;
    fp[2] = z;
    float* tp = (float*)(dst + 32);
    tp[0] += texDS;
    tp[1] += texDT;
}

float ImmTexOffsetRange(u8 enumVal) {
    static const float kRange[] = {0.f, 1.f/16.f, 1.f/8.f, 1.f/4.f, 1.f/2.f, 1.f};
    return (enumVal < 6) ? kRange[enumVal] : 0.f;
}

void ImmLineHalfOffset(float ax, float ay, float bx, float by,
                       float halfWidthPx, float vpW, float vpH,
                       float* ox, float* oy) {
    const float dx = (bx - ax) * vpW * 0.5f;
    const float dy = (ay - by) * vpH * 0.5f;
    if (fabsf(dx) > fabsf(dy)) {
        *ox = 0.0f;
        *oy = ((dx > 0.0f) ? 1.0f : -1.0f) * halfWidthPx * 2.0f / vpH;
    } else {
        *ox = ((dy > 0.0f) ? 1.0f : -1.0f) * halfWidthPx * 2.0f / vpW;
        *oy = 0.0f;
    }
}

} // anonymous namespace

void Device::ImmFlushWideLines(u32 srcCount, float widthPx) {
    bool isList = (m_imm.primitive == GX_LINES);
    u32 segCount = isList ? (srcCount / 2) : (srcCount >= 2 ? srcCount - 1 : 0);
    if (segCount == 0) return;

    float vpW = m_submitState.vpWidth  > 0 ? m_submitState.vpWidth  : 1.0f;
    float vpH = m_submitState.vpHeight > 0 ? m_submitState.vpHeight : 1.0f;
    float halfW = widthPx * 0.5f;
    const float texS = (m_submitState.lineTexOffsetEnable & 1)
                           ? ImmTexOffsetRange(m_submitState.lineTexOffset) : 0.0f;

    u32 outCount = segCount * 6;
    u32 offset = 0;
    u8* dst = rainfall::frame::allocVertices(m_gpuFrameData, outCount, &offset);
    if (!dst) return;

    u32 emitted = 0;
    for (u32 i = 0; i < segCount; i++) {
        u32 a = isList ? i*2     : i;
        u32 b = isList ? i*2 + 1 : i + 1;
        const u8* sa = m_imm.buffer + a * RF_GPU_FIXED_VERTEX_STRIDE;
        const u8* sb = m_imm.buffer + b * RF_GPU_FIXED_VERTEX_STRIDE;

        float na[3], nb[3];
        if (!ImmProjectVertex(m_submitState, sa, na)) continue;
        if (!ImmProjectVertex(m_submitState, sb, nb)) continue;

        float ox, oy;
        ImmLineHalfOffset(na[0], na[1], nb[0], nb[1], halfW, vpW, vpH, &ox, &oy);

        u8* p = dst + emitted * RF_GPU_FIXED_VERTEX_STRIDE;
        ImmEmitProjectedTex(p + 0*RF_GPU_FIXED_VERTEX_STRIDE, sa, na[0] + ox, na[1] + oy, na[2], 0.0f, 0.0f);
        ImmEmitProjectedTex(p + 1*RF_GPU_FIXED_VERTEX_STRIDE, sa, na[0] - ox, na[1] - oy, na[2], texS, 0.0f);
        ImmEmitProjectedTex(p + 2*RF_GPU_FIXED_VERTEX_STRIDE, sb, nb[0] - ox, nb[1] - oy, nb[2], texS, 0.0f);
        ImmEmitProjectedTex(p + 3*RF_GPU_FIXED_VERTEX_STRIDE, sa, na[0] + ox, na[1] + oy, na[2], 0.0f, 0.0f);
        ImmEmitProjectedTex(p + 4*RF_GPU_FIXED_VERTEX_STRIDE, sb, nb[0] - ox, nb[1] - oy, nb[2], texS, 0.0f);
        ImmEmitProjectedTex(p + 5*RF_GPU_FIXED_VERTEX_STRIDE, sb, nb[0] + ox, nb[1] + oy, nb[2], 0.0f, 0.0f);
        emitted += 6;
    }

    if (emitted == 0) return;

    m_submitState.usePreTransformedPos = 1;
    state::setDirty(&m_submitState, RF_DIRTY_TEV);
    rfSubmitDraw(offset, emitted, 0);
    m_submitState.usePreTransformedPos = 0;
    state::setDirty(&m_submitState, RF_DIRTY_TEV);
}

void Device::ImmFlushWidePoints(u32 srcCount, float widthPx) {
    if (srcCount == 0) return;

    float vpW = m_submitState.vpWidth  > 0 ? m_submitState.vpWidth  : 1.0f;
    float vpH = m_submitState.vpHeight > 0 ? m_submitState.vpHeight : 1.0f;
    float halfW = widthPx * 0.5f;
    float ox = halfW * 2.0f / vpW;
    float oy = halfW * 2.0f / vpH;
    const float texRange = (m_submitState.pointTexOffsetEnable & 1)
                               ? ImmTexOffsetRange(m_submitState.pointTexOffset) : 0.0f;

    u32 outCount = srcCount * 6;
    u32 offset = 0;
    u8* dst = rainfall::frame::allocVertices(m_gpuFrameData, outCount, &offset);
    if (!dst) return;

    u32 emitted = 0;
    for (u32 i = 0; i < srcCount; i++) {
        const u8* sv = m_imm.buffer + i * RF_GPU_FIXED_VERTEX_STRIDE;
        float n[3];
        if (!ImmProjectVertex(m_submitState, sv, n)) continue;

        u8* p = dst + emitted * RF_GPU_FIXED_VERTEX_STRIDE;
        ImmEmitProjectedTex(p + 0*RF_GPU_FIXED_VERTEX_STRIDE, sv, n[0] - ox, n[1] - oy, n[2], 0.0f, 0.0f);
        ImmEmitProjectedTex(p + 1*RF_GPU_FIXED_VERTEX_STRIDE, sv, n[0] + ox, n[1] - oy, n[2], texRange, 0.0f);
        ImmEmitProjectedTex(p + 2*RF_GPU_FIXED_VERTEX_STRIDE, sv, n[0] + ox, n[1] + oy, n[2], texRange, texRange);
        ImmEmitProjectedTex(p + 3*RF_GPU_FIXED_VERTEX_STRIDE, sv, n[0] - ox, n[1] - oy, n[2], 0.0f, 0.0f);
        ImmEmitProjectedTex(p + 4*RF_GPU_FIXED_VERTEX_STRIDE, sv, n[0] + ox, n[1] + oy, n[2], texRange, texRange);
        ImmEmitProjectedTex(p + 5*RF_GPU_FIXED_VERTEX_STRIDE, sv, n[0] - ox, n[1] + oy, n[2], 0.0f, texRange);
        emitted += 6;
    }

    if (emitted == 0) return;

    m_submitState.usePreTransformedPos = 1;
    state::setDirty(&m_submitState, RF_DIRTY_TEV);
    rfSubmitDraw(offset, emitted, 0);
    m_submitState.usePreTransformedPos = 0;
    state::setDirty(&m_submitState, RF_DIRTY_TEV);
}

void Device::ImmFlush() {
    if (m_imm.currentVertex == 0 || !m_gpuFrameData) return;

    u32 srcCount = m_imm.currentVertex;

    const bool isLine  = (m_imm.primitive == GX_LINES || m_imm.primitive == GX_LINESTRIP);
    const bool isPoint = (m_imm.primitive == GX_POINTS);
    if (isLine && m_submitState.lineWidth6 >= 6) {
        ImmFlushWideLines(srcCount, m_submitState.lineWidth6 / 6.0f);
        return;
    }
    if (isPoint && m_submitState.pointSize6 >= 6) {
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
            memcpy(dst + (dv++) * RF_GPU_FIXED_VERTEX_STRIDE, m_imm.buffer + v0 * RF_GPU_FIXED_VERTEX_STRIDE, RF_GPU_FIXED_VERTEX_STRIDE);
            memcpy(dst + (dv++) * RF_GPU_FIXED_VERTEX_STRIDE, m_imm.buffer + v1 * RF_GPU_FIXED_VERTEX_STRIDE, RF_GPU_FIXED_VERTEX_STRIDE);
            memcpy(dst + (dv++) * RF_GPU_FIXED_VERTEX_STRIDE, m_imm.buffer + v2 * RF_GPU_FIXED_VERTEX_STRIDE, RF_GPU_FIXED_VERTEX_STRIDE);
            memcpy(dst + (dv++) * RF_GPU_FIXED_VERTEX_STRIDE, m_imm.buffer + v0 * RF_GPU_FIXED_VERTEX_STRIDE, RF_GPU_FIXED_VERTEX_STRIDE);
            memcpy(dst + (dv++) * RF_GPU_FIXED_VERTEX_STRIDE, m_imm.buffer + v2 * RF_GPU_FIXED_VERTEX_STRIDE, RF_GPU_FIXED_VERTEX_STRIDE);
            memcpy(dst + (dv++) * RF_GPU_FIXED_VERTEX_STRIDE, m_imm.buffer + v3 * RF_GPU_FIXED_VERTEX_STRIDE, RF_GPU_FIXED_VERTEX_STRIDE);
        }
    } else if (m_imm.needsFanConvert) {
        u32 dv = 0;
        for (u32 i = 2; i < srcCount; i++) {
            memcpy(dst + (dv++) * RF_GPU_FIXED_VERTEX_STRIDE, m_imm.buffer, RF_GPU_FIXED_VERTEX_STRIDE);
            memcpy(dst + (dv++) * RF_GPU_FIXED_VERTEX_STRIDE, m_imm.buffer + (i - 1) * RF_GPU_FIXED_VERTEX_STRIDE, RF_GPU_FIXED_VERTEX_STRIDE);
            memcpy(dst + (dv++) * RF_GPU_FIXED_VERTEX_STRIDE, m_imm.buffer + i * RF_GPU_FIXED_VERTEX_STRIDE, RF_GPU_FIXED_VERTEX_STRIDE);
        }
    } else {
        memcpy(dst, m_imm.buffer, srcCount * RF_GPU_FIXED_VERTEX_STRIDE);
    }

    rfSubmitDraw(offset, outCount, m_imm.sdlPrim);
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
    u32 needed = (u32)nverts * RF_GPU_FIXED_VERTEX_STRIDE;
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

void Device::GXEnd(void) {
    if (!m_imm.inBegin) return;
    m_imm.inBegin = false;
    m_inBegin = GX_FALSE;
    ImmFlush();
}

namespace {

f32 ImmPosFracScale(const RFGXState& state, u8 vtxFmt) {
    if (vtxFmt >= GX_MAX_VTXFMT)
        return 1.0f;
    const u8 frac = state.vtxFmts[vtxFmt].attrs[GX_VA_POS].frac;
    return frac > 0 ? 1.0f / (f32)(1u << frac) : 1.0f;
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
    ImmAttrWritten();
}
void Device::GXPosition3u8(u8 x, u8 y, u8 z) {
    if (GXIsDLRecording()) { GXParam1u8(x); GXParam1u8(y); GXParam1u8(z); return; }
    const f32 s = ImmPosFracScale(m_submitState, m_imm.vtxFmt);
    GXPosition3f32((f32)x * s, (f32)y * s, (f32)z * s);
}
void Device::GXPosition3s8(s8 x, s8 y, s8 z) {
    if (GXIsDLRecording()) { GXParam1s8(x); GXParam1s8(y); GXParam1s8(z); return; }
    const f32 s = ImmPosFracScale(m_submitState, m_imm.vtxFmt);
    GXPosition3f32((f32)x * s, (f32)y * s, (f32)z * s);
}
void Device::GXPosition3u16(u16 x, u16 y, u16 z) {
    if (GXIsDLRecording()) { GXParam1u16(x); GXParam1u16(y); GXParam1u16(z); return; }
    const f32 s = ImmPosFracScale(m_submitState, m_imm.vtxFmt);
    GXPosition3f32((f32)x * s, (f32)y * s, (f32)z * s);
}
void Device::GXPosition3s16(s16 x, s16 y, s16 z) {
    if (GXIsDLRecording()) { GXParam1s16(x); GXParam1s16(y); GXParam1s16(z); return; }
    const f32 s = ImmPosFracScale(m_submitState, m_imm.vtxFmt);
    GXPosition3f32((f32)x * s, (f32)y * s, (f32)z * s);
}
void Device::GXPosition2f32(f32 x, f32 y) { GXPosition3f32(x, y, 0.0f); }
void Device::GXPosition2u8(u8 x, u8 y) {
    if (GXIsDLRecording()) { GXParam1u8(x); GXParam1u8(y); return; }
    const f32 s = ImmPosFracScale(m_submitState, m_imm.vtxFmt);
    GXPosition3f32((f32)x * s, (f32)y * s, 0.0f);
}
void Device::GXPosition2s8(s8 x, s8 y) {
    if (GXIsDLRecording()) { GXParam1s8(x); GXParam1s8(y); return; }
    const f32 s = ImmPosFracScale(m_submitState, m_imm.vtxFmt);
    GXPosition3f32((f32)x * s, (f32)y * s, 0.0f);
}
void Device::GXPosition2u16(u16 x, u16 y) {
    if (GXIsDLRecording()) { GXParam1u16(x); GXParam1u16(y); return; }
    const f32 s = ImmPosFracScale(m_submitState, m_imm.vtxFmt);
    GXPosition3f32((f32)x * s, (f32)y * s, 0.0f);
}
void Device::GXPosition2s16(s16 x, s16 y) {
    if (GXIsDLRecording()) { GXParam1s16(x); GXParam1s16(y); return; }
    const f32 s = ImmPosFracScale(m_submitState, m_imm.vtxFmt);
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
        x = rfReadF32(p, m_submitState.vtxArrays[GX_VA_POS].nativeEndian); y = rfReadF32(p+4, m_submitState.vtxArrays[GX_VA_POS].nativeEndian);
        if (cnt == GX_POS_XYZ) z = rfReadF32(p+8, m_submitState.vtxArrays[GX_VA_POS].nativeEndian);
    } else if (ct == GX_S16) {
        f32 scale = (f32)(1 << frac);
        x = (f32)rfReadS16(p, m_submitState.vtxArrays[GX_VA_POS].nativeEndian) / scale; y = (f32)rfReadS16(p+2, m_submitState.vtxArrays[GX_VA_POS].nativeEndian) / scale;
        if (cnt == GX_POS_XYZ) z = (f32)rfReadS16(p+4, m_submitState.vtxArrays[GX_VA_POS].nativeEndian) / scale;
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
        x = rfReadF32(p, m_submitState.vtxArrays[GX_VA_POS].nativeEndian); y = rfReadF32(p+4, m_submitState.vtxArrays[GX_VA_POS].nativeEndian);
        if (cnt == GX_POS_XYZ) z = rfReadF32(p+8, m_submitState.vtxArrays[GX_VA_POS].nativeEndian);
    } else if (ct == GX_S16) {
        f32 scale = (f32)(1 << frac);
        x = (f32)rfReadS16(p, m_submitState.vtxArrays[GX_VA_POS].nativeEndian) / scale; y = (f32)rfReadS16(p+2, m_submitState.vtxArrays[GX_VA_POS].nativeEndian) / scale;
        if (cnt == GX_POS_XYZ) z = (f32)rfReadS16(p+4, m_submitState.vtxArrays[GX_VA_POS].nativeEndian) / scale;
    } else if (ct == GX_S8) {
        f32 scale = (frac > 0) ? (f32)(1 << frac) : 1.0f;
        x = (f32)(s8)p[0] / scale; y = (f32)(s8)p[1] / scale;
        if (cnt == GX_POS_XYZ) z = (f32)(s8)p[2] / scale;
    }
    GXPosition3f32(x, y, z);
}

namespace {

void ImmReadNrmFromPtr(const u8* p, GXCompType ct, u8 nf, GXBool nativeEndian, f32* ox, f32* oy, f32* oz) {
    if (ct == GX_S8) { *ox = (f32)(s8)p[0]/64.0f; *oy = (f32)(s8)p[1]/64.0f; *oz = (f32)(s8)p[2]/64.0f; }
    else if (ct == GX_S16) {
        f32 scale = (nf > 0) ? (f32)(1 << nf) : 16384.0f;
        *ox = (f32)rfReadS16(p, nativeEndian)/scale; *oy = (f32)rfReadS16(p+2, nativeEndian)/scale; *oz = (f32)rfReadS16(p+4, nativeEndian)/scale;
    } else {
        *ox = rfReadF32(p, nativeEndian); *oy = rfReadF32(p+4, nativeEndian); *oz = rfReadF32(p+8, nativeEndian);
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
    ImmReadNrmFromPtr(p, ct, nf, m_submitState.vtxArrays[GX_VA_NRM].nativeEndian, &x, &y, &z);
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
    ImmReadNrmFromPtr(p, ct, nf, m_submitState.vtxArrays[GX_VA_NRM].nativeEndian, &x, &y, &z);
    u8* v = ImmCurVtx();
    if (v) {
        float* nfp = (float*)(v + 12);
        nfp[0] = x; nfp[1] = y; nfp[2] = z;
    }
    ImmAttrWritten();
}

void Device::GXColor4u8(u8 r, u8 g, u8 b, u8 a) {
    if (GXIsDLRecording()) { GXParam1u8(r); GXParam1u8(g); GXParam1u8(b); GXParam1u8(a); return; }
    u8* v = ImmCurVtx();
    if (!v) return;
    u8 ch = m_imm.curColorChannel;
    if (ch > 1) ch = 1;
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
    GXColor4u8((r5 << 3) | (r5 >> 2), (g6 << 2) | (g6 >> 4), (b5 << 3) | (b5 >> 2), 255);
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
        u = rfReadF32(p, m_submitState.vtxArrays[GX_VA_TEX0 + ch].nativeEndian);
        if (cnt == GX_TEX_ST) v = rfReadF32(p+4, m_submitState.vtxArrays[GX_VA_TEX0 + ch].nativeEndian);
    } else if (ct == GX_S16 || ct == GX_U16) {
        u = (f32)rfReadS16(p, m_submitState.vtxArrays[GX_VA_TEX0 + ch].nativeEndian) / scale;
        if (cnt == GX_TEX_ST) v = (f32)rfReadS16(p+2, m_submitState.vtxArrays[GX_VA_TEX0 + ch].nativeEndian) / scale;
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
        u = rfReadF32(p, m_submitState.vtxArrays[GX_VA_TEX0 + ch].nativeEndian);
        if (cnt == GX_TEX_ST) v = rfReadF32(p+4, m_submitState.vtxArrays[GX_VA_TEX0 + ch].nativeEndian);
    } else if (ct == GX_S16 || ct == GX_U16) {
        u = (f32)rfReadS16(p, m_submitState.vtxArrays[GX_VA_TEX0 + ch].nativeEndian) / scale;
        if (cnt == GX_TEX_ST) v = (f32)rfReadS16(p+2, m_submitState.vtxArrays[GX_VA_TEX0 + ch].nativeEndian) / scale;
    } else {
        u = (f32)(s8)p[0] / scale;
        if (cnt == GX_TEX_ST) v = (f32)(s8)p[1] / scale;
    }
    GXTexCoord2f32(u, v);
}

void Device::GXMatrixIndex1u8(u8 x) {
    (void)x;
}

} // namespace rainfall::gx
