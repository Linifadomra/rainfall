#pragma once

#include "rainfall/render/gpu/gpu.h"

#include <stddef.h>
#include <string.h>

#ifdef __cplusplus
extern "C" {
#endif

static inline void rfTransposeMat4(float dst[16], const float src[16]) {
    for (int c = 0; c < 4; c++) {
        for (int r = 0; r < 4; r++) {
            dst[c * 4 + r] = src[r * 4 + c];
        }
    }
}

static inline void rfPackDrawVtxUniformsColumnMajor(RFGPUDrawVtxUniforms* dst,
                                                    const RFGPUDrawVtxUniforms* src) {
    rfTransposeMat4(dst->modelView, src->modelView);
#if RF_GPU_MOTION_VECTORS
    rfTransposeMat4(dst->prevModelView, src->prevModelView);
#endif
    memcpy(dst->normalMtx, src->normalMtx, sizeof(dst->normalMtx));
}

static inline void rfPackStateVtxUniformsColumnMajor(RFGPUStateVtxUniforms* dst,
                                                     const RFGPUStateVtxUniforms* src) {
    rfTransposeMat4(dst->projection, src->projection);
    for (int i = 0; i < 10; i++) {
        rfTransposeMat4(dst->texMtx[i], src->texMtx[i]);
        rfTransposeMat4(dst->ptTexMtx[i], src->ptTexMtx[i]);
    }
    memcpy(dst->lights, src->lights,
           sizeof(RFGPUStateVtxUniforms) - offsetof(RFGPUStateVtxUniforms, lights));
}

static inline void rfPackBoneVtxUniformsColumnMajor(RFGPUBoneVtxUniforms* dst,
                                                    const RFGPUBoneVtxUniforms* src) {
    for (int i = 0; i < RF_GPU_MAX_BONE_MATRICES; i++) {
        rfTransposeMat4(dst->boneMtx[i], src->boneMtx[i]);
#if RF_GPU_MOTION_VECTORS
        rfTransposeMat4(dst->prevBoneMtx[i], src->prevBoneMtx[i]);
#endif
    }
#if RF_GPU_MOTION_VECTORS
    rfTransposeMat4(dst->prevProjection, src->prevProjection);
#endif
    dst->hasBones = src->hasBones;
    dst->_pad[0] = src->_pad[0];
    dst->_pad[1] = src->_pad[1];
    dst->_pad[2] = src->_pad[2];
    memcpy(dst->boneNrmMtx, src->boneNrmMtx, sizeof(dst->boneNrmMtx));
}

#ifdef __cplusplus
}
#endif
