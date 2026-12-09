#pragma once

#ifndef RAINFALL_TEXTURE_PACK_BACKEND_H
#define RAINFALL_TEXTURE_PACK_BACKEND_H

#include "dolphin/types.h"

namespace rainfall::texpack {
enum class TexFormat {
    Invalid = 0,
    Rgba8,
    Bc1,
    Bc1Srgb,
    Bc2,
    Bc2Srgb,
    Bc3,
    Bc3Srgb,
    Bc7,
    Bc7Srgb,
};
} // namespace rainfall::texpack

namespace rainfall {
struct PackTexUpload {
    texpack::TexFormat format;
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

    virtual bool supportsFormat(rainfall::texpack::TexFormat format) = 0;
    virtual bool canGenerateMips(rainfall::texpack::TexFormat format) = 0;
    virtual void* createTexture(const rainfall::PackTexUpload& upload) = 0;
    virtual void releaseTexture(void* texture) = 0;
};

namespace rainfall::texturepack {
void texPackSetBackend(IRFTexturePackBackend* backend);
} // namespace rainfall::texturepack


#endif
