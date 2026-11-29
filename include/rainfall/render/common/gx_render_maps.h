#pragma once

#include "dolphin/types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum RFGpuBlendFactor {
    RF_GPU_BLEND_ZERO = 0,
    RF_GPU_BLEND_ONE,
    RF_GPU_BLEND_SRC_COLOR,
    RF_GPU_BLEND_INV_SRC_COLOR,
    RF_GPU_BLEND_DST_COLOR,
    RF_GPU_BLEND_INV_DST_COLOR,
    RF_GPU_BLEND_SRC_ALPHA,
    RF_GPU_BLEND_INV_SRC_ALPHA,
    RF_GPU_BLEND_DST_ALPHA,
    RF_GPU_BLEND_INV_DST_ALPHA,
} RFGpuBlendFactor;

}

namespace rainfall::gx {
static inline RFGpuBlendFactor resolveBlendFactor(u8 gxFactor, int isSrcFactor) {
    switch (gxFactor) {
    case 0:
        return RF_GPU_BLEND_ZERO;
    case 1:
        return RF_GPU_BLEND_ONE;
    case 2:
        return isSrcFactor ? RF_GPU_BLEND_DST_COLOR : RF_GPU_BLEND_SRC_COLOR;
    case 3:
        return isSrcFactor ? RF_GPU_BLEND_INV_DST_COLOR : RF_GPU_BLEND_INV_SRC_COLOR;
    case 4:
        return RF_GPU_BLEND_SRC_ALPHA;
    case 5:
        return RF_GPU_BLEND_INV_SRC_ALPHA;
    case 6:
        return RF_GPU_BLEND_DST_ALPHA;
    case 7:
        return RF_GPU_BLEND_INV_DST_ALPHA;
    default:
        return RF_GPU_BLEND_ONE;
    }
}
} // namespace rainfall::gx

extern "C" {


typedef enum RFGpuCompareOp {
    RF_GPU_COMPARE_NEVER = 0,
    RF_GPU_COMPARE_LESS,
    RF_GPU_COMPARE_EQUAL,
    RF_GPU_COMPARE_LEQUAL,
    RF_GPU_COMPARE_GREATER,
    RF_GPU_COMPARE_NEQUAL,
    RF_GPU_COMPARE_GEQUAL,
    RF_GPU_COMPARE_ALWAYS,
} RFGpuCompareOp;

}

namespace rainfall::gx {
static inline RFGpuCompareOp resolveCompareOp(u8 gxFunc) {
    switch (gxFunc) {
    case 0:
        return RF_GPU_COMPARE_NEVER;
    case 1:
        return RF_GPU_COMPARE_LESS;
    case 2:
        return RF_GPU_COMPARE_EQUAL;
    case 3:
        return RF_GPU_COMPARE_LEQUAL;
    case 4:
        return RF_GPU_COMPARE_GREATER;
    case 5:
        return RF_GPU_COMPARE_NEQUAL;
    case 6:
        return RF_GPU_COMPARE_GEQUAL;
    case 7:
        return RF_GPU_COMPARE_ALWAYS;
    default:
        return RF_GPU_COMPARE_LEQUAL;
    }
}
} // namespace rainfall::gx

extern "C" {


namespace rainfall::gx {
struct CullState {
    int enabled;
    int cullFront;
};
} // namespace rainfall::gx

}

namespace rainfall::gx {
static inline CullState resolveCull(u8 gxCull) {
    CullState s;
    switch (gxCull) {
    case 1:
        s.enabled = 1;
        s.cullFront = 1;
        break;
    case 2:
        s.enabled = 1;
        s.cullFront = 0;
        break;
    default:
        s.enabled = 0;
        s.cullFront = 0;
        break;
    }
    return s;
}
} // namespace rainfall::gx

extern "C" {


typedef enum RFGpuWrapMode {
    RF_GPU_WRAP_CLAMP = 0,
    RF_GPU_WRAP_REPEAT = 1,
    RF_GPU_WRAP_MIRROR = 2,
} RFGpuWrapMode;

}

namespace rainfall::gx {
static inline RFGpuWrapMode resolveWrap(u8 gxWrap) {
    switch (gxWrap) {
    case 0:
        return RF_GPU_WRAP_CLAMP;
    case 1:
        return RF_GPU_WRAP_REPEAT;
    case 2:
        return RF_GPU_WRAP_MIRROR;
    default:
        return RF_GPU_WRAP_REPEAT;
    }
}

static inline int filterIsNearest(u8 gxFilter) {
    return gxFilter == 0 ? 1 : 0;
}
} // namespace rainfall::gx

extern "C" {


typedef enum RFGpuPrimType {
    RF_GPU_PRIM_TRIANGLES = 0,
    RF_GPU_PRIM_TRISTRIP,
    RF_GPU_PRIM_LINES,
    RF_GPU_PRIM_LINESTRIP,
    RF_GPU_PRIM_POINTS,
} RFGpuPrimType;

}

namespace rainfall::gx {
static inline RFGpuPrimType resolvePrim(u8 primType) {
    switch (primType) {
    case 0:
        return RF_GPU_PRIM_TRIANGLES;
    case 1:
        return RF_GPU_PRIM_TRISTRIP;
    case 2:
        return RF_GPU_PRIM_LINES;
    case 3:
        return RF_GPU_PRIM_LINESTRIP;
    case 4:
        return RF_GPU_PRIM_POINTS;
    default:
        return RF_GPU_PRIM_TRIANGLES;
    }
}
} // namespace rainfall::gx
