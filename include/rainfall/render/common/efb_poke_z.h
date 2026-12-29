#pragma once

#include "dolphin/types.h"
#include "dolphin/gx/GXEnum.h"

namespace rainfall::render::efb {

constexpr u16 kPokeZWidth = 640;
constexpr u16 kPokeZHeight = 528;

struct PokeZDirtyRect {
    u16 x, y, w, h;
};

void pokeZInit();
void pokeZShutdown();
void pokeZOnDepthClear();

void pokeZMode(GXBool compare_enable, GXCompare func, GXBool update_enable);
void pokeZ(u16 x, u16 y, u32 z);
bool pokeZTryPeek(u16 x, u16 y, u32* outZ);

bool pokeZGetDirtyRect(PokeZDirtyRect* outRect);
bool pokeZTakeDirty(PokeZDirtyRect* outRect, u32* outZ24, u32 outCapacity);

inline float gxZ24ToReversedDepth(u32 z24) {
    return 1.0f - (float)(z24 & 0x00FFFFFFu) * (1.0f / 16777215.0f);
}

} // namespace rainfall::render::efb
