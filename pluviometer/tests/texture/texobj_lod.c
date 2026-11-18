#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 pixels[128 + 32 + 32 + 32] __attribute__((aligned(32)));
static int built;

static u16 level0(int x, int y) {
    (void)x;
    (void)y;
    return GXT_MIP_COLOR(0);
}

static u16 level1(int x, int y) {
    (void)x;
    (void)y;
    return GXT_MIP_COLOR(1);
}

static u16 level2(int x, int y) {
    (void)x;
    (void)y;
    return GXT_MIP_COLOR(2);
}

static u16 level3(int x, int y) {
    (void)x;
    (void)y;
    return GXT_MIP_COLOR(3);
}

static void init(GXTexObj* obj) {
    GXInitTexObj(obj, pixels, 8, 8, GX_TF_RGB565, GX_REPEAT, GX_REPEAT, GX_TRUE);
    GXInitTexObjFilter(obj, GX_NEAR_MIP_NEAR, GX_NEAR);
    GXInitTexObjMinLOD(obj, 0.0f);
    GXInitTexObjMaxLOD(obj, 3.0f);
    GXInitTexObjLODBias(obj, 0.0f);
}

static void quad(int index, GXTexObj* obj) {
    GXLoadTexObj(obj, GX_TEXMAP0);
    const f32 x = 20.0f + (index % 4) * 150.0f;
    const f32 y = 40.0f + (index / 4) * 150.0f;
    gxt_tex_rect(x, y, x + 120.0f, y + 120.0f, -0.5f, 32.0f, 32.0f);
}

static void draw(void) {
    if (!built) {
        gxt_build_16bit(pixels, 8, 8, level0);
        gxt_build_16bit(pixels + 128, 4, 4, level1);
        gxt_build_16bit(pixels + 160, 2, 2, level2);
        gxt_build_16bit(pixels + 192, 1, 1, level3);
        gxt_flush(pixels, sizeof(pixels));
        built = 1;
    }
    gxt_texture_replace();
    GXInvalidateTexAll();

    GXTexObj obj;

    init(&obj);
    quad(0, &obj);

    init(&obj);
    GXInitTexObjMinLOD(&obj, 1.0f);
    quad(1, &obj);

    init(&obj);
    GXInitTexObjMinLOD(&obj, 2.0f);
    quad(2, &obj);

    init(&obj);
    GXInitTexObjMaxLOD(&obj, 1.0f);
    quad(3, &obj);

    init(&obj);
    GXInitTexObjLODBias(&obj, 1.0f);
    quad(4, &obj);

    init(&obj);
    GXInitTexObjLODBias(&obj, 2.0f);
    quad(5, &obj);

    init(&obj);
    GXInitTexObjLODBias(&obj, -2.0f);
    quad(6, &obj);

    init(&obj);
    GXInitTexObjLODBias(&obj, 2.0f);
    GXInitTexObjMaxLOD(&obj, 1.0f);
    quad(7, &obj);
}

GXT_TEST(texture, texobj_lod);
