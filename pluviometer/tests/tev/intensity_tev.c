#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 i4[32] __attribute__((aligned(32)));
static u8 i8[64] __attribute__((aligned(32)));
static int built;

static u8 nibble(int x, int y) {
    return (u8)((x * 5 + y * 3 + 1) & 15);
}

static u8 byte(int x, int y) {
    return (u8)(x * 29 + y * 17 + 11);
}

static void cell(f32 x, f32 y, u8 r, u8 g, u8 b, u8 a) {
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    for (int i = 0; i < 4; i++) {
        const f32 px = x + ((i == 1 || i == 2) ? 160.0f : 0.0f);
        const f32 py = y + ((i >= 2) ? 160.0f : 0.0f);
        GXPosition3f32(px, py, -0.5f);
        GXColor4u8(r, g, b, a);
        GXTexCoord2f32((i == 1 || i == 2) ? 1.0f : 0.0f, (i >= 2) ? 1.0f : 0.0f);
    }
    GXEnd();
}

static void bind_texture(u8 map, void* data, GXTexFmt format) {
    GXTexObj obj;
    GXInitTexObj(&obj, data, 8, 8, format, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&obj, GX_LINEAR, GX_LINEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, map);
}

static void single_stage(void) {
    GXSetNumChans(1);
    GXSetNumTexGens(1);
    GXSetNumTevStages(1);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
}

static void draw(void) {
    if (!built) {
        gxt_build_4bit(i4, 8, 8, nibble);
        gxt_build_8bit(i8, 8, 8, byte);
        gxt_flush(i4, sizeof(i4));
        gxt_flush(i8, sizeof(i8));
        built = 1;
    }
    gxt_vertex_format_color_texture();
    GXInvalidateTexAll();

    single_stage();
    bind_texture(GX_TEXMAP0, i8, GX_TF_I8);
    GXSetTevOp(GX_TEVSTAGE0, GX_MODULATE);
    cell(20.0f, 20.0f, 200, 100, 50, 255);

    bind_texture(GX_TEXMAP0, i4, GX_TF_I4);
    cell(220.0f, 20.0f, 60, 180, 220, 255);

    bind_texture(GX_TEXMAP0, i8, GX_TF_I8);
    GXSetTevOp(GX_TEVSTAGE0, GX_DECAL);
    cell(420.0f, 20.0f, 220, 40, 120, 255);

    GXSetTevOp(GX_TEVSTAGE0, GX_PASSCLR);
    cell(20.0f, 240.0f, 240, 220, 40, 255);
    GXSetTevOp(GX_TEVSTAGE0, GX_MODULATE);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    cell(20.0f, 240.0f, 20, 40, 200, 255);
    GXSetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);

    GXSetTevOp(GX_TEVSTAGE0, GX_REPLACE);
    GXSetAlphaCompare(GX_GREATER, 100, GX_AOP_AND, GX_ALWAYS, 0);
    cell(220.0f, 240.0f, 255, 255, 255, 255);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);

    GXSetNumTexGens(2);
    GXSetNumTevStages(2);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetTexCoordGen(GX_TEXCOORD1, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    GXSetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD1, GX_TEXMAP1, GX_COLOR_NULL);
    bind_texture(GX_TEXMAP0, i8, GX_TF_I8);
    bind_texture(GX_TEXMAP1, i4, GX_TF_I4);
    GXSetTevOp(GX_TEVSTAGE0, GX_MODULATE);
    GXSetTevOp(GX_TEVSTAGE1, GX_MODULATE);
    cell(420.0f, 240.0f, 255, 200, 160, 255);
}

GXT_TEST_NO_DISPLAY_LIST(tev, intensity_tev);
