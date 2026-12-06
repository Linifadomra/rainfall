#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 pixels[32] __attribute__((aligned(32)));
static u8 coords[4 * 2 * 2] __attribute__((aligned(32)));
static int built;

static u16 texel(int x, int y) {
    return (u16)((x * 0x3800 + y * 0x0741 + 0x0842) & 0xFFFF);
}

static void put16(u8* p, int v) {
    p[0] = (u8)(v >> 8);
    p[1] = (u8)v;
}

static void quad(int index, int wide) {
    const f32 x = 20.0f + index * 200.0f;
    const f32 y = 60.0f;
    const f32 xs[4] = {x, x + 160.0f, x + 160.0f, x};
    const f32 ys[4] = {y, y, y + 160.0f, y + 160.0f};
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    for (int i = 0; i < 4; i++) {
        GXPosition3f32(xs[i], ys[i], -0.5f);
        if (wide) {
            GXTexCoord1x16((u16)i);
        } else {
            GXTexCoord1x8((u8)i);
        }
    }
    GXEnd();
}

static void draw(void) {
    if (!built) {
        gxt_build_16bit(pixels, 4, 4, texel);
        gxt_flush(pixels, sizeof(pixels));
        const int values[4][2] = {{0, 0}, {256, 0}, {256, 256}, {0, 256}};
        for (int i = 0; i < 4; i++) {
            put16(coords + i * 4, values[i][0]);
            put16(coords + i * 4 + 2, values[i][1]);
        }
        gxt_flush(coords, sizeof(coords));
        built = 1;
    }
    GXClearVtxDesc();
    GXSetVtxDesc(GX_VA_POS, GX_DIRECT);
    GXSetVtxDesc(GX_VA_TEX0, GX_INDEX8);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(GX_VTXFMT0, GX_VA_TEX0, GX_TEX_ST, GX_U16, 8);
    GXSetArray(GX_VA_TEX0, coords, 4);
    GXInvalidateVtxCache();

    GXSetNumChans(0);
    GXSetNumTexGens(1);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    GXSetTevOrder(GX_TEVSTAGE0, GX_TEXCOORD0, GX_TEXMAP0, GX_COLOR_NULL);
    GXSetTevOp(GX_TEVSTAGE0, GX_REPLACE);
    GXInvalidateTexAll();

    GXTexObj obj;
    GXInitTexObj(&obj, pixels, 4, 4, GX_TF_RGB565, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);

    quad(0, 0);
    GXSetVtxDesc(GX_VA_TEX0, GX_INDEX16);
    quad(1, 1);
}

GXT_TEST_NO_DISPLAY_LIST(primitives, texcoord_index);
