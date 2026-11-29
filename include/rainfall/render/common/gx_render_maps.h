#pragma once

#include "dolphin/types.h"

#ifdef __cplusplus
extern "C" {
#endif

namespace rainfall::gpu {
enum class BlendFactor {
    Zero = 0,
    One,
    SrcColor,
    InvSrcColor,
    DstColor,
    InvDstColor,
    SrcAlpha,
    InvSrcAlpha,
    DstAlpha,
    InvDstAlpha,
};
} // namespace rainfall::gpu

}

namespace rainfall::gx {
static inline gpu::BlendFactor resolveBlendFactor(u8 gxFactor, int isSrcFactor) {
    switch (gxFactor) {
    case 0:
        return gpu::BlendFactor::Zero;
    case 1:
        return gpu::BlendFactor::One;
    case 2:
        return isSrcFactor ? gpu::BlendFactor::DstColor : gpu::BlendFactor::SrcColor;
    case 3:
        return isSrcFactor ? gpu::BlendFactor::InvDstColor : gpu::BlendFactor::InvSrcColor;
    case 4:
        return gpu::BlendFactor::SrcAlpha;
    case 5:
        return gpu::BlendFactor::InvSrcAlpha;
    case 6:
        return gpu::BlendFactor::DstAlpha;
    case 7:
        return gpu::BlendFactor::InvDstAlpha;
    default:
        return gpu::BlendFactor::One;
    }
}
} // namespace rainfall::gx

extern "C" {


namespace rainfall::gpu {
enum class CompareOp {
    Never = 0,
    Less,
    Equal,
    Lequal,
    Greater,
    Nequal,
    Gequal,
    Always,
};
} // namespace rainfall::gpu

}

namespace rainfall::gx {
static inline gpu::CompareOp resolveCompareOp(u8 gxFunc) {
    switch (gxFunc) {
    case 0:
        return gpu::CompareOp::Never;
    case 1:
        return gpu::CompareOp::Less;
    case 2:
        return gpu::CompareOp::Equal;
    case 3:
        return gpu::CompareOp::Lequal;
    case 4:
        return gpu::CompareOp::Greater;
    case 5:
        return gpu::CompareOp::Nequal;
    case 6:
        return gpu::CompareOp::Gequal;
    case 7:
        return gpu::CompareOp::Always;
    default:
        return gpu::CompareOp::Lequal;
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


namespace rainfall::gpu {
enum class WrapMode {
    Clamp = 0,
    Repeat = 1,
    Mirror = 2,
};
} // namespace rainfall::gpu

}

namespace rainfall::gx {
static inline gpu::WrapMode resolveWrap(u8 gxWrap) {
    switch (gxWrap) {
    case 0:
        return gpu::WrapMode::Clamp;
    case 1:
        return gpu::WrapMode::Repeat;
    case 2:
        return gpu::WrapMode::Mirror;
    default:
        return gpu::WrapMode::Repeat;
    }
}

static inline int filterIsNearest(u8 gxFilter) {
    return gxFilter == 0 ? 1 : 0;
}
} // namespace rainfall::gx

extern "C" {


namespace rainfall::gpu {
enum class PrimType {
    Triangles = 0,
    Tristrip,
    Lines,
    Linestrip,
    Points,
};
} // namespace rainfall::gpu

}

namespace rainfall::gx {
static inline gpu::PrimType resolvePrim(u8 primType) {
    switch (primType) {
    case 0:
        return gpu::PrimType::Triangles;
    case 1:
        return gpu::PrimType::Tristrip;
    case 2:
        return gpu::PrimType::Lines;
    case 3:
        return gpu::PrimType::Linestrip;
    case 4:
        return gpu::PrimType::Points;
    default:
        return gpu::PrimType::Triangles;
    }
}
} // namespace rainfall::gx
