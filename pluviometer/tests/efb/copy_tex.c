#include <gxt/gxt.h>

static u8 rgba8[128 * 128 * 4] __attribute__((aligned(32)));
static u8 rgb565[128 * 128 * 2] __attribute__((aligned(32)));
static u8 rgb5a3[128 * 128 * 2] __attribute__((aligned(32)));
static u8 ia8[128 * 128 * 2] __attribute__((aligned(32)));
static u8 i8[128 * 128] __attribute__((aligned(32)));
static u8 i4[128 * 128 / 2] __attribute__((aligned(32)));
static u8 ia4[128 * 128] __attribute__((aligned(32)));

static void pattern(void) {
    GXBegin(GX_TRIANGLES, GX_VTXFMT0, 3);
    GXPosition3f32(4.0f, 4.0f, -0.5f);
    GXColor4u8(255, 20, 20, 255);
    GXPosition3f32(124.0f, 20.0f, -0.5f);
    GXColor4u8(20, 255, 20, 255);
    GXPosition3f32(30.0f, 124.0f, -0.5f);
    GXColor4u8(20, 20, 255, 255);
    GXEnd();
    gxt_rect(70.0f, 70.0f, 120.0f, 120.0f, -0.4f, 250, 220, 40, 255);
}

static void copy(void* dest, GXTexFmt format) {
    GXSetTexCopySrc(0, 0, 128, 128);
    GXSetTexCopyDst(128, 128, format, GX_FALSE);
    GXCopyTex(dest, GX_FALSE);
}

static void show(f32 x, f32 y, void* data, GXTexFmt format) {
    gxt_texture_replace();
    GXInvalidateTexAll();
    GXTexObj obj;
    GXInitTexObj(&obj, data, 128, 128, format, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);
    gxt_tex_rect(x, y, x + 128.0f, y + 128.0f, -0.5f, 1.0f, 1.0f);
}

static void draw(void) {
    pattern();
    copy(rgba8, GX_TF_RGBA8);
    copy(rgb565, GX_TF_RGB565);
    copy(rgb5a3, GX_TF_RGB5A3);
    copy(ia8, GX_TF_IA8);
    copy(i8, GX_TF_I8);
    copy(i4, GX_TF_I4);
    copy(ia4, GX_TF_IA4);
    GXPixModeSync();

    show(160.0f, 10.0f, rgba8, GX_TF_RGBA8);
    show(320.0f, 10.0f, rgb565, GX_TF_RGB565);
    show(480.0f, 10.0f, rgb5a3, GX_TF_RGB5A3);
    show(160.0f, 160.0f, ia8, GX_TF_IA8);
    show(320.0f, 160.0f, i8, GX_TF_I8);
    show(480.0f, 160.0f, i4, GX_TF_I4);
    show(160.0f, 310.0f, ia4, GX_TF_IA4);
}

GXT_TEST_NO_DISPLAY_LIST(efb, copy_tex);
