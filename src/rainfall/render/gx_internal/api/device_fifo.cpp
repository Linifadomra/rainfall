#include "rainfall/render/gx_internal/device.hpp"
#include "rainfall/log.h"
#include "rainfall/render/common/efb_poke_z.h"
#include "rainfall/render/rf/renderer.h"

namespace rainfall::gx {

static GXDrawSyncCallback s_drawSyncCallback = nullptr;
static u16 s_drawSyncToken = 0;

void Device::GXSetMisc(GXMiscToken token, u32 val) { RF_STUB(); (void)token; (void)val; }
void Device::GXFlush(void) { RF_STUB(); }
void Device::GXResetWriteGatherPipe(void) { RF_STUB(); }
void Device::GXAbortFrame(void) { RF_STUB(); }
void Device::GXSetDrawSync(u16 token) {
    s_drawSyncToken = token;
    if (s_drawSyncCallback) s_drawSyncCallback(token);
}
u16  Device::GXReadDrawSync(void) { return s_drawSyncToken; }
void Device::GXSetDrawDone(void) { RF_STUB(); }
void Device::GXWaitDrawDone(void) { RF_STUB(); }
void Device::GXDrawDone(void) { RF_STUB(); }
void Device::GXPixModeSync(void) { RF_STUB(); }
void Device::GXTexModeSync(void) { RF_STUB(); }

void Device::__GXAbortWaitPECopyDone(void) { RF_STUB(); }

GXDrawSyncCallback Device::GXSetDrawSyncCallback(GXDrawSyncCallback cb) {
    GXDrawSyncCallback old = s_drawSyncCallback;
    s_drawSyncCallback = cb;
    return old;
}
GXDrawDoneCallback Device::GXSetDrawDoneCallback(GXDrawDoneCallback cb) { RF_STUB(); (void)cb; return nullptr; }

void Device::GXInitFifoBase(GXFifoObj* fifo, void* base, u32 size) { RF_STUB(); (void)fifo; (void)base; (void)size; }
void Device::GXInitFifoPtrs(GXFifoObj* fifo, void* readPtr, void* writePtr) { RF_STUB(); (void)fifo; (void)readPtr; (void)writePtr; }
void Device::GXInitFifoLimits(GXFifoObj* fifo, u32 hiWatermark, u32 loWatermark) { RF_STUB(); (void)fifo; (void)hiWatermark; (void)loWatermark; }
void Device::GXSetCPUFifo(GXFifoObj* fifo) { RF_STUB(); (void)fifo; }
void Device::GXSetGPFifo(GXFifoObj* fifo) { RF_STUB(); (void)fifo; }
void Device::GXSaveCPUFifo(GXFifoObj* fifo) { RF_STUB(); (void)fifo; }
void Device::GXSaveGPFifo(GXFifoObj* fifo) { RF_STUB(); (void)fifo; }

void Device::GXGetGPStatus(GXBool* overhi, GXBool* underlow, GXBool* readIdle, GXBool* cmdIdle, GXBool* brkpt) {
    RF_STUB();
    if (overhi) *overhi = GX_FALSE;
    if (underlow) *underlow = GX_FALSE;
    if (readIdle) *readIdle = GX_TRUE;
    if (cmdIdle) *cmdIdle = GX_TRUE;
    if (brkpt) *brkpt = GX_FALSE;
}

void Device::GXGetFifoStatus(GXFifoObj* fifo, GXBool* overhi, GXBool* underflow, u32* fifoCount, GXBool* cpuWrite, GXBool* gpRead, GXBool* fifowrap) {
    RF_STUB();
    (void)fifo;
    if (overhi) *overhi = GX_FALSE;
    if (underflow) *underflow = GX_FALSE;
    if (fifoCount) *fifoCount = 0;
    if (cpuWrite) *cpuWrite = GX_FALSE;
    if (gpRead) *gpRead = GX_FALSE;
    if (fifowrap) *fifowrap = GX_FALSE;
}

void Device::GXGetFifoPtrs(GXFifoObj* fifo, void** readPtr, void** writePtr) {
    RF_STUB();
    (void)fifo;
    if (readPtr) *readPtr = nullptr;
    if (writePtr) *writePtr = nullptr;
}

void* Device::GXGetFifoBase(const GXFifoObj* fifo) { RF_STUB(); (void)fifo; return nullptr; }
u32  Device::GXGetFifoSize(const GXFifoObj* fifo) { RF_STUB(); (void)fifo; return 0; }

void Device::GXGetFifoLimits(const GXFifoObj* fifo, u32* hi, u32* lo) {
    RF_STUB();
    (void)fifo;
    if (hi) *hi = 0;
    if (lo) *lo = 0;
}

GXBreakPtCallback Device::GXSetBreakPtCallback(GXBreakPtCallback cb) { RF_STUB(); (void)cb; return nullptr; }
void Device::GXEnableBreakPt(void* break_pt) { RF_STUB(); (void)break_pt; }
void Device::GXDisableBreakPt(void) { RF_STUB(); }

OSThread* Device::GXSetCurrentGXThread(void) { RF_STUB(); return nullptr; }
OSThread* Device::GXGetCurrentGXThread(void) { RF_STUB(); return nullptr; }

u32  Device::GXGetOverflowCount(void) { RF_STUB(); return 0; }
u32  Device::GXResetOverflowCount(void) { RF_STUB(); return 0; }
volatile void* Device::GXRedirectWriteGatherPipe(void* ptr) { RF_STUB(); (void)ptr; return nullptr; }
void Device::GXRestoreWriteGatherPipe(void) { RF_STUB(); }
void Device::__GXCalculateVLim(void) { RF_STUB(); }

void Device::GXPeekZ(u16 x, u16 y, u32* z) {
    if (!z)
        return;
    namespace efb = rainfall::render::efb;
    efb::pokeZInit();
    if (efb::pokeZTryPeek(x, y, z))
        return;
    bool hit = false;
    float depth = rainfall::renderer::readDepth(x, y, &hit);
    *z = hit ? (u32)(depth * 16777215.0f) : 0x00FFFFFFu;
}
void Device::GXPokeZ(u16 x, u16 y, u32 z) {
    namespace efb = rainfall::render::efb;
    efb::pokeZInit();
    efb::pokeZ(x, y, z);
}
void Device::GXSetAlphaReadMode(GXAlphaReadMode mode) { RF_STUB(); (void)mode; }
void Device::GXPokeAlphaMode(GXCompare func, u8 threshold) { RF_STUB(); (void)func; (void)threshold; }
void Device::GXPokeAlphaRead(GXAlphaReadMode mode) { RF_STUB(); (void)mode; }
void Device::GXPokeAlphaUpdate(GXBool update_enable) { RF_STUB(); (void)update_enable; }
void Device::GXPokeBlendMode(GXBlendMode type, GXBlendFactor src_factor, GXBlendFactor dst_factor, GXLogicOp op) { RF_STUB(); (void)type; (void)src_factor; (void)dst_factor; (void)op; }
void Device::GXPokeColorUpdate(GXBool update_enable) { RF_STUB(); (void)update_enable; }
void Device::GXPokeDstAlpha(GXBool enable, u8 alpha) { RF_STUB(); (void)enable; (void)alpha; }
void Device::GXPokeDither(GXBool dither) { RF_STUB(); (void)dither; }
void Device::GXPokeZMode(GXBool compare_enable, GXCompare func, GXBool update_enable) {
    namespace efb = rainfall::render::efb;
    efb::pokeZInit();
    efb::pokeZMode(compare_enable, func, update_enable);
}

void Device::GXSetGPMetric(GXPerf0 perf0, GXPerf1 perf1) { RF_STUB(); (void)perf0; (void)perf1; }
void Device::GXReadGPMetric(u32* cnt0, u32* cnt1) { RF_STUB(); if (cnt0) *cnt0 = 0; if (cnt1) *cnt1 = 0; }
void Device::GXClearGPMetric(void) { RF_STUB(); }
u32  Device::GXReadGP0Metric(void) { RF_STUB(); return 0; }
u32  Device::GXReadGP1Metric(void) { RF_STUB(); return 0; }
void Device::GXReadMemMetric(u32* cp_req, u32* tc_req, u32* cpu_rd_req, u32* cpu_wr_req, u32* dsp_req, u32* io_req, u32* vi_req, u32* pe_req, u32* rf_req, u32* fi_req) {
    RF_STUB();
    if (cp_req) *cp_req = 0; if (tc_req) *tc_req = 0; if (cpu_rd_req) *cpu_rd_req = 0; if (cpu_wr_req) *cpu_wr_req = 0;
    if (dsp_req) *dsp_req = 0; if (io_req) *io_req = 0; if (vi_req) *vi_req = 0; if (pe_req) *pe_req = 0;
    if (rf_req) *rf_req = 0; if (fi_req) *fi_req = 0;
}
void Device::GXClearMemMetric(void) { RF_STUB(); }
void Device::GXReadPixMetric(u32* top_pixels_in, u32* top_pixels_out, u32* bot_pixels_in, u32* bot_pixels_out, u32* clr_pixels_in, u32* copy_clks) {
    RF_STUB();
    if (top_pixels_in) *top_pixels_in = 0; if (top_pixels_out) *top_pixels_out = 0;
    if (bot_pixels_in) *bot_pixels_in = 0; if (bot_pixels_out) *bot_pixels_out = 0;
    if (clr_pixels_in) *clr_pixels_in = 0; if (copy_clks) *copy_clks = 0;
}
void Device::GXClearPixMetric(void) { RF_STUB(); }
void Device::GXSetVCacheMetric(GXVCachePerf attr) { RF_STUB(); (void)attr; }
void Device::GXReadVCacheMetric(u32* check, u32* miss, u32* stall) { RF_STUB(); if (check) *check = 0; if (miss) *miss = 0; if (stall) *stall = 0; }
void Device::GXClearVCacheMetric(void) { RF_STUB(); }
void Device::GXInitXfRasMetric(void) { RF_STUB(); }
void Device::GXReadXfRasMetric(u32* xf_wait_in, u32* xf_wait_out, u32* ras_busy, u32* clocks) {
    RF_STUB();
    if (xf_wait_in) *xf_wait_in = 0; if (xf_wait_out) *xf_wait_out = 0;
    if (ras_busy) *ras_busy = 0; if (clocks) *clocks = 0;
}
u32  Device::GXReadClksPerVtx(void) { RF_STUB(); return 0; }

void Device::GXDrawCylinder(u8 numEdges) { RF_STUB(); (void)numEdges; }
void Device::GXDrawTorus(f32 rc, u8 numc, u8 numt) { RF_STUB(); (void)rc; (void)numc; (void)numt; }
void Device::GXDrawSphere(u8 numMajor, u8 numMinor) { RF_STUB(); (void)numMajor; (void)numMinor; }
void Device::GXDrawCube(void) { RF_STUB(); }
void Device::GXDrawDodeca(void) { RF_STUB(); }
void Device::GXDrawOctahedron(void) { RF_STUB(); }
void Device::GXDrawIcosahedron(void) { RF_STUB(); }
void Device::GXDrawSphere1(u8 depth) { RF_STUB(); (void)depth; }
u32  Device::GXGenNormalTable(u8 depth, f32* table) { RF_STUB(); (void)depth; (void)table; return 0; }

} // namespace rainfall::gx
