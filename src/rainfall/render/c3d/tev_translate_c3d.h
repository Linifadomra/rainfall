#pragma once

#ifndef RAINFALL_TEV_TRANSLATE_C3D_H
#define RAINFALL_TEV_TRANSLATE_C3D_H

#include "dolphin/types.h"
#include "rainfall/render/gx_internal/shader.h"
#include "rainfall/render/gpu/gpu.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RF_C3D_TEV_MAX_STAGES 6
#define RF_C3D_TEV_MAX_UNITS 3

enum RFC3DTevReport {
    RF_C3D_TEV_RPT_TRUNCATED        = 1u << 0,
    RF_C3D_TEV_RPT_INDIRECT_SKIPPED = 1u << 1,
    RF_C3D_TEV_RPT_SWAP_APPROX      = 1u << 2,
    RF_C3D_TEV_RPT_COMPARE_APPROX   = 1u << 3,
    RF_C3D_TEV_RPT_REG_APPROX       = 1u << 4,
    RF_C3D_TEV_RPT_TEXMAP_DROPPED   = 1u << 5,
    RF_C3D_TEV_RPT_KONST_CONFLICT   = 1u << 6,
    RF_C3D_TEV_RPT_DUAL_ALPHA_TEST  = 1u << 7,
    RF_C3D_TEV_RPT_COMBINE_APPROX   = 1u << 8,
    RF_C3D_TEV_RPT_TEXCOORD_DROPPED = 1u << 9,
};

enum RFC3DTevSrcKind {
    RF_C3D_SRC_PRIMARY = 0,
    RF_C3D_SRC_TEXTURE,
    RF_C3D_SRC_PREVIOUS,
    RF_C3D_SRC_PREVIOUS_BUFFER,
    RF_C3D_SRC_CONSTANT,
};

enum RFC3DTevOperand {
    RF_C3D_OPD_SRC_COLOR = 0,
    RF_C3D_OPD_OM_SRC_COLOR,
    RF_C3D_OPD_SRC_ALPHA,
    RF_C3D_OPD_OM_SRC_ALPHA,
    RF_C3D_OPD_SRC_R,
    RF_C3D_OPD_OM_SRC_R,
    RF_C3D_OPD_SRC_G,
    RF_C3D_OPD_OM_SRC_G,
    RF_C3D_OPD_SRC_B,
    RF_C3D_OPD_OM_SRC_B,
};

enum RFC3DTevFunc {
    RF_C3D_FUNC_REPLACE = 0,
    RF_C3D_FUNC_MODULATE,
    RF_C3D_FUNC_ADD,
    RF_C3D_FUNC_ADD_SIGNED,
    RF_C3D_FUNC_INTERPOLATE,
    RF_C3D_FUNC_SUBTRACT,
    RF_C3D_FUNC_MULTIPLY_ADD,
    RF_C3D_FUNC_ADD_MULTIPLY,
};

enum RFC3DTevScaleMode {
    RF_C3D_SCALE_1 = 0,
    RF_C3D_SCALE_2,
    RF_C3D_SCALE_4,
};

enum RFC3DConstKind {
    RF_C3D_CONST_NONE = 0,
    RF_C3D_CONST_KONST,
    RF_C3D_CONST_REG,
    RF_C3D_CONST_ONE,
    RF_C3D_CONST_HALF,
    RF_C3D_CONST_ZERO,
};

typedef struct RFC3DConstDesc {
    u8 kind;
    u8 sel;
} RFC3DConstDesc;

typedef struct RFC3DTevStagePlan {
    u8 srcC[3];
    u8 opC[3];
    u8 srcA[3];
    u8 opA[3];
    u8 funcC;
    u8 funcA;
    u8 scaleC;
    u8 scaleA;
    u8 texUnit;
    u8 bufUpdateRgb;
    u8 bufUpdateAlpha;
    u8 dSignedC;
    u8 dSignedA;
    u8 _pad;
    RFC3DConstDesc constColor;
    RFC3DConstDesc constAlpha;
} RFC3DTevStagePlan;

typedef struct RFC3DTevPlan {
    u8 numStages;
    u8 usesPrevBuffer;
    u8 alphaTestEnabled;
    u8 alphaTestFunc;
    u8 alphaTestRef;
    u8 _pad0;
    u16 _pad1;
    u32 reportFlags;
    u8 unitForTexMap[8];
    u8 texMapForUnit[3];
    u8 texCoordForUnit[3];
    RFC3DTevStagePlan stages[RF_C3D_TEV_MAX_STAGES];
} RFC3DTevPlan;

bool rfC3DTevTranslate(const RFShaderConfig* cfg, RFC3DTevPlan* out);

const RFC3DTevPlan* rfC3DTevPlanCacheGet(u64 shaderHash,
                                         const RFShaderConfig* cfg);

void rfC3DTevPlanCacheClear(void);

extern u8 g_rfC3DTevRegSchedule;

#ifdef __3DS__
void rfC3DTevApply(const RFC3DTevPlan* plan, const RFGPUFragUniforms* frag);
void rfC3DTevShadowInvalidate(void);
#endif

#ifdef __cplusplus
}
#endif

#endif
