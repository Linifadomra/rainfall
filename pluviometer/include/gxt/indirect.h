#ifndef GXT_INDIRECT_H
#define GXT_INDIRECT_H

#include "gxt.h"
#include "tex.h"

static u8 gxt_ind_base[256] __attribute__((aligned(32)));
static u8 gxt_ind_offsets[256] __attribute__((aligned(32)));
static int gxt_ind_built;

static inline void gxt_ind_base_texel(int x, int y, u8 c[4]) {
    const int on = ((x >> 1) + (y >> 1)) & 1;
    c[0] = on ? 240 : 30;
    c[1] = on ? 200 : 60;
    c[2] = on ? 40 : 180;
    c[3] = 255;
}

static inline void gxt_ind_offset_texel(int x, int y, u8 c[4]) {
    c[0] = (u8)(x * 36);
    c[1] = (u8)(y * 36);
    c[2] = (u8)(128 + (x - y) * 18);
    c[3] = 255;
}

static inline void gxt_ind_prepare(void) {
    if (!gxt_ind_built) {
        gxt_build_rgba8(gxt_ind_base, 8, 8, gxt_ind_base_texel);
        gxt_build_rgba8(gxt_ind_offsets, 8, 8, gxt_ind_offset_texel);
        gxt_flush(gxt_ind_base, sizeof(gxt_ind_base));
        gxt_flush(gxt_ind_offsets, sizeof(gxt_ind_offsets));
        gxt_ind_built = 1;
    }
    gxt_vertex_format_texture();
    GXSetNumChans(0);
    GXSetNumTexGens(2);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetTexCoordGen(GX_TEXCOORD1, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetNumIndStages(1);
    GXSetIndTexOrder(GX_INDTEXSTAGE0, GX_TEXCOORD1, GX_TEXMAP1);
    GXSetIndTexCoordScale(GX_INDTEXSTAGE0, GX_ITS_1, GX_ITS_1);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetTevOp(GX_TEVSTAGE0, GX_REPLACE);
    GXInvalidateTexAll();

    GXTexObj baseObj;
    GXTexObj offsetObj;
    GXInitTexObj(&baseObj, gxt_ind_base, 8, 8, GX_TF_RGBA8, GX_REPEAT, GX_REPEAT, GX_FALSE);
    GXInitTexObjLOD(&baseObj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXInitTexObj(&offsetObj, gxt_ind_offsets, 8, 8, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&offsetObj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&baseObj, GX_TEXMAP0);
    GXLoadTexObj(&offsetObj, GX_TEXMAP1);
}

static inline void gxt_ind_matrix(f32 a, f32 b, f32 c, f32 d) {
    f32 m[2][3] = {{a, b, 0.0f}, {c, d, 0.0f}};
    GXSetIndTexMtx(GX_ITM_0, m, 0);
}

static inline void gxt_ind_quad(int index, f32 repeat) {
    const f32 x = 20.0f + (index % 3) * 200.0f;
    const f32 y = 30.0f + (index / 3) * 210.0f;
    gxt_tex_rect(x, y, x + 160.0f, y + 160.0f, -0.5f, repeat, repeat);
}

#endif
