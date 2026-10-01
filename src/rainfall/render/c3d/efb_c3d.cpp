
#include "backend_c3d_internal.h"
#include "rainfall/render/texture/texture_cache.h"

#include <string.h>

#define RF_GX_TF_I4     0x00
#define RF_GX_TF_I8     0x01
#define RF_GX_TF_IA4    0x02
#define RF_GX_TF_IA8    0x03
#define RF_GX_TF_CTF    0x20
#define RF_GX_CTF_R4    0x00
#define RF_GX_CTF_RA4   0x02
#define RF_GX_CTF_RA8   0x03
#define RF_GX_CTF_R8    0x08
#define RF_GX_TF_C4     0x08
#define RF_GX_TF_C8     0x09
#define RF_GX_TF_C14X2  0x0A
#define RF_GX_TF_Z8     0x11
#define RF_GX_TF_Z16    0x13
#define RF_GX_TF_Z24X8  0x16

extern "C" u16 rfC3DEfbPotDim(u16 v) {
    u16 pot = 8;
    while (pot < v && pot < RF_C3D_EFB_MAX_DIM) pot = (u16)(pot << 1);
    return pot;
}

extern "C" u16 rfC3DEfbScaledDim(u16 gxDim, float scale) {
    if (gxDim == 0) return 0;
    const float f = (float)gxDim * scale;
    u32 v = (u32)f;
    if ((float)v < f) v++;
    if (v < 1u) v = 1u;
    if (v > gxDim) v = gxDim;
    return (u16)v;
}

extern "C" u32 rfC3DEfbMortonIndex(u32 x, u32 y) {
    return (x & 1) | ((y & 1) << 1) | ((x & 2) << 1) | ((y & 2) << 2) |
           ((x & 4) << 2) | ((y & 4) << 3);
}

extern "C" u32 rfC3DEfbTileIndex(u16 potW, u32 dx, u32 dy) {
    const u32 tilesPerRow = (u32)potW >> 3;
    const u32 tile = (dy >> 3) * tilesPerRow + (dx >> 3);
    return tile * 64u + rfC3DEfbMortonIndex(dx & 7u, dy & 7u);
}

extern "C" int rfC3DEfbIntensityMode(const RFGPUEFBCopyCmd* cmd) {
    if (!cmd || cmd->isDepth) return RF_C3D_EFB_MODE_NONE;
    const u8 baseFmt = (u8)(cmd->dstFmt & ~RF_GX_TF_CTF);
    if (cmd->isCtf) {
        return (baseFmt == RF_GX_CTF_R4 || baseFmt == RF_GX_CTF_R8 ||
                baseFmt == RF_GX_CTF_RA4 || baseFmt == RF_GX_CTF_RA8)
                   ? RF_C3D_EFB_MODE_RED : RF_C3D_EFB_MODE_NONE;
    }
    return (baseFmt == RF_GX_TF_I4 || baseFmt == RF_GX_TF_I8 ||
            baseFmt == RF_GX_TF_IA4 || baseFmt == RF_GX_TF_IA8)
               ? RF_C3D_EFB_MODE_LUMA : RF_C3D_EFB_MODE_NONE;
}

extern "C" int rfC3DEfbIntensityHasAlpha(const RFGPUEFBCopyCmd* cmd) {
    if (rfC3DEfbIntensityMode(cmd) == RF_C3D_EFB_MODE_NONE) return 0;
    const u8 baseFmt = (u8)(cmd->dstFmt & ~RF_GX_TF_CTF);
    if (cmd->isCtf) return (baseFmt == RF_GX_CTF_RA4 || baseFmt == RF_GX_CTF_RA8) ? 1 : 0;
    return (baseFmt == RF_GX_TF_IA4 || baseFmt == RF_GX_TF_IA8) ? 1 : 0;
}

extern "C" int rfC3DEfbIsIntensity(const RFGPUEFBCopyCmd* cmd) {
    return rfC3DEfbIntensityMode(cmd) != RF_C3D_EFB_MODE_NONE;
}

extern "C" bool rfC3DEfbRectBuild(const RFGPUEFBCopyCmd* cmd, u16 dstW,
                                  u16 dstH, RFC3DEfbRect* out) {
    if (!cmd || !out || dstW == 0 || dstH == 0) return false;

    memset(out, 0, sizeof(*out));
    out->dstW = dstW;
    out->dstH = dstH;

    const float srcX = (float)cmd->srcX;
    const float srcY = (float)cmd->srcY;
    const float srcW = (cmd->srcW > 0) ? (float)cmd->srcW : RF_C3D_EFB_SRC_W;
    const float srcH = (cmd->srcH > 0) ? (float)cmd->srcH : RF_C3D_EFB_SRC_H;

    const float scaleX = (float)RF_C3D_SCREEN_W / RF_C3D_EFB_SRC_W;
    const float scaleY = (float)RF_C3D_SCREEN_H / RF_C3D_EFB_SRC_H;

    out->fxStep = (s32)((srcH / (float)dstH) * scaleY * 65536.0f);
    out->fyStep = (s32)((srcW / (float)dstW) * scaleX * 65536.0f);
    out->fxStart = (s32)(((float)RF_C3D_SCREEN_H -
                          (srcY + 0.5f / (float)dstH * srcH) * scaleY) *
                         65536.0f);
    out->fyStart = (s32)((srcX + 0.5f / (float)dstW * srcW) * scaleX *
                         65536.0f);

    out->boxFilter = (cmd->srcW > 0 && cmd->srcH > 0 &&
                      cmd->dstW == cmd->srcW / 2 && cmd->dstH == cmd->srcH / 2) ? 1 : 0;

    out->isIntensity = (u8)rfC3DEfbIntensityMode(cmd);
    out->hasAlpha = (u8)rfC3DEfbIntensityHasAlpha(cmd);
    out->isDepth = cmd->isDepth ? 1 : 0;
    return true;
}

extern "C" void rfC3DEfbRectMap(const RFC3DEfbRect* rect, u32 dx, u32 dy,
                                int fbW, int fbH, int* outFx, int* outFy) {
    if (!rect || !outFx || !outFy) return;

    const s64 fx64 = (s64)rect->fxStart - (s64)dy * (s64)rect->fxStep;
    const s64 fy64 = (s64)rect->fyStart + (s64)dx * (s64)rect->fyStep;

    s64 fx = fx64 >> 16;
    s64 fy = fy64 >> 16;

    if (fx < 0) fx = 0;
    else if (fx >= fbW) fx = fbW - 1;
    if (fy < 0) fy = 0;
    else if (fy >= fbH) fy = fbH - 1;

    *outFx = (int)fx;
    *outFy = (int)fy;
}

extern "C" void rfC3DEfbBlitUV(const RFGPUEFBCopyCmd* cmd, u16 fbW, u16 fbH,
                               float out[4]) {
    if (!cmd || !out || fbW == 0 || fbH == 0) return;

    const float srcX = (float)cmd->srcX;
    const float srcY = (float)cmd->srcY;
    const float srcW = (cmd->srcW > 0) ? (float)cmd->srcW : RF_C3D_EFB_SRC_W;
    const float srcH = (cmd->srcH > 0) ? (float)cmd->srcH : RF_C3D_EFB_SRC_H;

    const float scaleX = (float)RF_C3D_SCREEN_W / RF_C3D_EFB_SRC_W;
    const float scaleY = (float)RF_C3D_SCREEN_H / RF_C3D_EFB_SRC_H;

    out[0] = ((float)RF_C3D_SCREEN_H - scaleY * srcY) / (float)fbW;
    out[1] = ((float)RF_C3D_SCREEN_H - scaleY * (srcY + srcH)) / (float)fbW;
    out[2] = 1.0f - (scaleX * (srcX + srcW)) / (float)fbH;
    out[3] = 1.0f - (scaleX * srcX) / (float)fbH;
}

extern "C" u32 rfC3DEfbIntensityEncode(u32 rgba, int hasAlpha) {
    const u32 r = (rgba >> 24) & 0xFF;
    const u32 g = (rgba >> 16) & 0xFF;
    const u32 b = (rgba >> 8) & 0xFF;
    u32 y = ((66u * r + 129u * g + 25u * b) >> 8) + 16u;
    if (y > 255u) y = 255u;
    const u32 a = hasAlpha ? (rgba & 0xFFu) : y;
    return (y << 24) | (y << 16) | (y << 8) | a;
}

extern "C" u32 rfC3DEfbChannelEncode(u32 rgba, int mode, int hasAlpha) {
    if (mode == RF_C3D_EFB_MODE_RED) {
        const u32 r = (rgba >> 24) & 0xFF;
        const u32 a = hasAlpha ? (rgba & 0xFFu) : r;
        return (r << 24) | (r << 16) | (r << 8) | a;
    }
    if (mode == RF_C3D_EFB_MODE_LUMA) {
        return rfC3DEfbIntensityEncode(rgba, hasAlpha);
    }
    return rgba;
}

extern "C" u32 rfC3DEfbDepthEncode(u32 picaRaw, u8 dstFmt) {
    const u32 picaZ24 = picaRaw & 0x00FFFFFFu;
    const u32 gxZ24 = 0x00FFFFFFu - picaZ24;

    if (dstFmt == RF_GX_TF_Z8) {
        const u32 hi = (gxZ24 >> 16) & 0xFFu;
        return (hi << 24) | (hi << 16) | (hi << 8) | hi;
    }
    if (dstFmt == RF_GX_TF_Z24X8) {
        const u32 b23 = (gxZ24 >> 16) & 0xFFu;
        const u32 b15 = (gxZ24 >> 8) & 0xFFu;
        const u32 b7 = gxZ24 & 0xFFu;
        return (b23 << 24) | (b15 << 16) | (b7 << 8) | 0xFFu;
    }
    const u32 hi = (gxZ24 >> 16) & 0xFFu;
    const u32 lo = (gxZ24 >> 8) & 0xFFu;
    return (hi << 24) | (hi << 16) | (hi << 8) | lo;
}

static inline int rfC3DEfbClampFixed(s64 fixed, int limit) {
    const s64 value = fixed >> 16;
    if (value < 0) return 0;
    if (value >= limit) return limit - 1;
    return (int)value;
}

extern "C" bool rfC3DEfbDepthCopyOptimized(const RFC3DEfbRect* rect,
                                             const u32* dsrc, u32* texData,
                                             u16 fbW, u16 fbH, u8 dstFmt) {
    if (!rect || !dsrc || !texData || fbW == 0 || fbH == 0 ||
        rect->dstW == 0 || rect->dstH == 0 ||
        rect->dstW > RF_C3D_EFB_MAX_DIM ||
        rect->dstH > RF_C3D_EFB_MAX_DIM ||
        fbW > RF_C3D_EFB_MAX_DIM || fbH > RF_C3D_EFB_MAX_DIM) {
        return false;
    }

    const u16 potW = rfC3DEfbPotDim(rect->dstW);
    const u16 potH = rfC3DEfbPotDim(rect->dstH);
    if (potW < rect->dstW || potH < rect->dstH) return false;

    u32 sourceY[RF_C3D_EFB_MAX_DIM];
    u32 sourceX[RF_C3D_EFB_MAX_DIM];
    u32 destX[RF_C3D_EFB_MAX_DIM];
    u32 destY[RF_C3D_EFB_MAX_DIM];
    const u32 srcTilesPerRow = (u32)fbW >> 3;
    const u32 dstTilesPerRow = (u32)potW >> 3;

    for (u32 dx = 0; dx < rect->dstW; dx++) {
        const s64 fyFixed = (s64)rect->fyStart +
                            (s64)dx * (s64)rect->fyStep;
        const u32 fy = (u32)rfC3DEfbClampFixed(fyFixed, (int)fbH);
        sourceY[dx] = (fy >> 3) * srcTilesPerRow * 64u +
                      rfC3DEfbMortonIndex(0, fy & 7u);
        destX[dx] = (dx >> 3) * 64u +
                    rfC3DEfbMortonIndex(dx & 7u, 0);
    }
    for (u32 dy = 0; dy < rect->dstH; dy++) {
        const s64 fxFixed = (s64)rect->fxStart -
                            (s64)dy * (s64)rect->fxStep;
        const u32 fx = (u32)rfC3DEfbClampFixed(fxFixed, (int)fbW);
        sourceX[dy] = (fx >> 3) * 64u +
                      rfC3DEfbMortonIndex(fx & 7u, 0);
        destY[dy] = (dy >> 3) * dstTilesPerRow * 64u +
                    rfC3DEfbMortonIndex(0, dy & 7u);
    }

    for (u32 dy = 0; dy < rect->dstH; dy++) {
        const u32 sourceXIndex = sourceX[dy];
        const u32 destYIndex = destY[dy];
        for (u32 dx = 0; dx < rect->dstW; dx++) {
            const u32 raw = dsrc[sourceXIndex + sourceY[dx]];
            texData[destYIndex + destX[dx]] =
                rfC3DEfbDepthEncode(raw, dstFmt);
        }
    }
    return true;
}

#ifdef __3DS__

#include "backend_c3d.h"
#include "tev_translate_c3d.h"
#include "rainfall/render/c3d_diag.h"

#include <stdio.h>
#include <stdlib.h>

struct RFC3DEFBEntry {
    const void*       destPtr;
    RFC3DTexture*     tex;
    C3D_RenderTarget* rt;
    u16 dstW;
    u16 dstH;
    u16 texW;
    u16 texH;
    u8  isDepth;
    u8  used;
    u8  sampledThisFrame;
    u8  inVram;
    u32 lastUsedFrame;
    u32 copyCount;
    const u8* indexPalette;
    u16 indexEntries;
    u8  indexShift;
};

struct RFC3DEFBRetired {
    RFC3DTexture*     tex;
    C3D_RenderTarget* rt;
};

struct RFC3DEFBScratch {
    C3D_Tex     tex;
    bool        ready;
    bool        valid;
    u32         boundary;
    const void* src;
};

enum {
    RF_C3D_EFB_BLIT_RGB = 0,
    RF_C3D_EFB_BLIT_LUMA,
    RF_C3D_EFB_BLIT_RED,
    RF_C3D_EFB_BLIT_DEPTH
};

#define RF_C3D_EFB_RECLAIM_FRAMES 300u
#define RF_C3D_EFB_RETIRED_CAP    (RF_GPU_MAX_EFB_COPIES * 2)
#define RF_C3D_EFB_SCRATCH_W      256
#define RF_C3D_EFB_SCRATCH_H      512
#define RF_C3D_EFB_QUEUE_HEADROOM 8u

static RFC3DEFBEntry      s_efbEntries[RF_GPU_MAX_EFB_COPIES];
static int                s_efbEntryCount = 0;
static u32                s_efbFrameCounter = 0;
static RFC3DEFBRetired    s_efbRetired[RF_C3D_EFB_RETIRED_CAP];
static int                s_efbRetiredCount = 0;
static RFC3DEFBFrameStats s_efbStats;
static u32                s_efbCreateFailures = 0;

static int s_efbColorUseGPU = 1;
static u32 s_efbScalePercent = RF_C3D_EFB_SCALE_DEFAULT;

struct RFC3DEFBBlitVertex {
    float x, y, z;
    float u, v;
};

static DVLB_s*             s_blitDvlb    = nullptr;
static shaderProgram_s     s_blitProgram = {};
static int                 s_blitTapLoc  = -1;
static bool                s_blitReady   = false;
static RFC3DEFBBlitVertex* s_blitVerts   = nullptr;
static u32                 s_blitVertHead = 0;
static RFC3DEFBScratch     s_efbColorScratch;
static RFC3DEFBScratch     s_efbDepthScratch;
static bool                s_efbDepthScratchTried = false;
static u32                 s_efbSplitBoundary = 0xFFFFFFFFu;
static bool                s_efbSplitValid    = false;

extern "C" const u8 vshader_efb_blit_shbin[];
extern "C" const u8 vshader_efb_blit_shbin_end[];

extern "C" gxCmdQueue_s __C3D_Context;

void rfC3DEFBSetColorGPU(int on) {
    s_efbColorUseGPU = on ? 1 : 0;
}

RFC3DTexture* rfC3DEFBGetSharedTexture(void) {
    return rfC3DGetGrayTexture();
}

static inline u32 rfC3DEFBPackColor(u32 r, u32 g, u32 b, u32 a) {
    return (r & 0xFFu) | ((g & 0xFFu) << 8) | ((b & 0xFFu) << 16) | ((a & 0xFFu) << 24);
}

void rfC3DEFBFreeRetired(void) {
    if (s_efbRetiredCount == 0) return;
    gxCmdQueueWait(&__C3D_Context, -1);
    for (int i = 0; i < s_efbRetiredCount; i++) {
        RFC3DEFBRetired& r = s_efbRetired[i];
        if (r.rt) C3D_RenderTargetDelete(r.rt);
        if (r.tex) {
            C3D_TexDelete(&r.tex->tex);
            free(r.tex);
        }
        r.rt  = nullptr;
        r.tex = nullptr;
    }
    s_efbRetiredCount = 0;
}

static void rfC3DEFBRetireEntry(RFC3DEFBEntry* e) {
    if (!e) return;
    if (e->tex) rfTextureCacheUntrackValid(e->tex);
    if (e->destPtr) g_rfTextureCache.invalidate(e->destPtr);
    if (e->tex || e->rt) {
        if (s_efbRetiredCount < RF_C3D_EFB_RETIRED_CAP) {
            RFC3DEFBRetired& r = s_efbRetired[s_efbRetiredCount++];
            r.tex = e->tex;
            r.rt  = e->rt;
        } else {
            if (e->rt) C3D_RenderTargetDelete(e->rt);
            if (e->tex) {
                C3D_TexDelete(&e->tex->tex);
                free(e->tex);
            }
        }
    }
    e->tex       = nullptr;
    e->rt        = nullptr;
    e->destPtr   = nullptr;
    e->used      = 0;
    e->inVram    = 0;
    e->copyCount = 0;
}

extern "C" void rfC3DDiagSetEfbScale(uint32_t percent) {
    if (percent < RF_C3D_EFB_SCALE_MIN) percent = RF_C3D_EFB_SCALE_MIN;
    if (percent > RF_C3D_EFB_SCALE_MAX) percent = RF_C3D_EFB_SCALE_MAX;
    if (percent == s_efbScalePercent) return;
    s_efbScalePercent = percent;
    for (int i = 0; i < s_efbEntryCount; i++) {
        if (s_efbEntries[i].used) rfC3DEFBRetireEntry(&s_efbEntries[i]);
    }
    while (s_efbEntryCount > 0 && !s_efbEntries[s_efbEntryCount - 1].used) {
        s_efbEntryCount--;
    }
}

extern "C" uint32_t rfC3DDiagEfbScale(void) {
    return s_efbScalePercent;
}

void rfC3DEFBReclaimStale(void) {
    for (int i = 0; i < s_efbEntryCount; i++) {
        RFC3DEFBEntry& e = s_efbEntries[i];
        if (!e.used || !e.tex) continue;
        if (s_efbFrameCounter - e.lastUsedFrame <= RF_C3D_EFB_RECLAIM_FRAMES) continue;
        rfC3DEFBRetireEntry(&e);
    }
    while (s_efbEntryCount > 0 && !s_efbEntries[s_efbEntryCount - 1].used) {
        s_efbEntryCount--;
    }
}

extern "C" void rfC3DEFBInvalidateScratch(void) {
    s_efbColorScratch.valid = false;
    s_efbDepthScratch.valid = false;
}

static void rfC3DEFBNoteIndexedBinding(const RFGPUFrameData* frame, RFC3DEFBEntry* entry,
                                       const RFGPUTexBinding& binding) {
    if (binding.format != RF_GX_TF_C4 && binding.format != RF_GX_TF_C8 &&
        binding.format != RF_GX_TF_C14X2) {
        return;
    }
    if (binding.paletteSnapshotIdx == RF_GPU_PALETTE_SNAPSHOT_NONE) return;
    u16 entries = 0;
    const u8* rgba = rainfall::frame::getPaletteSnapshot(frame, binding.paletteSnapshotIdx,
                                                         nullptr, &entries, nullptr);
    if (!rgba || entries == 0) return;
    entry->indexPalette = rgba;
    entry->indexEntries = entries;
    entry->indexShift   = (binding.format == RF_GX_TF_C4) ? 4 : 0;
}

static inline u32 rfC3DEFBPaletteLookup(const RFC3DEFBEntry* entry, u32 value) {
    const u32 index = ((value >> 24) & 0xFFu) >> entry->indexShift;
    if (index >= entry->indexEntries) return 0;
    const u8* c = entry->indexPalette + index * 4u;
    return ((u32)c[0] << 24) | ((u32)c[1] << 16) | ((u32)c[2] << 8) | (u32)c[3];
}

void rfC3DEFBBeginFrame(const RFGPUFrameData* frame) {
    s_efbSplitValid         = false;
    s_efbColorScratch.valid = false;
    s_efbDepthScratch.valid = false;
    s_blitVertHead          = 0;
    s_efbFrameCounter++;
    memset(&s_efbStats, 0, sizeof(s_efbStats));
    for (int i = 0; i < s_efbEntryCount; i++) {
        s_efbEntries[i].sampledThisFrame = 0;
        s_efbEntries[i].indexPalette     = nullptr;
        s_efbEntries[i].indexEntries     = 0;
    }
    if (!frame) {
        return;
    }
    s_efbStats.copies = frame->efbCopyCount;
    for (u32 c = 0; c < frame->commandCount; c++) {
        const RFGPUDrawCommand& cmd = frame->commands[c];
        if (cmd.numTexBindings == 0 ||
            cmd.texBindingsOffset == RF_GPU_TEXBINDINGS_OFFSET_NONE) {
            continue;
        }
        const RFGPUTexBinding* bindings =
            (const RFGPUTexBinding*)(frame->texBindingsPool + cmd.texBindingsOffset);
        for (int m = 0; m < (int)cmd.numTexBindings && m < 8; m++) {
            const void* src = bindings[m].sourceData;
            const void* tx  = bindings[m].texture;
            for (int e = 0; e < s_efbEntryCount; e++) {
                if (!s_efbEntries[e].used) continue;
                if (s_efbEntries[e].destPtr == src ||
                    (tx && (RFC3DTexture*)tx == s_efbEntries[e].tex)) {
                    s_efbEntries[e].sampledThisFrame = 1;
                    s_efbEntries[e].lastUsedFrame = s_efbFrameCounter;
                    rfC3DEFBNoteIndexedBinding(frame, &s_efbEntries[e], bindings[m]);
                }
            }
        }
    }
}

void rfC3DEFBGetFrameStats(RFC3DEFBFrameStats* out) {
    if (!out) return;
    *out = s_efbStats;
    out->scalePercent = s_efbScalePercent;
    out->createFailures = s_efbCreateFailures;
    out->retiredPending = (u32)s_efbRetiredCount;
    for (int i = 0; i < s_efbEntryCount; i++) {
        const RFC3DEFBEntry& e = s_efbEntries[i];
        if (!e.used || !e.tex) continue;
        out->liveEntries++;
        out->liveBytes += e.tex->tex.size;
        if (e.inVram) out->liveVramBytes += e.tex->tex.size;
    }
}

int rfC3DEFBFrameIsDiscardable(const RFGPUFrameData* frame) {
    if (!frame) return 1;
    for (u32 i = 0; i < frame->efbCopyCount; i++) {
        const RFGPUEFBCopyCmd& cmd = frame->efbCopies[i];
        const RFC3DEFBEntry* entry = nullptr;
        for (int e = 0; e < s_efbEntryCount; e++) {
            if (s_efbEntries[e].used && s_efbEntries[e].destPtr == cmd.destPtr &&
                s_efbEntries[e].dstW == cmd.dstW && s_efbEntries[e].dstH == cmd.dstH) {
                entry = &s_efbEntries[e];
                break;
            }
        }
        if (!entry || entry->copyCount < 2u) return 0;
    }
    return 1;
}

static RFC3DEFBEntry* rfC3DEFBFindExact(const void* destPtr, u16 w, u16 h) {
    for (int i = 0; i < s_efbEntryCount; i++) {
        if (s_efbEntries[i].used && s_efbEntries[i].destPtr == destPtr &&
            s_efbEntries[i].dstW == w && s_efbEntries[i].dstH == h)
            return &s_efbEntries[i];
    }
    return nullptr;
}

static RFC3DEFBEntry* rfC3DEFBFindColorByDest(const void* destPtr) {
    RFC3DEFBEntry* found = nullptr;
    for (int i = 0; i < s_efbEntryCount; i++) {
        if (s_efbEntries[i].used && s_efbEntries[i].destPtr == destPtr &&
            !s_efbEntries[i].isDepth && s_efbEntries[i].tex)
            found = &s_efbEntries[i];
    }
    return found;
}

static RFC3DEFBEntry* rfC3DEFBFindAnyByDest(const void* destPtr) {
    for (int i = 0; i < s_efbEntryCount; i++) {
        if (s_efbEntries[i].used && s_efbEntries[i].destPtr == destPtr)
            return &s_efbEntries[i];
    }
    return nullptr;
}

static bool rfC3DEFBAllocEntryTexture(RFC3DEFBEntry* entry) {
    if (!entry || entry->dstW == 0 || entry->dstH == 0 ||
        entry->dstW > RF_C3D_EFB_MAX_DIM || entry->dstH > RF_C3D_EFB_MAX_DIM) {
        return false;
    }

    const float scale = (float)s_efbScalePercent / 100.0f;
    entry->texW = rfC3DEfbScaledDim(entry->dstW, scale);
    entry->texH = rfC3DEfbScaledDim(entry->dstH, scale);

    RFC3DTexture* tex = (RFC3DTexture*)calloc(1, sizeof(RFC3DTexture));
    if (!tex) {
        s_efbCreateFailures++;
        return false;
    }

    const u16 potW = rfC3DEfbPotDim(entry->texW);
    const u16 potH = rfC3DEfbPotDim(entry->texH);

    bool inVram = C3D_TexInitVRAM(&tex->tex, potW, potH, GPU_RGBA8);
    bool ok = inVram;
    if (!ok) ok = C3D_TexInit(&tex->tex, potW, potH, GPU_RGBA8);
    if (!ok) {
        free(tex);
        s_efbCreateFailures++;
        return false;
    }

    memset(tex->tex.data, 0, tex->tex.size);
    GSPGPU_FlushDataCache(tex->tex.data, tex->tex.size);
    C3D_TexSetFilter(&tex->tex, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&tex->tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);

    tex->origW  = entry->texW;
    tex->origH  = entry->texH;
    tex->uScale = (float)entry->texW / (float)potW;
    tex->vScale = (float)entry->texH / (float)potH;

    entry->tex    = tex;
    entry->inVram = inVram ? 1 : 0;
    entry->rt     = C3D_RenderTargetCreateFromTex(&tex->tex, GPU_TEXFACE_2D, 0, -1);
    return true;
}

RFGPUHandle RFBackendC3D::efbGetOrCreate(const void* destPtr,
                                         u16 w, u16 h, u8 isDepth) {
    if (!destPtr || w == 0 || h == 0 || w > RF_C3D_EFB_MAX_DIM ||
        h > RF_C3D_EFB_MAX_DIM) {
        return (RFGPUHandle)(uintptr_t)rfC3DGetGrayTexture();
    }

    RFC3DEFBEntry* entry = rfC3DEFBFindExact(destPtr, w, h);
    if (entry) {
        if (!entry->tex) {
            entry->isDepth = isDepth;
            rfC3DEFBAllocEntryTexture(entry);
        }
        entry->lastUsedFrame = s_efbFrameCounter;
        entry->copyCount++;
        return entry->tex ? (RFGPUHandle)(uintptr_t)entry->tex
                          : (RFGPUHandle)(uintptr_t)rfC3DGetGrayTexture();
    }

    entry = nullptr;
    for (int i = 0; i < s_efbEntryCount; i++) {
        if (!s_efbEntries[i].used) { entry = &s_efbEntries[i]; break; }
    }
    if (!entry) {
        if (s_efbEntryCount >= RF_GPU_MAX_EFB_COPIES) {
            return (RFGPUHandle)(uintptr_t)rfC3DGetGrayTexture();
        }
        entry = &s_efbEntries[s_efbEntryCount++];
    }
    memset(entry, 0, sizeof(*entry));
    entry->destPtr = destPtr;
    entry->dstW    = w;
    entry->dstH    = h;
    entry->isDepth = isDepth;
    entry->used    = 1;
    entry->lastUsedFrame = s_efbFrameCounter;
    entry->copyCount = 1;
    rfC3DEFBAllocEntryTexture(entry);
    return entry->tex ? (RFGPUHandle)(uintptr_t)entry->tex
                      : (RFGPUHandle)(uintptr_t)rfC3DGetGrayTexture();
}

RFGPUHandle RFBackendC3D::efbLookup(const void* destPtr, u16 w, u16 h) {
    RFC3DEFBEntry* entry = rfC3DEFBFindExact(destPtr, w, h);
    if (entry) {
        return entry->tex ? (RFGPUHandle)(uintptr_t)entry->tex
                          : (RFGPUHandle)(uintptr_t)rfC3DGetGrayTexture();
    }
    RFC3DEFBEntry* color = rfC3DEFBFindColorByDest(destPtr);
    if (color && color->tex) {
        return (RFGPUHandle)(uintptr_t)color->tex;
    }
    RFC3DEFBEntry* any = rfC3DEFBFindAnyByDest(destPtr);
    if (any) {
        return any->tex ? (RFGPUHandle)(uintptr_t)any->tex
                        : (RFGPUHandle)(uintptr_t)rfC3DGetGrayTexture();
    }
    return RF_GPU_HANDLE_NULL;
}

RFC3DTexture* rfC3DEFBLookupColorTexture(const void* destPtr, u16 w, u16 h) {
    RFC3DEFBEntry* entry = rfC3DEFBFindExact(destPtr, w, h);
    if (entry && entry->tex) return entry->tex;
    RFC3DEFBEntry* color = rfC3DEFBFindColorByDest(destPtr);
    if (color && color->tex) return color->tex;
    RFC3DEFBEntry* any = rfC3DEFBFindAnyByDest(destPtr);
    return any ? any->tex : nullptr;
}

int RFBackendC3D::efbIsKnownDest(const void* destPtr) {
    return rfC3DEFBFindAnyByDest(destPtr) ? 1 : 0;
}

int rfC3DEFBIsKnownDest(const void* destPtr) {
    return rfC3DEFBFindAnyByDest(destPtr) ? 1 : 0;
}

int rfC3DEFBIsEFBTexture(const RFC3DTexture* tex) {
    if (!tex) return 0;
    for (int i = 0; i < s_efbEntryCount; i++) {
        if (s_efbEntries[i].used && s_efbEntries[i].tex == tex) return 1;
    }
    for (int i = 0; i < s_efbRetiredCount; i++) {
        if (s_efbRetired[i].tex == tex) return 1;
    }
    return 0;
}

int rfC3DEFBSourceIsColorEFB(const void* sourceData) {
    if (!sourceData) return 0;
    return rfC3DEFBFindColorByDest(sourceData) ? 1 : 0;
}

static inline u32 rfC3DEFBFetchTexel(const u32* csrc, int fx, int fy,
                                     int fbW, int fbH, u32 srcTilesPerRow) {
    if (fx < 0) fx = 0;
    else if (fx >= fbW) fx = fbW - 1;
    if (fy < 0) fy = 0;
    else if (fy >= fbH) fy = fbH - 1;
    const u32 sTile = (((u32)fy >> 3) * srcTilesPerRow) + ((u32)fx >> 3);
    return csrc[sTile * 64 + rfC3DEfbMortonIndex((u32)fx & 7, (u32)fy & 7)];
}

static inline u32 rfC3DEFBBox2x2(const u32* csrc, int fx, int fy,
                                 int fbW, int fbH, u32 srcTilesPerRow) {
    const u32 c0 = rfC3DEFBFetchTexel(csrc, fx,     fy,     fbW, fbH, srcTilesPerRow);
    const u32 c1 = rfC3DEFBFetchTexel(csrc, fx + 1, fy,     fbW, fbH, srcTilesPerRow);
    const u32 c2 = rfC3DEFBFetchTexel(csrc, fx,     fy + 1, fbW, fbH, srcTilesPerRow);
    const u32 c3 = rfC3DEFBFetchTexel(csrc, fx + 1, fy + 1, fbW, fbH, srcTilesPerRow);
    const u32 r = (((c0 >> 24) & 0xFF) + ((c1 >> 24) & 0xFF) +
                   ((c2 >> 24) & 0xFF) + ((c3 >> 24) & 0xFF)) >> 2;
    const u32 g = (((c0 >> 16) & 0xFF) + ((c1 >> 16) & 0xFF) +
                   ((c2 >> 16) & 0xFF) + ((c3 >> 16) & 0xFF)) >> 2;
    const u32 b = (((c0 >> 8) & 0xFF) + ((c1 >> 8) & 0xFF) +
                   ((c2 >> 8) & 0xFF) + ((c3 >> 8) & 0xFF)) >> 2;
    const u32 a = ((c0 & 0xFF) + (c1 & 0xFF) + (c2 & 0xFF) + (c3 & 0xFF)) >> 2;
    return (r << 24) | (g << 16) | (b << 8) | a;
}

static bool rfC3DEFBScratchInit(RFC3DEFBScratch* s) {
    if (s->ready) return true;
    s->ready = C3D_TexInitVRAM(&s->tex, RF_C3D_EFB_SCRATCH_W, RF_C3D_EFB_SCRATCH_H,
                               GPU_RGBA8);
    s->valid = false;
    return s->ready;
}

void rfC3DEFBInit(void) {
    if (s_blitReady) return;

    const u32 shbinSize =
        (u32)(vshader_efb_blit_shbin_end - vshader_efb_blit_shbin);
    s_blitDvlb = DVLB_ParseFile(
        (__ctru_u32*)const_cast<u8*>(vshader_efb_blit_shbin), shbinSize);
    if (!s_blitDvlb) {
        printf("[efbgpu] blit DVLB parse failed\n");
        return;
    }

    shaderProgramInit(&s_blitProgram);
    shaderProgramSetVsh(&s_blitProgram, &s_blitDvlb->DVLE[0]);
    s_blitTapLoc = shaderInstanceGetUniformLocation(s_blitProgram.vertexShader,
                                                    "tapOfs");

    s_blitVerts = (RFC3DEFBBlitVertex*)linearAlloc(
        sizeof(RFC3DEFBBlitVertex) * 4 * RF_GPU_MAX_EFB_COPIES);
    if (!s_blitVerts) {
        printf("[efbgpu] blit vertex alloc failed\n");
        shaderProgramFree(&s_blitProgram);
        DVLB_Free(s_blitDvlb);
        s_blitDvlb = nullptr;
        return;
    }

    if (!rfC3DEFBScratchInit(&s_efbColorScratch)) {
        printf("[efbgpu] scratch texture alloc failed\n");
    }

    s_blitReady = true;
}

static void rfC3DEFBSplitOnce(const RFGPUEFBCopyCmd* cmd) {
    if (!s_efbSplitValid || cmd->afterCommandIndex != s_efbSplitBoundary) {
        C3D_FrameSplit(GX_CMDLIST_FLUSH);
        s_efbSplitBoundary = cmd->afterCommandIndex;
        s_efbSplitValid    = true;
        s_efbStats.splits++;
    }
}

static void rfC3DEFBDrainGPU(void) {
    gxCmdQueue_s* queue = &__C3D_Context;
    gxCmdQueueRun(queue);
    if (gxCmdQueueWait(queue, -1)) {
        gxCmdQueueStop(queue);
        gxCmdQueueClear(queue);
    }
    s_efbStats.gpuDrains++;
}

void rfC3DEFBReserveQueue(void) {
    const gxCmdQueue_s* queue = &__C3D_Context;
    if ((u32)queue->numEntries + RF_C3D_EFB_QUEUE_HEADROOM <= (u32)queue->maxEntries) return;
    rfC3DEFBDrainGPU();
}

static bool rfC3DEFBEnsureScratch(RFC3DEFBScratch* s, const RFGPUEFBCopyCmd* cmd,
                                  const void* srcBuf, u16 fbW, u16 fbH) {
    if (!s->ready || !srcBuf) return false;
    if (fbW != RF_C3D_SCREEN_H || fbH != RF_C3D_SCREEN_W) return false;
    if (s->valid && s->boundary == cmd->afterCommandIndex && s->src == srcBuf) {
        return true;
    }

    C3D_FrameSplit(GX_CMDLIST_FLUSH);

    const u32 srcRowBytes = ((u32)fbW >> 3) * 256u;
    const u32 dstRowBytes = ((u32)RF_C3D_EFB_SCRATCH_W >> 3) * 256u;
    const u32 tileRows    = (u32)fbH >> 3;
    const u32 gapBytes    = dstRowBytes - srcRowBytes;

    GX_TextureCopy((u32*)srcBuf,
                   GX_BUFFER_DIM(srcRowBytes >> 4, 0),
                   (u32*)s->tex.data,
                   GX_BUFFER_DIM(srcRowBytes >> 4, gapBytes >> 4),
                   tileRows * srcRowBytes,
                   (1 << 3) | (1 << 2));
    s->boundary = cmd->afterCommandIndex;
    s->src      = srcBuf;
    s->valid    = true;
    s_efbStats.restrides++;
    return true;
}

static void rfC3DEFBSetupTevRgb(bool tapFilter) {
    C3D_TexEnv* env = C3D_GetTexEnv(0);
    C3D_TexEnvInit(env);
    if (tapFilter) {
        C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE1, GPU_TEXTURE2, GPU_CONSTANT);
        C3D_TexEnvFunc(env, C3D_Both, GPU_INTERPOLATE);
        C3D_TexEnvColor(env, 0x80808080u);

        C3D_TexEnv* env1 = C3D_GetTexEnv(1);
        C3D_TexEnvInit(env1);
        C3D_TexEnvSrc(env1, C3D_Both, GPU_PREVIOUS, GPU_TEXTURE0, GPU_CONSTANT);
        C3D_TexEnvFunc(env1, C3D_Both, GPU_INTERPOLATE);
        C3D_TexEnvColor(env1, 0x80808080u);

        for (int i = 2; i < RF_C3D_TEV_MAX_STAGES; i++) {
            C3D_TexEnvInit(C3D_GetTexEnv(i));
        }
    } else {
        C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, GPU_PRIMARY_COLOR,
                      GPU_PRIMARY_COLOR);
        C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
        for (int i = 1; i < RF_C3D_TEV_MAX_STAGES; i++) {
            C3D_TexEnvInit(C3D_GetTexEnv(i));
        }
    }
}

static void rfC3DEFBSetupTevLuma(bool hasAlpha) {
    static const GPU_TEVOP_RGB rgbOps[3] = {
        GPU_TEVOP_RGB_SRC_R, GPU_TEVOP_RGB_SRC_G, GPU_TEVOP_RGB_SRC_B
    };
    static const GPU_TEVOP_A alphaOps[3] = {
        GPU_TEVOP_A_SRC_R, GPU_TEVOP_A_SRC_G, GPU_TEVOP_A_SRC_B
    };
    static const u32 weights[3] = { 66u, 129u, 25u };

    C3D_TexEnv* env = C3D_GetTexEnv(0);
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_RGB, GPU_CONSTANT, GPU_CONSTANT, GPU_CONSTANT);
    C3D_TexEnvFunc(env, C3D_RGB, GPU_REPLACE);
    if (hasAlpha) {
        C3D_TexEnvSrc(env, C3D_Alpha, GPU_TEXTURE0, GPU_TEXTURE0, GPU_TEXTURE0);
    } else {
        C3D_TexEnvSrc(env, C3D_Alpha, GPU_CONSTANT, GPU_CONSTANT, GPU_CONSTANT);
    }
    C3D_TexEnvFunc(env, C3D_Alpha, GPU_REPLACE);
    C3D_TexEnvColor(env, rfC3DEFBPackColor(16u, 16u, 16u, 16u));

    for (int i = 0; i < 3; i++) {
        C3D_TexEnv* e = C3D_GetTexEnv(i + 1);
        C3D_TexEnvInit(e);
        C3D_TexEnvSrc(e, C3D_RGB, GPU_TEXTURE0, GPU_CONSTANT, GPU_PREVIOUS);
        C3D_TexEnvOpRgb(e, rgbOps[i], GPU_TEVOP_RGB_SRC_COLOR, GPU_TEVOP_RGB_SRC_COLOR);
        C3D_TexEnvFunc(e, C3D_RGB, GPU_MULTIPLY_ADD);
        if (hasAlpha) {
            C3D_TexEnvSrc(e, C3D_Alpha, GPU_PREVIOUS, GPU_PREVIOUS, GPU_PREVIOUS);
            C3D_TexEnvFunc(e, C3D_Alpha, GPU_REPLACE);
        } else {
            C3D_TexEnvSrc(e, C3D_Alpha, GPU_TEXTURE0, GPU_CONSTANT, GPU_PREVIOUS);
            C3D_TexEnvOpAlpha(e, alphaOps[i], GPU_TEVOP_A_SRC_ALPHA, GPU_TEVOP_A_SRC_ALPHA);
            C3D_TexEnvFunc(e, C3D_Alpha, GPU_MULTIPLY_ADD);
        }
        C3D_TexEnvColor(e, rfC3DEFBPackColor(weights[i], weights[i], weights[i], weights[i]));
    }
    for (int i = 4; i < RF_C3D_TEV_MAX_STAGES; i++) {
        C3D_TexEnvInit(C3D_GetTexEnv(i));
    }
}

static void rfC3DEFBSetupTevRed(bool hasAlpha) {
    C3D_TexEnv* env = C3D_GetTexEnv(0);
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, GPU_TEXTURE0, GPU_TEXTURE0);
    C3D_TexEnvOpRgb(env, GPU_TEVOP_RGB_SRC_R, GPU_TEVOP_RGB_SRC_R, GPU_TEVOP_RGB_SRC_R);
    C3D_TexEnvOpAlpha(env, hasAlpha ? GPU_TEVOP_A_SRC_ALPHA : GPU_TEVOP_A_SRC_R,
                      GPU_TEVOP_A_SRC_ALPHA, GPU_TEVOP_A_SRC_ALPHA);
    C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
    for (int i = 1; i < RF_C3D_TEV_MAX_STAGES; i++) {
        C3D_TexEnvInit(C3D_GetTexEnv(i));
    }
}

static void rfC3DEFBSetupTevDepth(u8 dstFmt) {
    C3D_TexEnv* env = C3D_GetTexEnv(0);
    C3D_TexEnvInit(env);
    C3D_TexEnvSrc(env, C3D_Both, GPU_TEXTURE0, GPU_TEXTURE0, GPU_TEXTURE0);
    C3D_TexEnvOpRgb(env, GPU_TEVOP_RGB_ONE_MINUS_SRC_G, GPU_TEVOP_RGB_SRC_COLOR,
                    GPU_TEVOP_RGB_SRC_COLOR);
    C3D_TexEnvOpAlpha(env, (dstFmt == RF_GX_TF_Z8) ? GPU_TEVOP_A_ONE_MINUS_SRC_G
                                                   : GPU_TEVOP_A_ONE_MINUS_SRC_B,
                      GPU_TEVOP_A_SRC_ALPHA, GPU_TEVOP_A_SRC_ALPHA);
    C3D_TexEnvFunc(env, C3D_Both, GPU_REPLACE);
    for (int i = 1; i < RF_C3D_TEV_MAX_STAGES; i++) {
        C3D_TexEnvInit(C3D_GetTexEnv(i));
    }
}

static bool rfC3DEFBDrawBlit(RFC3DEFBEntry* entry, const RFGPUEFBCopyCmd* cmd,
                             C3D_Tex* src, int kind, bool hasAlpha, u8 dstFmt) {
    if (!s_blitReady || !entry->rt || !src ||
        s_blitVertHead >= RF_GPU_MAX_EFB_COPIES) {
        return false;
    }

    const u16 texW = entry->texW;
    const u16 texH = entry->texH;

    float uv[4];
    rfC3DEfbBlitUV(cmd, RF_C3D_EFB_SCRATCH_W, RF_C3D_EFB_SCRATCH_H, uv);
    const float uTop = uv[0], uBot = uv[1], vLeft = uv[2], vRight = uv[3];

    const int firstVertex = (int)(s_blitVertHead * 4);
    RFC3DEFBBlitVertex* q = &s_blitVerts[s_blitVertHead * 4];
    s_blitVertHead++;

    q[0].x = -1.0f; q[0].y = -1.0f; q[0].z = 0.0f; q[0].u = uBot; q[0].v = vRight;
    q[1].x =  1.0f; q[1].y = -1.0f; q[1].z = 0.0f; q[1].u = uBot; q[1].v = vLeft;
    q[2].x = -1.0f; q[2].y =  1.0f; q[2].z = 0.0f; q[2].u = uTop; q[2].v = vRight;
    q[3].x =  1.0f; q[3].y =  1.0f; q[3].z = 0.0f; q[3].u = uTop; q[3].v = vLeft;
    GSPGPU_FlushDataCache(q, sizeof(RFC3DEFBBlitVertex) * 4);

    const float scaleX = (float)RF_C3D_SCREEN_W / RF_C3D_EFB_SRC_W;
    const float srcW = (cmd->srcW > 0) ? (float)cmd->srcW : RF_C3D_EFB_SRC_W;
    const bool depth = (kind == RF_C3D_EFB_BLIT_DEPTH);
    const bool downscale = ((float)texW + 0.5f) < srcW * scaleX;
    const bool wantLinear = downscale && !cmd->nearestFilter && !depth;
    const GPU_TEXTURE_FILTER_PARAM filt = wantLinear ? GPU_LINEAR : GPU_NEAREST;
    C3D_TexSetFilter(src, filt, filt);
    C3D_TexSetWrap(src, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);

    C3D_FrameDrawOn(entry->rt);
    C3D_SetViewport(0, (u32)(rfC3DEfbPotDim(texH) - texH), texW, texH);
    C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
    C3D_DepthTest(false, GPU_ALWAYS,
                  (GPU_WRITEMASK)(GPU_WRITE_COLOR | GPU_WRITE_ALPHA));
    C3D_AlphaTest(false, GPU_ALWAYS, 0);
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO,
                   GPU_ONE, GPU_ZERO);
    C3D_CullFace(GPU_CULL_NONE);
    rfC3DFogForceDisable();
    C3D_BindProgram(&s_blitProgram);

    C3D_AttrInfo* attr = C3D_GetAttrInfo();
    AttrInfo_Init(attr);
    AttrInfo_AddLoader(attr, 0, GPU_FLOAT, 3);
    AttrInfo_AddLoader(attr, 1, GPU_FLOAT, 2);

    const bool tapFilter = (kind == RF_C3D_EFB_BLIT_RGB) && downscale &&
                           s_blitTapLoc >= 0;
    if (tapFilter) {
        const float uSpan = (uTop > uBot) ? (uTop - uBot) : (uBot - uTop);
        const float tapU = (texH > 0) ? (uSpan / (float)texH) * 0.5f : 0.0f;
        C3D_FVUnifSet(GPU_VERTEX_SHADER, s_blitTapLoc, tapU, 0.0f, 0.0f, 0.0f);
    } else if (s_blitTapLoc >= 0) {
        C3D_FVUnifSet(GPU_VERTEX_SHADER, s_blitTapLoc, 0.0f, 0.0f, 0.0f, 0.0f);
    }

    switch (kind) {
        case RF_C3D_EFB_BLIT_LUMA:  rfC3DEFBSetupTevLuma(hasAlpha); break;
        case RF_C3D_EFB_BLIT_RED:   rfC3DEFBSetupTevRed(hasAlpha);  break;
        case RF_C3D_EFB_BLIT_DEPTH: rfC3DEFBSetupTevDepth(dstFmt);  break;
        default:                    rfC3DEFBSetupTevRgb(tapFilter); break;
    }

    C3D_TexBind(0, src);
    if (tapFilter) {
        C3D_TexBind(1, src);
        C3D_TexBind(2, src);
    }

    C3D_BufInfo* buf = C3D_GetBufInfo();
    BufInfo_Init(buf);
    BufInfo_Add(buf, s_blitVerts, sizeof(RFC3DEFBBlitVertex), 2, 0x10);

    C3D_DrawArrays(GPU_TRIANGLE_STRIP, firstVertex, 4);
    return true;
}

static void rfC3DEFBCaptureColorCPU(RFC3DEFBEntry* entry, const RFGPUEFBCopyCmd* cmd,
                                    const void* colorBuf, u16 fbW, u16 fbH) {
    RFC3DEfbRect rect;
    if (!rfC3DEfbRectBuild(cmd, entry->texW, entry->texH, &rect)) return;

    rfC3DEFBSplitOnce(cmd);
    rfC3DEFBDrainGPU();

    RFC3DTexture* tex = entry->tex;
    const u16 potW = rfC3DEfbPotDim(rect.dstW);
    u32* texData = (u32*)tex->tex.data;
    const u32* csrc = (const u32*)colorBuf;
    const u32 srcTilesPerRow = (u32)fbW >> 3;
    const int fbWi = (int)fbW;
    const int fbHi = (int)fbH;
    const bool indexed = entry->indexPalette != nullptr;
    if (indexed) rect.boxFilter = 0;

    for (u32 dy = 0; dy < rect.dstH; dy++) {
        for (u32 dx = 0; dx < rect.dstW; dx++) {
            int fx, fy;
            rfC3DEfbRectMap(&rect, dx, dy, fbWi, fbHi, &fx, &fy);

            u32 value = rect.boxFilter
                ? rfC3DEFBBox2x2(csrc, fx, fy, fbWi, fbHi, srcTilesPerRow)
                : rfC3DEFBFetchTexel(csrc, fx, fy, fbWi, fbHi, srcTilesPerRow);
            if (rect.isIntensity) {
                value = rfC3DEfbChannelEncode(value, rect.isIntensity, rect.hasAlpha);
            }
            if (indexed) {
                value = rfC3DEFBPaletteLookup(entry, value);
            }
            texData[rfC3DEfbTileIndex(potW, dx, dy)] = value;
        }
    }
    GSPGPU_FlushDataCache(tex->tex.data, tex->tex.size);

    s_efbStats.cpuCaptures++;
    s_efbStats.cpuCaptureTexels += (u32)rect.dstW * (u32)rect.dstH *
                                   (rect.boxFilter ? 4u : 1u);
    s_efbStats.cpuCaptureBytes += tex->tex.size;
}

void rfC3DEFBCaptureColorRT(const RFGPUEFBCopyCmd* cmd, void* srcRenderTarget) {
    C3D_RenderTarget* src = (C3D_RenderTarget*)srcRenderTarget;
    if (!cmd || !src) return;

    void* colorBuf = src->frameBuf.colorBuf;
    const u16 fbW = src->frameBuf.width;
    const u16 fbH = src->frameBuf.height;
    if (!colorBuf || fbW == 0 || fbH == 0) return;

    RFC3DEFBEntry* entry = rfC3DEFBFindExact(cmd->destPtr, cmd->dstW, cmd->dstH);
    if (!entry || entry->isDepth || !entry->tex) return;
    if (!entry->sampledThisFrame) {
        s_efbStats.skippedUnsampled++;
        return;
    }
    s_efbStats.captured++;

    if (s_efbColorUseGPU && entry->rt && s_blitReady && !entry->indexPalette) {
        rfC3DEFBSplitOnce(cmd);
        if (rfC3DEFBEnsureScratch(&s_efbColorScratch, cmd, colorBuf, fbW, fbH)) {
            const int mode = rfC3DEfbIntensityMode(cmd);
            const int kind = (mode == RF_C3D_EFB_MODE_LUMA) ? RF_C3D_EFB_BLIT_LUMA
                           : (mode == RF_C3D_EFB_MODE_RED)  ? RF_C3D_EFB_BLIT_RED
                                                            : RF_C3D_EFB_BLIT_RGB;
            const bool hasAlpha = rfC3DEfbIntensityHasAlpha(cmd) != 0;
            if (rfC3DEFBDrawBlit(entry, cmd, &s_efbColorScratch.tex, kind, hasAlpha,
                                 cmd->dstFmt)) {
                if (kind == RF_C3D_EFB_BLIT_RGB) s_efbStats.gpuColorBlits++;
                else s_efbStats.gpuIntensityBlits++;
                return;
            }
        }
    }

    rfC3DEFBCaptureColorCPU(entry, cmd, colorBuf, fbW, fbH);
}

void rfC3DEFBCaptureColor(const RFGPUEFBCopyCmd* cmd,
                         void* colorBuf, u16 fbW, u16 fbH) {
    if (!cmd || !colorBuf || fbW == 0 || fbH == 0) return;

    RFC3DEFBEntry* entry = rfC3DEFBFindExact(cmd->destPtr, cmd->dstW, cmd->dstH);
    if (!entry || entry->isDepth || !entry->tex) return;
    if (!entry->sampledThisFrame) {
        s_efbStats.skippedUnsampled++;
        return;
    }
    s_efbStats.captured++;
    rfC3DEFBCaptureColorCPU(entry, cmd, colorBuf, fbW, fbH);
}

void rfC3DEFBCaptureDepth(const RFGPUEFBCopyCmd* cmd,
                         void* depthBuf, u16 fbW, u16 fbH) {
    if (!cmd || !depthBuf || fbW == 0 || fbH == 0) return;

    RFC3DEFBEntry* entry = rfC3DEFBFindExact(cmd->destPtr, cmd->dstW, cmd->dstH);
    if (!entry || !entry->isDepth || !entry->tex) return;
    if (!entry->sampledThisFrame) {
        s_efbStats.skippedUnsampled++;
        return;
    }
    s_efbStats.captured++;

    const u8 fmt = cmd->dstFmt;

    if (entry->rt && s_blitReady && fmt != RF_GX_TF_Z24X8) {
        if (!s_efbDepthScratchTried) {
            s_efbDepthScratchTried = true;
            if (!rfC3DEFBScratchInit(&s_efbDepthScratch)) {
                printf("[efbgpu] depth scratch alloc failed\n");
            }
        }
        rfC3DEFBSplitOnce(cmd);
        if (rfC3DEFBEnsureScratch(&s_efbDepthScratch, cmd, depthBuf, fbW, fbH) &&
            rfC3DEFBDrawBlit(entry, cmd, &s_efbDepthScratch.tex,
                             RF_C3D_EFB_BLIT_DEPTH, false, fmt)) {
            s_efbStats.gpuDepthBlits++;
            return;
        }
    }

    RFC3DEfbRect rect;
    if (!rfC3DEfbRectBuild(cmd, entry->texW, entry->texH, &rect)) return;

    rfC3DEFBSplitOnce(cmd);
    rfC3DEFBDrainGPU();

    RFC3DTexture* tex = entry->tex;
    const u16 potW = rfC3DEfbPotDim(rect.dstW);
    u32* texData = (u32*)tex->tex.data;
    const u32* dsrc = (const u32*)depthBuf;
    const u32 srcTilesPerRow = (u32)fbW >> 3;
    const int fbWi = (int)fbW;
    const int fbHi = (int)fbH;

    if (!rfC3DEfbDepthCopyOptimized(&rect, dsrc, texData, fbW, fbH, fmt)) {
        for (u32 dy = 0; dy < rect.dstH; dy++) {
            for (u32 dx = 0; dx < rect.dstW; dx++) {
                int fx, fy;
                rfC3DEfbRectMap(&rect, dx, dy, fbWi, fbHi, &fx, &fy);
                const u32 raw = rfC3DEFBFetchTexel(
                    dsrc, fx, fy, fbWi, fbHi, srcTilesPerRow);
                texData[rfC3DEfbTileIndex(potW, dx, dy)] =
                    rfC3DEfbDepthEncode(raw, fmt);
            }
        }
    }
    const u32 wroteBytes = (u32)potW * (u32)rfC3DEfbPotDim(rect.dstH) * 4u;
    const u32 flushBytes = wroteBytes < tex->tex.size ? wroteBytes : tex->tex.size;
    GSPGPU_FlushDataCache(tex->tex.data, flushBytes);

    s_efbStats.cpuCaptures++;
    s_efbStats.cpuCaptureTexels += (u32)rect.dstW * (u32)rect.dstH;
    s_efbStats.cpuCaptureBytes += flushBytes;
}

void rfC3DEFBCleanup(void) {
    for (int i = 0; i < s_efbEntryCount; i++) {
        rfC3DEFBRetireEntry(&s_efbEntries[i]);
        s_efbEntries[i] = {};
    }
    s_efbEntryCount = 0;
}

void rfC3DEFBShutdown(void) {
    rfC3DEFBCleanup();
    rfC3DEFBFreeRetired();
    if (s_efbColorScratch.ready) {
        C3D_TexDelete(&s_efbColorScratch.tex);
        s_efbColorScratch.ready = false;
    }
    if (s_efbDepthScratch.ready) {
        C3D_TexDelete(&s_efbDepthScratch.tex);
        s_efbDepthScratch.ready = false;
    }
    s_efbDepthScratchTried = false;
    if (s_blitVerts) {
        linearFree(s_blitVerts);
        s_blitVerts = nullptr;
    }
    if (s_blitReady) {
        shaderProgramFree(&s_blitProgram);
    }
    if (s_blitDvlb) {
        DVLB_Free(s_blitDvlb);
        s_blitDvlb = nullptr;
    }
    s_blitReady    = false;
    s_blitVertHead = 0;
}

void RFBackendC3D::efbCopyCleanup() {
    rfC3DEFBCleanup();
}

void RFBackendC3D::efbFlushDeferredDestroy() {}

#endif
