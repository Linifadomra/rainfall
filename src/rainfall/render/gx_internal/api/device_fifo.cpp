#include "rainfall/render/gx_internal/device.hpp"
#include "rainfall/render/rf/renderer.h"

namespace rainfall::gx {

static GXDrawSyncCallback s_drawSyncCallback = NULL;

void Device::GXSetMisc(GXMiscToken token, u32 val) { (void)token; (void)val; }  // stub
void Device::GXFlush(void) {}  // stub
void Device::GXResetWriteGatherPipe(void) {}  // stub
void Device::GXAbortFrame(void) {}  // stub
void Device::GXSetDrawSync(u16 token) {
    if (s_drawSyncCallback) s_drawSyncCallback(token);
}
u16  Device::GXReadDrawSync(void) { return 0; }  // stub
void Device::GXSetDrawDone(void) {}  // stub
void Device::GXWaitDrawDone(void) {}  // stub
void Device::GXDrawDone(void) {}  // stub
void Device::GXPixModeSync(void) {}  // stub
void Device::GXTexModeSync(void) {}  // stub

void Device::__GXAbortWaitPECopyDone(void) {}  // stub

GXDrawSyncCallback Device::GXSetDrawSyncCallback(GXDrawSyncCallback cb) {
    GXDrawSyncCallback old = s_drawSyncCallback;
    s_drawSyncCallback = cb;
    return old;
}
GXDrawDoneCallback Device::GXSetDrawDoneCallback(GXDrawDoneCallback cb) { (void)cb; return NULL; }  // stub

void Device::GXInitFifoBase(GXFifoObj* fifo, void* base, u32 size) { (void)fifo; (void)base; (void)size; }  // stub
void Device::GXInitFifoPtrs(GXFifoObj* fifo, void* readPtr, void* writePtr) { (void)fifo; (void)readPtr; (void)writePtr; }  // stub
void Device::GXInitFifoLimits(GXFifoObj* fifo, u32 hiWatermark, u32 loWatermark) { (void)fifo; (void)hiWatermark; (void)loWatermark; }  // stub
void Device::GXSetCPUFifo(GXFifoObj* fifo) { (void)fifo; }  // stub
void Device::GXSetGPFifo(GXFifoObj* fifo) { (void)fifo; }  // stub
void Device::GXSaveCPUFifo(GXFifoObj* fifo) { (void)fifo; }  // stub
void Device::GXSaveGPFifo(GXFifoObj* fifo) { (void)fifo; }  // stub

void Device::GXGetGPStatus(GXBool* overhi, GXBool* underlow, GXBool* readIdle, GXBool* cmdIdle, GXBool* brkpt) {  // stub
    if (overhi) *overhi = GX_FALSE;
    if (underlow) *underlow = GX_FALSE;
    if (readIdle) *readIdle = GX_TRUE;
    if (cmdIdle) *cmdIdle = GX_TRUE;
    if (brkpt) *brkpt = GX_FALSE;
}

void Device::GXGetFifoStatus(GXFifoObj* fifo, GXBool* overhi, GXBool* underflow, u32* fifoCount, GXBool* cpuWrite, GXBool* gpRead, GXBool* fifowrap) {  // stub
    (void)fifo;
    if (overhi) *overhi = GX_FALSE;
    if (underflow) *underflow = GX_FALSE;
    if (fifoCount) *fifoCount = 0;
    if (cpuWrite) *cpuWrite = GX_FALSE;
    if (gpRead) *gpRead = GX_FALSE;
    if (fifowrap) *fifowrap = GX_FALSE;
}

void Device::GXGetFifoPtrs(GXFifoObj* fifo, void** readPtr, void** writePtr) {  // stub
    (void)fifo;
    if (readPtr) *readPtr = NULL;
    if (writePtr) *writePtr = NULL;
}

void* Device::GXGetFifoBase(const GXFifoObj* fifo) { (void)fifo; return NULL; }  // stub
u32  Device::GXGetFifoSize(const GXFifoObj* fifo) { (void)fifo; return 0; }  // stub

void Device::GXGetFifoLimits(const GXFifoObj* fifo, u32* hi, u32* lo) {  // stub
    (void)fifo;
    if (hi) *hi = 0;
    if (lo) *lo = 0;
}

GXBreakPtCallback Device::GXSetBreakPtCallback(GXBreakPtCallback cb) { (void)cb; return NULL; }  // stub
void Device::GXEnableBreakPt(void* break_pt) { (void)break_pt; }  // stub
void Device::GXDisableBreakPt(void) {}  // stub

OSThread* Device::GXSetCurrentGXThread(void) { return NULL; }  // stub
OSThread* Device::GXGetCurrentGXThread(void) { return NULL; }  // stub

u32  Device::GXGetOverflowCount(void) { return 0; }  // stub
u32  Device::GXResetOverflowCount(void) { return 0; }  // stub
volatile void* Device::GXRedirectWriteGatherPipe(void* ptr) { (void)ptr; return NULL; }  // stub
void Device::GXRestoreWriteGatherPipe(void) {}  // stub
void Device::__GXCalculateVLim(void) {}  // stub

void Device::GXPeekZ(u16 x, u16 y, u32* z) {
    if (z) {
        bool hit = false;
        float depth = rfRendererReadDepth(x, y, &hit);
        if (hit) *z = (u32)(depth * 16777215.0f);
    }
}
void Device::GXPokeZ(u16 x, u16 y, u32 z) { (void)x; (void)y; (void)z; }  // stub
void Device::GXSetAlphaReadMode(GXAlphaReadMode mode) { (void)mode; }  // stub
void Device::GXPokeAlphaMode(GXCompare func, u8 threshold) { (void)func; (void)threshold; }  // stub
void Device::GXPokeAlphaRead(GXAlphaReadMode mode) { (void)mode; }  // stub
void Device::GXPokeAlphaUpdate(GXBool update_enable) { (void)update_enable; }  // stub
void Device::GXPokeBlendMode(GXBlendMode type, GXBlendFactor src_factor, GXBlendFactor dst_factor, GXLogicOp op) { (void)type; (void)src_factor; (void)dst_factor; (void)op; }  // stub
void Device::GXPokeColorUpdate(GXBool update_enable) { (void)update_enable; }  // stub
void Device::GXPokeDstAlpha(GXBool enable, u8 alpha) { (void)enable; (void)alpha; }  // stub
void Device::GXPokeDither(GXBool dither) { (void)dither; }  // stub
void Device::GXPokeZMode(GXBool compare_enable, GXCompare func, GXBool update_enable) { (void)compare_enable; (void)func; (void)update_enable; }  // stub

void Device::GXSetGPMetric(GXPerf0 perf0, GXPerf1 perf1) { (void)perf0; (void)perf1; }  // stub
void Device::GXReadGPMetric(u32* cnt0, u32* cnt1) { if (cnt0) *cnt0 = 0; if (cnt1) *cnt1 = 0; }  // stub
void Device::GXClearGPMetric(void) {}  // stub
u32  Device::GXReadGP0Metric(void) { return 0; }  // stub
u32  Device::GXReadGP1Metric(void) { return 0; }  // stub
void Device::GXReadMemMetric(u32* cp_req, u32* tc_req, u32* cpu_rd_req, u32* cpu_wr_req, u32* dsp_req, u32* io_req, u32* vi_req, u32* pe_req, u32* rf_req, u32* fi_req) {  // stub
    if (cp_req) *cp_req = 0; if (tc_req) *tc_req = 0; if (cpu_rd_req) *cpu_rd_req = 0; if (cpu_wr_req) *cpu_wr_req = 0;
    if (dsp_req) *dsp_req = 0; if (io_req) *io_req = 0; if (vi_req) *vi_req = 0; if (pe_req) *pe_req = 0;
    if (rf_req) *rf_req = 0; if (fi_req) *fi_req = 0;
}
void Device::GXClearMemMetric(void) {}  // stub
void Device::GXReadPixMetric(u32* top_pixels_in, u32* top_pixels_out, u32* bot_pixels_in, u32* bot_pixels_out, u32* clr_pixels_in, u32* copy_clks) {  // stub
    if (top_pixels_in) *top_pixels_in = 0; if (top_pixels_out) *top_pixels_out = 0;
    if (bot_pixels_in) *bot_pixels_in = 0; if (bot_pixels_out) *bot_pixels_out = 0;
    if (clr_pixels_in) *clr_pixels_in = 0; if (copy_clks) *copy_clks = 0;
}
void Device::GXClearPixMetric(void) {}  // stub
void Device::GXSetVCacheMetric(GXVCachePerf attr) { (void)attr; }  // stub
void Device::GXReadVCacheMetric(u32* check, u32* miss, u32* stall) { if (check) *check = 0; if (miss) *miss = 0; if (stall) *stall = 0; }  // stub
void Device::GXClearVCacheMetric(void) {}  // stub
void Device::GXInitXfRasMetric(void) {}  // stub
void Device::GXReadXfRasMetric(u32* xf_wait_in, u32* xf_wait_out, u32* ras_busy, u32* clocks) {  // stub
    if (xf_wait_in) *xf_wait_in = 0; if (xf_wait_out) *xf_wait_out = 0;
    if (ras_busy) *ras_busy = 0; if (clocks) *clocks = 0;
}
u32  Device::GXReadClksPerVtx(void) { return 0; }  // stub

void Device::GXDrawCylinder(u8 numEdges) { (void)numEdges; }  // stub
void Device::GXDrawTorus(f32 rc, u8 numc, u8 numt) { (void)rc; (void)numc; (void)numt; }  // stub
void Device::GXDrawSphere(u8 numMajor, u8 numMinor) { (void)numMajor; (void)numMinor; }  // stub
void Device::GXDrawCube(void) {}  // stub
void Device::GXDrawDodeca(void) {}  // stub
void Device::GXDrawOctahedron(void) {}  // stub
void Device::GXDrawIcosahedron(void) {}  // stub
void Device::GXDrawSphere1(u8 depth) { (void)depth; }  // stub
u32  Device::GXGenNormalTable(u8 depth, f32* table) { (void)depth; (void)table; return 0; }  // stub

} // namespace rainfall::gx
