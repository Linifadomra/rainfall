#include "wide_prim.h"

#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/rf/renderer.h"

#include <math.h>
#include <string.h>

namespace rainfall {
namespace {

void mul34(const float m[3][4], const float in[3], float out[3]) {
    out[0] = m[0][0] * in[0] + m[0][1] * in[1] + m[0][2] * in[2] + m[0][3];
    out[1] = m[1][0] * in[0] + m[1][1] * in[1] + m[1][2] * in[2] + m[1][3];
    out[2] = m[2][0] * in[0] + m[2][1] * in[1] + m[2][2] * in[2] + m[2][3];
}

void mul44v3(const float m[4][4], const float view[3], float out[4]) {
    out[0] = m[0][0] * view[0] + m[0][1] * view[1] + m[0][2] * view[2] + m[0][3];
    out[1] = m[1][0] * view[0] + m[1][1] * view[1] + m[1][2] * view[2] + m[1][3];
    out[2] = m[2][0] * view[0] + m[2][1] * view[1] + m[2][2] * view[2] + m[2][3];
    out[3] = m[3][0] * view[0] + m[3][1] * view[1] + m[3][2] * view[2] + m[3][3];
}

bool projectVertex(const RFGXState& state, const u8* srcVtx, float ndc[3]) {
    const float* obj = (const float*)srcVtx;
    float view[3];
    mul34(state.pnMtx[state.currentPnMtx].pos, obj, view);
    float clip[4];
    mul44v3(state.projection, view, clip);
    float w = clip[3];
    if (!(w > 1e-6f)) return false;
    if (rfRendererClipDepthRemapEnabled()) {
        const bool glClipDepth = (g_rfBackend != nullptr &&
                                  g_rfBackend->kind == RF_BACKEND_KIND_OPENGL &&
                                  !g_rfBackend->reversedDepth);
        clip[2] = glClipDepth ? 2.0f * clip[2] + clip[3] : clip[2] + clip[3];
    }
    const float inv = 1.0f / w;
    ndc[0] = clip[0] * inv;
    ndc[1] = clip[1] * inv;
    ndc[2] = clip[2] * inv;
    return true;
}

void emitProjectedTex(u8* dst, const u8* srcVtx, float x, float y, float z, float ds, float dt) {
    memcpy(dst, srcVtx, RF_GPU_FIXED_VERTEX_STRIDE);
    float* fp = (float*)dst;
    fp[0] = x;
    fp[1] = y;
    fp[2] = z;
    float* tp = (float*)(dst + 32);
    tp[0] += ds;
    tp[1] += dt;
}

float texOffsetRange(u8 enumVal) {
    static const float kRange[] = {0.f, 1.f / 16.f, 1.f / 8.f, 1.f / 4.f, 1.f / 2.f, 1.f};
    return (enumVal < 6) ? kRange[enumVal] : 0.f;
}

void lineHalfOffset(float ax, float ay, float bx, float by, float halfWidthPx, float vpW, float vpH,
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

} // namespace

u32 rfWidenLines(const RFGXState& state, const u8* src, u32 srcCount, bool lineList, float widthPx,
                 u8* dst) {
    const u32 segCount = lineList ? (srcCount / 2) : (srcCount >= 2 ? srcCount - 1 : 0);
    if (segCount == 0 || !dst) return 0;

    const float vpW = state.vpWidth > 0 ? state.vpWidth : 1.0f;
    const float vpH = state.vpHeight > 0 ? state.vpHeight : 1.0f;
    const float halfW = widthPx * 0.5f;
    const float texS =
        (state.lineTexOffsetEnable & 1) ? texOffsetRange(state.lineTexOffset) : 0.0f;

    u32 emitted = 0;
    for (u32 i = 0; i < segCount; i++) {
        const u32 a = lineList ? i * 2 : i;
        const u32 b = lineList ? i * 2 + 1 : i + 1;
        const u8* sa = src + a * RF_GPU_FIXED_VERTEX_STRIDE;
        const u8* sb = src + b * RF_GPU_FIXED_VERTEX_STRIDE;

        float na[3], nb[3];
        if (!projectVertex(state, sa, na) || !projectVertex(state, sb, nb)) continue;

        float ox, oy;
        lineHalfOffset(na[0], na[1], nb[0], nb[1], halfW, vpW, vpH, &ox, &oy);

        u8* p = dst + emitted * RF_GPU_FIXED_VERTEX_STRIDE;
        emitProjectedTex(p + 0 * RF_GPU_FIXED_VERTEX_STRIDE, sa, na[0] + ox, na[1] + oy, na[2], 0.f, 0.f);
        emitProjectedTex(p + 1 * RF_GPU_FIXED_VERTEX_STRIDE, sa, na[0] - ox, na[1] - oy, na[2], texS, 0.f);
        emitProjectedTex(p + 2 * RF_GPU_FIXED_VERTEX_STRIDE, sb, nb[0] - ox, nb[1] - oy, nb[2], texS, 0.f);
        emitProjectedTex(p + 3 * RF_GPU_FIXED_VERTEX_STRIDE, sa, na[0] + ox, na[1] + oy, na[2], 0.f, 0.f);
        emitProjectedTex(p + 4 * RF_GPU_FIXED_VERTEX_STRIDE, sb, nb[0] - ox, nb[1] - oy, nb[2], texS, 0.f);
        emitProjectedTex(p + 5 * RF_GPU_FIXED_VERTEX_STRIDE, sb, nb[0] + ox, nb[1] + oy, nb[2], 0.f, 0.f);
        emitted += 6;
    }
    return emitted;
}

u32 rfWidenPoints(const RFGXState& state, const u8* src, u32 srcCount, float sizePx, u8* dst) {
    if (srcCount == 0 || !dst) return 0;

    const float vpW = state.vpWidth > 0 ? state.vpWidth : 1.0f;
    const float vpH = state.vpHeight > 0 ? state.vpHeight : 1.0f;
    const float halfW = sizePx * 0.5f;
    const float ox = halfW * 2.0f / vpW;
    const float oy = halfW * 2.0f / vpH;
    const float tex =
        (state.pointTexOffsetEnable & 1) ? texOffsetRange(state.pointTexOffset) : 0.0f;

    u32 emitted = 0;
    for (u32 i = 0; i < srcCount; i++) {
        const u8* sv = src + i * RF_GPU_FIXED_VERTEX_STRIDE;
        float n[3];
        if (!projectVertex(state, sv, n)) continue;

        u8* p = dst + emitted * RF_GPU_FIXED_VERTEX_STRIDE;
        emitProjectedTex(p + 0 * RF_GPU_FIXED_VERTEX_STRIDE, sv, n[0] - ox, n[1] - oy, n[2], 0.f, 0.f);
        emitProjectedTex(p + 1 * RF_GPU_FIXED_VERTEX_STRIDE, sv, n[0] + ox, n[1] - oy, n[2], tex, 0.f);
        emitProjectedTex(p + 2 * RF_GPU_FIXED_VERTEX_STRIDE, sv, n[0] + ox, n[1] + oy, n[2], tex, tex);
        emitProjectedTex(p + 3 * RF_GPU_FIXED_VERTEX_STRIDE, sv, n[0] - ox, n[1] - oy, n[2], 0.f, 0.f);
        emitProjectedTex(p + 4 * RF_GPU_FIXED_VERTEX_STRIDE, sv, n[0] + ox, n[1] + oy, n[2], tex, tex);
        emitProjectedTex(p + 5 * RF_GPU_FIXED_VERTEX_STRIDE, sv, n[0] - ox, n[1] + oy, n[2], 0.f, tex);
        emitted += 6;
    }
    return emitted;
}

} // namespace rainfall
