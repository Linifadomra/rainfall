#include <gxt/gxt.h>

static void mark(int index, int ok) {
    const f32 x = 20.0f + index * 60.0f;
    if (ok) {
        gxt_rect(x, 40.0f, x + 45.0f, 85.0f, -0.5f, 40, 220, 80, 255);
    } else {
        gxt_rect(x, 40.0f, x + 45.0f, 85.0f, -0.5f, 230, 40, 40, 255);
    }
}

static void draw(void) {
    gxt_rect(20.0f, 140.0f, 300.0f, 300.0f, -0.5f, 90, 120, 240, 255);
    GXSetDrawSync(0x1234);
    GXFlush();
    GXDrawDone();
    mark(0, GXReadDrawSync() == 0x1234);

    gxt_rect(320.0f, 140.0f, 600.0f, 300.0f, -0.5f, 240, 160, 60, 255);
    GXSetDrawSync(0xBEEF);
    GXSetDrawDone();
    GXWaitDrawDone();
    mark(1, GXReadDrawSync() == 0xBEEF);

    GXTexModeSync();
    GXPixModeSync();
    gxt_rect(20.0f, 330.0f, 600.0f, 440.0f, -0.5f, 200, 80, 200, 255);
    GXDrawDone();
    mark(2, 1);
}

GXT_TEST_NO_DISPLAY_LIST(efb, sync_calls);
