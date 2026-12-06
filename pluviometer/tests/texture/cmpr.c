#include <gxt/gxt.h>

static u8 opaque[32] __attribute__((aligned(32)));
static u8 punchthrough[32] __attribute__((aligned(32)));
static int built;

static void block(u8* out, u16 c0, u16 c1, u8 r0, u8 r1, u8 r2, u8 r3) {
    out[0] = (u8)(c0 >> 8);
    out[1] = (u8)c0;
    out[2] = (u8)(c1 >> 8);
    out[3] = (u8)c1;
    out[4] = r0;
    out[5] = r1;
    out[6] = r2;
    out[7] = r3;
}

static void draw(void) {
    if (!built) {
        block(opaque + 0, 0xF800, 0x001F, 0x1B, 0xE4, 0x1B, 0xE4);
        block(opaque + 8, 0x07E0, 0xFFE0, 0x00, 0x55, 0xAA, 0xFF);
        block(opaque + 16, 0xFFFF, 0x0000, 0x1B, 0x1B, 0xE4, 0xE4);
        block(opaque + 24, 0x8410, 0x7BEF, 0x6C, 0x93, 0x6C, 0x93);
        block(punchthrough + 0, 0x001F, 0xF800, 0x1B, 0xE4, 0x1B, 0xE4);
        block(punchthrough + 8, 0x07E0, 0xFFE0, 0x00, 0x55, 0xAA, 0xFF);
        block(punchthrough + 16, 0x0000, 0xFFFF, 0x1B, 0x1B, 0xE4, 0xE4);
        block(punchthrough + 24, 0x7BEF, 0x8410, 0x6C, 0x93, 0x6C, 0x93);
        gxt_flush(opaque, sizeof(opaque));
        gxt_flush(punchthrough, sizeof(punchthrough));
        built = 1;
    }
    gxt_texture_replace();
    GXInvalidateTexAll();

    void* data[2] = {opaque, punchthrough};
    for (int i = 0; i < 2; i++) {
        GXTexObj obj;
        GXInitTexObj(&obj, data[i], 8, 8, GX_TF_CMPR, GX_CLAMP, GX_CLAMP, GX_FALSE);
        GXInitTexObjLOD(&obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
        GXLoadTexObj(&obj, GX_TEXMAP0);
        gxt_tex_rect(40.0f + i * 290.0f, 100.0f, 40.0f + i * 290.0f + 256.0f, 356.0f, -0.5f, 1.0f, 1.0f);
    }
}

GXT_TEST_NO_DISPLAY_LIST(texture, cmpr);
