#include "rainfall/render/common/efb_poke_z.h"

#include <cstdlib>
#include <cstring>

namespace rainfall::render::efb {
namespace {

constexpr u32 kZ24Mask = 0x00FFFFFFu;
constexpr u32 kFarZ24 = 0x00FFFFFFu;
constexpr u32 kPixelCount = (u32)kPokeZWidth * (u32)kPokeZHeight;

u32* s_depth = nullptr;
u8* s_poked = nullptr;
bool s_compareEnable = true;
GXCompare s_compareFunc = GX_ALWAYS;
bool s_updateEnable = true;
bool s_dirty = false;
bool s_written = false;
u16 s_dirtyX0 = 0, s_dirtyY0 = 0, s_dirtyX1 = 0, s_dirtyY1 = 0;

bool compareZ(u32 src, u32 dst, GXCompare func) {
    switch (func) {
    case GX_NEVER:   return false;
    case GX_LESS:    return src < dst;
    case GX_EQUAL:   return src == dst;
    case GX_LEQUAL:  return src <= dst;
    case GX_GREATER: return src > dst;
    case GX_NEQUAL:  return src != dst;
    case GX_GEQUAL:  return src >= dst;
    case GX_ALWAYS:  return true;
    default:         return true;
    }
}

void expandDirty(u16 x, u16 y) {
    if (!s_dirty) {
        s_dirty = true;
        s_dirtyX0 = s_dirtyX1 = x;
        s_dirtyY0 = s_dirtyY1 = y;
        return;
    }
    if (x < s_dirtyX0) s_dirtyX0 = x;
    if (x > s_dirtyX1) s_dirtyX1 = x;
    if (y < s_dirtyY0) s_dirtyY0 = y;
    if (y > s_dirtyY1) s_dirtyY1 = y;
}

} // namespace

void pokeZInit() {
    if (s_depth)
        return;
    s_depth = (u32*)malloc(kPixelCount * sizeof(u32));
    s_poked = (u8*)malloc(kPixelCount);
    if (!s_depth || !s_poked) {
        free(s_depth);
        free(s_poked);
        s_depth = nullptr;
        s_poked = nullptr;
        return;
    }
    s_written = true;
    pokeZOnDepthClear();
    s_compareEnable = true;
    s_compareFunc = GX_ALWAYS;
    s_updateEnable = true;
}

void pokeZShutdown() {
    free(s_depth);
    free(s_poked);
    s_depth = nullptr;
    s_poked = nullptr;
    s_dirty = false;
    s_written = false;
}

void pokeZOnDepthClear() {
    if (!s_depth || !s_poked || !s_written)
        return;
    for (u32 i = 0; i < kPixelCount; i++)
        s_depth[i] = kFarZ24;
    memset(s_poked, 0, kPixelCount);
    s_dirty = false;
    s_written = false;
}

void pokeZMode(GXBool compare_enable, GXCompare func, GXBool update_enable) {
    s_compareEnable = compare_enable != GX_FALSE;
    s_compareFunc = func;
    s_updateEnable = update_enable != GX_FALSE;
}

void pokeZ(u16 x, u16 y, u32 z) {
    if (!s_depth || x >= kPokeZWidth || y >= kPokeZHeight)
        return;
    if (!s_compareEnable)
        return;

    const u32 z24 = z & kZ24Mask;
    const u32 index = (u32)y * kPokeZWidth + x;
    if (!compareZ(z24, s_depth[index], s_compareFunc))
        return;
    if (!s_updateEnable)
        return;

    s_depth[index] = z24;
    s_poked[index] = 1;
    s_written = true;
    expandDirty(x, y);
}

bool pokeZTryPeek(u16 x, u16 y, u32* outZ) {
    if (!s_depth || !s_poked || !outZ)
        return false;
    if (x >= kPokeZWidth || y >= kPokeZHeight)
        return false;
    const u32 index = (u32)y * kPokeZWidth + x;
    if (!s_poked[index])
        return false;
    *outZ = s_depth[index];
    return true;
}

bool pokeZGetDirtyRect(PokeZDirtyRect* outRect) {
    if (!s_dirty || !s_depth || !outRect)
        return false;
    outRect->x = s_dirtyX0;
    outRect->y = s_dirtyY0;
    outRect->w = (u16)(s_dirtyX1 - s_dirtyX0 + 1);
    outRect->h = (u16)(s_dirtyY1 - s_dirtyY0 + 1);
    return true;
}

bool pokeZTakeDirty(PokeZDirtyRect* outRect, u32* outZ24, u32 outCapacity) {
    if (!s_dirty || !s_depth || !outRect || !outZ24)
        return false;

    const u32 width = (u32)(s_dirtyX1 - s_dirtyX0 + 1);
    const u32 height = (u32)(s_dirtyY1 - s_dirtyY0 + 1);
    if (width * height > outCapacity)
        return false;

    outRect->x = s_dirtyX0;
    outRect->y = s_dirtyY0;
    outRect->w = (u16)width;
    outRect->h = (u16)height;

    u32* dst = outZ24;
    for (u32 y = s_dirtyY0; y <= s_dirtyY1; y++) {
        const u32* row = s_depth + y * kPokeZWidth + s_dirtyX0;
        memcpy(dst, row, width * sizeof(u32));
        dst += width;
    }
    s_dirty = false;
    return true;
}

} // namespace rainfall::render::efb
