#include "rainfall/render/gx_internal/device.hpp"
#include "rainfall/log.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/texture/texture_pack.h"
#include "rainfall/platform/pc.h"
#include <cstddef>

GXPaletteEntry g_palettes[GX_MAX_PALETTES];

namespace rainfall::gx {
namespace {

struct PCTexObjData {
    u32 dataLo;
    u32 dataHi;
    u16 width;
    u16 height;
    u8 format;
    u8 wrapS;
    u8 wrapT;
    u8 mipmap;
    u8 minFilter;
    u8 magFilter;
    u8 maxAniso;
    u8 biasClamp;
    u8 doEdgeLod;
    u8 pad0;
    u8 pad1;
    u8 pad2;
    f32 minLOD;
    f32 maxLOD;
    u32 lodBiasBits;
    u32 tlutIdx;

    void* cachedGpuTexture;
    u32   cachedDataHash;
    u32   cachedGeneration;
    void* userData;
};

static_assert(sizeof(PCTexObjData) <= sizeof(GXTexObj),
              "PCTexObjData must fit inside GXTexObj (64 bytes on PC)");

static_assert(sizeof(GXTexObj) == 64);
static_assert(sizeof(GXTlutObj) == 16);
static_assert(sizeof(GXTexRegion) == 16);
static_assert(sizeof(GXTlutRegion) == 16);
static_assert(GX_MAX_PALETTES == 32);
static_assert(sizeof(GXPaletteEntry) == 65548);
static_assert(offsetof(GXPaletteEntry, valid) == 0);
static_assert(offsetof(GXPaletteEntry, format) == 4);
static_assert(offsetof(GXPaletteEntry, numEntries) == 8);
static_assert(offsetof(GXPaletteEntry, rgba) == 10);

inline const void* texObjGetDataPtr(const PCTexObjData* p) {
    uintptr_t v = (uintptr_t)p->dataLo;
#if UINTPTR_MAX > 0xFFFFFFFFu
    v |= ((uintptr_t)p->dataHi) << 32;
#endif
    return (const void*)v;
}

inline void texObjSetDataPtr(PCTexObjData* p, const void* data) {
    uintptr_t v = (uintptr_t)data;
    p->dataLo = (u32)(v & 0xFFFFFFFFu);
#if UINTPTR_MAX > 0xFFFFFFFFu
    p->dataHi = (u32)(v >> 32);
#else
    p->dataHi = 0;
#endif
}

inline f32 texObjGetLodBias(const PCTexObjData* p) {
    f32 v;
    memcpy(&v, &p->lodBiasBits, sizeof(v));
    return v;
}

inline void texObjSetLodBias(PCTexObjData* p, f32 v) {
    memcpy(&p->lodBiasBits, &v, sizeof(p->lodBiasBits));
}

inline void texObjInvalidateCache(PCTexObjData* p) {
    p->cachedGpuTexture = nullptr;
    p->cachedDataHash = 0;
    p->cachedGeneration = 0;
}

inline bool texFormatIsPaletted(u8 format) {
    return format == GX_TF_C4 || format == GX_TF_C8 || format == GX_TF_C14X2;
}

bool updatePalettedIndexedSampling(TexObjState& ts, bool isEfb) {
    const u8 prev = ts.useIndexedSampling;
    if (!texFormatIsPaletted((u8)ts.format) ||
        ts.tlutName >= GX_MAX_PALETTES || !g_palettes[ts.tlutName].valid) {
        ts.useIndexedSampling = 0;
        ts.indexedMemory = 0;
        ts.indexedLinear = 0;
        return ts.useIndexedSampling != prev;
    }
    if (isEfb) {
        if (!ts.useIndexedSampling) {
            ts.useIndexedSampling = 1;
            ts.indexedLinear = (ts.magFilter != GX_NEAR) ? 1 : 0;
            ts.minFilter = GX_NEAR;
            ts.magFilter = GX_NEAR;
        }
        return ts.useIndexedSampling != prev;
    }
    const u8 fmt = (u8)ts.format;
    if (ts.data && ts.width > 0 && ts.height > 0 && ts.width <= 4096 && ts.height <= 4096 &&
        (fmt == GX_TF_C4 || fmt == GX_TF_C8) &&
        rainfall::texturecache::paletteIndexSupported() &&
        ts.minFilter == ts.magFilter &&
        (ts.minFilter == GX_NEAR || ts.minFilter == GX_LINEAR) &&
        !(rainfall::texpack::isEnabled() && rainfall::texpack::getTextureCount() > 0) &&
        !rainfall::texpack::isDumpEnabled()) {
        ts.useIndexedSampling = 1;
        ts.indexedMemory = 1;
        ts.indexedLinear = (ts.magFilter != GX_NEAR) ? 1 : 0;
    } else {
        ts.useIndexedSampling = 0;
        ts.indexedMemory = 0;
        ts.indexedLinear = 0;
    }
    return ts.useIndexedSampling != prev;
}

inline u8 pal_expand3to8(u8 val) { return (val << 5) | (val << 2) | (val >> 1); }
inline u8 pal_expand4to8(u8 val) { return (val << 4) | val; }
inline u8 pal_expand5to8(u8 val) { return (val << 3) | (val >> 2); }
inline u8 pal_expand6to8(u8 val) { return (val << 2) | (val >> 4); }

void GX_DecodePaletteEntry(const u8* src, GXTlutFmt format, u8* rgba) {
    switch (format) {
        case GX_TL_IA8: {
            u8 a = src[0]; u8 i = src[1];
            rgba[0] = i; rgba[1] = i; rgba[2] = i; rgba[3] = a;
            break;
        }
        case GX_TL_RGB565: {
            u16 pixel = (src[0] << 8) | src[1];
            rgba[0] = pal_expand5to8((pixel >> 11) & 0x1F);
            rgba[1] = pal_expand6to8((pixel >> 5) & 0x3F);
            rgba[2] = pal_expand5to8(pixel & 0x1F);
            rgba[3] = 255;
            break;
        }
        case GX_TL_RGB5A3: {
            u16 pixel = (src[0] << 8) | src[1];
            if (pixel & 0x8000) {
                rgba[0] = pal_expand5to8((pixel >> 10) & 0x1F);
                rgba[1] = pal_expand5to8((pixel >> 5) & 0x1F);
                rgba[2] = pal_expand5to8(pixel & 0x1F);
                rgba[3] = 255;
            } else {
                rgba[3] = pal_expand3to8((pixel >> 12) & 0x7);
                rgba[0] = pal_expand4to8((pixel >> 8) & 0xF);
                rgba[1] = pal_expand4to8((pixel >> 4) & 0xF);
                rgba[2] = pal_expand4to8(pixel & 0xF);
            }
            break;
        }
        default:
            rgba[0] = rgba[1] = rgba[2] = 128; rgba[3] = 255;
            break;
    }
}

struct PCTlutObjData {
    u32 dataLo;
    u32 dataHi;
    GXTlutFmt fmt;
    u16 entries;
};

static_assert(sizeof(PCTlutObjData) <= sizeof(GXTlutObj),
              "PCTlutObjData must fit inside host GXTlutObj (16 bytes)");

inline const void* tlutObjGetDataPtr(const PCTlutObjData* p) {
    uintptr_t v = (uintptr_t)p->dataLo;
#if UINTPTR_MAX > 0xFFFFFFFFu
    v |= ((uintptr_t)p->dataHi) << 32;
#endif
    return (const void*)v;
}

inline void tlutObjSetDataPtr(PCTlutObjData* p, const void* data) {
    uintptr_t v = (uintptr_t)data;
    p->dataLo = (u32)(v & 0xFFFFFFFFu);
#if UINTPTR_MAX > 0xFFFFFFFFu
    p->dataHi = (u32)(v >> 32);
#else
    p->dataHi = 0;
#endif
}

}
} // namespace rainfall::gx
 // anonymous namespace

namespace rainfall::gx {

void Device::GXInitTexObj(GXTexObj* obj, const void* data, u16 width, u16 height, GXTexFmt format, GXTexWrapMode wrap_s, GXTexWrapMode wrap_t, GXBool mipmap) {
    if (!obj) return;
    memset(obj, 0, sizeof(*obj));
    PCTexObjData* pcData = (PCTexObjData*)obj;
    texObjSetDataPtr(pcData, data);
    pcData->width = width;
    pcData->height = height;
    pcData->format = (u8)format;
    pcData->wrapS = (u8)wrap_s;
    pcData->wrapT = (u8)wrap_t;
    pcData->mipmap = mipmap ? 1 : 0;
    pcData->minFilter = mipmap ? GX_LIN_MIP_LIN : GX_LINEAR;
    pcData->magFilter = GX_LINEAR;
    pcData->minLOD = 0.0f;
    pcData->maxLOD = mipmap ? 10.0f : 0.0f;
    pcData->tlutIdx = 0;
    texObjInvalidateCache(pcData);
}

void Device::GXInitTexObjCI(GXTexObj* obj, const void* data, u16 width, u16 height, GXCITexFmt format, GXTexWrapMode wrap_s, GXTexWrapMode wrap_t, GXBool mipmap, u32 tlut) {
    if (!obj) return;
    memset(obj, 0, sizeof(*obj));
    PCTexObjData* pcData = (PCTexObjData*)obj;
    texObjSetDataPtr(pcData, data);
    pcData->width = width;
    pcData->height = height;
    pcData->format = (u8)format;
    pcData->wrapS = (u8)wrap_s;
    pcData->wrapT = (u8)wrap_t;
    pcData->mipmap = mipmap ? 1 : 0;
    pcData->minFilter = mipmap ? GX_LIN_MIP_LIN : GX_LINEAR;
    pcData->magFilter = GX_LINEAR;
    pcData->minLOD = 0.0f;
    pcData->maxLOD = mipmap ? 10.0f : 0.0f;
    pcData->tlutIdx = tlut;
}

void Device::GXInitTexObjLOD(GXTexObj* obj, GXTexFilter min_filt, GXTexFilter mag_filt, f32 min_lod, f32 max_lod, f32 lod_bias, GXBool bias_clamp, GXBool do_edge_lod, GXAnisotropy max_aniso) {
    if (!obj) return;
    PCTexObjData* pcData = (PCTexObjData*)obj;
    pcData->minFilter = (u8)min_filt;
    pcData->magFilter = (u8)mag_filt;
    if (min_lod < 0.0f) min_lod = 0.0f;
    if (min_lod > 10.0f) min_lod = 10.0f;
    pcData->minLOD = min_lod;
    if (max_lod < 0.0f) max_lod = 0.0f;
    if (max_lod > 10.0f) max_lod = 10.0f;
    pcData->maxLOD = max_lod;
    if (lod_bias < -4.0f) lod_bias = -4.0f;
    if (lod_bias > 3.96875f) lod_bias = 3.96875f;
    texObjSetLodBias(pcData, lod_bias);
    pcData->biasClamp = bias_clamp ? 1 : 0;
    pcData->doEdgeLod = do_edge_lod ? 1 : 0;
    pcData->maxAniso = (u8)max_aniso;
}

void Device::GXInitTexObjData(GXTexObj* obj, void* image_ptr) {
    if (!obj) return;
    PCTexObjData* pcData = (PCTexObjData*)obj;
    texObjSetDataPtr(pcData, image_ptr);
    texObjInvalidateCache(pcData);
}

void Device::GXInitTexObjWrapMode(GXTexObj* obj, GXTexWrapMode s, GXTexWrapMode t) {
    if (!obj) return;
    PCTexObjData* pcData = (PCTexObjData*)obj;
    pcData->wrapS = (u8)s;
    pcData->wrapT = (u8)t;
}

void Device::GXInitTexObjTlut(GXTexObj* obj, u32 tlut_name) {
    if (!obj) return;
    PCTexObjData* pcData = (PCTexObjData*)obj;
    if (pcData->tlutIdx != tlut_name)
        texObjInvalidateCache(pcData);
    pcData->tlutIdx = tlut_name;
}

void Device::GXInitTexObjUserData(GXTexObj* obj, void* user_data) {
    if (!obj) return;
    ((PCTexObjData*)obj)->userData = user_data;
}
void* Device::GXGetTexObjUserData(const GXTexObj* obj) {
    return obj ? ((const PCTexObjData*)obj)->userData : nullptr;
}

u16 Device::GXGetTexObjWidth(const GXTexObj* obj) {
    if (!obj) return 0;
    return ((const PCTexObjData*)obj)->width;
}

u16 Device::GXGetTexObjHeight(const GXTexObj* obj) {
    if (!obj) return 0;
    return ((const PCTexObjData*)obj)->height;
}

GXTexWrapMode Device::GXGetTexObjWrapS(const GXTexObj* obj) {
    if (!obj) return GX_CLAMP;
    return (GXTexWrapMode)((const PCTexObjData*)obj)->wrapS;
}

GXTexWrapMode Device::GXGetTexObjWrapT(const GXTexObj* obj) {
    if (!obj) return GX_CLAMP;
    return (GXTexWrapMode)((const PCTexObjData*)obj)->wrapT;
}

u32 Device::GXGetTexObjTlut(const GXTexObj* obj) {
    if (!obj) return 0;
    return ((const PCTexObjData*)obj)->tlutIdx;
}

GXTexFmt Device::GXGetTexObjFmt(const GXTexObj* obj) {
    if (!obj) return GX_TF_RGBA8;
    return (GXTexFmt)((const PCTexObjData*)obj)->format;
}

GXBool Device::GXGetTexObjMipMap(const GXTexObj* obj) {
    if (!obj) return GX_FALSE;
    return (GXBool)((const PCTexObjData*)obj)->mipmap;
}

void Device::GXGetTexObjAll(const GXTexObj* obj, void** image_ptr, u16* width, u16* height, GXTexFmt* format, GXTexWrapMode* wrap_s, GXTexWrapMode* wrap_t, GXBool* mipmap) {
    if (!obj) return;
    const PCTexObjData* pcData = (const PCTexObjData*)obj;
    *image_ptr = (void*)texObjGetDataPtr(pcData);
    *width = pcData->width;
    *height = pcData->height;
    *format = (GXTexFmt)pcData->format;
    *wrap_s = (GXTexWrapMode)pcData->wrapS;
    *wrap_t = (GXTexWrapMode)pcData->wrapT;
    *mipmap = (GXBool)pcData->mipmap;
}

void Device::GXGetTexObjLODAll(const GXTexObj* obj, GXTexFilter* min_filt, GXTexFilter* mag_filt, f32* min_lod, f32* max_lod, f32* lod_bias, GXBool* bias_clamp, GXBool* do_edge_lod, GXAnisotropy* max_aniso) {
    if (!obj) return;
    const PCTexObjData* pcData = (const PCTexObjData*)obj;
    *min_filt = (GXTexFilter)pcData->minFilter;
    *mag_filt = (GXTexFilter)pcData->magFilter;
    *min_lod = pcData->minLOD;
    *max_lod = pcData->maxLOD;
    *lod_bias = texObjGetLodBias(pcData);
    *bias_clamp = (GXBool)pcData->biasClamp;
    *do_edge_lod = (GXBool)pcData->doEdgeLod;
    *max_aniso = (GXAnisotropy)pcData->maxAniso;
}

void Device::GXInitTexObjFilter(GXTexObj* obj, GXTexFilter min_filt, GXTexFilter mag_filt) {
    if (!obj) return;
    PCTexObjData* pcData = (PCTexObjData*)obj;
    pcData->minFilter = (u8)min_filt;
    pcData->magFilter = (u8)mag_filt;
}

void Device::GXInitTexObjMaxLOD(GXTexObj* obj, f32 max_lod) {
    if (!obj) return;
    if (max_lod < 0.0f) max_lod = 0.0f;
    if (max_lod > 10.0f) max_lod = 10.0f;
    ((PCTexObjData*)obj)->maxLOD = max_lod;
}

void Device::GXInitTexObjMinLOD(GXTexObj* obj, f32 min_lod) {
    if (!obj) return;
    if (min_lod < 0.0f) min_lod = 0.0f;
    if (min_lod > 10.0f) min_lod = 10.0f;
    ((PCTexObjData*)obj)->minLOD = min_lod;
}

void Device::GXInitTexObjLODBias(GXTexObj* obj, f32 lod_bias) {
    if (!obj) return;
    if (lod_bias < -4.0f) lod_bias = -4.0f;
    if (lod_bias > 3.96875f) lod_bias = 3.96875f;
    texObjSetLodBias((PCTexObjData*)obj, lod_bias);
}

void Device::GXInitTexObjBiasClamp(GXTexObj* obj, u8 bias_clamp) {
    if (!obj) return;
    ((PCTexObjData*)obj)->biasClamp = bias_clamp ? 1 : 0;
}

void Device::GXInitTexObjEdgeLOD(GXTexObj* obj, u8 do_edge_lod) {
    if (!obj) return;
    ((PCTexObjData*)obj)->doEdgeLod = do_edge_lod ? 1 : 0;
}

void Device::GXInitTexObjMaxAniso(GXTexObj* obj, GXAnisotropy max_aniso) {
    if (!obj) return;
    ((PCTexObjData*)obj)->maxAniso = (u8)max_aniso;
}

void Device::RefreshTexCoordScaleRegs() {
    bool changed = false;
    for (int i = 0; i < GX_MAX_TEXCOORD; i++) {
        TexCoordScale& sc = m_submitState.texCoordScales[i];
        if (!sc.enable && sc.hwActive) {
            sc.hwActive = 0;
            changed = true;
        }
    }
    if (changed)
        state::setDirty(&m_submitState, gx::dirty::Indirect | gx::dirty::Texgen);
}

void Device::GXLoadTexObj(const GXTexObj* obj, GXTexMapID id) {
    if (!obj || id >= GX_MAX_TEXMAP) return;
    RefreshTexCoordScaleRegs();
    const PCTexObjData* pcData = (const PCTexObjData*)obj;

    const void* dataPtr = texObjGetDataPtr(pcData);
    u16 texW = pcData->width;
    u16 texH = pcData->height;
    if (dataPtr && pcData->format != GX_TF_RGBA8 && texW > 0 && texH > 0) {
        pcEmbeddedTexClampDims(dataPtr, pcData->format, &texW, &texH);
    }
    f32 lodBias = texObjGetLodBias(pcData);

    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxLoadTexObj);
    rainfall::gx::cmdWriteU8((u8)id);
    rainfall::gx::cmdWriteData(&dataPtr, sizeof(dataPtr));
    rainfall::gx::cmdWriteU16(texW);
    rainfall::gx::cmdWriteU16(texH);
    rainfall::gx::cmdWriteU8(pcData->format);
    rainfall::gx::cmdWriteU8(pcData->wrapS);
    rainfall::gx::cmdWriteU8(pcData->wrapT);
    rainfall::gx::cmdWriteU8(pcData->minFilter);
    rainfall::gx::cmdWriteU8(pcData->magFilter);
    rainfall::gx::cmdWriteU32(pcData->tlutIdx);
    rainfall::gx::cmdWriteF32(lodBias);
    rainfall::gx::cmdWriteU8(pcData->maxAniso);
    rainfall::gx::cmdWriteF32(pcData->minLOD);
    rainfall::gx::cmdWriteF32(pcData->maxLOD);

    m_submitState.textures[id].valid = GX_TRUE;
    m_submitState.textures[id].data = dataPtr;
    m_submitState.textures[id].width = texW;
    m_submitState.textures[id].height = texH;
    m_submitState.textures[id].format = (GXTexFmt)pcData->format;
    m_submitState.textures[id].wrapS = (GXTexWrapMode)pcData->wrapS;
    m_submitState.textures[id].wrapT = (GXTexWrapMode)pcData->wrapT;
    m_submitState.textures[id].minFilter = (GXTexFilter)pcData->minFilter;
    m_submitState.textures[id].magFilter = (GXTexFilter)pcData->magFilter;
    m_submitState.textures[id].tlutName = pcData->tlutIdx;
    m_submitState.textures[id].lodBias = lodBias;
    m_submitState.textures[id].maxAniso = pcData->maxAniso;
    m_submitState.textures[id].minLOD = pcData->minLOD;
    m_submitState.textures[id].maxLOD = pcData->maxLOD;
    m_submitState.textures[id].useIndexedSampling = 0;
    m_submitState.textures[id].indexedLinear = 0;
    m_submitState.textures[id].indexedMemory = 0;
    m_submitState.textures[id].efbLumaMode = 0;

    {
        void* efbTex = nullptr;
        int isColorCopy = 0;
        if (g_rfBackend) {
            gpu::Handle h = g_rfBackend->efbLookupEx(
                dataPtr, pcData->width, pcData->height, &isColorCopy);
            if (h != gpu::kHandleNull)
                efbTex = (void*)(uintptr_t)h;
        }
        if (efbTex) {
            PCTexObjData* mutablePcData = (PCTexObjData*)obj;
            texObjInvalidateCache(mutablePcData);
            m_submitState.textures[id].gpuTexture = efbTex;
            m_submitState.textures[id].wrapS = GX_CLAMP;
            m_submitState.textures[id].wrapT = GX_CLAMP;
            if (isColorCopy) {
                if (pcData->format == GX_TF_I8)
                    m_submitState.textures[id].efbLumaMode = 1;
                else if (pcData->format == GX_TF_IA8)
                    m_submitState.textures[id].efbLumaMode = 2;
                else if (pcData->format == GX_TF_I4)
                    m_submitState.textures[id].efbLumaMode = 3;
                else if (pcData->format == GX_TF_IA4)
                    m_submitState.textures[id].efbLumaMode = 4;
            }
            if (texFormatIsPaletted(pcData->format)) {
                updatePalettedIndexedSampling(m_submitState.textures[id], true);
            }
        } else if (dataPtr && pcData->width > 0 && pcData->height > 0 &&
                   texW > 0 && texH > 0 && texW <= 4096 && texH <= 4096) {
            PCTexObjData* mutablePcData = (PCTexObjData*)obj;

            if (texFormatIsPaletted(pcData->format)) {
                texObjInvalidateCache(mutablePcData);
                m_submitState.textures[id].gpuTexture = nullptr;
                updatePalettedIndexedSampling(m_submitState.textures[id], false);
            } else {
                void* gpuTex = mutablePcData->cachedGpuTexture;
                if (gpuTex) {
                    u32 curHash = TextureCache::computeDataHash(dataPtr, texW, texH, pcData->format);
                    if (curHash == 0 || curHash != mutablePcData->cachedDataHash ||
                        mutablePcData->cachedGeneration != g_rfTextureCache.getGeneration() ||
                        !g_rfTextureCache.isValid(gpuTex)) {
                        texObjInvalidateCache(mutablePcData);
                        gpuTex = nullptr;
                    }
                }
                if (!gpuTex) {
                    bool isEFB = false;
                    u32 dataHash = 0;
                    u32 generation = g_rfTextureCache.getGeneration();
                    gpuTex = g_rfTextureCache.getOrDecode(
                        dataPtr, texW, texH, pcData->format,
                        pcData->wrapS, pcData->wrapT, pcData->minFilter, pcData->magFilter,
                        pcData->tlutIdx, pcData->maxLOD, &isEFB, &dataHash);
                    if (gpuTex) {
                        if (isEFB || generation != g_rfTextureCache.getGeneration()) {
                            texObjInvalidateCache(mutablePcData);
                            if (isEFB) {
                                m_submitState.textures[id].wrapS = GX_CLAMP;
                                m_submitState.textures[id].wrapT = GX_CLAMP;
                            }
                        } else {
                            mutablePcData->cachedGpuTexture = gpuTex;
                            mutablePcData->cachedDataHash = dataHash;
                            mutablePcData->cachedGeneration = generation;
                        }
                    }
                }
                m_submitState.textures[id].gpuTexture = gpuTex;
            }
        } else {
            m_submitState.textures[id].gpuTexture = nullptr;
        }
    }

    state::setDirty(&m_submitState, gx::dirty::Texture);
}

void Device::GXLoadTexObjPreLoaded(GXTexObj* obj, GXTexRegion* region, GXTexMapID id) {
    (void)region;
    GXLoadTexObj(obj, id);
}

void Device::GXInitTlutObj(GXTlutObj* tlut_obj, const void* data, GXTlutFmt fmt, u16 entries) {
    memset(tlut_obj, 0, sizeof(PCTlutObjData));
    PCTlutObjData* pc = (PCTlutObjData*)tlut_obj;
    tlutObjSetDataPtr(pc, data);
    pc->fmt = fmt;
    pc->entries = entries;
}

void Device::GXLoadTlut(const GXTlutObj* obj, u32 id) {
    if (!obj || id >= 20) return;
    const PCTlutObjData* pc = (const PCTlutObjData*)obj;
    const void* data = tlutObjGetDataPtr(pc);
    GXTlutFmt fmt = pc->fmt;
    u16 entries = pc->entries;
    if (!data || entries == 0) return;
    if (entries > 16384) entries = 16384;
    rainfall::gx::cmdWriteOpcode(gpu::RenderCommandOpcode::GxLoadTlut);
    rainfall::gx::cmdWriteU32(id);
    rainfall::gx::cmdWriteU32((u32)fmt);
    rainfall::gx::cmdWriteU16(entries);
    rainfall::gx::cmdWriteData(data, (u32)entries * 2u);
    if (id < GX_MAX_PALETTES) {
        g_palettes[id].valid = GX_TRUE;
        g_palettes[id].format = fmt;
        g_palettes[id].numEntries = entries;
        const u8* src = (const u8*)data;
        for (u16 i = 0; i < entries; i++) {
            GX_DecodePaletteEntry(src + i * 2, fmt, g_palettes[id].rgba[i]);
        }
        rainfall::texpack::noteTlutData(id, data, (u32)entries * 2u, (const u8*)g_palettes[id].rgba, entries);

        u32 dirtyFlags = gx::dirty::None;
        for (int t = 0; t < GX_MAX_TEXMAP; t++) {
            TexObjState& ts = m_submitState.textures[t];
            if (!ts.valid || !texFormatIsPaletted((u8)ts.format) || ts.tlutName != id)
                continue;

            const bool indexedChanged = updatePalettedIndexedSampling(ts, ts.gpuTexture != nullptr);
            dirtyFlags |= gx::dirty::Texture;
            if (indexedChanged) {
                dirtyFlags |= gx::dirty::Tev;
            }
        }
        if (dirtyFlags != gx::dirty::None) {
            state::setDirty(&m_submitState, dirtyFlags);
        }
    }
}

void Device::GXInitTexCacheRegion(GXTexRegion* region, u8 is_32b_mipmap, u32 tmem_even, GXTexCacheSize size_even, u32 tmem_odd, GXTexCacheSize size_odd) {
    (void)region; (void)is_32b_mipmap; (void)tmem_even; (void)size_even; (void)tmem_odd; (void)size_odd;
}

void Device::GXInitTexPreLoadRegion(GXTexRegion* region, u32 tmem_even, u32 size_even, u32 tmem_odd, u32 size_odd) {
    (void)region; (void)tmem_even; (void)size_even; (void)tmem_odd; (void)size_odd;
}

void Device::GXInitTlutRegion(GXTlutRegion* region, u32 tmem_addr, GXTlutSize tlut_size) { rainfall::logging::stub(); (void)region; (void)tmem_addr; (void)tlut_size; }
void Device::GXInvalidateTexRegion(GXTexRegion* region) { rainfall::logging::stub(); (void)region; }
void Device::GXInvalidateTexAll() { g_rfTextureCache.incrementGeneration(); }
GXTexRegionCallback Device::GXSetTexRegionCallback(GXTexRegionCallback f) { rainfall::logging::stub(); (void)f; return nullptr; }
GXTlutRegionCallback Device::GXSetTlutRegionCallback(GXTlutRegionCallback f) { rainfall::logging::stub(); (void)f; return nullptr; }
void Device::GXPreLoadEntireTexture(GXTexObj* tex_obj, GXTexRegion* region) { rainfall::logging::stub(); (void)tex_obj; (void)region; }

void Device::GXSetTexCoordScaleManually(GXTexCoordID coord, u8 enable, u16 ss, u16 ts) {
    if (coord >= GX_MAX_TEXCOORD) return;
    m_submitState.texCoordScales[coord].enable = enable ? GX_TRUE : GX_FALSE;
    if (enable) {
        m_submitState.texCoordScales[coord].hwActive = 2;
        m_submitState.texCoordScales[coord].scaleS = ss;
        m_submitState.texCoordScales[coord].scaleT = ts;
    }
    state::setDirty(&m_submitState, gx::dirty::Indirect | gx::dirty::Texgen);
}

void Device::GXSetTexCoordCylWrap(GXTexCoordID coord, u8 s_enable, u8 t_enable) {
    if (coord >= GX_MAX_TEXCOORD) return;
    m_submitState.texCoordScales[coord].cylWrapS = s_enable ? 1 : 0;
    m_submitState.texCoordScales[coord].cylWrapT = t_enable ? 1 : 0;
    state::setDirty(&m_submitState, gx::dirty::Indirect | gx::dirty::Texgen);
}

void Device::GXSetTexCoordBias(GXTexCoordID coord, u8 s_enable, u8 t_enable) {
    if (coord >= GX_MAX_TEXCOORD) return;
    m_submitState.texCoordScales[coord].biasS = s_enable ? 1 : 0;
    m_submitState.texCoordScales[coord].biasT = t_enable ? 1 : 0;
    state::setDirty(&m_submitState, gx::dirty::Indirect | gx::dirty::Texgen);
}

} // namespace rainfall::gx
