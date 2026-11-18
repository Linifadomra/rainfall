#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 pixels[64 * 32 * 2] __attribute__((aligned(32)));
static int marker;

static void check(int index, int ok) {
    const f32 x = 20.0f + (index % 8) * 75.0f;
    const f32 y = 40.0f + (index / 8) * 100.0f;
    if (ok) {
        gxt_rect(x, y, x + 60.0f, y + 60.0f, -0.5f, 40, 220, 80, 255);
    } else {
        gxt_rect(x, y, x + 60.0f, y + 60.0f, -0.5f, 230, 40, 40, 255);
    }
}

static void draw(void) {
    GXTexObj plain;
    GXInitTexObj(&plain, pixels, 64, 32, GX_TF_RGB565, GX_REPEAT, GX_MIRROR, GX_FALSE);
    GXInitTexObjUserData(&plain, &marker);

    GXTexObj mipped;
    GXInitTexObj(&mipped, pixels, 16, 16, GX_TF_RGB5A3, GX_CLAMP, GX_REPEAT, GX_TRUE);

    check(0, GXGetTexObjWidth(&plain) == 64);
    check(1, GXGetTexObjHeight(&plain) == 32);
    check(2, GXGetTexObjFmt(&plain) == GX_TF_RGB565);
    check(3, GXGetTexObjWrapS(&plain) == GX_REPEAT);
    check(4, GXGetTexObjWrapT(&plain) == GX_MIRROR);
    check(5, GXGetTexObjMipMap(&plain) == GX_FALSE);
    check(6, GXGetTexObjUserData(&plain) == &marker);

    check(8, GXGetTexObjWidth(&mipped) == 16);
    check(9, GXGetTexObjHeight(&mipped) == 16);
    check(10, GXGetTexObjFmt(&mipped) == GX_TF_RGB5A3);
    check(11, GXGetTexObjWrapS(&mipped) == GX_CLAMP);
    check(12, GXGetTexObjWrapT(&mipped) == GX_REPEAT);
    check(13, GXGetTexObjMipMap(&mipped) == GX_TRUE);
}

GXT_TEST(texture, texobj_getters);
