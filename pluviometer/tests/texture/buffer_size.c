#include <gxt/gxt.h>

static void bar(int index, u32 value) {
    const f32 y = 20.0f + index * 22.0f;
    const f32 width = (f32)(value % 560u) + 10.0f;
    gxt_rect(20.0f, y, 20.0f + width, y + 16.0f, -0.5f, (u8)(60 + index * 12), 200, (u8)(240 - index * 8), 255);
}

static void draw(void) {
    const GXTexFmt formats[8] = {GX_TF_RGBA8, GX_TF_RGB565, GX_TF_RGB5A3, GX_TF_I4, GX_TF_I8, GX_TF_IA8, GX_TF_CMPR, GX_TF_Z16};
    int row = 0;
    for (int i = 0; i < 8; i++) {
        bar(row++, GXGetTexBufferSize(64, 64, formats[i], GX_FALSE, 0));
    }
    bar(row++, GXGetTexBufferSize(128, 32, GX_TF_RGB565, GX_TRUE, 7));
    bar(row++, GXGetTexBufferSize(33, 17, GX_TF_RGBA8, GX_FALSE, 0));
    bar(row++, GXGetTexBufferSize(256, 256, GX_TF_CMPR, GX_TRUE, 8));
    bar(row++, GXGetTexBufferSize(7, 5, GX_TF_I4, GX_FALSE, 0));

    const struct {
        u16 efb;
        u16 xfb;
    } scales[4] = {{480, 480}, {240, 480}, {528, 480}, {480, 574}};
    for (int i = 0; i < 4; i++) {
        bar(row++, (u32)(GXGetYScaleFactor(scales[i].efb, scales[i].xfb) * 100.0f + 0.5f));
    }
}

GXT_TEST(texture, buffer_size);
