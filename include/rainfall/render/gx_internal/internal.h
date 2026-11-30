#pragma once

#include "dolphin/gx.h"
#include "rainfall/render/gx_internal/state.h"
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/texture/texture_cache.h"
#include "rainfall/render/gx_internal/export.h"

#include <cstring>
#include <cstdlib>
#include <cmath>

#define GX_MAX_LIGHTS 8
#define GX_MAX_PNMTX 20
#define GX_MAX_PALETTES 32

struct GXLightState {
    GXColorF32 color;
    f32 posX, posY, posZ;
    f32 dirX, dirY, dirZ;
    f32 a0, a1, a2;
    f32 k0, k1, k2;
};

static_assert(sizeof(GXLightState) == sizeof(rainfall::LightState));
static_assert(offsetof(GXLightState, color) == offsetof(rainfall::LightState, color));
static_assert(offsetof(GXLightState, posX) == offsetof(rainfall::LightState, posX));
static_assert(offsetof(GXLightState, dirX) == offsetof(rainfall::LightState, dirX));
static_assert(offsetof(GXLightState, a0) == offsetof(rainfall::LightState, a0));
static_assert(offsetof(GXLightState, k0) == offsetof(rainfall::LightState, k0));

struct GXPaletteEntry {
    bool valid;
    u32 format;
    u16 numEntries;
    u8 rgba[16384][4];
};

using GXDrawSyncCallback = void (*)(u16 token);
using GXTexRegionCallback = GXTexRegion* (*)(GXTexObj* t_obj, GXTexMapID id);
using GXTlutRegionCallback = GXTlutRegion* (*)(u32 idx);

/* Dolphin GX API functions, defined with C linkage in src/dolphin/gx/GX.cpp. */
extern "C" {
GXDrawSyncCallback GXSetDrawSyncCallback(GXDrawSyncCallback cb);
GXTexRegionCallback GXSetTexRegionCallback(GXTexRegionCallback f);
GXTlutRegionCallback GXSetTlutRegionCallback(GXTlutRegionCallback f);
}

namespace rainfall {
using DrawSubmitCallback = void (*)(u32 vertexOffset, u32 vertexCount, u8 primitiveType);
} // namespace rainfall

namespace rainfall::gpu {
struct FrameData;
} // namespace rainfall::gpu

extern rainfall::gx::State          g_gxState;
extern rainfall::gx::State          g_gxSubmitState;
extern rainfall::gpu::FrameData*    s_gpuFrameData;
extern u32                g_rfGXFrameEpoch;
extern GXBool             s_nativeEndianArrays;
extern GXBool             s_immutableArrays;
extern GXPaletteEntry     g_palettes[GX_MAX_PALETTES];
GXLIB_API extern GXWGPipe GXWGFifo;
extern GXBool             __GXinBegin;

namespace rainfall::draw {
void drawSubmitBeginFrame();

void submitDraw(u32 ringOffset, u32 vertCount, u8 sdlPrim);
void submitDrawWithVertexBuffer(u64 vertexBufferHandle, u32 ringOffset, u32 vertCount,
                              u8 sdlPrim);
void submitDrawIndexed(u64 vertexBufferHandle, u32 vertexOffset, u32 vertCount,
                         u32 indexByteOffset, u32 indexCount);
} // namespace rainfall::draw

namespace rainfall::dl {
void setFogCoefs(f32 a, f32 b, f32 c);
} // namespace rainfall::dl

namespace rainfall::gx {
struct DisplayListTextureBinding {
    const void* data;
    u32 tlutName;
};
} // namespace rainfall::gx

namespace rainfall::gx {
using DisplayListTextureResolver = int (*)(u32 encodedAddress, void* userData,
    rainfall::gx::DisplayListTextureBinding* outBinding);
} // namespace rainfall::gx
namespace rainfall::gx {
void setDisplayListTextureResolver(DisplayListTextureResolver resolver,
                                       void* userData);
u32 registerDisplayListTexture(const void* data);
void replayDisplayListStateOnly(const void* list, u32 nbytes);
void replayDisplayListStateOnlyEx(State* state, GXBool nativeEndian,
                                      const void* list, u32 nbytes);
} // namespace rainfall::gx

namespace rainfall::gx {
GXLIB_API void setItem3DDrawMode(GXBool enabled);
GXLIB_API GXBool isItem3DDrawMode();
} // namespace rainfall::gx

namespace rainfall::draw {
GXLIB_API void setDrawSubmitCallback(DrawSubmitCallback cb);
} // namespace rainfall::draw

namespace rainfall::gpu {
GXLIB_API void setGPUFrameData(FrameData* frame);
} // namespace rainfall::gpu

#ifndef RF_GX_RECORD_RENDER_COMMANDS
#define RF_GX_RECORD_RENDER_COMMANDS 0
#endif

namespace rainfall::gx {
static inline void cmdWriteOpcode(rainfall::gpu::RenderCommandOpcode opcode) {
#if RF_GX_RECORD_RENDER_COMMANDS
    if (!s_gpuFrameData) return;
    rainfall::gpu::framePushByte(s_gpuFrameData, (u8)opcode);
#else
    (void)opcode;
#endif
}

static inline void cmdWriteData(const void* data, u32 size) {
#if RF_GX_RECORD_RENDER_COMMANDS
    if (!s_gpuFrameData) return;
    rainfall::gpu::framePushBytes(s_gpuFrameData, data, size);
#else
    (void)data;
    (void)size;
#endif
}

static inline void cmdWriteU8(u8 value) {
#if RF_GX_RECORD_RENDER_COMMANDS
    if (!s_gpuFrameData) return;
    rainfall::gpu::framePushByte(s_gpuFrameData, value);
#else
    (void)value;
#endif
}

static inline void cmdWriteU16(u16 value) {
#if RF_GX_RECORD_RENDER_COMMANDS
    if (!s_gpuFrameData) return;
    rainfall::gpu::framePushBytes(s_gpuFrameData, &value, sizeof(value));
#else
    (void)value;
#endif
}

static inline void cmdWriteU32(u32 value) {
#if RF_GX_RECORD_RENDER_COMMANDS
    if (!s_gpuFrameData) return;
    rainfall::gpu::framePushBytes(s_gpuFrameData, &value, sizeof(value));
#else
    (void)value;
#endif
}

static inline void cmdWriteS8(s8 value) {
#if RF_GX_RECORD_RENDER_COMMANDS
    if (!s_gpuFrameData) return;
    rainfall::gpu::framePushBytes(s_gpuFrameData, &value, sizeof(value));
#else
    (void)value;
#endif
}

static inline void cmdWriteF32(f32 value) {
#if RF_GX_RECORD_RENDER_COMMANDS
    if (!s_gpuFrameData) return;
    rainfall::gpu::framePushBytes(s_gpuFrameData, &value, sizeof(value));
#else
    (void)value;
#endif
}
} // namespace rainfall::gx

#define GX_NOP              0x00
#define GX_LOAD_CP_REG      0x08
#define GX_LOAD_XF_REG      0x10
#define GX_LOAD_INDX_A      0x20
#define GX_LOAD_INDX_B      0x28
#define GX_LOAD_INDX_C      0x30
#define GX_LOAD_INDX_D      0x38
#define GX_CMD_CALL_DL      0x40
#define GX_LOAD_BP_REG      0x61

#define GX_DRAW_QUADS_CMD       0x80
#define GX_DRAW_TRIANGLES_CMD   0x90
#define GX_DRAW_TRISTRIP_CMD    0x98
#define GX_DRAW_TRIFAN_CMD     0xA0
#define GX_DRAW_LINES_CMD      0xA8
#define GX_DRAW_LINESTRIP_CMD  0xB0
#define GX_DRAW_POINTS_CMD     0xB8

namespace rainfall::endian {
static inline f32 readBEF32(const u8* p) {
    u32 v = ((u32)p[0]<<24)|((u32)p[1]<<16)|((u32)p[2]<<8)|p[3];
    f32 r; memcpy(&r, &v, 4); return r;
}

static inline s16 readBES16(const u8* p) {
    return (s16)(((u16)p[0]<<8)|p[1]);
}
} // namespace rainfall::endian

#if defined(__GNUC__) || defined(__clang__)
using unaligned_f32 = f32 __attribute__((aligned(1), may_alias));
using unaligned_s16 = s16 __attribute__((aligned(1), may_alias));
using unaligned_u16 = u16 __attribute__((aligned(1), may_alias));
using unaligned_u32 = u32 __attribute__((aligned(1), may_alias));

namespace rainfall::endian {
static inline f32 readNativeF32(const u8* p) {
    return *(const unaligned_f32*)p;
}

static inline s16 readNativeS16(const u8* p) {
    return *(const unaligned_s16*)p;
}

static inline u16 readNativeU16(const u8* p) {
    return *(const unaligned_u16*)p;
}

static inline u32 readNativeU32(const u8* p) {
    return *(const unaligned_u32*)p;
}
} // namespace rainfall::endian

#else
namespace rainfall::endian {
static inline f32 readNativeF32(const u8* p) {
    f32 r; memcpy(&r, p, 4); return r;
}

static inline s16 readNativeS16(const u8* p) {
    s16 r; memcpy(&r, p, 2); return r;
}

static inline u16 readNativeU16(const u8* p) {
    u16 r; memcpy(&r, p, 2); return r;
}

static inline u32 readNativeU32(const u8* p) {
    u32 r; memcpy(&r, p, 4); return r;
}
} // namespace rainfall::endian

#endif

namespace rainfall::endian {
static inline f32 readF32(const u8* p, GXBool nativeEndian) {
    return nativeEndian ? rainfall::endian::readNativeF32(p) : rainfall::endian::readBEF32(p);
}

static inline s16 readS16(const u8* p, GXBool nativeEndian) {
    return nativeEndian ? rainfall::endian::readNativeS16(p) : rainfall::endian::readBES16(p);
}
} // namespace rainfall::endian

