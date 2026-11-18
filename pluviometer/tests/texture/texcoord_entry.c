#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 pixels[32] __attribute__((aligned(32)));
static int built;

static u16 texel(int x, int y) {
    return (u16)((x * 0x3800 + y * 0x0741 + 0x0842) & 0xFFFF);
}

static void coord(int kind, f32 s, f32 t) {
    switch (kind) {
    case 0: GXTexCoord2s16((s16)(s * 256.0f), (s16)(t * 256.0f)); break;
    case 1: GXTexCoord2u16((u16)(s * 256.0f), (u16)(t * 256.0f)); break;
    case 2: GXTexCoord2s8((s8)(s * 64.0f), (s8)(t * 64.0f)); break;
    case 3: GXTexCoord2u8((u8)(s * 128.0f), (u8)(t * 128.0f)); break;
    case 4: GXTexCoord1f32(s); break;
    case 5: GXTexCoord1s16((s16)(s * 256.0f)); break;
    case 6: GXTexCoord1u16((u16)(s * 256.0f)); break;
    case 7: GXTexCoord1u8((u8)(s * 128.0f)); break;
    default: GXTexCoord1s8((s8)(s * 64.0f)); break;
    }
}

static void cell(int index, int kind) {
    const GXVtxFmt fmt = (GXVtxFmt)(GX_VTXFMT0 + (index & 7));
    static const struct {
        GXCompCnt cnt;
        GXCompType type;
        u8 frac;
    } formats[9] = {
        {GX_TEX_ST, GX_S16, 8}, {GX_TEX_ST, GX_U16, 8}, {GX_TEX_ST, GX_S8, 6},
        {GX_TEX_ST, GX_U8, 7},  {GX_TEX_S, GX_F32, 0},  {GX_TEX_S, GX_S16, 8},
        {GX_TEX_S, GX_U16, 8},  {GX_TEX_S, GX_U8, 7},   {GX_TEX_S, GX_S8, 6},
    };
    GXSetVtxAttrFmt(fmt, GX_VA_POS, GX_POS_XYZ, GX_F32, 0);
    GXSetVtxAttrFmt(fmt, GX_VA_TEX0, formats[kind].cnt, formats[kind].type, formats[kind].frac);

    const f32 x = 20.0f + (index % 3) * 200.0f;
    const f32 y = 20.0f + (index / 3) * 150.0f;
    const f32 xs[4] = {x, x + 120.0f, x + 120.0f, x};
    const f32 ys[4] = {y, y, y + 120.0f, y + 120.0f};
    const f32 ss[4] = {0.0f, 1.0f, 1.0f, 0.0f};
    const f32 ts[4] = {0.0f, 0.0f, 1.0f, 1.0f};
    GXBegin(GX_QUADS, fmt, 4);
    for (int i = 0; i < 4; i++) {
        GXPosition3f32(xs[i], ys[i], -0.5f);
        coord(kind, ss[i], ts[i]);
    }
    GXEnd();
}

static void draw(void) {
    if (!built) {
        gxt_build_16bit(pixels, 4, 4, texel);
        gxt_flush(pixels, sizeof(pixels));
        built = 1;
    }
    gxt_texture_replace();
    GXInvalidateTexAll();

    GXTexObj obj;
    GXInitTexObj(&obj, pixels, 4, 4, GX_TF_RGB565, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&obj, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXLoadTexObj(&obj, GX_TEXMAP0);

    for (int i = 0; i < 9; i++) {
        cell(i, i);
    }
}

GXT_TEST(texture, texcoord_entry);
