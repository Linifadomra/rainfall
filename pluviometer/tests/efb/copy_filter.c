#include <gxt/gxt.h>

static u8 results[6][128 * 128 * 4] __attribute__((aligned(32)));

static void pattern(void) {
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(0.0f, 0.0f, -0.5f);
    GXColor4u8(255, 40, 40, 255);
    GXPosition3f32(128.0f, 0.0f, -0.5f);
    GXColor4u8(40, 255, 40, 255);
    GXPosition3f32(128.0f, 128.0f, -0.5f);
    GXColor4u8(40, 40, 255, 255);
    GXPosition3f32(0.0f, 128.0f, -0.5f);
    GXColor4u8(255, 255, 40, 255);
    GXEnd();
    for (int i = 0; i < 64; i++) {
        gxt_rect(0.0f, (f32)(i * 2), 128.0f, (f32)(i * 2 + 1), -0.4f, 255, 255, 255, 255);
    }
}

static void copy(int slot, int height, int filter, u8 coefficients[7], u8 clamp) {
    u8 samples[12][2] = {{6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}, {6, 6}};
    GXSetCopyFilter(GX_FALSE, samples, filter ? GX_TRUE : GX_FALSE, coefficients);
    GXSetCopyClamp(clamp);
    GXSetTexCopySrc(0, 0, 128, (u16)height);
    GXSetTexCopyDst(128, (u16)height, GX_TF_RGBA8, GX_FALSE);
    GXCopyTex(results[slot], GX_FALSE);
}

static void show(int index, int height) {
    const f32 x = 170.0f + (index % 3) * 150.0f;
    const f32 y = 20.0f + (index / 3) * 200.0f;
    GXTexObj obj;
    GXInitTexObj(&obj, results[index], 128, (u16)height, GX_TF_RGBA8, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);
    gxt_tex_rect(x, y, x + 128.0f, y + (f32)height, -0.5f, 1.0f, 1.0f);
}

static void draw(void) {
    u8 soft[7] = {0, 0, 21, 22, 21, 0, 0};
    u8 wide[7] = {8, 8, 16, 16, 8, 8, 0};
    u8 none[7] = {0, 0, 0, 64, 0, 0, 0};

    pattern();
    copy(0, 128, 0, none, GX_CLAMP_NONE);
    copy(1, 128, 1, soft, GX_CLAMP_NONE);
    copy(2, 128, 1, wide, GX_CLAMP_NONE);
    copy(3, 64, 1, soft, GX_CLAMP_NONE);
    copy(4, 64, 1, soft, GX_CLAMP_TOP | GX_CLAMP_BOTTOM);
    copy(5, 64, 1, soft, GX_CLAMP_BOTTOM);
    GXSetCopyClamp(GX_CLAMP_NONE);
    GXPixModeSync();

    gxt_texture_replace();
    GXInvalidateTexAll();
    for (int i = 0; i < 6; i++) {
        show(i, i >= 3 ? 64 : 128);
    }
}

GXT_TEST_NO_DISPLAY_LIST(efb, copy_filter);
