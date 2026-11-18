#pragma once

#include "dolphin/types.h"
#include "dolphin/gx/GXEnum.h"

namespace rainfall::render::efb {

constexpr u16 kPokeZWidth = 640;
constexpr u16 kPokeZHeight = 528;

#define RF_EFB_POKE_Z_WIDTH  640
#define RF_EFB_POKE_Z_HEIGHT 528

struct PokeZDirtyRect {
    u16 x, y, w, h;
};
using RFEfbPokeZDirtyRect = PokeZDirtyRect;

void pokeZInit();
void pokeZShutdown();
void pokeZOnDepthClear();

void pokeZMode(GXBool compare_enable, GXCompare func, GXBool update_enable);
void pokeZ(u16 x, u16 y, u32 z);
bool pokeZTryPeek(u16 x, u16 y, u32* outZ);

bool pokeZTakeDirty(PokeZDirtyRect* outRect, u32* outZ24, u32 outCapacity);

inline float gxZ24ToReversedDepth(u32 z24) {
    return 1.0f - (float)(z24 & 0x00FFFFFFu) * (1.0f / 16777215.0f);
}

inline void rfEfbPokeZInit() { pokeZInit(); }
inline void rfEfbPokeZShutdown() { pokeZShutdown(); }
inline void rfEfbPokeZOnDepthClear() { pokeZOnDepthClear(); }
inline void rfEfbPokeZMode(GXBool compare_enable, GXCompare func, GXBool update_enable) {
    pokeZMode(compare_enable, func, update_enable);
}
inline void rfEfbPokeZ(u16 x, u16 y, u32 z) { pokeZ(x, y, z); }
inline bool rfEfbPokeZTryPeek(u16 x, u16 y, u32* outZ) { return pokeZTryPeek(x, y, outZ); }
inline bool rfEfbPokeZTakeDirty(PokeZDirtyRect* outRect, u32* outZ24, u32 outCapacity) {
    return pokeZTakeDirty(outRect, outZ24, outCapacity);
}
inline float rfGxZ24ToReversedDepth(u32 z24) { return gxZ24ToReversedDepth(z24); }

} // namespace rainfall::render::efb

using namespace rainfall::render::efb;
