#include "rainfall/render/gx_internal/internal.h"
#include "rainfall/render/gx_internal/device.hpp"
#include "rainfall/render/rf/renderer.h"
#include "rainfall/heap_diag.h"

extern "C" {

GXRenderModeObj GXNtsc480Int = {
    VI_TVMODE_NTSC_INT, 640, 480, 480, 0, 0, 640, 480, VI_XFBMODE_SF, 0, 0,
    {{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6}},
    {0,0,21,22,21,0,0}
};
GXLIB_API GXRenderModeObj GXNtsc480IntDf = {
    VI_TVMODE_NTSC_INT, 640, 480, 480, 0, 0, 640, 480, VI_XFBMODE_DF, 0, 0,
    {{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6}},
    {0,0,21,22,21,0,0}
};
GXLIB_API GXRenderModeObj GXNtsc480Prog = {
    VI_TVMODE_NTSC_PROG, 640, 480, 480, 0, 0, 640, 480, VI_XFBMODE_SF, 0, 0,
    {{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6}},
    {0,0,21,22,21,0,0}
};
GXRenderModeObj GXPal528Int = {
    VI_TVMODE_PAL_INT, 640, 528, 528, 0, 0, 640, 528, VI_XFBMODE_SF, 0, 0,
    {{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6}},
    {0,0,21,22,21,0,0}
};
GXRenderModeObj GXPal528IntDf = {
    VI_TVMODE_PAL_INT, 640, 528, 528, 0, 0, 640, 528, VI_XFBMODE_DF, 0, 0,
    {{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6}},
    {0,0,21,22,21,0,0}
};
GXRenderModeObj GXMpal480Int = {
    VI_TVMODE_MPAL_INT, 640, 480, 480, 0, 0, 640, 480, VI_XFBMODE_SF, 0, 0,
    {{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6}},
    {0,0,21,22,21,0,0}
};
GXRenderModeObj GXMpal480IntDf = {
    VI_TVMODE_MPAL_INT, 640, 480, 480, 0, 0, 640, 480, VI_XFBMODE_DF, 0, 0,
    {{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6},{6,6}},
    {0,0,21,22,21,0,0}
};

GXLIB_API GXWGPipe GXWGFifo;

static GXFifoObj s_defaultFifo;

BOOL IsWriteGatherBufferEmpty() { return TRUE; }

GXFifoObj* GXInit(void* base, u32 size) {
    (void)base; (void)size;
    rainfall::gx::getDevice().InitState();
    memset(&s_defaultFifo, 0, sizeof(s_defaultFifo));
    return &s_defaultFifo;
}

GXFifoObj* GXGetCPUFifo() { return &s_defaultFifo; }
GXFifoObj* GXGetGPFifo() { return &s_defaultFifo; }

static bool s_isDLRecording = false;
static u8* s_dlPtr = nullptr;
static u8* s_dlStart = nullptr;
static u32 s_dlCapacity = 0;

BOOL GXIsDLRecording() {
    return s_isDLRecording;
}

void GXBeginDisplayList(void* list, u32 size) {
    s_isDLRecording = true;
    s_dlPtr = (u8*)list;
    s_dlStart = (u8*)list;
    s_dlCapacity = size;
}

u32 GXEndDisplayList() {
    if (!s_isDLRecording) return 0;
    s_isDLRecording = false;
    if (!s_dlStart || !s_dlPtr) return 0;
    u32 len = (u32)(s_dlPtr - s_dlStart);
    while (len % 32 != 0 && len < s_dlCapacity) {
        *s_dlPtr++ = 0;
        len++;
    }
    if (len > 0) {
        rainfall::dl::cacheInvalidateRange(s_dlStart, s_dlStart + len);
    }
    return len;
}

static inline bool dlCanWrite(u32 bytes) {
    if (!s_isDLRecording || !s_dlPtr || !s_dlStart) return false;
    const u32 used = (u32)(s_dlPtr - s_dlStart);
    return used <= s_dlCapacity && bytes <= s_dlCapacity - used;
}

static inline void dlWriteU8(u8 x) {
    if (dlCanWrite(1)) {
        *s_dlPtr++ = x;
    }
}

static inline void dlWriteU16(u16 x) {
    if (dlCanWrite(2)) {
        s_dlPtr[0] = (u8)(x >> 8);
        s_dlPtr[1] = (u8)(x & 0xFF);
        s_dlPtr += 2;
    }
}

static inline void dlWriteU32(u32 x) {
    if (dlCanWrite(4)) {
        s_dlPtr[0] = (u8)(x >> 24);
        s_dlPtr[1] = (u8)(x >> 16);
        s_dlPtr[2] = (u8)(x >> 8);
        s_dlPtr[3] = (u8)(x & 0xFF);
        s_dlPtr += 4;
    }
}

static inline void dlWriteF32(f32 x) {
    uint32_t u;
    memcpy(&u, &x, 4);
    dlWriteU32(u);
}

void GXCmd1u8(u8 x) { dlWriteU8(x); }
void GXCmd1u16(u16 x) { dlWriteU16(x); }
void GXCmd1u32(u32 x) { dlWriteU32(x); }
void GXParam1u8(u8 x) { dlWriteU8(x); }
void GXParam1u16(u16 x) { dlWriteU16(x); }
void GXParam1u32(u32 x) { dlWriteU32(x); }
void GXParam1s8(s8 x) { dlWriteU8((u8)x); }
void GXParam1s16(s16 x) { dlWriteU16((u16)x); }
void GXParam1s32(s32 x) { dlWriteU32((u32)x); }
void GXParam1f32(f32 x) { dlWriteF32(x); }
void GXParam3f32(f32 x, f32 y, f32 z) { dlWriteF32(x); dlWriteF32(y); dlWriteF32(z); }
void GXParam4f32(f32 x, f32 y, f32 z, f32 w) { dlWriteF32(x); dlWriteF32(y); dlWriteF32(z); dlWriteF32(w); }

}

namespace rainfall::draw {
void setDrawSubmitCallback(DrawSubmitCallback cb) {
    rainfall::gx::getDevice().SetDrawSubmitCallback(cb);
}
} // namespace rainfall::draw


namespace rainfall::gpu {
void setGPUFrameData(FrameData* frame) {
    rainfall::gx::getDevice().SetGPUFrameData(frame);
}
} // namespace rainfall::gpu


namespace rainfall::gx {
void setItem3DDrawMode(GXBool enabled) {
    rainfall::gx::getDevice().SetItem3DDrawMode(enabled);
}

GXBool isItem3DDrawMode() {
    return rainfall::gx::getDevice().IsItem3DDrawMode() ? GX_TRUE : GX_FALSE;
}
} // namespace rainfall::gx
