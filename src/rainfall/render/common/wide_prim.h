#pragma once

#include "rainfall/render/gx_internal/state.h"

namespace rainfall {

inline u32 widenLineOutCount(u32 srcCount, bool lineList) {
    if (lineList) return (srcCount / 2) * 6;
    return (srcCount >= 2) ? (srcCount - 1) * 6 : 0;
}

inline u32 widenPointOutCount(u32 srcCount) { return srcCount * 6; }

u32 widenLines(const rainfall::gx::State& state, const u8* src, u32 srcCount, bool lineList,
                 float widthPx, u8* dst);
u32 widenPoints(const rainfall::gx::State& state, const u8* src, u32 srcCount, float sizePx, u8* dst);

} // namespace rainfall
