#include "cafe/gx2/GX2Surface.h"
#include "cafe/gx2/GX2AddrLib.h"

#include <cstring>
#include <utility>

namespace Cafe {
namespace GX2 {

namespace {

u32 bitsPerElement(u32 format) {
    switch (format) {
        case GX2_SURFACE_FORMAT_R8:
        case GX2_SURFACE_FORMAT_R4_G4: return 8;
        case GX2_SURFACE_FORMAT_R8_G8:
        case GX2_SURFACE_FORMAT_R5_G6_B5: return 16;
        case GX2_SURFACE_FORMAT_R8_G8_B8_A8: return 32;
        case GX2_SURFACE_FORMAT_BC1: return 64;
        default: return 0;
    }
}

void expand565(u16 c, u8* out) {
    const u32 r = (c >> 11) & 31, g = (c >> 5) & 63, b = c & 31;
    out[0] = u8((r * 527 + 23) >> 6);
    out[1] = u8((g * 259 + 33) >> 6);
    out[2] = u8((b * 527 + 23) >> 6);
}

void decodeBc1Block(const u8* block, u8* rgba, u32 stride) {
    const u16 c0 = block[0] | (block[1] << 8);
    const u16 c1 = block[2] | (block[3] << 8);

    u8 palette[4][4];
    expand565(c0, palette[0]);
    expand565(c1, palette[1]);
    for (int i = 0; i < 4; i++) palette[i][3] = 255;

    for (int i = 0; i < 3; i++) {
        if (c0 > c1) {
            palette[2][i] = u8((2 * palette[0][i] + palette[1][i]) / 3);
            palette[3][i] = u8((palette[0][i] + 2 * palette[1][i]) / 3);
        } else {
            palette[2][i] = u8((palette[0][i] + palette[1][i]) / 2);
            palette[3][i] = 0;
        }
    }
    if (c0 <= c1) palette[3][3] = 0;

    const u32 bits = block[4] | (block[5] << 8) | (block[6] << 16) | (u32(block[7]) << 24);
    for (u32 y = 0; y < 4; y++) {
        for (u32 x = 0; x < 4; x++) {
            std::memcpy(rgba + y * stride + x * 4, palette[(bits >> (2 * (y * 4 + x))) & 3], 4);
        }
    }
}

void decodeElement(u32 format, const u8* e, u8* out) {
    switch (format) {
        case GX2_SURFACE_FORMAT_R8:
            out[0] = e[0];
            out[1] = out[2] = 0;
            out[3] = 255;
            break;
        case GX2_SURFACE_FORMAT_R4_G4:
            out[0] = u8((e[0] & 15) * 17);
            out[1] = u8((e[0] >> 4) * 17);
            out[2] = 0;
            out[3] = 255;
            break;
        case GX2_SURFACE_FORMAT_R8_G8:
            out[0] = e[0];
            out[1] = e[1];
            out[2] = 0;
            out[3] = 255;
            break;
        case GX2_SURFACE_FORMAT_R5_G6_B5:
            expand565(u16(e[1] << 8 | e[0]), out);
            std::swap(out[0], out[2]);
            out[3] = 255;
            break;
        default:
            std::memcpy(out, e, 4);
            break;
    }
}

void applyComponentMap(u32 map, u8* px) {
    const u8 native[4] = {px[0], px[1], px[2], px[3]};
    for (int i = 0; i < 4; i++) {
        const u32 select = (map >> (24 - 8 * i)) & 0xFF;
        px[i] = select < 4 ? native[select] : (select == 4 ? 0 : 255);
    }
}

}

u32 surfaceByteSize(const void* surface) {
    if (!surface) return 0;
    SurfaceDesc desc;
    std::memcpy(&desc, surface, sizeof(desc));
    return u32(sizeof(SurfaceDesc)) + desc.imageSize;
}

u32 surfaceMinByteSize(u16 width, u16 height) {
    return u32(sizeof(SurfaceDesc)) + u32(width) * height / 2;
}

bool decodeSurface(const void* surface, u8* rgba, u16 width, u16 height) {
    SurfaceDesc desc;
    std::memcpy(&desc, surface, sizeof(desc));
    if (desc.width != width || desc.height != height) return false;

    const u32 bpp = bitsPerElement(desc.format);
    if (bpp == 0) return false;

    const u8* image = surfaceImage(surface);
    const bool compressed = desc.format == GX2_SURFACE_FORMAT_BC1;
    const u32 bytes = bpp / 8;
    const u32 blocksW = compressed ? (width + 3) / 4 : width;
    const u32 blocksH = compressed ? (height + 3) / 4 : height;
    const u32 pitch = desc.pitch;

    for (u32 by = 0; by < blocksH; by++) {
        for (u32 bx = 0; bx < blocksW; bx++) {
            const u64 offset = surfaceElementOffset(bx, by, bpp, pitch, blocksH,
                                                    desc.tileMode, desc.swizzle);
            if (offset + bytes > desc.imageSize) return false;
            const u8* element = image + offset;

            if (!compressed) {
                u8* px = rgba + (size_t(by) * width + bx) * 4;
                decodeElement(desc.format, element, px);
                applyComponentMap(desc.componentMap, px);
                continue;
            }

            u8 block[4 * 16];
            decodeBc1Block(element, block, 16);
            for (u32 y = 0; y < 4 && by * 4 + y < height; y++) {
                for (u32 x = 0; x < 4 && bx * 4 + x < width; x++) {
                    u8* px = rgba + (size_t(by * 4 + y) * width + bx * 4 + x) * 4;
                    std::memcpy(px, block + y * 16 + x * 4, 4);
                    applyComponentMap(desc.componentMap, px);
                }
            }
        }
    }
    return true;
}

}
}
