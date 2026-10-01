#ifdef __3DS__

#include "rainfall/render/backend.h"
#include "rainfall/render/gx_internal/internal.h"
#include "rainfall/render/texture/texture_cache.h"
#include "backend_c3d_internal.h"
#include "backend_c3d.h"
#include "etc1_transcode_c3d.h"

#define RF_CTRU_COMPAT_CITRO3D
#include <rainfall/platform/ctru_compat.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern "C" SDL_GPUTexture* rfC3DTexCacheCreateFmt(u16 w, u16 h, const u8* d,
                                                  int lvl, u8 gxFormat, u8 dynamic);

#define RF_C3D_MAX_RETIRED_TEXTURES 1024u

static RFC3DTexture* s_whiteTexture = nullptr;
static RFC3DTexture* s_grayTexture  = nullptr;
static u32 s_liveTextureCount = 0;
static u32 s_liveTextureBytes = 0;
static RFC3DTexture* s_retiredTextures[RF_C3D_MAX_RETIRED_TEXTURES];
static u32 s_retiredTextureCount = 0;
static u32 s_retiredTextureBytes = 0;
static u32 s_textureCreateFailCount = 0;
static u32 s_textureCreateFailBytes = 0;
static RFC3DTexture** s_textureRegistry = nullptr;
static u32 s_textureRegistryCount = 0;
static u32 s_textureRegistryCapacity = 0;
static u32 s_textureEpoch = 1;
static u32 s_textureEvictedLastFrame = 0;
static void* s_textureStaging[RF_C3D_MAX_TEX_STAGING];
static u32 s_textureStagingCount = 0;
static u64 s_textureCreateCount = 0;
static u64 s_textureCreateBytes = 0;

static void rfC3DTextureRegister(RFC3DTexture* tex) {
    if (s_textureRegistryCount >= s_textureRegistryCapacity) {
        u32 grown = s_textureRegistryCapacity ? s_textureRegistryCapacity * 2u : 256u;
        RFC3DTexture** next =
            (RFC3DTexture**)realloc(s_textureRegistry, grown * sizeof(RFC3DTexture*));
        if (!next) return;
        s_textureRegistry = next;
        s_textureRegistryCapacity = grown;
    }
    s_textureRegistry[s_textureRegistryCount] = tex;
    tex->registrySlot = s_textureRegistryCount + 1u;
    s_textureRegistryCount++;
}

static void rfC3DTextureUnregister(RFC3DTexture* tex) {
    if (tex->registrySlot == 0) return;
    const u32 slot = tex->registrySlot - 1u;
    if (slot >= s_textureRegistryCount || s_textureRegistry[slot] != tex) {
        tex->registrySlot = 0;
        return;
    }
    const u32 last = s_textureRegistryCount - 1u;
    if (slot != last) {
        s_textureRegistry[slot] = s_textureRegistry[last];
        s_textureRegistry[slot]->registrySlot = slot + 1u;
    }
    s_textureRegistry[last] = nullptr;
    s_textureRegistryCount = last;
    tex->registrySlot = 0;
}

void rfC3DTextureTrackAllocation(RFC3DTexture* tex) {
    if (!tex) return;
    s_liveTextureCount++;
    if (!tex->inVram) s_liveTextureBytes += tex->tex.size;
    s_textureCreateCount++;
    s_textureCreateBytes += tex->tex.size;
    tex->lastUsedEpoch = s_textureEpoch;
    rfC3DTextureRegister(tex);
}

bool rfC3DTextureVramFits(u32 bytes) {
    if (s_textureStagingCount >= RF_C3D_MAX_TEX_STAGING) return false;
    return vramSpaceFree() >= bytes + RF_C3D_TEX_VRAM_RESERVE;
}

void rfC3DTextureRetireStaging(void* staging) {
    if (!staging) return;
    if (s_textureStagingCount >= RF_C3D_MAX_TEX_STAGING) {
        linearFree(staging);
        return;
    }
    s_textureStaging[s_textureStagingCount++] = staging;
}

void rfC3DTextureGetCreateTotals(u64* count, u64* bytes) {
    if (count) *count = s_textureCreateCount;
    if (bytes) *bytes = s_textureCreateBytes;
}

void rfC3DTextureBeginFrame(void) {
    s_textureEpoch++;
}

void rfC3DTextureMarkUsed(RFC3DTexture* tex) {
    if (tex) tex->lastUsedEpoch = s_textureEpoch;
}

u32 rfC3DTextureEvictedLastFrame(void) {
    return s_textureEvictedLastFrame;
}

static int rfC3DTextureCompareAge(const void* a, const void* b) {
    const RFC3DTexture* ta = *(RFC3DTexture* const*)a;
    const RFC3DTexture* tb = *(RFC3DTexture* const*)b;
    if (ta->lastUsedEpoch < tb->lastUsedEpoch) return -1;
    if (ta->lastUsedEpoch > tb->lastUsedEpoch) return 1;
    return 0;
}

u32 rfC3DTextureEvictOverBudget(void) {
    s_textureEvictedLastFrame = 0;
    if (s_liveTextureBytes <= RF_C3D_TEX_EVICT_CEIL || s_textureRegistryCount == 0)
        return 0;

    RFC3DTexture** candidates =
        (RFC3DTexture**)malloc(s_textureRegistryCount * sizeof(RFC3DTexture*));
    if (!candidates) return 0;
    u32 candidateCount = 0;
    for (u32 i = 0; i < s_textureRegistryCount; i++) {
        RFC3DTexture* tex = s_textureRegistry[i];
        if (tex == s_whiteTexture || tex == s_grayTexture) continue;
        if (tex->lastUsedEpoch == s_textureEpoch) continue;
        if (tex->inVram) continue;
        candidates[candidateCount++] = tex;
    }
    qsort(candidates, candidateCount, sizeof(RFC3DTexture*), rfC3DTextureCompareAge);

    u32 remaining = s_liveTextureBytes;
    u32 evicted = 0;
    u32 next = 0;
    while (next < candidateCount && remaining > RF_C3D_TEX_EVICT_FLOOR) {
        u32 projected = remaining;
        u32 end = next;
        while (end < candidateCount && projected > RF_C3D_TEX_EVICT_FLOOR) {
            const u32 size = candidates[end]->tex.size;
            projected -= size < projected ? size : projected;
            end++;
        }
        const u32 hit =
            g_rfTextureCache.evictGpuTextures((void**)(candidates + next), end - next);
        for (u32 i = 0; i < hit; i++) {
            const u32 size = candidates[next + i]->tex.size;
            remaining -= size < remaining ? size : remaining;
        }
        evicted += hit;
        next = end;
    }
    free(candidates);
    s_textureEvictedLastFrame = evicted;
    return evicted;
}

void rfC3DTextureNoteCreateFailure(u32 bytes) {
    s_textureCreateFailCount++;
    s_textureCreateFailBytes = bytes;
}

static void rfC3DTextureRelease(RFC3DTexture* tex) {
    C3D_TexDelete(&tex->tex);
    free(tex);
}

void rfC3DTextureFreeRetired(void) {
    for (u32 i = 0; i < s_retiredTextureCount; i++) {
        rfC3DTextureRelease(s_retiredTextures[i]);
        s_retiredTextures[i] = nullptr;
    }
    s_retiredTextureCount = 0;
    s_retiredTextureBytes = 0;
    for (u32 i = 0; i < s_textureStagingCount; i++) {
        linearFree(s_textureStaging[i]);
        s_textureStaging[i] = nullptr;
    }
    s_textureStagingCount = 0;
}

void rfC3DGetTextureMemoryStats(u32* liveCount, u32* liveBytes, u32* retiredCount,
                                u32* retiredBytes, u32* createFailCount,
                                u32* createFailBytes, u32* linearFree, u32* vramFree) {
    if (liveCount) *liveCount = s_liveTextureCount;
    if (liveBytes) *liveBytes = s_liveTextureBytes;
    if (retiredCount) *retiredCount = s_retiredTextureCount;
    if (retiredBytes) *retiredBytes = s_retiredTextureBytes;
    if (createFailCount) *createFailCount = s_textureCreateFailCount;
    if (createFailBytes) *createFailBytes = s_textureCreateFailBytes;
    if (linearFree) *linearFree = linearSpaceFree();
    if (vramFree) *vramFree = vramSpaceFree();
}

static u16 rfC3DPotDim(u16 v) {
    u16 pot = 8;
    while (pot < v && pot < 1024) pot <<= 1;
    return pot;
}

static inline u32 rfC3DMortonIndex(u32 x, u32 y) {
    return (x & 1) | ((y & 1) << 1) | ((x & 2) << 1) | ((y & 2) << 2) |
           ((x & 4) << 2) | ((y & 4) << 3);
}

static void rfC3DSwizzleRGBA8(u32* dst, const u8* rgba,
                              u16 srcW, u16 srcH, u16 potW, u16 potH) {
    const u32 tilesPerRow = potW >> 3;
    for (u32 y = 0; y < potH; y++) {
        u32 srcY = y < srcH ? y : (u32)(srcH - 1);
        for (u32 x = 0; x < potW; x++) {
            u32 srcX = x < srcW ? x : (u32)(srcW - 1);
            const u8* px = rgba + (srcY * srcW + srcX) * 4;
            u32 value = ((u32)px[0] << 24) | ((u32)px[1] << 16) |
                        ((u32)px[2] << 8) | (u32)px[3];
            u32 tile = (y >> 3) * tilesPerRow + (x >> 3);
            dst[tile * 64 + rfC3DMortonIndex(x & 7, y & 7)] = value;
        }
    }
}

RFC3DTexture* rfC3DTextureCreateInternal(u16 width, u16 height,
                                         const u8* rgbaData, int numLevels) {
    (void)numLevels;
    if (!rgbaData || width == 0 || height == 0) return nullptr;

    RFC3DTexture* tex = (RFC3DTexture*)calloc(1, sizeof(RFC3DTexture));
    if (!tex) return nullptr;

    const u16 potW = rfC3DPotDim(width);
    const u16 potH = rfC3DPotDim(height);

    if (!C3D_TexInit(&tex->tex, potW, potH, GPU_RGBA8)) {
        free(tex);
        RFC3DTexturePlan plan;
        if (!rfC3DTexturePlanBuild(width, height, rgbaData,
                                   0xFF,
                                   0, 0, &plan)) {
            return nullptr;
        }
        return rfC3DCreateTextureLadder(width, height, rgbaData, &plan, 0xFF);
    }

    rfC3DSwizzleRGBA8((u32*)tex->tex.data, rgbaData, width, height, potW, potH);
    GSPGPU_FlushDataCache(tex->tex.data, tex->tex.size);

    tex->origW  = width;
    tex->origH  = height;
    tex->uScale = (float)width  / (float)potW;
    tex->vScale = (float)height / (float)potH;
    rfC3DTextureTrackAllocation(tex);
    return tex;
}

void rfC3DTextureDestroyInternal(RFC3DTexture* tex) {
    if (!tex) return;
    if (tex == s_whiteTexture || tex == s_grayTexture) return;
    if (!rfC3DEFBIsEFBTexture(tex)) {
        s_liveTextureCount--;
        if (!tex->inVram) s_liveTextureBytes -= tex->tex.size;
    }
    rfC3DTextureUnregister(tex);
    if (s_retiredTextureCount >= RF_C3D_MAX_RETIRED_TEXTURES) {
        rfC3DTextureRelease(tex);
        return;
    }
    s_retiredTextures[s_retiredTextureCount++] = tex;
    s_retiredTextureBytes += tex->tex.size;
}

u32 rfC3DTextureLiveCount(void) {
    return s_liveTextureCount;
}

u32 rfC3DTextureLiveBytes(void) {
    return s_liveTextureBytes;
}

void rfC3DApplySamplerToTexture(RFC3DTexture* tex,
                                u8 wrapS, u8 wrapT, u8 minFilter, u8 magFilter) {
    if (!tex) return;

    GPU_TEXTURE_WRAP_PARAM ws = GPU_REPEAT;
    switch (wrapS) {
        case 0: ws = GPU_CLAMP_TO_EDGE;   break;
        case 1: ws = GPU_REPEAT;          break;
        case 2: ws = GPU_MIRRORED_REPEAT; break;
        default: break;
    }
    GPU_TEXTURE_WRAP_PARAM wt = GPU_REPEAT;
    switch (wrapT) {
        case 0: wt = GPU_CLAMP_TO_EDGE;   break;
        case 1: wt = GPU_REPEAT;          break;
        case 2: wt = GPU_MIRRORED_REPEAT; break;
        default: break;
    }
    C3D_TexSetWrap(&tex->tex, ws, wt);

    GPU_TEXTURE_FILTER_PARAM mag = (magFilter == 0) ? GPU_NEAREST : GPU_LINEAR;
    GPU_TEXTURE_FILTER_PARAM min = (minFilter & 1u) ? GPU_LINEAR : GPU_NEAREST;
    C3D_TexSetFilter(&tex->tex, mag, min);
}

RFC3DTexture* rfC3DGetWhiteTexture(void) {
    return s_whiteTexture;
}

RFC3DTexture* rfC3DGetGrayTexture(void) {
    return s_grayTexture;
}

static RFC3DTexture* rfC3DCreateSolidTexture(u8 r, u8 g, u8 b, u8 a) {
    u8 pixels[8 * 8 * 4];
    for (int i = 0; i < 8 * 8; i++) {
        pixels[i * 4 + 0] = r;
        pixels[i * 4 + 1] = g;
        pixels[i * 4 + 2] = b;
        pixels[i * 4 + 3] = a;
    }
    return rfC3DTextureCreateInternal(8, 8, pixels, 1);
}

static SDL_GPUTexture* c3dTexCacheCreate(u16 w, u16 h, const u8* d, int lvl) {
    return (SDL_GPUTexture*)rfC3DTextureCreateInternal(w, h, d, lvl);
}

static void c3dTexCacheDestroy(SDL_GPUTexture* tex) {
    rfC3DTextureDestroyInternal((RFC3DTexture*)tex);
}

static SDL_GPUTexture* c3dTexCacheEFBLookup(const void* destPtr, u16 w, u16 h) {
    return (SDL_GPUTexture*)rfC3DEFBLookupColorTexture(destPtr, w, h);
}

static int c3dTexCacheEFBIsKnownDest(const void* destPtr) {
    return rfC3DEFBIsKnownDest(destPtr);
}

bool rfC3DTexturesInit(void) {
    if (!s_whiteTexture) {
        RFC3DTexture* white = rfC3DCreateSolidTexture(255, 255, 255, 255);
        s_whiteTexture = white;
    }
    if (!s_grayTexture) {
        RFC3DTexture* gray = rfC3DCreateSolidTexture(128, 128, 128, 255);
        s_grayTexture = gray;
    }
    if (!s_whiteTexture || !s_grayTexture) {
        return false;
    }

    RFTextureCacheCallbacks texCb = {};
    texCb.textureCreate  = c3dTexCacheCreate;
    texCb.textureCreateFmt = rfC3DTexCacheCreateFmt;
    texCb.textureDestroy = c3dTexCacheDestroy;
    texCb.efbLookup      = c3dTexCacheEFBLookup;
    texCb.efbIsKnownDest = c3dTexCacheEFBIsKnownDest;
    g_rfTextureCache.init(texCb, (RFPaletteEntry*)g_palettes);
    return true;
}

void rfC3DTexturesShutdown(void) {
    rfC3DTextureFreeRetired();
    if (s_whiteTexture) {
        C3D_TexDelete(&s_whiteTexture->tex);
        free(s_whiteTexture);
        s_whiteTexture = nullptr;
    }
    if (s_grayTexture) {
        C3D_TexDelete(&s_grayTexture->tex);
        free(s_grayTexture);
        s_grayTexture = nullptr;
    }
}

RFGPUHandle RFBackendC3D::textureCreate(u16 width, u16 height,
                                        const u8* rgbaData, int numLevels) {
    return (RFGPUHandle)(uintptr_t)rfC3DTextureCreateInternal(width, height,
                                                              rgbaData, numLevels);
}

void RFBackendC3D::textureDestroy(RFGPUHandle tex) {
    rfC3DTextureDestroyInternal((RFC3DTexture*)(uintptr_t)tex);
}

#endif
