#include "wide_prim.h"

#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/rf/renderer.h"

#include <cmath>
#include <cstring>

namespace rainfall {
namespace {

struct Proj {
    float mvp[4][4];
    bool remapDepth;
    bool glClipDepth;
};

void initProj(const gx::State& state, Proj* proj) {
    const float(*mv)[4] = state.pnMtx[state.currentPnMtx].pos;
    const float(*p)[4] = state.projection;
    for (int r = 0; r < 4; r++) {
        proj->mvp[r][0] = p[r][0] * mv[0][0] + p[r][1] * mv[1][0] + p[r][2] * mv[2][0];
        proj->mvp[r][1] = p[r][0] * mv[0][1] + p[r][1] * mv[1][1] + p[r][2] * mv[2][1];
        proj->mvp[r][2] = p[r][0] * mv[0][2] + p[r][1] * mv[1][2] + p[r][2] * mv[2][2];
        proj->mvp[r][3] = p[r][0] * mv[0][3] + p[r][1] * mv[1][3] + p[r][2] * mv[2][3] + p[r][3];
    }
    proj->remapDepth = rainfall::renderer::clipDepthRemapEnabled();
    proj->glClipDepth = (g_rfBackend != nullptr &&
                         (g_rfBackend->kind == backend::Kind::Opengl ||
                          g_rfBackend->kind == backend::Kind::Deko3d) &&
                         !g_rfBackend->reversedDepth);
}

bool projectVertex(const Proj& proj, const u8* srcVtx, float ndc[3]) {
    const float* obj = (const float*)srcVtx;
    float clip[4];
    for (int r = 0; r < 4; r++)
        clip[r] = proj.mvp[r][0] * obj[0] + proj.mvp[r][1] * obj[1] + proj.mvp[r][2] * obj[2] +
                  proj.mvp[r][3];
    float w = clip[3];
    if (!(w > 1e-6f)) return false;
    if (proj.remapDepth)
        clip[2] = proj.glClipDepth ? 2.0f * clip[2] + clip[3] : clip[2] + clip[3];
    const float inv = 1.0f / w;
    ndc[0] = clip[0] * inv;
    ndc[1] = clip[1] * inv;
    ndc[2] = clip[2] * inv;
    return true;
}

void emitProjectedTex(u8* dst, const u8* srcVtx, float x, float y, float z, float ds, float dt) {
    memcpy(dst, srcVtx, gpu::kFixedVertexStride);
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

u32 widenLines(const gx::State& state, const u8* src, u32 srcCount, bool lineList, float widthPx,
                 u8* dst) {
    const u32 segCount = lineList ? (srcCount / 2) : (srcCount >= 2 ? srcCount - 1 : 0);
    if (segCount == 0 || !dst) return 0;

    Proj proj;
    initProj(state, &proj);
    const float vpW = state.vpWidth > 0 ? state.vpWidth : 1.0f;
    const float vpH = state.vpHeight > 0 ? state.vpHeight : 1.0f;
    const float halfW = widthPx * 0.5f;
    const float texS =
        (state.lineTexOffsetEnable & 1) ? texOffsetRange(state.lineTexOffset) : 0.0f;

    u32 emitted = 0;
    for (u32 i = 0; i < segCount; i++) {
        const u32 a = lineList ? i * 2 : i;
        const u32 b = lineList ? i * 2 + 1 : i + 1;
        const u8* sa = src + a * gpu::kFixedVertexStride;
        const u8* sb = src + b * gpu::kFixedVertexStride;

        float na[3], nb[3];
        if (!projectVertex(proj, sa, na) || !projectVertex(proj, sb, nb)) continue;

        float ox, oy;
        lineHalfOffset(na[0], na[1], nb[0], nb[1], halfW, vpW, vpH, &ox, &oy);

        u8* p = dst + emitted * gpu::kFixedVertexStride;
        emitProjectedTex(p + 0 * gpu::kFixedVertexStride, sa, na[0] + ox, na[1] + oy, na[2], 0.f, 0.f);
        emitProjectedTex(p + 1 * gpu::kFixedVertexStride, sa, na[0] - ox, na[1] - oy, na[2], texS, 0.f);
        emitProjectedTex(p + 2 * gpu::kFixedVertexStride, sb, nb[0] - ox, nb[1] - oy, nb[2], texS, 0.f);
        emitProjectedTex(p + 3 * gpu::kFixedVertexStride, sa, na[0] + ox, na[1] + oy, na[2], 0.f, 0.f);
        emitProjectedTex(p + 4 * gpu::kFixedVertexStride, sb, nb[0] - ox, nb[1] - oy, nb[2], texS, 0.f);
        emitProjectedTex(p + 5 * gpu::kFixedVertexStride, sb, nb[0] + ox, nb[1] + oy, nb[2], 0.f, 0.f);
        emitted += 6;
    }
    return emitted;
}

u32 widenPoints(const gx::State& state, const u8* src, u32 srcCount, float sizePx, u8* dst) {
    if (srcCount == 0 || !dst) return 0;

    Proj proj;
    initProj(state, &proj);
    const float vpW = state.vpWidth > 0 ? state.vpWidth : 1.0f;
    const float vpH = state.vpHeight > 0 ? state.vpHeight : 1.0f;
    const float halfW = sizePx * 0.5f;
    const float ox = halfW * 2.0f / vpW;
    const float oy = halfW * 2.0f / vpH;
    const float tex =
        (state.pointTexOffsetEnable & 1) ? texOffsetRange(state.pointTexOffset) : 0.0f;

    u32 emitted = 0;
    for (u32 i = 0; i < srcCount; i++) {
        const u8* sv = src + i * gpu::kFixedVertexStride;
        float n[3];
        if (!projectVertex(proj, sv, n)) continue;

        u8* p = dst + emitted * gpu::kFixedVertexStride;
        emitProjectedTex(p + 0 * gpu::kFixedVertexStride, sv, n[0] - ox, n[1] - oy, n[2], 0.f, 0.f);
        emitProjectedTex(p + 1 * gpu::kFixedVertexStride, sv, n[0] + ox, n[1] - oy, n[2], tex, 0.f);
        emitProjectedTex(p + 2 * gpu::kFixedVertexStride, sv, n[0] + ox, n[1] + oy, n[2], tex, tex);
        emitProjectedTex(p + 3 * gpu::kFixedVertexStride, sv, n[0] - ox, n[1] - oy, n[2], 0.f, 0.f);
        emitProjectedTex(p + 4 * gpu::kFixedVertexStride, sv, n[0] + ox, n[1] + oy, n[2], tex, tex);
        emitProjectedTex(p + 5 * gpu::kFixedVertexStride, sv, n[0] - ox, n[1] + oy, n[2], 0.f, tex);
        emitted += 6;
    }
    return emitted;
}

} // namespace rainfall
