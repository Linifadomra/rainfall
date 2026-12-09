#include <gxt/gxt.h>

static u8 plain[128 * 128 * 4] __attribute__((aligned(32)));
static u8 cleared[128 * 128 * 4] __attribute__((aligned(32)));
static u8 half[64 * 64 * 4] __attribute__((aligned(32)));
static u8 mipped[128 * 128 * 4 * 2] __attribute__((aligned(32)));
static u8 region[64 * 64 * 4] __attribute__((aligned(32)));

static void pattern(void) {
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(4.0f, 4.0f, -0.5f);
    GXColor4u8(255, 20, 20, 255);
    GXPosition3f32(124.0f, 4.0f, -0.5f);
    GXColor4u8(20, 255, 20, 255);
    GXPosition3f32(124.0f, 124.0f, -0.5f);
    GXColor4u8(20, 20, 255, 255);
    GXPosition3f32(4.0f, 124.0f, -0.5f);
    GXColor4u8(255, 255, 20, 255);
    GXEnd();
    for (int i = 0; i < 8; i++) {
        gxt_rect(4.0f + i * 16.0f, 60.0f, 12.0f + i * 16.0f, 68.0f, -0.4f, (i & 1) ? 255 : 0, (i & 1) ? 255 : 0, (i & 1) ? 255 : 0, 255);
    }
}

static void show(f32 x, f32 y, f32 size, void* data, int width, int mipmap) {
    gxt_texture_replace();
    GXInvalidateTexAll();
    GXTexObj obj;
    GXInitTexObj(&obj, data, (u16)width, (u16)width, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, mipmap ? GX_TRUE : GX_FALSE);
    GXInitTexObjLOD(&obj, mipmap ? GX_NEAR_MIP_NEAR : GX_NEAR, GX_NEAR, 0.0f, mipmap ? 7.0f : 0.0f, 0.0f, GX_FALSE, GX_FALSE,
                    GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);
    gxt_tex_rect(x, y, x + size, y + size, -0.5f, 1.0f, 1.0f);
}

static void draw(void) {
    GXColor clear = {30, 60, 90, 255};
    pattern();

    GXSetTexCopySrc(0, 0, 128, 128);
    GXSetTexCopyDst(128, 128, GX_TF_RGBA8, GX_FALSE);
    GXCopyTex(plain, GX_FALSE);

    GXSetTexCopySrc(0, 0, 128, 128);
    GXSetTexCopyDst(64, 64, GX_TF_RGBA8, GX_FALSE);
    GXCopyTex(half, GX_FALSE);

    GXSetTexCopySrc(0, 0, 128, 128);
    GXSetTexCopyDst(128, 128, GX_TF_RGBA8, GX_TRUE);
    GXCopyTex(mipped, GX_FALSE);

    GXSetTexCopySrc(32, 32, 64, 64);
    GXSetTexCopyDst(64, 64, GX_TF_RGBA8, GX_FALSE);
    GXCopyTex(region, GX_FALSE);

    GXSetCopyClear(clear, 0x00FFFFFF);
    GXSetTexCopySrc(0, 0, 128, 128);
    GXSetTexCopyDst(128, 128, GX_TF_RGBA8, GX_FALSE);
    GXCopyTex(cleared, GX_TRUE);
    GXPixModeSync();

    show(160.0f, 10.0f, 128.0f, plain, 128, 0);
    show(320.0f, 10.0f, 128.0f, half, 64, 0);
    show(480.0f, 10.0f, 128.0f, mipped, 128, 1);
    show(160.0f, 160.0f, 128.0f, region, 64, 0);
    show(320.0f, 160.0f, 128.0f, cleared, 128, 0);
    show(480.0f, 160.0f, 32.0f, mipped, 128, 1);
}

GXT_TEST_NO_DISPLAY_LIST(efb, copy_modes);
