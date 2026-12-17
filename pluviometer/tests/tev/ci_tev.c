#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 tex_a[64] __attribute__((aligned(32)));
static u8 tex_b[32] __attribute__((aligned(32)));
static u8 palette_a[512] __attribute__((aligned(32)));
static u8 palette_b[32] __attribute__((aligned(32)));
static int built;

static u16 palette_entry(int i, int salt) {
    const u32 v = (u32)(i * 2477 + salt * 6091 + (i * i) * 131 + 17);
    return (u16)(v ^ (v >> 7));
}

static void fill_palette(u8* out, int count, int salt) {
    for (int i = 0; i < count; i++) {
        const u16 v = palette_entry(i, salt);
        out[i * 2] = (u8)(v >> 8);
        out[i * 2 + 1] = (u8)v;
    }
}

static u8 index_a(int x, int y) {
    return (u8)(x * 29 + y * 41 + 7);
}

static u8 index_b(int x, int y) {
    return (u8)((x * 3 + y * 5) & 15);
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

static void bind_texture(u8 map, int is8) {
    GXTexObj obj;
    if (is8) {
        GXInitTexObjCI(&obj, tex_a, 8, 8, GX_TF_C8, GX_CLAMP, GX_CLAMP, GX_FALSE, GX_BIGTLUT0);
    } else {
        GXInitTexObjCI(&obj, tex_b, 8, 8, GX_TF_C4, GX_CLAMP, GX_CLAMP, GX_FALSE, GX_TLUT0);
    }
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
        gxt_build_8bit(tex_a, 8, 8, index_a);
        gxt_build_4bit(tex_b, 8, 8, index_b);
        fill_palette(palette_a, 256, 3);
        fill_palette(palette_b, 16, 9);
        gxt_flush(tex_a, sizeof(tex_a));
        gxt_flush(tex_b, sizeof(tex_b));
        gxt_flush(palette_a, sizeof(palette_a));
        gxt_flush(palette_b, sizeof(palette_b));
        built = 1;
    }
    gxt_vertex_format_color_texture();
    GXInvalidateTexAll();

    GXTlutObj tlut_a;
    GXTlutObj tlut_b;
    GXInitTlutObj(&tlut_a, palette_a, GX_TL_RGB5A3, 256);
    GXLoadTlut(&tlut_a, GX_BIGTLUT0);
    GXInitTlutObj(&tlut_b, palette_b, GX_TL_RGB5A3, 16);
    GXLoadTlut(&tlut_b, GX_TLUT0);

    single_stage();
    bind_texture(GX_TEXMAP0, 1);
    GXSetTevOp(GX_TEVSTAGE0, GX_MODULATE);
    cell(20.0f, 20.0f, 200, 100, 50, 180);

    GXSetTevOp(GX_TEVSTAGE0, GX_DECAL);
    cell(220.0f, 20.0f, 60, 180, 220, 255);

    GXSetTevOp(GX_TEVSTAGE0, GX_BLEND);
    cell(420.0f, 20.0f, 220, 40, 120, 255);

    GXSetTevOp(GX_TEVSTAGE0, GX_REPLACE);
    GXSetAlphaCompare(GX_GREATER, 100, GX_AOP_AND, GX_ALWAYS, 0);
    cell(20.0f, 240.0f, 255, 255, 255, 255);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);

    GXSetTevOp(GX_TEVSTAGE0, GX_MODULATE);
    GXSetBlendMode(GX_BM_BLEND, GX_BL_SRCALPHA, GX_BL_INVSRCALPHA, GX_LO_CLEAR);
    cell(220.0f, 240.0f, 240, 220, 40, 120);
    GXSetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_CLEAR);

    GXSetNumTexGens(2);
    GXSetNumTevStages(2);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetTexCoordGen(GX_TEXCOORD1, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    GXSetTevOrder(GX_TEVSTAGE1, GX_TEXCOORD1, GX_TEXMAP1, GX_COLOR_NULL);
    bind_texture(GX_TEXMAP0, 1);
    bind_texture(GX_TEXMAP1, 0);
    GXSetTevOp(GX_TEVSTAGE0, GX_MODULATE);
    GXSetTevOp(GX_TEVSTAGE1, GX_MODULATE);
    cell(420.0f, 240.0f, 255, 200, 160, 255);
}

GXT_TEST_NO_DISPLAY_LIST(tev, ci_tev);
