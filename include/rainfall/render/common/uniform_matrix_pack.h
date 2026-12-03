#pragma once

#include "rainfall/render/gpu/gpu.h"

#include <cstddef>
#include <cstring>


namespace rainfall::uniforms {
static inline void transposeMat4(float dst[16], const float src[16]) {
    for (int c = 0; c < 4; c++) {
        for (int r = 0; r < 4; r++) {
            dst[c * 4 + r] = src[r * 4 + c];
        }
    }
}

static inline void packDrawVtxUniformsColumnMajor(rainfall::gpu::DrawVtxUniforms* dst,
                                                    const rainfall::gpu::DrawVtxUniforms* src) {
    rainfall::uniforms::transposeMat4(dst->modelView, src->modelView);
#if RF_GPU_MOTION_VECTORS
    rainfall::uniforms::transposeMat4(dst->prevModelView, src->prevModelView);
#endif
    memcpy(dst->normalMtx, src->normalMtx, sizeof(dst->normalMtx));
}

static inline void packStateVtxUniformsColumnMajor(rainfall::gpu::StateVtxUniforms* dst,
                                                     const rainfall::gpu::StateVtxUniforms* src) {
    rainfall::uniforms::transposeMat4(dst->projection, src->projection);
    for (int i = 0; i < 10; i++) {
        rainfall::uniforms::transposeMat4(dst->texMtx[i], src->texMtx[i]);
        rainfall::uniforms::transposeMat4(dst->ptTexMtx[i], src->ptTexMtx[i]);
    }
    memcpy(dst->lights, src->lights,
           sizeof(rainfall::gpu::StateVtxUniforms) - offsetof(rainfall::gpu::StateVtxUniforms, lights));
}

static inline void packBoneVtxUniformsColumnMajor(rainfall::gpu::BoneVtxUniforms* dst,
                                                    const rainfall::gpu::BoneVtxUniforms* src) {
    for (int i = 0; i < rainfall::gpu::kMaxBoneMatrices; i++) {
        rainfall::uniforms::transposeMat4(dst->boneMtx[i], src->boneMtx[i]);
#if RF_GPU_MOTION_VECTORS
        rainfall::uniforms::transposeMat4(dst->prevBoneMtx[i], src->prevBoneMtx[i]);
#endif
    }
#if RF_GPU_MOTION_VECTORS
    rainfall::uniforms::transposeMat4(dst->prevProjection, src->prevProjection);
#endif
    dst->hasBones = src->hasBones;
    dst->_pad[0] = src->_pad[0];
    dst->_pad[1] = src->_pad[1];
    dst->_pad[2] = src->_pad[2];
    memcpy(dst->boneNrmMtx, src->boneNrmMtx, sizeof(dst->boneNrmMtx));
}
} // namespace rainfall::uniforms


