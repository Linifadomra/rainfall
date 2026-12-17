#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 i4[256] __attribute__((aligned(32)));
static u8 i8[416] __attribute__((aligned(32)));
static int built;

#define NIBBLE_LEVEL(n) \
    static u8 nibble##n(int x, int y) { return (u8)((x * 3 + y * 5 + (n) * 4) & 15); }
#define BYTE_LEVEL(n) \
    static u8 byte##n(int x, int y) { return (u8)(x * 13 + y * 29 + (n) * 51); }

NIBBLE_LEVEL(0)
NIBBLE_LEVEL(1)
NIBBLE_LEVEL(2)
NIBBLE_LEVEL(3)
NIBBLE_LEVEL(4)
BYTE_LEVEL(0)
BYTE_LEVEL(1)
BYTE_LEVEL(2)
BYTE_LEVEL(3)
BYTE_LEVEL(4)

static void quad(int column, int row, void* data, GXTexFmt format, f32 repeat, GXTexFilter minFilter) {
    GXTexObj obj;
    GXInitTexObj(&obj, data, 16, 16, format, GX_REPEAT, GX_REPEAT, GX_TRUE);
    GXInitTexObjLOD(&obj, minFilter, GX_NEAR, 0.0f, 4.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);
    const f32 x = 20.0f + column * 100.0f;
    const f32 y = 40.0f + row * 120.0f;
    gxt_tex_rect(x, y, x + 64.0f, y + 64.0f, -0.5f, repeat, repeat);
}

static void draw(void) {
    if (!built) {
        gxt_build_4bit(i4, 16, 16, nibble0);
        gxt_build_4bit(i4 + 128, 8, 8, nibble1);
        gxt_build_4bit(i4 + 160, 4, 4, nibble2);
        gxt_build_4bit(i4 + 192, 2, 2, nibble3);
        gxt_build_4bit(i4 + 224, 1, 1, nibble4);
        gxt_build_8bit(i8, 16, 16, byte0);
        gxt_build_8bit(i8 + 256, 8, 8, byte1);
        gxt_build_8bit(i8 + 320, 4, 4, byte2);
        gxt_build_8bit(i8 + 352, 2, 2, byte3);
        gxt_build_8bit(i8 + 384, 1, 1, byte4);
        gxt_flush(i4, sizeof(i4));
        gxt_flush(i8, sizeof(i8));
        built = 1;
    }
    gxt_texture_replace();
    GXInvalidateTexAll();

    const f32 repeats[3] = {4.0f, 8.0f, 16.0f};
    const GXTexFilter filters[3] = {GX_NEAR_MIP_NEAR, GX_LIN_MIP_NEAR, GX_LIN_MIP_LIN};
    for (int row = 0; row < 3; row++) {
        for (int i = 0; i < 3; i++) {
            quad(i, row, i4, GX_TF_I4, repeats[i], filters[row]);
            quad(i + 3, row, i8, GX_TF_I8, repeats[i], filters[row]);
        }
    }
}

GXT_TEST_NO_DISPLAY_LIST(texture, intensity_mips);
