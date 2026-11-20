#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 base[256] __attribute__((aligned(32)));
static u8 offsets[256] __attribute__((aligned(32)));
static int built;

static void base_texel(int x, int y, u8 c[4]) {
    const int on = ((x >> 1) + (y >> 1)) & 1;
    c[0] = on ? 240 : 30;
    c[1] = on ? 200 : 60;
    c[2] = on ? 40 : 180;
    c[3] = 255;
}

static void offset_texel(int x, int y, u8 c[4]) {
    c[0] = (u8)(x * 36);
    c[1] = (u8)(y * 36);
    c[2] = (u8)(128 + (x - y) * 18);
    c[3] = 255;
}

static void cell(int index, f32 scale, GXIndTexBiasSel bias) {
    f32 offset[2][3] = {{scale, 0.0f, 0.0f}, {0.0f, scale, 0.0f}};
    GXSetIndTexMtx(GX_ITM_0, offset, 0);
    GXSetTevIndirect(GX_TEVSTAGE0, GX_INDTEXSTAGE0, GX_ITF_8, bias, GX_ITM_0, GX_ITW_OFF, GX_ITW_OFF, GX_FALSE, GX_FALSE,
                     GX_ITBA_OFF);
    const f32 x = 20.0f + (index % 3) * 200.0f;
    const f32 y = 30.0f + (index / 3) * 210.0f;
    gxt_tex_rect(x, y, x + 160.0f, y + 160.0f, -0.5f, 1.0f, 1.0f);
}

static void draw(void) {
    if (!built) {
        gxt_build_rgba8(base, 8, 8, base_texel);
        gxt_build_rgba8(offsets, 8, 8, offset_texel);
        gxt_flush(base, sizeof(base));
        gxt_flush(offsets, sizeof(offsets));
        built = 1;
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
    GXInitTexObj(&baseObj, base, 8, 8, GX_TF_RGBA8, GX_REPEAT, GX_REPEAT, GX_FALSE);
    GXInitTexObjLOD(&baseObj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXInitTexObj(&offsetObj, offsets, 8, 8, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&offsetObj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&baseObj, GX_TEXMAP0);
    GXLoadTexObj(&offsetObj, GX_TEXMAP1);

    cell(0, 0.02f, GX_ITB_STU);
    cell(1, 0.05f, GX_ITB_STU);
    cell(2, 0.1f, GX_ITB_STU);
    cell(3, 0.05f, GX_ITB_NONE);
    cell(4, -0.05f, GX_ITB_STU);
    cell(5, 0.05f, GX_ITB_ST);
}

GXT_TEST_NO_DISPLAY_LIST(tev, indirect);
