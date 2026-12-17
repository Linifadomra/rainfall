#include "rainfall/log.h"
#include <dolphin/types.h>
#include <dolphin/gx/GXEnum.h>
#include <rainfall/render/gx_internal/texture.h>
#include <cstring>

namespace rainfall::texture {
static inline u8 expand4to8(u8 val) {
    return (val << 4) | val;
}

static inline u8 expand3to8(u8 val) {
    return (val << 5) | (val << 2) | (val >> 1);
}

static inline u8 expand5to8(u8 val) {
    return (val << 3) | (val >> 2);
}

static inline u8 expand6to8(u8 val) {
    return (val << 2) | (val >> 4);
}

static inline u16 readBE16(const u8* data) {
    return (u16)((data[0] << 8) | data[1]);
}
} // namespace rainfall::texture


namespace Rainfall {

void decodeRGB5A3Color(u16 color, u8* r, u8* g, u8* b, u8* a) {
    if (color & 0x8000) {
        *r = rainfall::texture::expand5to8((color >> 10) & 0x1F);
        *g = rainfall::texture::expand5to8((color >> 5) & 0x1F);
        *b = rainfall::texture::expand5to8(color & 0x1F);
        *a = 255;
    } else {
        *a = rainfall::texture::expand3to8((color >> 12) & 0x07);
        *r = rainfall::texture::expand4to8((color >> 8) & 0x0F);
        *g = rainfall::texture::expand4to8((color >> 4) & 0x0F);
        *b = rainfall::texture::expand4to8(color & 0x0F);
    }
}

void decodeI4(const u8* src, u8* dst, u16 width, u16 height) {
    const u32 tileW = (width + 7) / 8;
    const u32 tileH = (height + 7) / 8;

    u32 srcIdx = 0;
    for (u32 ty = 0; ty < tileH; ty++) {
        for (u32 tx = 0; tx < tileW; tx++) {
            for (u32 py = 0; py < 8; py++) {
                for (u32 px = 0; px < 8; px += 2) {
                    u8 byte = src[srcIdx++];
                    u8 i0 = rainfall::texture::expand4to8((byte >> 4) & 0x0F);
                    u8 i1 = rainfall::texture::expand4to8(byte & 0x0F);

                    u32 dstX0 = tx * 8 + px;
                    u32 dstX1 = tx * 8 + px + 1;
                    u32 dstY = ty * 8 + py;

                    if (dstX0 < width && dstY < height) {
                        u32 dstIdx = (dstY * width + dstX0) * 4;
                        *(u32*)(dst + dstIdx) = i0 * 0x01010101u;
                    }
                    if (dstX1 < width && dstY < height) {
                        u32 dstIdx = (dstY * width + dstX1) * 4;
                        *(u32*)(dst + dstIdx) = i1 * 0x01010101u;
                    }
                }
            }
        }
    }
}

void decodeI8(const u8* src, u8* dst, u16 width, u16 height) {
    const u32 tileW = (width + 7) / 8;
    const u32 tileH = (height + 3) / 4;

    u32 srcIdx = 0;
    for (u32 ty = 0; ty < tileH; ty++) {
        for (u32 tx = 0; tx < tileW; tx++) {
            for (u32 py = 0; py < 4; py++) {
                for (u32 px = 0; px < 8; px++) {
                    u8 intensity = src[srcIdx++];

                    u32 dstX = tx * 8 + px;
                    u32 dstY = ty * 4 + py;

                    if (dstX < width && dstY < height) {
                        u32 dstIdx = (dstY * width + dstX) * 4;
                        *(u32*)(dst + dstIdx) = intensity * 0x01010101u;
                    }
                }
            }
        }
    }
}

void decodeI4ToR8(const u8* src, u8* dst, u16 width, u16 height) {
    const u32 tileW = (width + 7) / 8;
    const u32 tileH = (height + 7) / 8;

    u32 srcIdx = 0;
    for (u32 ty = 0; ty < tileH; ty++) {
        for (u32 tx = 0; tx < tileW; tx++) {
            for (u32 py = 0; py < 8; py++) {
                for (u32 px = 0; px < 8; px += 2) {
                    const u8 byte = src[srcIdx++];
                    const u32 dstX0 = tx * 8 + px;
                    const u32 dstY = ty * 8 + py;
                    if (dstY >= height) continue;
                    if (dstX0 < width)
                        dst[dstY * width + dstX0] = rainfall::texture::expand4to8((byte >> 4) & 0x0F);
                    if (dstX0 + 1 < width)
                        dst[dstY * width + dstX0 + 1] = rainfall::texture::expand4to8(byte & 0x0F);
                }
            }
        }
    }
}

void decodeC4ToR8(const u8* src, u8* dst, u16 width, u16 height) {
    const u32 tileW = (width + 7) / 8;
    const u32 tileH = (height + 7) / 8;

    u32 srcIdx = 0;
    for (u32 ty = 0; ty < tileH; ty++) {
        for (u32 tx = 0; tx < tileW; tx++) {
            for (u32 py = 0; py < 8; py++) {
                for (u32 px = 0; px < 8; px += 2) {
                    const u8 byte = src[srcIdx++];
                    const u32 dstX0 = tx * 8 + px;
                    const u32 dstY = ty * 8 + py;
                    if (dstY >= height) continue;
                    if (dstX0 < width)
                        dst[dstY * width + dstX0] = (byte >> 4) & 0x0F;
                    if (dstX0 + 1 < width)
                        dst[dstY * width + dstX0 + 1] = byte & 0x0F;
                }
            }
        }
    }
}

void decodeI8ToR8(const u8* src, u8* dst, u16 width, u16 height) {
    const u32 tileW = (width + 7) / 8;
    const u32 tileH = (height + 3) / 4;

    u32 srcIdx = 0;
    for (u32 ty = 0; ty < tileH; ty++) {
        for (u32 tx = 0; tx < tileW; tx++) {
            for (u32 py = 0; py < 4; py++) {
                const u32 dstY = ty * 4 + py;
                for (u32 px = 0; px < 8; px++) {
                    const u8 intensity = src[srcIdx++];
                    const u32 dstX = tx * 8 + px;
                    if (dstX < width && dstY < height)
                        dst[dstY * width + dstX] = intensity;
                }
            }
        }
    }
}

void decodeIA4ToRG8(const u8* src, u8* dst, u16 width, u16 height) {
    const u32 tileW = (width + 7) / 8;
    const u32 tileH = (height + 3) / 4;

    u32 srcIdx = 0;
    for (u32 ty = 0; ty < tileH; ty++) {
        for (u32 tx = 0; tx < tileW; tx++) {
            for (u32 py = 0; py < 4; py++) {
                const u32 dstY = ty * 4 + py;
                for (u32 px = 0; px < 8; px++) {
                    const u8 byte = src[srcIdx++];
                    const u32 dstX = tx * 8 + px;
                    if (dstX < width && dstY < height) {
                        u8* out = dst + ((size_t)dstY * width + dstX) * 2;
                        out[0] = rainfall::texture::expand4to8(byte & 0x0F);
                        out[1] = rainfall::texture::expand4to8((byte >> 4) & 0x0F);
                    }
                }
            }
        }
    }
}

void decodeIA8ToRG8(const u8* src, u8* dst, u16 width, u16 height) {
    const u32 tileW = (width + 3) / 4;
    const u32 tileH = (height + 3) / 4;

    u32 srcIdx = 0;
    for (u32 ty = 0; ty < tileH; ty++) {
        for (u32 tx = 0; tx < tileW; tx++) {
            for (u32 py = 0; py < 4; py++) {
                const u32 dstY = ty * 4 + py;
                for (u32 px = 0; px < 4; px++) {
                    const u8 alpha = src[srcIdx++];
                    const u8 intensity = src[srcIdx++];
                    const u32 dstX = tx * 4 + px;
                    if (dstX < width && dstY < height) {
                        u8* out = dst + ((size_t)dstY * width + dstX) * 2;
                        out[0] = intensity;
                        out[1] = alpha;
                    }
                }
            }
        }
    }
}

void decodeIA4(const u8* src, u8* dst, u16 width, u16 height) {
    const u32 tileW = (width + 7) / 8;
    const u32 tileH = (height + 3) / 4;

    u32 srcIdx = 0;
    for (u32 ty = 0; ty < tileH; ty++) {
        for (u32 tx = 0; tx < tileW; tx++) {
            for (u32 py = 0; py < 4; py++) {
                for (u32 px = 0; px < 8; px++) {
                    u8 byte = src[srcIdx++];
                    u8 alpha = rainfall::texture::expand4to8((byte >> 4) & 0x0F);
                    u8 intensity = rainfall::texture::expand4to8(byte & 0x0F);

                    u32 dstX = tx * 8 + px;
                    u32 dstY = ty * 4 + py;

                    if (dstX < width && dstY < height) {
                        u32 dstIdx = (dstY * width + dstX) * 4;
                        *(u32*)(dst + dstIdx) = (u32)intensity | ((u32)intensity << 8) | ((u32)intensity << 16) | ((u32)alpha << 24);
                    }
                }
            }
        }
    }
}

void decodeIA8(const u8* src, u8* dst, u16 width, u16 height) {
    const u32 tileW = (width + 3) / 4;
    const u32 tileH = (height + 3) / 4;

    u32 srcIdx = 0;
    for (u32 ty = 0; ty < tileH; ty++) {
        for (u32 tx = 0; tx < tileW; tx++) {
            for (u32 py = 0; py < 4; py++) {
                for (u32 px = 0; px < 4; px++) {
                    u8 alpha     = src[srcIdx++];
                    u8 intensity = src[srcIdx++];

                    u32 dstX = tx * 4 + px;
                    u32 dstY = ty * 4 + py;

                    if (dstX < width && dstY < height) {
                        u32 dstIdx = (dstY * width + dstX) * 4;
                        *(u32*)(dst + dstIdx) = (u32)intensity | ((u32)intensity << 8) | ((u32)intensity << 16) | ((u32)alpha << 24);
                    }
                }
            }
        }
    }
}

void decodeRGB565(const u8* src, u8* dst, u16 width, u16 height) {
    const u32 tileW = (width + 3) / 4;
    const u32 tileH = (height + 3) / 4;

    u32 srcIdx = 0;
    for (u32 ty = 0; ty < tileH; ty++) {
        for (u32 tx = 0; tx < tileW; tx++) {
            for (u32 py = 0; py < 4; py++) {
                for (u32 px = 0; px < 4; px++) {
                    u16 color = rainfall::texture::readBE16(src + srcIdx);
                    srcIdx += 2;

                    u32 dstX = tx * 4 + px;
                    u32 dstY = ty * 4 + py;

                    if (dstX < width && dstY < height) {
                        u32 dstIdx = (dstY * width + dstX) * 4;
                        *(u32*)(dst + dstIdx) = (u32)rainfall::texture::expand5to8((color >> 11) & 0x1F)
                            | ((u32)rainfall::texture::expand6to8((color >> 5) & 0x3F) << 8)
                            | ((u32)rainfall::texture::expand5to8(color & 0x1F) << 16)
                            | 0xFF000000u;
                    }
                }
            }
        }
    }
}

void decodeRGB5A3(const u8* src, u8* dst, u16 width, u16 height) {
    const u32 tileW = (width + 3) / 4;
    const u32 tileH = (height + 3) / 4;

    u32 srcIdx = 0;
    for (u32 ty = 0; ty < tileH; ty++) {
        for (u32 tx = 0; tx < tileW; tx++) {
            for (u32 py = 0; py < 4; py++) {
                for (u32 px = 0; px < 4; px++) {
                    u16 color = rainfall::texture::readBE16(src + srcIdx);
                    srcIdx += 2;

                    u32 dstX = tx * 4 + px;
                    u32 dstY = ty * 4 + py;

                    if (dstX < width && dstY < height) {
                        u32 dstIdx = (dstY * width + dstX) * 4;
                        decodeRGB5A3Color(color,
                            &dst[dstIdx + 0], &dst[dstIdx + 1],
                            &dst[dstIdx + 2], &dst[dstIdx + 3]);
                    }
                }
            }
        }
    }
}

void decodeRGBA8(const u8* src, u8* dst, u16 width, u16 height) {
    const u32 tileW = (width + 3) / 4;
    const u32 tileH = (height + 3) / 4;

    u32 srcIdx = 0;
    for (u32 ty = 0; ty < tileH; ty++) {
        for (u32 tx = 0; tx < tileW; tx++) {
            u8 ar[4][4][2];
            for (u32 py = 0; py < 4; py++) {
                for (u32 px = 0; px < 4; px++) {
                    ar[py][px][0] = src[srcIdx++];
                    ar[py][px][1] = src[srcIdx++];
                }
            }

            for (u32 py = 0; py < 4; py++) {
                for (u32 px = 0; px < 4; px++) {
                    u8 g = src[srcIdx++];
                    u8 b = src[srcIdx++];

                    u32 dstX = tx * 4 + px;
                    u32 dstY = ty * 4 + py;

                    if (dstX < width && dstY < height) {
                        u32 dstIdx = (dstY * width + dstX) * 4;
                        dst[dstIdx + 0] = ar[py][px][1];
                        dst[dstIdx + 1] = g;
                        dst[dstIdx + 2] = b;
                        dst[dstIdx + 3] = ar[py][px][0];
                    }
                }
            }
        }
    }
}

static void decodeCMPRBlock(const u8* src, u8* dst, u32 dstStride, u32 dstX, u32 dstY, u32 maxW, u32 maxH) {
    u16 c0 = rainfall::texture::readBE16(src);
    u16 c1 = rainfall::texture::readBE16(src + 2);

    u8 palette[4][4];
    palette[0][0] = rainfall::texture::expand5to8((c0 >> 11) & 0x1F);
    palette[0][1] = rainfall::texture::expand6to8((c0 >> 5) & 0x3F);
    palette[0][2] = rainfall::texture::expand5to8(c0 & 0x1F);
    palette[0][3] = 255;

    palette[1][0] = rainfall::texture::expand5to8((c1 >> 11) & 0x1F);
    palette[1][1] = rainfall::texture::expand6to8((c1 >> 5) & 0x3F);
    palette[1][2] = rainfall::texture::expand5to8(c1 & 0x1F);
    palette[1][3] = 255;

    if (c0 > c1) {
        palette[2][0] = (5 * palette[0][0] + 3 * palette[1][0]) >> 3;
        palette[2][1] = (5 * palette[0][1] + 3 * palette[1][1]) >> 3;
        palette[2][2] = (5 * palette[0][2] + 3 * palette[1][2]) >> 3;
        palette[2][3] = 255;
        palette[3][0] = (3 * palette[0][0] + 5 * palette[1][0]) >> 3;
        palette[3][1] = (3 * palette[0][1] + 5 * palette[1][1]) >> 3;
        palette[3][2] = (3 * palette[0][2] + 5 * palette[1][2]) >> 3;
        palette[3][3] = 255;
    } else {
        palette[2][0] = (palette[0][0] + palette[1][0]) / 2;
        palette[2][1] = (palette[0][1] + palette[1][1]) / 2;
        palette[2][2] = (palette[0][2] + palette[1][2]) / 2;
        palette[2][3] = 255;
        palette[3][0] = palette[2][0];
        palette[3][1] = palette[2][1];
        palette[3][2] = palette[2][2];
        palette[3][3] = 0;
    }

    for (int py = 0; py < 4; py++) {
        if (dstY + py >= maxH) continue;
        u8 rowByte = src[4 + py];
        for (int px = 0; px < 4; px++) {
            if (dstX + px >= maxW) continue;
            int colorIdx = (rowByte >> (6 - px * 2)) & 0x3;

            u32 outIdx = ((dstY + py) * dstStride + (dstX + px)) * 4;
            dst[outIdx + 0] = palette[colorIdx][0];
            dst[outIdx + 1] = palette[colorIdx][1];
            dst[outIdx + 2] = palette[colorIdx][2];
            dst[outIdx + 3] = palette[colorIdx][3];
        }
    }
}

void decodeCMPR(const u8* src, u8* dst, u16 width, u16 height) {
    const u32 blockW = (width + 7) / 8;
    const u32 blockH = (height + 7) / 8;

    u32 srcIdx = 0;
    for (u32 by = 0; by < blockH; by++) {
        for (u32 bx = 0; bx < blockW; bx++) {
            for (int sy = 0; sy < 2; sy++) {
                for (int sx = 0; sx < 2; sx++) {
                    u32 dstX = bx * 8 + sx * 4;
                    u32 dstY = by * 8 + sy * 4;

                    if (dstX < width && dstY < height) {
                        decodeCMPRBlock(src + srcIdx, dst, width, dstX, dstY, width, height);
                    }
                    srcIdx += 8;
                }
            }
        }
    }
}

void decodePaletteIA8(const u8* src, u8* dst, u16 count) {
    for (u32 i = 0; i < count; i++) {
        u8 intensity = src[i * 2 + 1];
        u8 alpha = src[i * 2];
        dst[i * 4 + 0] = intensity;
        dst[i * 4 + 1] = intensity;
        dst[i * 4 + 2] = intensity;
        dst[i * 4 + 3] = alpha;
    }
}

void decodePaletteRGB565(const u8* src, u8* dst, u16 count) {
    for (u32 i = 0; i < count; i++) {
        u16 color = rainfall::texture::readBE16(src + i * 2);
        dst[i * 4 + 0] = rainfall::texture::expand5to8((color >> 11) & 0x1F);
        dst[i * 4 + 1] = rainfall::texture::expand6to8((color >> 5) & 0x3F);
        dst[i * 4 + 2] = rainfall::texture::expand5to8(color & 0x1F);
        dst[i * 4 + 3] = 255;
    }
}

void decodePaletteRGB5A3(const u8* src, u8* dst, u16 count) {
    for (u32 i = 0; i < count; i++) {
        u16 color = rainfall::texture::readBE16(src + i * 2);
        decodeRGB5A3Color(color,
            &dst[i * 4 + 0], &dst[i * 4 + 1],
            &dst[i * 4 + 2], &dst[i * 4 + 3]);
    }
}

void decodeC4(const u8* src, u8* dst, u16 width, u16 height,
              const u8* palette, u8 palFmt, u16 palEntries) {
    (void)palFmt;
    (void)palEntries;

    if (!palette) {
        memset(dst, 128, width * height * 4);
        return;
    }

    const u8* palRGBA = palette;

    const u32 tileW = (width + 7) / 8;
    const u32 tileH = (height + 7) / 8;

    u32 srcIdx = 0;
    for (u32 ty = 0; ty < tileH; ty++) {
        for (u32 tx = 0; tx < tileW; tx++) {
            for (u32 py = 0; py < 8; py++) {
                for (u32 px = 0; px < 8; px += 2) {
                    u8 byte = src[srcIdx++];
                    u8 idx0 = (byte >> 4) & 0x0F;
                    u8 idx1 = byte & 0x0F;

                    u32 dstX0 = tx * 8 + px;
                    u32 dstX1 = tx * 8 + px + 1;
                    u32 dstY = ty * 8 + py;

                    if (dstX0 < width && dstY < height) {
                        u32 dstIdx = (dstY * width + dstX0) * 4;
                        *(u32*)(dst + dstIdx) = *(const u32*)(palRGBA + idx0 * 4);
                    }
                    if (dstX1 < width && dstY < height) {
                        u32 dstIdx = (dstY * width + dstX1) * 4;
                        *(u32*)(dst + dstIdx) = *(const u32*)(palRGBA + idx1 * 4);
                    }
                }
            }
        }
    }
}

void decodeC8(const u8* src, u8* dst, u16 width, u16 height,
              const u8* palette, u8 palFmt, u16 palEntries) {
    (void)palFmt;
    (void)palEntries;

    if (!palette) {
        memset(dst, 128, width * height * 4);
        return;
    }

    const u8* palRGBA = palette;

    const u32 tileW = (width + 7) / 8;
    const u32 tileH = (height + 3) / 4;
    const u32 srcSize = (u32)width * height;

    u32 srcIdx = 0;
    for (u32 ty = 0; ty < tileH; ty++) {
        for (u32 tx = 0; tx < tileW; tx++) {
            for (u32 py = 0; py < 4; py++) {
                for (u32 px = 0; px < 8; px++) {
                    u8 idx = (srcIdx < srcSize) ? src[srcIdx] : 0;
                    srcIdx++;

                    u32 dstX = tx * 8 + px;
                    u32 dstY = ty * 4 + py;

                    if (dstX < width && dstY < height) {
                        u32 dstIdx = (dstY * width + dstX) * 4;
                        *(u32*)(dst + dstIdx) = *(const u32*)(palRGBA + idx * 4);
                    }
                }
            }
        }
    }
}

void decodeC14X2(const u8* src, u8* dst, u16 width, u16 height,
                 const u8* palette, u8 palFmt, u16 palEntries) {
    (void)palFmt;

    if (!palette) {
        memset(dst, 128, width * height * 4);
        return;
    }

    const u8* palRGBA = palette;
    u16 maxEntries = palEntries < 16384 ? palEntries : 16384;

    const u32 tileW = (width + 3) / 4;
    const u32 tileH = (height + 3) / 4;

    u32 srcIdx = 0;
    for (u32 ty = 0; ty < tileH; ty++) {
        for (u32 tx = 0; tx < tileW; tx++) {
            for (u32 py = 0; py < 4; py++) {
                for (u32 px = 0; px < 4; px++) {
                    u16 idx = rainfall::texture::readBE16(src + srcIdx) & 0x3FFF;
                    srcIdx += 2;

                    u32 dstX = tx * 4 + px;
                    u32 dstY = ty * 4 + py;

                    if (dstX < width && dstY < height) {
                        u32 dstIdx = (dstY * width + dstX) * 4;
                        if (idx < maxEntries) {
                            *(u32*)(dst + dstIdx) = *(const u32*)(palRGBA + idx * 4);
                        } else {
                            dst[dstIdx + 0] = 0;
                            dst[dstIdx + 1] = 0;
                            dst[dstIdx + 2] = 0;
                            dst[dstIdx + 3] = 0;
                        }
                    }
                }
            }
        }
    }
}

bool decodeTexture(const u8* src, u8* dst, u16 width, u16 height,
                   u8 format, const u8* palette, u8 palFmt, u16 palEntries) {
    if (!src || !dst || width == 0 || height == 0 || width > 4096 || height > 4096) {
        rainfall::logging::error("texture", "decodeTexture: invalid params src=%p dst=%p w=%u h=%u fmt=%u",
                 (const void*)src, (void*)dst, width, height, format);
        return false;
    }

    switch (format) {
        case GX_TF_I4:
            decodeI4(src, dst, width, height);
            return true;
        case GX_TF_I8:
            decodeI8(src, dst, width, height);
            return true;
        case GX_TF_IA4:
            decodeIA4(src, dst, width, height);
            return true;
        case GX_TF_IA8:
            decodeIA8(src, dst, width, height);
            return true;
        case GX_TF_RGB565:
            decodeRGB565(src, dst, width, height);
            return true;
        case GX_TF_RGB5A3:
            decodeRGB5A3(src, dst, width, height);
            return true;
        case GX_TF_RGBA8:
            decodeRGBA8(src, dst, width, height);
            return true;
        case GX_TF_CMPR:
            decodeCMPR(src, dst, width, height);
            return true;
        case GX_TF_C4:
            decodeC4(src, dst, width, height, palette, palFmt, palEntries);
            return true;
        case GX_TF_C8:
            decodeC8(src, dst, width, height, palette, palFmt, palEntries);
            return true;
        case GX_TF_C14X2:
            decodeC14X2(src, dst, width, height, palette, palFmt, palEntries);
            return true;
        case GX_TF_Z8:
            decodeI8(src, dst, width, height);
            return true;
        case GX_TF_Z16:
            decodeIA8(src, dst, width, height);
            return true;
        case GX_TF_Z24X8:
            decodeRGBA8(src, dst, width, height);
            return true;
        default:
            memset(dst, 0, width * height * 4);
            return false;
    }
}

static u32 mipBlockBytes(u8 format) {
    switch (format) {
        case GX_TF_I4:    return 32;
        case GX_TF_I8:
        case GX_TF_Z8:    return 32;
        case GX_TF_IA4:   return 32;
        case GX_TF_IA8:
        case GX_TF_Z16:   return 32;
        case GX_TF_RGB565: return 32;
        case GX_TF_RGB5A3: return 32;
        case GX_TF_RGBA8:
        case GX_TF_Z24X8: return 64;
        case GX_TF_CMPR:  return 32;
        case GX_TF_C4:    return 32;
        case GX_TF_C8:    return 32;
        case GX_TF_C14X2: return 32;
        default:          return 32;
    }
}

u32 getMipByteSize(u8 format, u16 width, u16 height) {
    if (width == 0 || height == 0) return 0;
    u32 blockW = 4, blockH = 4;
    switch (format) {
        case GX_TF_I4:
        case GX_TF_C4:
        case GX_TF_CMPR: blockW = 8; blockH = 8; break;
        case GX_TF_I8:
        case GX_TF_Z8:
        case GX_TF_IA4:
        case GX_TF_C8:   blockW = 8; blockH = 4; break;
        default:         blockW = 4; blockH = 4; break;
    }
    u32 blocksX = (width + blockW - 1) / blockW;
    u32 blocksY = (height + blockH - 1) / blockH;
    return blocksX * blocksY * mipBlockBytes(format);
}

u32 getMipByteOffset(u8 format, u16 baseW, u16 baseH, int mipLevel) {
    u32 offset = 0;
    for (int m = 0; m < mipLevel; m++) {
        u16 w = baseW >> m;
        u16 h = baseH >> m;
        if (w < 1) w = 1;
        if (h < 1) h = 1;
        offset += getMipByteSize(format, w, h);
    }
    return offset;
}

void getTexBlockSize(u8 format, u32* blockW, u32* blockH) {
    switch (format) {
        case GX_TF_I4:
        case GX_TF_C4:
        case GX_TF_CMPR:
            *blockW = 8; *blockH = 8;
            break;
        case GX_TF_I8:
        case GX_TF_Z8:
        case GX_TF_IA4:
        case GX_TF_C8:
            *blockW = 8; *blockH = 4;
            break;
        case GX_TF_IA8:
        case GX_TF_Z16:
        case GX_TF_RGB565:
        case GX_TF_RGB5A3:
        case GX_TF_RGBA8:
        case GX_TF_Z24X8:
        case GX_TF_C14X2:
            *blockW = 4; *blockH = 4;
            break;
        default:
            *blockW = 4; *blockH = 4;
            break;
    }
}

u32 getTexBytesPerPixel(u8 format) {
    return 4;
}

bool isTexFormatPaletted(u8 format) {
    return format == GX_TF_C4 || format == GX_TF_C8 || format == GX_TF_C14X2;
}

}
