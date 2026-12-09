#include <gxt/gxt.h>

static void green_red(int index, int ok) {
    const f32 x = 20.0f + index * 40.0f;
    if (ok) {
        gxt_rect(x, 400.0f, x + 30.0f, 430.0f, -0.5f, 40, 220, 80, 255);
    } else {
        gxt_rect(x, 400.0f, x + 30.0f, 430.0f, -0.5f, 230, 40, 40, 255);
    }
}

static void draw(void) {
    const int x0 = 20;
    const int y0 = 20;
    GXPokeZMode(GX_TRUE, GX_ALWAYS, GX_TRUE);
    for (int y = 0; y < 64; y++) {
        for (int x = 0; x < 128; x++) {
            GXPokeZ((u16)(x0 + x), (u16)(y0 + y), (u32)x * 0x20000u);
        }
    }

    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
    const f32 depths[3] = {-0.2f, -0.5f, -0.8f};
    for (int i = 0; i < 3; i++) {
        gxt_rect((f32)x0, (f32)(y0 + i * 20), (f32)(x0 + 128), (f32)(y0 + i * 20 + 20), depths[i], 240, 200, 40, 255);
    }
    GXSetZMode(GX_FALSE, GX_ALWAYS, GX_FALSE);

    const int probes[6] = {0, 20, 40, 64, 100, 127};
    for (int i = 0; i < 6; i++) {
        u32 z = 0;
        GXPeekZ((u16)(x0 + probes[i]), (u16)(y0 + 10), &z);
        green_red(i, (z & 0x00FFFFFF) == (u32)probes[i] * 0x20000u);
    }
}

GXT_TEST_NO_DISPLAY_LIST(efb, poke_z);
