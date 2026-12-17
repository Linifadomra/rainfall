#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 tex_a[128] __attribute__((aligned(32)));
static u8 tex_b[128] __attribute__((aligned(32)));
static int built;

static u16 texel_a(int x, int y) {
    return (u16)((x * 2477 + y * 6091 + x * y * 131) & 0xFFFF);
}

static u16 texel_b(int x, int y) {
    return (u16)((x * 3011 + y * 1873 + 911) & 0xFFFF);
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

static void bind_texture(u8 map, void* data) {
    GXTexObj obj;
    GXInitTexObj(&obj, data, 8, 8, GX_TF_RGB565, GX_CLAMP, GX_CLAMP, GX_FALSE);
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
        gxt_build_16bit(tex_a, 8, 8, texel_a);
        gxt_build_16bit(tex_b, 8, 8, texel_b);
        gxt_flush(tex_a, sizeof(tex_a));
        gxt_flush(tex_b, sizeof(tex_b));
        built = 1;
    }
    gxt_vertex_format_color_texture();
    GXInvalidateTexAll();

    single_stage();
    bind_texture(GX_TEXMAP0, tex_a);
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
    bind_texture(GX_TEXMAP0, tex_a);
    bind_texture(GX_TEXMAP1, tex_b);
    GXSetTevOp(GX_TEVSTAGE0, GX_MODULATE);
    GXSetTevOp(GX_TEVSTAGE1, GX_MODULATE);
    cell(420.0f, 240.0f, 255, 200, 160, 255);
}

GXT_TEST_NO_DISPLAY_LIST(tev, rgb565_tev);
