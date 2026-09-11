#include "rainfall/render/gx_internal/device.hpp"
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/gx_internal/texture.h"

namespace rainfall::gx {

void Device::GetTexBinding(RFGPUTexBinding* dst, const RFTexObjState* src) {
    if (!dst)
        return;
    memset(dst, 0, sizeof(*dst));
    if (!src || !src->valid)
        return;
    dst->texture = src->gpuTexture;
    dst->sampler = nullptr;
    dst->sourceData = src->data;
    dst->width = src->width;
    dst->height = src->height;
    dst->wrapS = (u8)src->wrapS;
    dst->wrapT = (u8)src->wrapT;
    dst->minFilter = (u8)src->minFilter;
    dst->magFilter = (u8)src->magFilter;
    dst->format = (u8)src->format;
    dst->maxAniso = (u8)src->maxAniso;
    dst->tlutIdx = (u16)src->tlutName;
    dst->paletteSnapshotIdx = RF_GPU_PALETTE_SNAPSHOT_NONE;
    if (Rainfall::isTexFormatPaletted((u8)src->format)) {
        u32 slot = src->tlutName;
        if (slot < GX_MAX_PALETTES && g_palettes[slot].valid) {
            u16 formatMax = (src->format == GX_TF_C4) ? 16
                          : (src->format == GX_TF_C8) ? 256
                          : 16384;
            u32 entries = g_palettes[slot].numEntries;
            if (entries == 0) entries = formatMax;
            if (entries > formatMax) entries = formatMax;
#ifndef __3DS__
            dst->paletteSnapshotIdx = rainfall::frame::snapshotPalette(
                m_gpuFrameData, (const u8*)g_palettes[slot].rgba, (u16)entries, (u8)src->format);
#else
            (void)entries;
#endif
        }
    }
    s32 mipIdx = (s32)(src->maxLOD + 0.5f);
    if (mipIdx < 0) mipIdx = 0;
    if (mipIdx > 15) mipIdx = 15;
    dst->maxLOD = (u8)mipIdx;
    dst->minLOD = src->minLOD;
    dst->maxLODFloat = src->maxLOD;
    dst->lodBias = src->lodBias;
    if (src->useIndexedSampling) {
        dst->minFilter = 0;
        dst->magFilter = 0;
    }
    dst->biasClamp = src->biasClamp;
    dst->doEdgeLod = src->doEdgeLod;
}

} // namespace rainfall::gx
