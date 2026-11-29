#pragma once

#ifndef RAINFALL_TEXTURE_PACK_BACKEND_H
#define RAINFALL_TEXTURE_PACK_BACKEND_H

#include "dolphin/types.h"

enum RFPackTexFormat {
    RF_PACKTEX_INVALID = 0,
    RF_PACKTEX_RGBA8,
    RF_PACKTEX_BC1,
    RF_PACKTEX_BC1_SRGB,
    RF_PACKTEX_BC2,
    RF_PACKTEX_BC2_SRGB,
    RF_PACKTEX_BC3,
    RF_PACKTEX_BC3_SRGB,
    RF_PACKTEX_BC7,
    RF_PACKTEX_BC7_SRGB,
};

namespace rainfall {
struct PackTexUpload {
    RFPackTexFormat format;
    u32 levelCount;
    const u8* const* levelData;
    const u32* levelSize;
    const u16* levelWidth;
    const u16* levelHeight;
    bool generateMips;
    u32 totalLevels;
};
} // namespace rainfall

class IRFTexturePackBackend {
public:
    virtual ~IRFTexturePackBackend() = default;

    virtual bool supportsFormat(RFPackTexFormat format) = 0;
    virtual bool canGenerateMips(RFPackTexFormat format) = 0;
    virtual void* createTexture(const rainfall::PackTexUpload& upload) = 0;
    virtual void releaseTexture(void* texture) = 0;
};

namespace rainfall::texturepack {
void texPackSetBackend(IRFTexturePackBackend* backend);
} // namespace rainfall::texturepack


#endif
