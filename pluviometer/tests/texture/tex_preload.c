#include <gxt/gxt.h>
#include <gxt/tex.h>

static u8 first[128] __attribute__((aligned(32)));
static u8 second[128] __attribute__((aligned(32)));
static int built;

static u16 texelA(int x, int y) {
    return (u16)((x * 0x2000 + y * 0x0741 + 0x0842) & 0xFFFF);
}

static u16 texelB(int x, int y) {
    return (u16)(((7 - x) * 0x0800 + (7 - y) * 0x2100 + 0x0020) & 0xFFFF);
}

static void draw(void) {
    if (!built) {
        gxt_build_16bit(first, 8, 8, texelA);
        gxt_build_16bit(second, 8, 8, texelB);
        gxt_flush(first, sizeof(first));
        gxt_flush(second, sizeof(second));
        built = 1;
    }
    gxt_texture_replace();
    GXInvalidateTexAll();

    GXTexObj a;
    GXTexObj b;
    GXInitTexObj(&a, first, 8, 8, GX_TF_RGB565, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&a, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);
    GXInitTexObj(&b, second, 8, 8, GX_TF_RGB565, GX_CLAMP, GX_CLAMP, GX_FALSE);
    GXInitTexObjLOD(&b, GX_NEAR, GX_NEAR, 0.0f, 0.0f, 0.0f, GX_FALSE, GX_FALSE, GX_ANISO_1);

    GXTexRegion regionA;
    GXTexRegion regionB;
    GXInitTexPreLoadRegion(&regionA, 0x70000, 0x2000, 0x78000, 0x2000);
    GXInitTexPreLoadRegion(&regionB, 0x74000, 0x2000, 0x7C000, 0x2000);
    GXPreLoadEntireTexture(&a, &regionA);
    GXPreLoadEntireTexture(&b, &regionB);

    GXLoadTexObjPreLoaded(&a, &regionA, GX_TEXMAP0);
    gxt_tex_rect(20.0f, 40.0f, 180.0f, 200.0f, -0.5f, 1.0f, 1.0f);

    GXLoadTexObjPreLoaded(&b, &regionB, GX_TEXMAP0);
    gxt_tex_rect(220.0f, 40.0f, 380.0f, 200.0f, -0.5f, 1.0f, 1.0f);

    GXLoadTexObjPreLoaded(&a, &regionA, GX_TEXMAP0);
    gxt_tex_rect(420.0f, 40.0f, 580.0f, 200.0f, -0.5f, 2.0f, 2.0f);

    GXTexRegion cache;
    GXInitTexCacheRegion(&cache, GX_FALSE, 0x0, GX_TEXCACHE_32K, 0x80000, GX_TEXCACHE_32K);
    GXInvalidateTexRegion(&cache);
    GXInvalidateTexAll();
    GXLoadTexObj(&b, GX_TEXMAP0);
    gxt_tex_rect(220.0f, 260.0f, 380.0f, 420.0f, -0.5f, 1.0f, 1.0f);
}

GXT_TEST_NO_DISPLAY_LIST(texture, tex_preload);
