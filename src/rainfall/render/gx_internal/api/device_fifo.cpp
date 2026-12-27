#include "rainfall/render/gx_internal/device.hpp"
#include "rainfall/log.h"
#include "rainfall/render/common/efb_poke_z.h"
#include "rainfall/render/rf/renderer.h"

#include <atomic>

namespace rainfall::gx {

static GXDrawSyncCallback s_drawSyncCallback = nullptr;
static u16 s_drawSyncToken = 0;
static std::atomic<GXDrawDoneCallback> s_drawDoneCallback{nullptr};

void Device::GXSetMisc(GXMiscToken token, u32 val) { rainfall::logging::stub(); (void)token; (void)val; }
void Device::GXFlush() { rainfall::logging::stub(); }
void Device::GXResetWriteGatherPipe() { rainfall::logging::stub(); }
void Device::GXAbortFrame() { rainfall::logging::stub(); }
void Device::GXSetDrawSync(u16 token) {
    s_drawSyncToken = token;
    if (s_drawSyncCallback) s_drawSyncCallback(token);
}
u16  Device::GXReadDrawSync() { return s_drawSyncToken; }
void Device::GXSetDrawDone() {
    GXDrawDoneCallback cb = s_drawDoneCallback.load(std::memory_order_acquire);
    if (cb) {
        cb();
    }
}
void Device::GXWaitDrawDone() {}
void Device::GXDrawDone() {
    GXSetDrawDone();
    GXWaitDrawDone();
}
void Device::GXPixModeSync() { rainfall::logging::stub(); }
void Device::GXTexModeSync() { rainfall::logging::stub(); }

void Device::__GXAbortWaitPECopyDone() { rainfall::logging::stub(); }

GXDrawSyncCallback Device::GXSetDrawSyncCallback(GXDrawSyncCallback cb) {
    GXDrawSyncCallback old = s_drawSyncCallback;
    s_drawSyncCallback = cb;
    return old;
}
GXDrawDoneCallback Device::GXSetDrawDoneCallback(GXDrawDoneCallback cb) {
    return s_drawDoneCallback.exchange(cb, std::memory_order_acq_rel);
}

void Device::GXInitFifoBase(GXFifoObj* fifo, void* base, u32 size) { rainfall::logging::stub(); (void)fifo; (void)base; (void)size; }
void Device::GXInitFifoPtrs(GXFifoObj* fifo, void* readPtr, void* writePtr) { rainfall::logging::stub(); (void)fifo; (void)readPtr; (void)writePtr; }
void Device::GXInitFifoLimits(GXFifoObj* fifo, u32 hiWatermark, u32 loWatermark) { rainfall::logging::stub(); (void)fifo; (void)hiWatermark; (void)loWatermark; }
void Device::GXSetCPUFifo(GXFifoObj* fifo) { rainfall::logging::stub(); (void)fifo; }
void Device::GXSetGPFifo(GXFifoObj* fifo) { rainfall::logging::stub(); (void)fifo; }
void Device::GXSaveCPUFifo(GXFifoObj* fifo) { rainfall::logging::stub(); (void)fifo; }
void Device::GXSaveGPFifo(GXFifoObj* fifo) { rainfall::logging::stub(); (void)fifo; }

void Device::GXGetGPStatus(GXBool* overhi, GXBool* underlow, GXBool* readIdle, GXBool* cmdIdle, GXBool* brkpt) {
    rainfall::logging::stub();
    if (overhi) *overhi = GX_FALSE;
    if (underlow) *underlow = GX_FALSE;
    if (readIdle) *readIdle = GX_TRUE;
    if (cmdIdle) *cmdIdle = GX_TRUE;
    if (brkpt) *brkpt = GX_FALSE;
}

void Device::GXGetFifoStatus(GXFifoObj* fifo, GXBool* overhi, GXBool* underflow, u32* fifoCount, GXBool* cpuWrite, GXBool* gpRead, GXBool* fifowrap) {
    rainfall::logging::stub();
    (void)fifo;
    if (overhi) *overhi = GX_FALSE;
    if (underflow) *underflow = GX_FALSE;
    if (fifoCount) *fifoCount = 0;
    if (cpuWrite) *cpuWrite = GX_FALSE;
    if (gpRead) *gpRead = GX_FALSE;
    if (fifowrap) *fifowrap = GX_FALSE;
}

void Device::GXGetFifoPtrs(GXFifoObj* fifo, void** readPtr, void** writePtr) {
    rainfall::logging::stub();
    (void)fifo;
    if (readPtr) *readPtr = nullptr;
    if (writePtr) *writePtr = nullptr;
}

void* Device::GXGetFifoBase(const GXFifoObj* fifo) { rainfall::logging::stub(); (void)fifo; return nullptr; }
u32  Device::GXGetFifoSize(const GXFifoObj* fifo) { rainfall::logging::stub(); (void)fifo; return 0; }

void Device::GXGetFifoLimits(const GXFifoObj* fifo, u32* hi, u32* lo) {
    rainfall::logging::stub();
    (void)fifo;
    if (hi) *hi = 0;
    if (lo) *lo = 0;
}

GXBreakPtCallback Device::GXSetBreakPtCallback(GXBreakPtCallback cb) { rainfall::logging::stub(); (void)cb; return nullptr; }
void Device::GXEnableBreakPt(void* break_pt) { rainfall::logging::stub(); (void)break_pt; }
void Device::GXDisableBreakPt() { rainfall::logging::stub(); }

OSThread* Device::GXSetCurrentGXThread() { rainfall::logging::stub(); return nullptr; }
OSThread* Device::GXGetCurrentGXThread() { rainfall::logging::stub(); return nullptr; }

u32  Device::GXGetOverflowCount() { rainfall::logging::stub(); return 0; }
u32  Device::GXResetOverflowCount() { rainfall::logging::stub(); return 0; }
volatile void* Device::GXRedirectWriteGatherPipe(void* ptr) { rainfall::logging::stub(); (void)ptr; return nullptr; }
void Device::GXRestoreWriteGatherPipe() { rainfall::logging::stub(); }
void Device::__GXCalculateVLim() { rainfall::logging::stub(); }

void Device::GXPeekZ(u16 x, u16 y, u32* z) {
    if (!z)
        return;
    namespace efb = rainfall::render::efb;
    efb::pokeZInit();
    if (efb::pokeZTryPeek(x, y, z))
        return;
    bool hit = false;
    float depth = rainfall::renderer::readDepth(x, y, &hit);
    if (hit) *z = (u32)(depth * 16777215.0f);
}
void Device::GXPokeZ(u16 x, u16 y, u32 z) {
    namespace efb = rainfall::render::efb;
    efb::pokeZInit();
    efb::pokeZ(x, y, z);
}
void Device::GXSetAlphaReadMode(GXAlphaReadMode mode) { rainfall::logging::stub(); (void)mode; }
void Device::GXPokeAlphaMode(GXCompare func, u8 threshold) { rainfall::logging::stub(); (void)func; (void)threshold; }
void Device::GXPokeAlphaRead(GXAlphaReadMode mode) { rainfall::logging::stub(); (void)mode; }
void Device::GXPokeAlphaUpdate(GXBool update_enable) { rainfall::logging::stub(); (void)update_enable; }
void Device::GXPokeBlendMode(GXBlendMode type, GXBlendFactor src_factor, GXBlendFactor dst_factor, GXLogicOp op) { rainfall::logging::stub(); (void)type; (void)src_factor; (void)dst_factor; (void)op; }
void Device::GXPokeColorUpdate(GXBool update_enable) { rainfall::logging::stub(); (void)update_enable; }
void Device::GXPokeDstAlpha(GXBool enable, u8 alpha) { rainfall::logging::stub(); (void)enable; (void)alpha; }
void Device::GXPokeDither(GXBool dither) { rainfall::logging::stub(); (void)dither; }
void Device::GXPokeZMode(GXBool compare_enable, GXCompare func, GXBool update_enable) {
    namespace efb = rainfall::render::efb;
    efb::pokeZInit();
    efb::pokeZMode(compare_enable, func, update_enable);
}

void Device::GXSetGPMetric(GXPerf0 perf0, GXPerf1 perf1) { rainfall::logging::stub(); (void)perf0; (void)perf1; }
void Device::GXReadGPMetric(u32* cnt0, u32* cnt1) { rainfall::logging::stub(); if (cnt0) *cnt0 = 0; if (cnt1) *cnt1 = 0; }
void Device::GXClearGPMetric() { rainfall::logging::stub(); }
u32  Device::GXReadGP0Metric() { rainfall::logging::stub(); return 0; }
u32  Device::GXReadGP1Metric() { rainfall::logging::stub(); return 0; }
void Device::GXReadMemMetric(u32* cp_req, u32* tc_req, u32* cpu_rd_req, u32* cpu_wr_req, u32* dsp_req, u32* io_req, u32* vi_req, u32* pe_req, u32* rf_req, u32* fi_req) {
    rainfall::logging::stub();
    if (cp_req) *cp_req = 0; if (tc_req) *tc_req = 0; if (cpu_rd_req) *cpu_rd_req = 0; if (cpu_wr_req) *cpu_wr_req = 0;
    if (dsp_req) *dsp_req = 0; if (io_req) *io_req = 0; if (vi_req) *vi_req = 0; if (pe_req) *pe_req = 0;
    if (rf_req) *rf_req = 0; if (fi_req) *fi_req = 0;
}
void Device::GXClearMemMetric() { rainfall::logging::stub(); }
void Device::GXReadPixMetric(u32* top_pixels_in, u32* top_pixels_out, u32* bot_pixels_in, u32* bot_pixels_out, u32* clr_pixels_in, u32* copy_clks) {
    rainfall::logging::stub();
    if (top_pixels_in) *top_pixels_in = 0; if (top_pixels_out) *top_pixels_out = 0;
    if (bot_pixels_in) *bot_pixels_in = 0; if (bot_pixels_out) *bot_pixels_out = 0;
    if (clr_pixels_in) *clr_pixels_in = 0; if (copy_clks) *copy_clks = 0;
}
void Device::GXClearPixMetric() { rainfall::logging::stub(); }
void Device::GXSetVCacheMetric(GXVCachePerf attr) { rainfall::logging::stub(); (void)attr; }
void Device::GXReadVCacheMetric(u32* check, u32* miss, u32* stall) { rainfall::logging::stub(); if (check) *check = 0; if (miss) *miss = 0; if (stall) *stall = 0; }
void Device::GXClearVCacheMetric() { rainfall::logging::stub(); }
void Device::GXInitXfRasMetric() { rainfall::logging::stub(); }
void Device::GXReadXfRasMetric(u32* xf_wait_in, u32* xf_wait_out, u32* ras_busy, u32* clocks) {
    rainfall::logging::stub();
    if (xf_wait_in) *xf_wait_in = 0; if (xf_wait_out) *xf_wait_out = 0;
    if (ras_busy) *ras_busy = 0; if (clocks) *clocks = 0;
}
u32  Device::GXReadClksPerVtx() { rainfall::logging::stub(); return 0; }

void Device::GXDrawCylinder(u8 numEdges) { rainfall::logging::stub(); (void)numEdges; }
void Device::GXDrawTorus(f32 rc, u8 numc, u8 numt) { rainfall::logging::stub(); (void)rc; (void)numc; (void)numt; }
void Device::GXDrawSphere(u8 numMajor, u8 numMinor) { rainfall::logging::stub(); (void)numMajor; (void)numMinor; }
void Device::GXDrawCube() { rainfall::logging::stub(); }
void Device::GXDrawDodeca() { rainfall::logging::stub(); }
void Device::GXDrawOctahedron() { rainfall::logging::stub(); }
void Device::GXDrawIcosahedron() { rainfall::logging::stub(); }
void Device::GXDrawSphere1(u8 depth) { rainfall::logging::stub(); (void)depth; }
u32  Device::GXGenNormalTable(u8 depth, f32* table) { rainfall::logging::stub(); (void)depth; (void)table; return 0; }

} // namespace rainfall::gx
