#include "rainfall/render/gx_internal/device.hpp"
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/backend.h"

#include <string.h>

namespace rainfall::gx {

static bool samplerIgnoresLodBias() {
    return strcmp(g_rfRenderState.backendName, "metal") == 0;
}

void Device::GetFragUniforms(RFGPUFragUniforms* frag, u32 dirty, bool dlFogCoefValid, f32 dlFogA, f32 dlFogB, f32 dlFogC) {
    if (dirty & RF_DIRTY_TEV) {
        for (int i = 0; i < 4; i++) {
            frag->tevReg[i][0] = m_submitState.tevRegs[i].r * (1.0f / 255.0f);
            frag->tevReg[i][1] = m_submitState.tevRegs[i].g * (1.0f / 255.0f);
            frag->tevReg[i][2] = m_submitState.tevRegs[i].b * (1.0f / 255.0f);
            frag->tevReg[i][3] = m_submitState.tevRegs[i].a * (1.0f / 255.0f);
        }
        for (int i = 0; i < 4; i++) {
            frag->kColor[i][0] = m_submitState.tevKColors[i].r * (1.0f / 255.0f);
            frag->kColor[i][1] = m_submitState.tevKColors[i].g * (1.0f / 255.0f);
            frag->kColor[i][2] = m_submitState.tevKColors[i].b * (1.0f / 255.0f);
            frag->kColor[i][3] = m_submitState.tevKColors[i].a * (1.0f / 255.0f);
        }
    }
    if (dirty & RF_DIRTY_LIGHTING) {
        for (int i = 0; i < 2; i++) {
            frag->matColor[i][0] = m_submitState.chanMatColor[i * 2].r * (1.0f / 255.0f);
            frag->matColor[i][1] = m_submitState.chanMatColor[i * 2].g * (1.0f / 255.0f);
            frag->matColor[i][2] = m_submitState.chanMatColor[i * 2].b * (1.0f / 255.0f);
            frag->matColor[i][3] = m_submitState.chanMatColor[i * 2 + 1].a * (1.0f / 255.0f);
        }
        for (int i = 0; i < 2; i++) {
            frag->ambColor[i][0] = m_submitState.chanAmbColor[i * 2].r * (1.0f / 255.0f);
            frag->ambColor[i][1] = m_submitState.chanAmbColor[i * 2].g * (1.0f / 255.0f);
            frag->ambColor[i][2] = m_submitState.chanAmbColor[i * 2].b * (1.0f / 255.0f);
            frag->ambColor[i][3] = m_submitState.chanAmbColor[i * 2 + 1].a * (1.0f / 255.0f);
        }
    }
    if (dirty & RF_DIRTY_FOG) {
        if (m_submitState.fog.type != GX_FOG_NONE) {
            frag->fogColor[0] = m_submitState.fog.color.r;
            frag->fogColor[1] = m_submitState.fog.color.g;
            frag->fogColor[2] = m_submitState.fog.color.b;
            frag->fogColor[3] = m_submitState.fog.color.a;
            if (dlFogCoefValid) {
                frag->fogParams[0] = dlFogA;
                frag->fogParams[1] = dlFogB;
                frag->fogParams[2] = dlFogC;
            } else {
                float startZ = m_submitState.fog.startZ, endZ = m_submitState.fog.endZ;
                float nearZ = m_submitState.fog.nearZ, farZ = m_submitState.fog.farZ;
                float depthRange = farZ - nearZ;
                float fogRange = endZ - startZ;
                if (depthRange != 0.0f && fogRange != 0.0f && (m_submitState.fog.type & 8)) {
                    frag->fogParams[0] = depthRange / fogRange;
                    frag->fogParams[1] = 0.0f;
                    frag->fogParams[2] = (startZ - nearZ) / fogRange;
                } else if (depthRange != 0.0f && fogRange != 0.0f) {
                    frag->fogParams[0] = (farZ * nearZ) / (depthRange * fogRange);
                    frag->fogParams[1] = farZ / depthRange;
                    frag->fogParams[2] = startZ / fogRange;
                } else {
                    frag->fogParams[0] = 0.0f;
                    frag->fogParams[1] = 0.5f;
                    frag->fogParams[2] = 0.0f;
                }
            }
            if (m_submitState.fog.rangeAdjEnable) {
                const f32 vpW = m_submitState.vpWidth > 0.0f ? m_submitState.vpWidth : 640.0f;
                frag->fogParams[3] =
                    ((f32)m_submitState.fog.rangeAdjCenter / vpW) * 2.0f - 1.0f;
                float* k = &frag->fogRangeK[0][0];
                for (int i = 0; i < 10; i++)
                    k[i] = (f32)m_submitState.fog.rangeAdjTable[i] * (1.0f / 64.0f);
            } else {
                frag->fogParams[3] = 0.0f;
            }
        } else {
            frag->fogColor[0] = frag->fogColor[1] = frag->fogColor[2] = frag->fogColor[3] = 0.0f;
            frag->fogParams[0] = frag->fogParams[1] = frag->fogParams[2] = frag->fogParams[3] = 0.0f;
        }
    }
    if (dirty & RF_DIRTY_INDIRECT) {
        if (m_submitState.numIndStages > 0) {
            for (int i = 0; i < 3; i++) {
                const RFIndTexMtxInfo& m = m_submitState.indTexMtx[i];
                float scale = (m.scaleExp >= 0) ? (float)(1 << m.scaleExp)
                                                 : (1.0f / (float)(1 << (-m.scaleExp)));
                frag->indTexMtx[i][0] = m.mtx[0][0];
                frag->indTexMtx[i][1] = m.mtx[0][1];
                frag->indTexMtx[i][2] = m.mtx[0][2];
                frag->indTexMtx[i][3] = 0.0f;
                frag->indTexMtxScale[i][0] = m.mtx[1][0];
                frag->indTexMtxScale[i][1] = m.mtx[1][1];
                frag->indTexMtxScale[i][2] = m.mtx[1][2];
                frag->indTexMtxScale[i][3] = scale;
            }
        } else {
            memset(frag->indTexMtx, 0, sizeof(frag->indTexMtx));
            memset(frag->indTexMtxScale, 0, sizeof(frag->indTexMtxScale));
        }

        {
            const RFTexCoordScale& sc = m_submitState.texCoordScales[0];
            frag->texCoordManual[0] = sc.enable ? 1.0f : 0.0f;
            frag->texCoordManual[1] = (float)sc.scaleS;
            frag->texCoordManual[2] = (float)sc.scaleT;
            frag->texCoordManual[3] = (float)((sc.biasS ? 1 : 0) | (sc.biasT ? 2 : 0));
        }

        for (int i = 0; i < 8; i++) {
            const RFTexCoordScale& sc = m_submitState.texCoordScales[i];
            frag->texCoordScale[i][0] = sc.hwActive ? 1.0f : 0.0f;
            frag->texCoordScale[i][1] = (float)sc.scaleS;
            frag->texCoordScale[i][2] = (float)sc.scaleT;
            frag->texCoordScale[i][3] = 0.0f;
        }
    }

    if (dirty & RF_DIRTY_TEXTURE) {
        for (int i = 0; i < 8; i++) {
            const RFTexObjState& tex = m_submitState.textures[i];
            const float w = (tex.valid && tex.width > 0) ? (float)tex.width : 1.0f;
            const float h = (tex.valid && tex.height > 0) ? (float)tex.height : 1.0f;
            frag->texSize[i][0] = w;
            frag->texSize[i][1] = h;
            frag->texSize[i][2] = (tex.valid && samplerIgnoresLodBias()) ? tex.lodBias : 0.0f;
            frag->texSize[i][3] = 1.0f / h;
        }
    }
}

} // namespace rainfall::gx
