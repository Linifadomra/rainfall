#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 pixels[736] __attribute__((aligned(32)));
static int built;

#define LEVEL(n) \
    static u16 level##n(int x, int y) { return (u16)((x * 2477 + y * 6091 + (n) * 9973 + 17) & 0xFFFF); }

LEVEL(0)
LEVEL(1)
LEVEL(2)
LEVEL(3)
LEVEL(4)

static void quad(int column, int row, f32 repeat, GXTexFilter minFilter) {
    GXTexObj obj;
    GXInitTexObj(&obj, pixels, 16, 16, GX_TF_RGB565, GX_REPEAT, GX_REPEAT, GX_TRUE);
    GXInitTexObjLOD(&obj, minFilter, GX_NEAR, 0.0f, 4.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);
    const f32 x = 20.0f + column * 100.0f;
    const f32 y = 40.0f + row * 120.0f;
    gxt_tex_rect(x, y, x + 64.0f, y + 64.0f, -0.5f, repeat, repeat);
}

static void draw(void) {
    if (!built) {
        gxt_build_16bit(pixels, 16, 16, level0);
        gxt_build_16bit(pixels + 512, 8, 8, level1);
        gxt_build_16bit(pixels + 640, 4, 4, level2);
        gxt_build_16bit(pixels + 672, 2, 2, level3);
        gxt_build_16bit(pixels + 704, 1, 1, level4);
        gxt_flush(pixels, sizeof(pixels));
        built = 1;
    }
    gxt_texture_replace();
    GXInvalidateTexAll();

    const f32 repeats[6] = {2.0f, 3.0f, 4.0f, 8.0f, 12.0f, 16.0f};
    const GXTexFilter filters[3] = {GX_NEAR_MIP_NEAR, GX_LIN_MIP_NEAR, GX_LIN_MIP_LIN};
    for (int row = 0; row < 3; row++) {
        for (int i = 0; i < 6; i++) {
            quad(i, row, repeats[i], filters[row]);
        }
    }
}

GXT_TEST_NO_DISPLAY_LIST(texture, rgb565_mips);
