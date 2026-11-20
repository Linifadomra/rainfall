#pragma once

#include "dolphin/types.h"

#include <math.h>

namespace rainfall::render::vtx {

inline u8 expand5to8(u8 v) { return (u8)((v << 3) | (v >> 2)); }
inline u8 expand6to8(u8 v) { return (u8)((v << 2) | (v >> 4)); }
inline u8 expand4to8(u8 v) { return (u8)((v << 4) | v); }

inline f32 compToFloat(s32 raw, u8 frac) {
    return (frac == 0) ? (f32)raw : ldexpf((f32)raw, -(int)frac);
}

} // namespace rainfall::render::vtx
