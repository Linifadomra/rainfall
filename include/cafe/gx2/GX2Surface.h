#ifndef _CAFE_GX2SURFACE
#define _CAFE_GX2SURFACE

#include <dolphin/types.h>

enum {
    GX_TF_GX2 = 0x62
};

namespace Cafe {
namespace GX2 {

enum SurfaceFormat {
    GX2_SURFACE_FORMAT_R8 = 0x01,
    GX2_SURFACE_FORMAT_R4_G4 = 0x02,
    GX2_SURFACE_FORMAT_R8_G8 = 0x07,
    GX2_SURFACE_FORMAT_R5_G6_B5 = 0x08,
    GX2_SURFACE_FORMAT_R8_G8_B8_A8 = 0x1A,
    GX2_SURFACE_FORMAT_BC1 = 0x31
};

struct SurfaceDesc {
    u32 width;
    u32 height;
    u32 format;
    u32 tileMode;
    u32 swizzle;
    u32 pitch;
    u32 imageSize;
    u32 componentMap;
};

inline const u8* surfaceImage(const void* surface) {
    return static_cast<const u8*>(surface) + sizeof(SurfaceDesc);
}

u32 surfaceByteSize(const void* surface);
u32 surfaceMinByteSize(u16 width, u16 height);
bool decodeSurface(const void* surface, u8* rgba, u16 width, u16 height);

}
}

#endif
