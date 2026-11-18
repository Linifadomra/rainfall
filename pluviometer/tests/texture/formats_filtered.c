#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 i4[32] __attribute__((aligned(32)));
static u8 i8[64] __attribute__((aligned(32)));
static u8 ia4[64] __attribute__((aligned(32)));
static u8 ia8[128] __attribute__((aligned(32)));
static u8 rgb565[128] __attribute__((aligned(32)));
static u8 rgb5a3[128] __attribute__((aligned(32)));
static u8 rgba8[256] __attribute__((aligned(32)));
static u8 cmpr[32] __attribute__((aligned(32)));
static int built;

static u8 nibble(int x, int y) {
    return (u8)((x * 5 + y * 3 + 1) & 15);
}

static u8 byte(int x, int y) {
    return (u8)(x * 29 + y * 17 + 11);
}

static u16 half(int x, int y) {
    return (u16)((x * 0x1111 + y * 0x0357 + 0x1234) & 0xFFFF);
}

static void full(int x, int y, u8 c[4]) {
    c[0] = (u8)(255 - x * 30);
    c[1] = (u8)(y * 30 + 10);
    c[2] = (u8)((x * y * 5) & 255);
    c[3] = (u8)(80 + x * 20);
}

static void block(u8* out, u16 c0, u16 c1, u8 r) {
    out[0] = (u8)(c0 >> 8);
    out[1] = (u8)c0;
    out[2] = (u8)(c1 >> 8);
    out[3] = (u8)c1;
    out[4] = r;
    out[5] = (u8)~r;
    out[6] = r;
    out[7] = (u8)~r;
}

static void show(int index, void* data, GXTexFmt format) {
    GXTexObj obj;
    GXInitTexObj(&obj, data, 8, 8, format, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&obj, GX_LINEAR, GX_LINEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);
    const f32 x = 20.0f + (index % 4) * 155.0f;
    const f32 y = 40.0f + (index / 4) * 200.0f;
    gxt_tex_rect(x, y, x + 140.0f, y + 140.0f, -0.5f, 1.0f, 1.0f);
}

static void draw(void) {
    if (!built) {
        gxt_build_4bit(i4, 8, 8, nibble);
        gxt_build_8bit(i8, 8, 8, byte);
        gxt_build_8bit(ia4, 8, 8, byte);
        gxt_build_16bit(ia8, 8, 8, half);
        gxt_build_16bit(rgb565, 8, 8, half);
        gxt_build_16bit(rgb5a3, 8, 8, half);
        gxt_build_rgba8(rgba8, 8, 8, full);
        block(cmpr + 0, 0xF800, 0x001F, 0x1B);
        block(cmpr + 8, 0x07E0, 0xFFE0, 0x4E);
        block(cmpr + 16, 0xFFFF, 0x0000, 0xB1);
        block(cmpr + 24, 0x8410, 0x2104, 0xE4);
        gxt_flush(i4, sizeof(i4));
        gxt_flush(i8, sizeof(i8));
        gxt_flush(ia4, sizeof(ia4));
        gxt_flush(ia8, sizeof(ia8));
        gxt_flush(rgb565, sizeof(rgb565));
        gxt_flush(rgb5a3, sizeof(rgb5a3));
        gxt_flush(rgba8, sizeof(rgba8));
        gxt_flush(cmpr, sizeof(cmpr));
        built = 1;
    }
    gxt_texture_replace();
    GXInvalidateTexAll();

    show(0, i4, GX_TF_I4);
    show(1, i8, GX_TF_I8);
    show(2, ia4, GX_TF_IA4);
    show(3, ia8, GX_TF_IA8);
    show(4, rgb565, GX_TF_RGB565);
    show(5, rgb5a3, GX_TF_RGB5A3);
    show(6, rgba8, GX_TF_RGBA8);
    show(7, cmpr, GX_TF_CMPR);
}

GXT_TEST_NO_DISPLAY_LIST(texture, formats_filtered);
