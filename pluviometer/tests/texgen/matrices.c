#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 pixels[128] __attribute__((aligned(32)));
static int built;

static u16 texel(int x, int y) {
    static const u16 colors[8] = {0xF800, 0x07E0, 0x001F, 0xFFE0, 0xF81F, 0x07FF, 0xFFFF, 0x8410};
    return colors[(x + y * 3) & 7];
}

static void source_quad(f32 x, f32 y, f32 size) {
    GXBegin(GX_QUADS, GX_VTXFMT0, 4);
    GXPosition3f32(x, y, -0.5f);
    GXTexCoord2f32(0.0f, 0.0f);
    GXPosition3f32(x + size, y, -0.5f);
    GXTexCoord2f32(1.0f, 0.0f);
    GXPosition3f32(x + size, y + size, -0.5f);
    GXTexCoord2f32(1.0f, 1.0f);
    GXPosition3f32(x, y + size, -0.5f);
    GXTexCoord2f32(0.0f, 1.0f);
    GXEnd();
}

static void draw(void) {
    if (!built) {
        gxt_build_16bit(pixels, 8, 8, texel);
        gxt_flush(pixels, sizeof(pixels));
        built = 1;
    }
    gxt_texture_replace();
    GXInvalidateTexAll();

    GXTexObj obj;
    GXInitTexObj(&obj, pixels, 8, 8, GX_TF_RGB565, GX_REPEAT, GX_REPEAT, GX_FALSE);
    GXInitTexObjLOD(&obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);

    source_quad(20.0f, 20.0f, 180.0f);

    f32 scale[3][4] = {{1.0f / 45.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f / 45.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    GXLoadTexMtxImm(scale, GX_TEXMTX0, GX_MTX2x4);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_POS, GX_TEXMTX0);
    source_quad(220.0f, 20.0f, 180.0f);

    f32 rotate[3][4] = {{0.0220f, 0.0127f, 0.0f, 0.1f}, {-0.0127f, 0.0220f, 0.0f, 0.3f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    GXLoadTexMtxImm(rotate, GX_TEXMTX1, GX_MTX2x4);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_POS, GX_TEXMTX1);
    source_quad(420.0f, 20.0f, 180.0f);

    f32 shear[3][4] = {{0.0f, 1.0f / 30.0f, 0.0f, 0.0f}, {1.0f / 60.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    GXLoadTexMtxImm(shear, GX_TEXMTX2, GX_MTX2x4);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_POS, GX_TEXMTX2);
    source_quad(20.0f, 250.0f, 180.0f);

    f32 projective[3][4] = {{1.0f / 45.0f, 0.0f, 0.0f, 0.0f}, {0.0f, 1.0f / 45.0f, 0.0f, 0.0f}, {1.0f / 400.0f, 0.0f, 0.0f, 1.0f}};
    GXLoadTexMtxImm(projective, GX_TEXMTX3, GX_MTX3x4);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX3x4, GX_TG_POS, GX_TEXMTX3);
    source_quad(220.0f, 250.0f, 180.0f);

    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_IDENTITY);
    f32 mirror[3][4] = {{-2.0f, 0.0f, 0.0f, 2.0f}, {0.0f, 2.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f, 1.0f}};
    GXLoadTexMtxImm(mirror, GX_TEXMTX4, GX_MTX2x4);
    GXSetTexCoordGen(GX_TEXCOORD0, GX_TG_MTX2x4, GX_TG_TEX0, GX_TEXMTX4);
    source_quad(420.0f, 250.0f, 180.0f);
}

GXT_TEST_NO_DISPLAY_LIST(texgen, matrices);
