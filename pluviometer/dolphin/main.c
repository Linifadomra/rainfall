#include <gccore.h>
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <gxt/run.h>

#define FIFO_SIZE (256 * 1024)
#define LINE_BYTES 90
#define LIST_BYTES (256 * 1024)

static u8* shot;
static u8* stream;
static u8 list[LIST_BYTES] __attribute__((aligned(32)));
static void* xfb;

static u32 encode_frame(const u8* src, u8* out) {
    u32 n = 0;
    u32 run = 0;
    u8 pr = 0, pg = 0, pb = 0;
    u8 rr = 0, rg = 0, rb = 0;
    for (int y = 0; y < GXT_HEIGHT; y++) {
        for (int x = 0; x < GXT_WIDTH; x++) {
            const u8* tile = src + ((y / 4) * (GXT_WIDTH / 4) + (x / 4)) * 64;
            int i = (y % 4) * 4 + (x % 4);
            u8 r = tile[i * 2 + 1];
            u8 g = tile[32 + i * 2];
            u8 b = tile[32 + i * 2 + 1];
            u8 dr = (u8)(r - pr), dg = (u8)(g - pg), db = (u8)(b - pb);
            pr = r;
            pg = g;
            pb = b;
            if (run > 0 && run < 65535 && dr == rr && dg == rg && db == rb) {
                run++;
                continue;
            }
            if (run > 0) {
                out[n++] = (u8)(run >> 8);
                out[n++] = (u8)run;
                out[n++] = rr;
                out[n++] = rg;
                out[n++] = rb;
            }
            run = 1;
            rr = dr;
            rg = dg;
            rb = db;
        }
    }
    out[n++] = (u8)(run >> 8);
    out[n++] = (u8)run;
    out[n++] = rr;
    out[n++] = rg;
    out[n++] = rb;
    return n;
}

static void print_hex(const char* tag, const char* name, const u8* data, u32 n) {
    static const char digits[] = "0123456789abcdef";
    char line[LINE_BYTES * 2 + 1];
    for (u32 at = 0; at < n; at += LINE_BYTES) {
        u32 count = n - at < LINE_BYTES ? n - at : LINE_BYTES;
        for (u32 i = 0; i < count; i++) {
            line[i * 2] = digits[data[at + i] >> 4];
            line[i * 2 + 1] = digits[data[at + i] & 15];
        }
        line[count * 2] = 0;
        SYS_Report("%s %s %s\n", tag, name, line);
    }
    SYS_Report("%sEND %s\n", tag, name);
}

static void report_frame(const char* name) {
    GX_SetTexCopySrc(0, 0, GXT_WIDTH, GXT_HEIGHT);
    GX_SetTexCopyDst(GXT_WIDTH, GXT_HEIGHT, GX_TF_RGBA8, GX_FALSE);
    GX_CopyTex(shot, GX_FALSE);
    GX_PixModeSync();
    GX_Flush();
    GX_DrawDone();
    DCInvalidateRange(shot, GXT_WIDTH * GXT_HEIGHT * 4);

    u32 n = encode_frame(shot, stream);
    print_hex("F", name, stream, n);
}

static void clear_efb(void) {
    GX_DrawDone();
    GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);
    GX_SetDstAlpha(GX_DISABLE, 0);
    GX_PixModeSync();
    GXColor black = {0, 0, 0, 255};
    GX_SetCopyClear(black, GX_MAX_Z24);
    GX_SetColorUpdate(GX_TRUE);
    GX_SetAlphaUpdate(GX_TRUE);
    GX_SetZMode(GX_TRUE, GX_ALWAYS, GX_TRUE);
    GX_SetScissor(0, 0, GXT_WIDTH, GXT_HEIGHT);
    GX_CopyDisp(xfb, GX_TRUE);
    GX_Flush();
    GX_DrawDone();
    VIDEO_SetNextFramebuffer(xfb);
    VIDEO_Flush();
    VIDEO_WaitVSync();
}

int main(void) {
    VIDEO_Init();
    GXRModeObj* rmode = &TVNtsc480Prog;
    xfb = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));
    VIDEO_Configure(rmode);
    VIDEO_SetNextFramebuffer(xfb);
    VIDEO_SetBlack(FALSE);
    VIDEO_Flush();
    VIDEO_WaitVSync();

    void* fifo = memalign(32, FIFO_SIZE);
    memset(fifo, 0, FIFO_SIZE);
    GX_Init(fifo, FIFO_SIZE);
    shot = memalign(32, GXT_WIDTH * GXT_HEIGHT * 4);
    stream = malloc(GXT_WIDTH * GXT_HEIGHT * 5 + 16);

    GXColor clear = {0, 0, 0, 255};
    u8 vfilter[7] = {0, 0, 0, 64, 0, 0, 0};
    GX_SetCopyClear(clear, GX_MAX_Z24);
    GX_SetDispCopySrc(0, 0, GXT_WIDTH, GXT_HEIGHT);
    GX_SetDispCopyDst(GXT_WIDTH, GXT_HEIGHT);
    GX_SetDispCopyYScale(1.0f);
    GX_SetCopyFilter(GX_FALSE, rmode->sample_pattern, GX_FALSE, vfilter);
    GX_SetDispCopyGamma(GX_GM_1_0);
    GX_SetPixelFmt(GX_PF_RGB8_Z24, GX_ZC_LINEAR);

    clear_efb();
    for (int t = 0; t < gxt_all_count; t++) {
        const GxtTest* test = gxt_all[t];
        gxt_run(test);
        GX_DrawDone();
        report_frame(test->name);
        clear_efb();

        if (!test->displayList) {
            continue;
        }
        char name[96];
        snprintf(name, sizeof(name), "%s@dl", test->name);
        GX_BeginDispList(list, LIST_BYTES);
        gxt_run(test);
        u32 size = GX_EndDispList();
        DCFlushRange(list, size);
        print_hex("D", test->name, list, size);
        GX_CallDispList(list, size);
        GX_DrawDone();
        report_frame(name);
        clear_efb();
    }
    SYS_Report("FRAMES_DONE\n");
    for (int i = 0; i < 200; i++) {
        SYS_Report("PAD 0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789\n");
    }
    for (int i = 0; i < 60; i++) {
        VIDEO_WaitVSync();
    }
    exit(0);
}
