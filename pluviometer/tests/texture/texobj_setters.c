#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 first[32] __attribute__((aligned(32)));
static u8 second[32] __attribute__((aligned(32)));
static int built;

static u16 texelA(int x, int y) {
    return (u16)((x * 0x3800 + y * 0x0741 + 0x0842) & 0xFFFF);
}

static u16 texelB(int x, int y) {
    return (u16)(((3 - x) * 0x0800 + (3 - y) * 0x4100 + 0x0020) & 0xFFFF);
}

static void init(GXTexObj* obj) {
    GXInitTexObj(obj, first, 4, 4, GX_TF_RGB565, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
}

static void quad(int index, GXTexObj* obj) {
    GXLoadTexObj(obj, GX_TEXMAP0);
    const f32 x = 20.0f + (index % 3) * 200.0f;
    const f32 y = 20.0f + (index / 3) * 150.0f;
    gxt_tex_rect_st(x, y, x + 120.0f, y + 120.0f, -0.5f, -0.5f, -0.5f, 1.5f, 1.5f);
}

static void draw(void) {
    if (!built) {
        gxt_build_16bit(first, 4, 4, texelA);
        gxt_build_16bit(second, 4, 4, texelB);
        gxt_flush(first, sizeof(first));
        gxt_flush(second, sizeof(second));
        built = 1;
    }
    gxt_texture_replace();
    GXInvalidateTexAll();

    GXTexObj obj;

    init(&obj);
    GXInitTexObjWrapMode(&obj, GX_REPEAT, GX_REPEAT);
    quad(0, &obj);

    init(&obj);
    GXInitTexObjWrapMode(&obj, GX_MIRROR, GX_CLAMP);
    quad(1, &obj);

    init(&obj);
    GXInitTexObjWrapMode(&obj, GX_REPEAT, GX_MIRROR);
    GXInitTexObjFilter(&obj, GX_LINEAR, GX_LINEAR);
    quad(2, &obj);

    init(&obj);
    GXInitTexObjFilter(&obj, GX_LINEAR, GX_NEAR);
    GXInitTexObjWrapMode(&obj, GX_REPEAT, GX_REPEAT);
    quad(3, &obj);

    init(&obj);
    GXInitTexObjData(&obj, second);
    GXInitTexObjWrapMode(&obj, GX_REPEAT, GX_REPEAT);
    quad(4, &obj);

    init(&obj);
    GXInitTexObjData(&obj, second);
    GXInitTexObjFilter(&obj, GX_LINEAR, GX_LINEAR);
    GXInitTexObjMaxAniso(&obj, GX_ANISO_4);
    GXInitTexObjEdgeLOD(&obj, GX_TRUE);
    GXInitTexObjBiasClamp(&obj, GX_TRUE);
    GXInitTexObjUserData(&obj, first);
    quad(5, &obj);
}

GXT_TEST_NO_DISPLAY_LIST(texture, texobj_setters);
