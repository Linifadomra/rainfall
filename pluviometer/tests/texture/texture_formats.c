#include <gxt/gxt.h>

#define TEX_SIZE 8

static u8 tex_i4[32] __attribute__((aligned(32)));
static u8 tex_i8[64] __attribute__((aligned(32)));
static u8 tex_ia4[64] __attribute__((aligned(32)));
static u8 tex_ia8[128] __attribute__((aligned(32)));
static u8 tex_rgb565[128] __attribute__((aligned(32)));
static u8 tex_rgb5a3[128] __attribute__((aligned(32)));
static u8 tex_rgba8[256] __attribute__((aligned(32)));
static int built;

static u16 texel16(int u, int v) {
    return (u16)((u * 0x1111 + v * 0x0357 + 0x1234) & 0xFFFF);
}

static u8 texel8(int u, int v) {
    return (u8)(u * 29 + v * 17 + 11);
}

static u8 texel4(int u, int v) {
    return (u8)((u * 5 + v * 3 + 1) & 15);
}

static void build_textures(void) {
    for (int y = 0; y < 8; y++)
        for (int x = 0; x < 8; x += 2)
            tex_i4[y * 4 + x / 2] = (u8)((texel4(x, y) << 4) | texel4(x + 1, y));

    for (int ty = 0; ty < 2; ty++)
        for (int y = 0; y < 4; y++)
            for (int x = 0; x < 8; x++) {
                tex_i8[ty * 32 + y * 8 + x] = texel8(x, ty * 4 + y);
                tex_ia4[ty * 32 + y * 8 + x] = texel8(y * 3 + x, ty * 4 + y);
            }

    for (int ty = 0; ty < 2; ty++)
        for (int tx = 0; tx < 2; tx++)
            for (int y = 0; y < 4; y++)
                for (int x = 0; x < 4; x++) {
                    u16 t = texel16(tx * 4 + x, ty * 4 + y);
                    int i = ((ty * 2 + tx) * 16 + y * 4 + x) * 2;
                    tex_ia8[i] = (u8)(t >> 8);
                    tex_ia8[i + 1] = (u8)t;
                    tex_rgb565[i] = (u8)(t >> 8);
                    tex_rgb565[i + 1] = (u8)t;
                    tex_rgb5a3[i] = (u8)(t >> 8);
                    tex_rgb5a3[i + 1] = (u8)t;
                }

    for (int ty = 0; ty < 2; ty++)
        for (int tx = 0; tx < 2; tx++)
            for (int y = 0; y < 4; y++)
                for (int x = 0; x < 4; x++) {
                    int u = tx * 4 + x;
                    int v = ty * 4 + y;
                    int base = (ty * 2 + tx) * 64 + (y * 4 + x) * 2;
                    tex_rgba8[base] = (u8)(255 - u * 20);
                    tex_rgba8[base + 1] = (u8)(u * 30 + 10);
                    tex_rgba8[base + 32] = (u8)(v * 30 + 10);
                    tex_rgba8[base + 33] = (u8)((u * 7 + v * 13) & 0xFF);
                }
}

static void show(f32 x, f32 y, void* data, GXTexFmt fmt) {
    GXTexObj obj;
    GXInitTexObj(&obj, data, TEX_SIZE, TEX_SIZE, fmt, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);
    gxt_tex_rect(x, y, x + 64.0f, y + 64.0f, -0.5f, 1.0f, 1.0f);
}

static void draw(void) {
    if (!built) {
        build_textures();
        gxt_flush(tex_i4, sizeof(tex_i4));
        gxt_flush(tex_i8, sizeof(tex_i8));
        gxt_flush(tex_ia4, sizeof(tex_ia4));
        gxt_flush(tex_ia8, sizeof(tex_ia8));
        gxt_flush(tex_rgb565, sizeof(tex_rgb565));
        gxt_flush(tex_rgb5a3, sizeof(tex_rgb5a3));
        gxt_flush(tex_rgba8, sizeof(tex_rgba8));
        built = 1;
    }

    gxt_vertex_format_texture();
    GXSetNumChans(0);
    GXSetNumTexGens(1);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetTevOp(GX_TEVSTAGE0, GX_REPLACE);
    GXInvalidateTexAll();

    show(20.0f, 20.0f, tex_i4, GX_TF_I4);
    show(120.0f, 20.0f, tex_i8, GX_TF_I8);
    show(220.0f, 20.0f, tex_ia4, GX_TF_IA4);
    show(320.0f, 20.0f, tex_ia8, GX_TF_IA8);
    show(420.0f, 20.0f, tex_rgb565, GX_TF_RGB565);
    show(520.0f, 20.0f, tex_rgb5a3, GX_TF_RGB5A3);
    show(20.0f, 120.0f, tex_rgba8, GX_TF_RGBA8);
}

GXT_TEST_NO_DISPLAY_LIST(texture, texture_formats);
