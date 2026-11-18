#ifndef GXT_DRAW_H
#define GXT_DRAW_H

#include "api.h"

#define GXT_ATTRFMT(attr, cnt, type, frac) {attr, cnt, type, frac}

static inline void gxt_ortho(f32 p[4][4]) {
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
            p[r][c] = 0.0f;
    p[0][0] = 2.0f / GXT_WIDTH;
    p[0][3] = -1.0f;
    p[1][1] = -2.0f / GXT_HEIGHT;
    p[1][3] = 1.0f;
    p[2][2] = -1.0f;
    p[2][3] = -1.0f;
    p[3][3] = 1.0f;
}

static inline void gxt_identity(f32 m[3][4]) {
    for (int r = 0; r < 3; r++)
        for (int c = 0; c < 4; c++)
            m[r][c] = (r == c) ? 1.0f : 0.0f;
}

static inline void gxt_vertex_format_color(void) {
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
}

static inline void gxt_vertex_format_texture(void) {
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
}

static inline void gxt_rect(f32 x0, f32 y0, f32 x1, f32 y1, f32 z, u8 r, u8 g, u8 b, u8 a) {
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(x0, y0, z);
    GXColor4u8(r, g, b, a);
    GXPosition3f32(x1, y0, z);
    GXColor4u8(r, g, b, a);
    GXPosition3f32(x1, y1, z);
    GXColor4u8(r, g, b, a);
    GXPosition3f32(x0, y1, z);
    GXColor4u8(r, g, b, a);
    GXEnd();
}

static inline void gxt_tex_rect(f32 x0, f32 y0, f32 x1, f32 y1, f32 z, f32 s1, f32 t1) {
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(x0, y0, z);
    GXTexCoord2f32(0.0f, 0.0f);
    GXPosition3f32(x1, y0, z);
    GXTexCoord2f32(s1, 0.0f);
    GXPosition3f32(x1, y1, z);
    GXTexCoord2f32(s1, t1);
    GXPosition3f32(x0, y1, z);
    GXTexCoord2f32(0.0f, t1);
    GXEnd();
}

static inline void gxt_flush(void* data, u32 size) {
#ifdef GEKKO
    DCFlushRange(data, size);
#else
    (void)data;
    (void)size;
#endif
}

static inline void gxt_vertex_format_color_texture(void) {
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_CLR0, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_CLR0, GX_CLR_RGBA, GX_RGBA8, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_F32, 0);
}

static inline void gxt_vertex_format_normal(void) {
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_NRM, GX_DIRECT);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_NRM, GX_NRM_XYZ, GX_F32, 0);
}

static inline void gxt_texture_replace(void) {
    gxt_vertex_format_texture();
    GXSetNumChans(0);
    GXSetNumTexGens(1);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetTevOp(GX_TEVSTAGE0, GX_REPLACE);
}

static inline void gxt_tex_rect_st(f32 x0, f32 y0, f32 x1, f32 y1, f32 z, f32 s0, f32 t0, f32 s1, f32 t1) {
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(x0, y0, z);
    GXTexCoord2f32(s0, t0);
    GXPosition3f32(x1, y0, z);
    GXTexCoord2f32(s1, t0);
    GXPosition3f32(x1, y1, z);
    GXTexCoord2f32(s1, t1);
    GXPosition3f32(x0, y1, z);
    GXTexCoord2f32(s0, t1);
    GXEnd();
}

#define GXT_FOCAL 415.69f

static inline void gxt_perspective_matrix(f32 p[4][4]) {
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++)
            p[r][c] = 0.0f;
    p[0][0] = 1.299038f;
    p[1][1] = 1.732051f;
    p[2][2] = -0.010101f;
    p[2][3] = -10.10101f;
    p[3][2] = -1.0f;
}

static inline void gxt_use_perspective(void) {
    f32 p[4][4];
    gxt_perspective_matrix(p);
    GXSetProjection(p, GX_PERSPECTIVE);
}

static inline f32 gxt_view_x(f32 px, f32 depth) {
    return (px - 320.0f) * depth / GXT_FOCAL;
}

static inline f32 gxt_view_y(f32 py, f32 depth) {
    return -(py - 240.0f) * depth / GXT_FOCAL;
}

static inline void gxt_view_rect(f32 x0, f32 y0, f32 x1, f32 y1, f32 depth, u8 r, u8 g, u8 b, u8 a) {
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(gxt_view_x(x0, depth), gxt_view_y(y0, depth), -depth);
    GXColor4u8(r, g, b, a);
    GXPosition3f32(gxt_view_x(x1, depth), gxt_view_y(y0, depth), -depth);
    GXColor4u8(r, g, b, a);
    GXPosition3f32(gxt_view_x(x1, depth), gxt_view_y(y1, depth), -depth);
    GXColor4u8(r, g, b, a);
    GXPosition3f32(gxt_view_x(x0, depth), gxt_view_y(y1, depth), -depth);
    GXColor4u8(r, g, b, a);
    GXEnd();
}

#endif
