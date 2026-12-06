#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 pixels[256] __attribute__((aligned(32)));
static int built;

static void texel(int x, int y, u8 c[4]) {
    c[0] = (u8)(x * 30 + 20);
    c[1] = (u8)(y * 30 + 20);
    c[2] = (u8)(255 - x * 20 - y * 10);
    c[3] = (u8)(40 + x * 25 + y * 5);
}

static void cell(f32 x, f32 y, GXTevMode mode) {
    GXSetTevOp(GX_TEVSTAGE0, mode);
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    for (int i = 0; i < 4; i++) {
        const f32 px = x + ((i == 1 || i == 2) ? 120.0f : 0.0f);
        const f32 py = y + ((i >= 2) ? 120.0f : 0.0f);
        GXPosition3f32(px, py, -0.5f);
        GXColor4u8(200, 100, 50, 180);
        GXTexCoord2f32((i == 1 || i == 2) ? 1.0f : 0.0f, (i >= 2) ? 1.0f : 0.0f);
    }
    GXEnd();
}

static void draw(void) {
    if (!built) {
        gxt_build_rgba8(pixels, 8, 8, texel);
        gxt_flush(pixels, sizeof(pixels));
        built = 1;
    }
    gxt_vertex_format_color_texture();
    GXSetNumChans(1);
    GXSetNumTexGens(1);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR0A0);
    GXInvalidateTexAll();

    GXTexObj obj;
    GXInitTexObj(&obj, pixels, 8, 8, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);

    const GXTevMode modes[6] = {GX_MODULATE, GX_DECAL, GX_BLEND, GX_REPLACE, GX_PASSCLR, GX_MODULATE};
    for (int i = 0; i < 6; i++) {
        cell(20.0f + (i % 3) * 200.0f, 20.0f + (i / 3) * 200.0f, modes[i]);
    }
}

GXT_TEST_NO_DISPLAY_LIST(tev, texture_modes);
