
#include "backend_c3d_internal.h"
#include "rainfall/render/texture/texture_cache.h"

#include <string.h>

#define RF_GX_TF_I4     0x00
#define RF_GX_TF_I8     0x01
#define RF_GX_TF_IA4    0x02
#define RF_GX_TF_IA8    0x03
#define RF_GX_TF_CTF    0x20
#define RF_GX_TF_Z8     0x11
#define RF_GX_TF_Z16    0x13
#define RF_GX_TF_Z24X8  0x16

extern "C" u16 rfC3DEfbPotDim(u16 v) {
    u16 pot = 8;
    while (pot < v && pot < RF_C3D_EFB_MAX_DIM) pot = (u16)(pot << 1);
    return pot;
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

extern "C" int rfC3DEfbIsIntensity(const RFGPUEFBCopyCmd* cmd) {
    if (!cmd) return 0;
    const u8 baseFmt = (u8)(cmd->dstFmt & ~RF_GX_TF_CTF);
    return (cmd->isCtf == 0) &&
           (baseFmt == RF_GX_TF_I4 || baseFmt == RF_GX_TF_I8 ||
            baseFmt == RF_GX_TF_IA4 || baseFmt == RF_GX_TF_IA8);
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
                      dstW == cmd->srcW / 2 && dstH == cmd->srcH / 2) ? 1 : 0;

    out->isIntensity = (u8)rfC3DEfbIsIntensity(cmd);
    const u8 baseFmt = (u8)(cmd->dstFmt & ~RF_GX_TF_CTF);
    out->hasAlpha = (out->isIntensity &&
                     (baseFmt == RF_GX_TF_IA4 || baseFmt == RF_GX_TF_IA8))
                        ? 1 : 0;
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
    const u32 a = hasAlpha ? (rgba & 0xFFu) : 0xFFu;
    return (y << 24) | (y << 16) | (y << 8) | a;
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

#include <stdio.h>
#include <stdlib.h>

struct RFC3DEFBEntry {
    const void*      destPtr;
    RFC3DTexture*    tex;
    C3D_RenderTarget* rt;
    u16 dstW;
    u16 dstH;
    u8  isDepth;
    u8  used;
    u8  sampledThisFrame;
    u32 lastUsedFrame;
};

static RFC3DEFBEntry s_efbEntries[RF_GPU_MAX_EFB_COPIES];
static int           s_efbEntryCount = 0;
static u32           s_efbFrameCounter = 0;

#define RF_C3D_EFB_RECLAIM_FRAMES 300u

static int s_efbColorUseGPU = 1;

struct RFC3DEFBBlitVertex {
    float x, y, z;
    float u, v;
};

static DVLB_s*          s_blitDvlb    = nullptr;
static shaderProgram_s  s_blitProgram = {};
static int              s_blitTapLoc  = -1;
static bool             s_blitReady   = false;
static RFC3DEFBBlitVertex* s_blitVerts = nullptr;
static C3D_Tex             s_efbScratch;
static bool                s_efbScratchReady = false;
#define RF_C3D_EFB_SCRATCH_W 256
#define RF_C3D_EFB_SCRATCH_H 512
static u32              s_blitVertHead = 0;

extern "C" const u8 vshader_efb_blit_shbin[];
extern "C" const u8 vshader_efb_blit_shbin_end[];

void rfC3DEFBSetColorGPU(int on) {
    s_efbColorUseGPU = on ? 1 : 0;
}

static u32         s_efbSplitBoundary = 0xFFFFFFFFu;
static bool        s_efbSplitValid    = false;
static const void* s_efbSplitSrc      = nullptr;
static u32         s_efbScratchBoundary = 0xFFFFFFFFu;
static const void* s_efbScratchSrc      = nullptr;
static bool        s_efbScratchValid    = false;

RFC3DTexture* rfC3DEFBGetSharedTexture(void) {
    return rfC3DGetGrayTexture();
}

void rfC3DEFBReclaimStale(void) {
    for (int i = 0; i < s_efbEntryCount; i++) {
        RFC3DEFBEntry& e = s_efbEntries[i];
        if (!e.used || !e.tex) continue;
        if (s_efbFrameCounter - e.lastUsedFrame <= RF_C3D_EFB_RECLAIM_FRAMES) continue;
        if (e.rt) {
            C3D_RenderTargetDelete(e.rt);
            e.rt = nullptr;
        }
        rfTextureCacheUntrackValid(e.tex);
        if (e.destPtr) g_rfTextureCache.invalidate(e.destPtr);
        rfC3DTextureDestroyInternal(e.tex);
        e.tex = nullptr;
        e.destPtr = nullptr;
        e.used = 0;
    }
    while (s_efbEntryCount > 0 && !s_efbEntries[s_efbEntryCount - 1].used) {
        s_efbEntryCount--;
    }
}

extern "C" void rfC3DEFBInvalidateScratch(void) {
    s_efbScratchValid = false;
}

void rfC3DEFBBeginFrame(const RFGPUFrameData* frame) {
    s_efbSplitValid   = false;
    s_efbScratchValid = false;
    s_blitVertHead    = 0;
    s_efbFrameCounter++;
    for (int i = 0; i < s_efbEntryCount; i++) {
        s_efbEntries[i].sampledThisFrame = 0;
    }
    if (!frame) {
        return;
    }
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
                }
            }
        }
    }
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

static RFC3DTexture* rfC3DEFBCreateTexture(u16 w, u16 h, u8 isDepth,
                                          C3D_RenderTarget** outRt) {
    if (outRt) *outRt = nullptr;
    if (w == 0 || h == 0 || w > RF_C3D_EFB_MAX_DIM ||
        h > RF_C3D_EFB_MAX_DIM) {
        return nullptr;
    }

    RFC3DTexture* tex = (RFC3DTexture*)calloc(1, sizeof(RFC3DTexture));
    if (!tex) return nullptr;

    const u16 potW = rfC3DEfbPotDim(w);
    const u16 potH = rfC3DEfbPotDim(h);

    bool isVram = false;
    bool ok;
    if (isDepth) {
        ok = C3D_TexInit(&tex->tex, potW, potH, GPU_RGBA8);
    } else {
        ok = C3D_TexInitVRAM(&tex->tex, potW, potH, GPU_RGBA8);
        if (ok) {
            isVram = true;
        } else {
            ok = C3D_TexInit(&tex->tex, potW, potH, GPU_RGBA8);
        }
    }
    if (!ok) {
        free(tex);
        return nullptr;
    }

    memset(tex->tex.data, 0, tex->tex.size);
    GSPGPU_FlushDataCache(tex->tex.data, tex->tex.size);
    C3D_TexSetFilter(&tex->tex, GPU_LINEAR, GPU_LINEAR);
    C3D_TexSetWrap(&tex->tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);

    tex->origW  = w;
    tex->origH  = h;
    tex->uScale = (float)w / (float)potW;
    tex->vScale = (float)h / (float)potH;

    if (isVram && outRt) {
        *outRt = C3D_RenderTargetCreateFromTex(&tex->tex, GPU_TEXFACE_2D, 0, -1);
    }
    return tex;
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
            entry->tex     = rfC3DEFBCreateTexture(w, h, isDepth, &entry->rt);
        }
        entry->lastUsedFrame = s_efbFrameCounter;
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
    entry->destPtr = destPtr;
    entry->dstW    = w;
    entry->dstH    = h;
    entry->isDepth = isDepth;
    entry->used    = 1;
    entry->lastUsedFrame = s_efbFrameCounter;
    entry->tex     = rfC3DEFBCreateTexture(w, h, isDepth, &entry->rt);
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

    s_efbScratchReady =
        C3D_TexInitVRAM(&s_efbScratch, RF_C3D_EFB_SCRATCH_W, RF_C3D_EFB_SCRATCH_H,
                        GPU_RGBA8);
    if (!s_efbScratchReady) {
        printf("[efbgpu] scratch texture alloc failed\n");
    }

    s_blitReady = true;
}

static bool rfC3DEFBRestride(const void* colorBuf, u16 fbW, u16 fbH) {
    if (!s_efbScratchReady || !colorBuf) return false;
    if (fbW != 240 || fbH != 400) return false;

    const u32 srcRowBytes = ((u32)fbW >> 3) * 256u;
    const u32 dstRowBytes = ((u32)RF_C3D_EFB_SCRATCH_W >> 3) * 256u;
    const u32 tileRows    = (u32)fbH >> 3;
    const u32 gapBytes    = dstRowBytes - srcRowBytes;

    C3D_SyncTextureCopy((u32*)colorBuf,
                        GX_BUFFER_DIM(srcRowBytes >> 4, 0),
                        (u32*)s_efbScratch.data,
                        GX_BUFFER_DIM(srcRowBytes >> 4, gapBytes >> 4),
                        tileRows * srcRowBytes,
                        (1 << 3) | (1 << 2));
    return true;
}

static void rfC3DEFBSplitOnce(const RFGPUEFBCopyCmd* cmd, const void* srcBuf);

static void rfC3DEFBBlit(RFC3DEFBEntry* entry, const RFGPUEFBCopyCmd* cmd,
                         void* colorBuf, u16 fbW, u16 fbH) {
    if (!s_blitReady || !entry->rt || s_blitVertHead >= RF_GPU_MAX_EFB_COPIES) {
        rfC3DEFBCaptureColor(cmd, colorBuf, fbW, fbH);
        return;
    }

    rfC3DEFBSplitOnce(cmd, colorBuf);

    if (!s_efbScratchValid ||
        s_efbScratchBoundary != cmd->afterCommandIndex ||
        s_efbScratchSrc != colorBuf) {
        if (!rfC3DEFBRestride(colorBuf, fbW, fbH)) {
            rfC3DEFBCaptureColor(cmd, colorBuf, fbW, fbH);
            return;
        }
        s_efbScratchBoundary = cmd->afterCommandIndex;
        s_efbScratchSrc      = colorBuf;
        s_efbScratchValid    = true;
    }

    const u16 dstW = entry->dstW;
    const u16 dstH = entry->dstH;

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

    C3D_Tex& fbTex = s_efbScratch;

    const bool downscale = (cmd->srcW == 0) || (dstW < cmd->srcW);
    const bool wantLinear = downscale && !cmd->nearestFilter;
    const GPU_TEXTURE_FILTER_PARAM filt = wantLinear ? GPU_LINEAR : GPU_NEAREST;
    C3D_TexSetFilter(&fbTex, filt, filt);
    C3D_TexSetWrap(&fbTex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);

    C3D_FrameDrawOn(entry->rt);
    C3D_SetViewport(0, (u32)(rfC3DEfbPotDim(dstH) - dstH), dstW, dstH);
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

    const bool tapFilter = downscale && s_blitTapLoc >= 0;
    if (tapFilter) {
        const float uSpan = (uTop > uBot) ? (uTop - uBot) : (uBot - uTop);
        const float tapU = (dstH > 0) ? (uSpan / (float)dstH) * 0.5f : 0.0f;
        C3D_FVUnifSet(GPU_VERTEX_SHADER, s_blitTapLoc, tapU, 0.0f, 0.0f, 0.0f);
    } else if (s_blitTapLoc >= 0) {
        C3D_FVUnifSet(GPU_VERTEX_SHADER, s_blitTapLoc, 0.0f, 0.0f, 0.0f, 0.0f);
    }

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

    C3D_TexBind(0, &fbTex);
    if (tapFilter) {
        C3D_TexBind(1, &fbTex);
        C3D_TexBind(2, &fbTex);
    }

    C3D_BufInfo* buf = C3D_GetBufInfo();
    BufInfo_Init(buf);
    BufInfo_Add(buf, s_blitVerts, sizeof(RFC3DEFBBlitVertex), 2, 0x10);

    C3D_DrawArrays(GPU_TRIANGLE_STRIP, firstVertex, 4);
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
    if (!entry->sampledThisFrame) return;

    if (!s_efbColorUseGPU || !entry->rt || rfC3DEfbIsIntensity(cmd)) {
        rfC3DEFBCaptureColor(cmd, colorBuf, fbW, fbH);
        return;
    }

    rfC3DEFBBlit(entry, cmd, colorBuf, fbW, fbH);
}

static void rfC3DEFBSplitOnce(const RFGPUEFBCopyCmd* cmd, const void* srcBuf) {
    if (!s_efbSplitValid || cmd->afterCommandIndex != s_efbSplitBoundary ||
        srcBuf != s_efbSplitSrc) {
        C3D_FrameSplit(GX_CMDLIST_FLUSH);
        s_efbSplitBoundary = cmd->afterCommandIndex;
        s_efbSplitSrc      = srcBuf;
        s_efbSplitValid    = true;
    }
}

void rfC3DEFBCaptureColor(const RFGPUEFBCopyCmd* cmd,
                         void* colorBuf, u16 fbW, u16 fbH) {
    if (!cmd || !colorBuf || fbW == 0 || fbH == 0) return;

    RFC3DEFBEntry* entry = rfC3DEFBFindExact(cmd->destPtr, cmd->dstW, cmd->dstH);
    if (!entry || entry->isDepth || !entry->tex) return;
    if (!entry->sampledThisFrame) return;

    RFC3DEfbRect rect;
    if (!rfC3DEfbRectBuild(cmd, entry->dstW, entry->dstH, &rect)) return;

    rfC3DEFBSplitOnce(cmd, colorBuf);

    RFC3DTexture* tex = entry->tex;
    const u16 potW = rfC3DEfbPotDim(rect.dstW);
    u32* texData = (u32*)tex->tex.data;
    const u32* csrc = (const u32*)colorBuf;
    const u32 srcTilesPerRow = (u32)fbW >> 3;
    const int fbWi = (int)fbW;
    const int fbHi = (int)fbH;

    for (u32 dy = 0; dy < rect.dstH; dy++) {
        for (u32 dx = 0; dx < rect.dstW; dx++) {
            int fx, fy;
            rfC3DEfbRectMap(&rect, dx, dy, fbWi, fbHi, &fx, &fy);

            u32 value = rect.boxFilter
                ? rfC3DEFBBox2x2(csrc, fx, fy, fbWi, fbHi, srcTilesPerRow)
                : rfC3DEFBFetchTexel(csrc, fx, fy, fbWi, fbHi, srcTilesPerRow);
            if (rect.isIntensity) {
                value = rfC3DEfbIntensityEncode(value, rect.hasAlpha);
            }
            texData[rfC3DEfbTileIndex(potW, dx, dy)] = value;
        }
    }
    GSPGPU_FlushDataCache(tex->tex.data, tex->tex.size);
}

void rfC3DEFBCaptureDepth(const RFGPUEFBCopyCmd* cmd,
                         void* depthBuf, u16 fbW, u16 fbH) {
    if (!cmd || !depthBuf || fbW == 0 || fbH == 0) return;

    RFC3DEFBEntry* entry = rfC3DEFBFindExact(cmd->destPtr, cmd->dstW, cmd->dstH);
    if (!entry || !entry->isDepth || !entry->tex) return;
    if (!entry->sampledThisFrame) return;

    RFC3DEfbRect rect;
    if (!rfC3DEfbRectBuild(cmd, entry->dstW, entry->dstH, &rect)) return;

    rfC3DEFBSplitOnce(cmd, depthBuf);

    RFC3DTexture* tex = entry->tex;
    const u16 potW = rfC3DEfbPotDim(rect.dstW);
    u32* texData = (u32*)tex->tex.data;
    const u32* dsrc = (const u32*)depthBuf;
    const u32 srcTilesPerRow = (u32)fbW >> 3;
    const u8 fmt = cmd->dstFmt;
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
    GSPGPU_FlushDataCache(tex->tex.data,
                          wroteBytes < tex->tex.size ? wroteBytes : tex->tex.size);
}

void rfC3DEFBCleanup(void) {
    for (int i = 0; i < s_efbEntryCount; i++) {
        if (s_efbEntries[i].rt) {
            C3D_RenderTargetDelete(s_efbEntries[i].rt);
        }
        if (s_efbEntries[i].tex) {
            rfC3DTextureDestroyInternal(s_efbEntries[i].tex);
        }
        s_efbEntries[i] = {};
    }
    s_efbEntryCount = 0;
}

void rfC3DEFBShutdown(void) {
    rfC3DEFBCleanup();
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
