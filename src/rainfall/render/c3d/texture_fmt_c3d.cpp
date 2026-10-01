
#ifdef __3DS__

#include "rainfall/render/backend.h"
#include "rainfall/render/gx_internal/internal.h"
#include "rainfall/render/texture/texture_cache.h"
#include "backend_c3d_internal.h"
#include "backend_c3d.h"
#include "etc1_transcode_c3d.h"
#include "tex_disk_cache_c3d.h"

#define RF_CTRU_COMPAT_CITRO3D
#include <rainfall/platform/ctru_compat.h>

#include <stdlib.h>
#include <string.h>

#if defined(N3DS_PROFILE_O3DS)
static int s_halfRes = 1;
#else
static int s_halfRes = 0;
#endif

extern "C" void rfC3DTexSetHalfRes(int enabled) {
    s_halfRes = enabled ? 1 : 0;
}

extern "C" int rfC3DTexGetHalfRes(void) {
    return s_halfRes;
}

static GPU_TEXCOLOR rfPicaToGpuFmt(RFPicaTexFormat fmt) {
    switch (fmt) {
        case RF_PICA_L8:     return GPU_L8;
        case RF_PICA_LA8:    return GPU_LA8;
        case RF_PICA_L4:     return GPU_L4;
        case RF_PICA_LA4:    return GPU_LA4;
        case RF_PICA_RGB565: return GPU_RGB565;
        case RF_PICA_RGBA4:  return GPU_RGBA4;
        case RF_PICA_ETC1:   return GPU_ETC1;
        case RF_PICA_ETC1A4: return GPU_ETC1A4;
        case RF_PICA_RGBA8:
        default:             return GPU_RGBA8;
    }
}

static u8* rfPlanScratch(u32 needed) {
    static u8* s_buf = nullptr;
    static u32 s_size = 0;
    if (needed > s_size) {
        u8* grown = (u8*)realloc(s_buf, needed);
        if (!grown) return nullptr;
        s_buf = grown;
        s_size = needed;
    }
    return s_buf;
}

static const u8* rfPlanPixels(const RFC3DTexturePlan* plan, u16 srcW, u16 srcH,
                              const u8* rgbaData) {
    if (!plan || !rgbaData) return nullptr;
    if (plan->srcW == srcW && plan->srcH == srcH) return rgbaData;

    u8* scratch = rfPlanScratch((u32)plan->srcW * (u32)plan->srcH * 4u);
    if (!scratch) return nullptr;
    rfPicaDownscaleRGBA8(rgbaData, srcW, srcH, scratch, plan->srcW, plan->srcH);
    return scratch;
}

static RFC3DTexture* rfC3DTexInitPlan(const RFC3DTexturePlan* plan,
                                      const u8* pixels, u8 gxFormat) {
    RFC3DTexture* tex = (RFC3DTexture*)calloc(1, sizeof(RFC3DTexture));
    if (!tex) return nullptr;

    const RFPicaTexFormat fmt = (RFPicaTexFormat)plan->fmt;
    const GPU_TEXCOLOR gpuFmt = rfPicaToGpuFmt(fmt);
    u8* staging = nullptr;
    if (rfC3DTextureVramFits(plan->byteSize) &&
        C3D_TexInitVRAM(&tex->tex, plan->potW, plan->potH, gpuFmt)) {
        staging = (u8*)linearAlloc(tex->tex.size);
        if (staging) {
            tex->inVram = 1;
        } else {
            C3D_TexDelete(&tex->tex);
        }
    }
    if (!tex->inVram && !C3D_TexInit(&tex->tex, plan->potW, plan->potH, gpuFmt)) {
        rfC3DTextureNoteCreateFailure(plan->byteSize);
        free(tex);
        return nullptr;
    }

    u8* dst = staging ? staging : (u8*)tex->tex.data;
    const int useDisk = (fmt == RF_PICA_ETC1 || fmt == RF_PICA_ETC1A4);
    const u32 hash = useDisk
        ? rfPicaHashDecoded(pixels, plan->srcW, plan->srcH, gxFormat, fmt) : 0u;

    if (!useDisk ||
        !rfTexDiskCacheLoad(hash, (u8)fmt, plan->potW, plan->potH,
                            dst, tex->tex.size)) {
        rfPicaBuildTiled(pixels, plan->srcW, plan->srcH, plan->potW, plan->potH,
                         fmt, dst);
        if (useDisk)
            rfTexDiskCacheStore(hash, (u8)fmt, plan->srcW, plan->srcH,
                                plan->potW, plan->potH,
                                dst, tex->tex.size);
    }

    GSPGPU_FlushDataCache(dst, tex->tex.size);
    if (staging) {
        C3D_TexLoadImage(&tex->tex, staging, GPU_TEXFACE_2D, 0);
        rfC3DTextureRetireStaging(staging);
    }

    tex->origW  = plan->srcW;
    tex->origH  = plan->srcH;
    tex->uScale = plan->uScale;
    tex->vScale = plan->vScale;
    rfC3DTextureTrackAllocation(tex);
    return tex;
}

RFC3DTexture* rfC3DCreateTextureLadder(u16 width, u16 height,
                                       const u8* rgbaData,
                                       const RFC3DTexturePlan* initialPlan,
                                       u8 gxFormat) {
    if (!rgbaData || !initialPlan || width == 0 || height == 0) return nullptr;

    RFC3DTexturePlan plan = *initialPlan;
    for (;;) {
        const u8* pixels = rfPlanPixels(&plan, width, height, rgbaData);
        if (pixels) {
            RFC3DTexture* tex = rfC3DTexInitPlan(&plan, pixels, gxFormat);
            if (tex) return tex;
        }
        if (!rfC3DTexturePlanDowngrade(&plan, rgbaData)) break;
    }
    return nullptr;
}

RFC3DTexture* rfC3DCreateTextureFmt(u16 width, u16 height, const u8* rgbaData,
                                    int numLevels, u8 gxFormat, u8 dynamic) {
    (void)numLevels;
    if (!rgbaData || width == 0 || height == 0) return nullptr;

    RFC3DTexturePlan plan;
    if (!rfC3DTexturePlanBuild(width, height, rgbaData, gxFormat,
                               dynamic ? 1 : 0,
                               (dynamic || !s_halfRes) ? 0 : 1, &plan)) {
        return nullptr;
    }

    for (;;) {
        const u8* pixels = rfPlanPixels(&plan, width, height, rgbaData);
        if (pixels) {
            RFC3DTexture* tex = rfC3DTexInitPlan(&plan, pixels, gxFormat);
            if (tex) return tex;
        }
        if (!rfC3DTexturePlanDowngrade(&plan, rgbaData)) break;
    }
    return nullptr;
}

extern "C" SDL_GPUTexture* rfC3DTexCacheCreateFmt(u16 w, u16 h, const u8* d,
                                                  int lvl, u8 gxFormat,
                                                  u8 dynamic) {
    return (SDL_GPUTexture*)rfC3DCreateTextureFmt(w, h, d, lvl, gxFormat,
                                                  dynamic);
}

#endif
