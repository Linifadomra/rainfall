#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 pixels[256] __attribute__((aligned(32)));
static int built;

static void texel(int x, int y, u8 c[4]) {
    c[0] = (u8)(x * 30 + 15);
    c[1] = (u8)(y * 30 + 15);
    c[2] = (u8)(200 - x * 10 - y * 10);
    c[3] = (u8)(60 + x * 12 + y * 12);
}

static void cell(int index, GXTevColorChan r, GXTevColorChan g, GXTevColorChan b, GXTevColorChan a) {
    GXSetTevSwapModeTable(GX_TEV_SWAP1, r, g, b, a);
    GXSetTevSwapMode(GX_TEVSTAGE0, GX_TEV_SWAP0, GX_TEV_SWAP1);
    const f32 x = 20.0f + (index % 3) * 200.0f;
    const f32 y = 30.0f + (index / 3) * 210.0f;
    gxt_tex_rect(x, y, x + 160.0f, y + 160.0f, -0.5f, 1.0f, 1.0f);
}

static void draw(void) {
    if (!built) {
        gxt_build_rgba8(pixels, 8, 8, texel);
        gxt_flush(pixels, sizeof(pixels));
        built = 1;
    }
    gxt_texture_replace();
    GXInvalidateTexAll();

    GXTexObj obj;
    GXInitTexObj(&obj, pixels, 8, 8, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);

    cell(0, GX_CH_RED, GX_CH_GREEN, GX_CH_BLUE, GX_CH_ALPHA);
    cell(1, GX_CH_BLUE, GX_CH_GREEN, GX_CH_RED, GX_CH_ALPHA);
    cell(2, GX_CH_RED, GX_CH_RED, GX_CH_RED, GX_CH_RED);
    cell(3, GX_CH_ALPHA, GX_CH_ALPHA, GX_CH_ALPHA, GX_CH_ALPHA);
    cell(4, GX_CH_GREEN, GX_CH_BLUE, GX_CH_ALPHA, GX_CH_RED);
    cell(5, GX_CH_ALPHA, GX_CH_BLUE, GX_CH_GREEN, GX_CH_RED);
}

GXT_TEST_NO_DISPLAY_LIST(tev, swap_tables);
