#include "rainfall/render/gx_internal/device.hpp"
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/rf/renderer.h"
#include "rainfall/render/rf/widescreen.h"
#include <cmath>

namespace rainfall::gx {

void Device::GetDrawVtxUniforms(gpu::DrawVtxUniforms* du, int uniformMtx) {
    u32 idx = (uniformMtx >= 0) ? (u32)uniformMtx : m_submitState.currentPnMtx;
    if (idx >= kPnmtx)
        idx = 0;
    const f32(*mv)[4] = m_submitState.pnMtx[idx].pos;
    memcpy(&du->modelView[0], &mv[0][0], 48);
    du->modelView[12] = 0;
    du->modelView[13] = 0;
    du->modelView[14] = 0;
    du->modelView[15] = 1.0f;
    memcpy(du->normalMtx, m_submitState.pnMtx[idx].nrm, sizeof(du->normalMtx));
}

void Device::GetBoneVtxUniforms(gpu::BoneVtxUniforms* bu) {
    bool hasPnMtx = (m_submitState.vtxDesc[GX_VA_PNMTXIDX] == GX_DIRECT);
    bu->hasBones = hasPnMtx ? 1u : 0u;
    bu->_pad[0] = bu->_pad[1] = bu->_pad[2] = 0u;
    if (hasPnMtx) {
        for (int i = 0; i < kPnmtx; i++) {
            const f32(*m)[4] = m_submitState.pnMtx[i].pos;
            float* d = bu->boneMtx[i];
            d[0]  = m[0][0]; d[1]  = m[0][1]; d[2]  = m[0][2]; d[3]  = m[0][3];
            d[4]  = m[1][0]; d[5]  = m[1][1]; d[6]  = m[1][2]; d[7]  = m[1][3];
            d[8]  = m[2][0]; d[9]  = m[2][1]; d[10] = m[2][2]; d[11] = m[2][3];
            d[12] = 0.0f;    d[13] = 0.0f;    d[14] = 0.0f;    d[15] = 1.0f;
            memcpy(bu->boneNrmMtx[i], m_submitState.pnMtx[i].nrm, sizeof(bu->boneNrmMtx[i]));
        }
    } else {
        memset(bu->boneMtx, 0, sizeof(bu->boneMtx));
        memset(bu->boneNrmMtx, 0, sizeof(bu->boneNrmMtx));
    }
}

void Device::GetStateVtxUniformsProjection(gpu::StateVtxUniforms* su) {
    memcpy(su->projection, m_submitState.projection, 64);
    if (rainfall::renderer::clipDepthRemapEnabled()) {
        const bool glClipDepth = (g_rfBackend != nullptr &&
                                  (g_rfBackend->kind == backend::Kind::Opengl ||
                                   g_rfBackend->kind == backend::Kind::Deko3d) &&
                                  !g_rfBackend->reversedDepth);
        if (glClipDepth) {
            for (int i = 0; i < 4; i++) {
                su->projection[8 + i] = 2.0f * su->projection[8 + i] + su->projection[12 + i];
            }
        } else {
            for (int i = 0; i < 4; i++) {
                su->projection[8 + i] += su->projection[12 + i];
            }
        }
    }
    if (rainfall::renderer::reversedDepthActive()) {
        for (int i = 0; i < 4; i++) {
            su->projection[8 + i] = su->projection[12 + i] - su->projection[8 + i];
        }
    }
    if (rainfall::renderer::isMirrorModeEnabled()) {
        bool isOrthoUI = (m_submitState.projType == GX_ORTHOGRAPHIC) &&
                         !m_submitState.zMode.enable &&
                         !m_submitState.zMode.updateEnable &&
                         m_submitState.numChans > 0 &&
                         su->projection[0] < 0.1f &&
                         su->projection[3] < -0.1f &&
                         fabsf(su->projection[5] + 0.0041666f) < 0.001f;
        bool is3DUI = IsItem3DDrawMode();
        if (isOrthoUI || is3DUI) {
            su->projection[0] = -su->projection[0];
            su->projection[3] = -su->projection[3];
        }
    }
}

void Device::GetStateVtxUniformsTexMtx(gpu::StateVtxUniforms* su) {
    for (int i = 0; i < 10; i++) {
        if (m_submitState.texMtxValid[i]) {
            memcpy(&su->texMtx[i][0], &m_submitState.texMtx[i][0][0], 48);
            su->texMtx[i][12] = 0;
            su->texMtx[i][13] = 0;
            su->texMtx[i][14] = 0;
            su->texMtx[i][15] = 1.0f;
        } else {
            su->texMtx[i][0]  = 1.0f; su->texMtx[i][1]  = 0.0f; su->texMtx[i][2]  = 0.0f; su->texMtx[i][3]  = 0.0f;
            su->texMtx[i][4]  = 0.0f; su->texMtx[i][5]  = 1.0f; su->texMtx[i][6]  = 0.0f; su->texMtx[i][7]  = 0.0f;
            su->texMtx[i][8]  = 0.0f; su->texMtx[i][9]  = 0.0f; su->texMtx[i][10] = 1.0f; su->texMtx[i][11] = 0.0f;
            su->texMtx[i][12] = 0.0f; su->texMtx[i][13] = 0.0f; su->texMtx[i][14] = 0.0f; su->texMtx[i][15] = 1.0f;
        }
    }

    for (int i = 0; i < 10; i++) {
        if (i < kPttexmtx && m_submitState.ptTexMtxValid[i]) {
            memcpy(&su->ptTexMtx[i][0], &m_submitState.ptTexMtx[i][0][0], 48);
            su->ptTexMtx[i][12] = 0;
            su->ptTexMtx[i][13] = 0;
            su->ptTexMtx[i][14] = 0;
            su->ptTexMtx[i][15] = 1.0f;
        } else {
            su->ptTexMtx[i][0]  = 1.0f; su->ptTexMtx[i][1]  = 0.0f; su->ptTexMtx[i][2]  = 0.0f; su->ptTexMtx[i][3]  = 0.0f;
            su->ptTexMtx[i][4]  = 0.0f; su->ptTexMtx[i][5]  = 1.0f; su->ptTexMtx[i][6]  = 0.0f; su->ptTexMtx[i][7]  = 0.0f;
            su->ptTexMtx[i][8]  = 0.0f; su->ptTexMtx[i][9]  = 0.0f; su->ptTexMtx[i][10] = 1.0f; su->ptTexMtx[i][11] = 0.0f;
            su->ptTexMtx[i][12] = 0.0f; su->ptTexMtx[i][13] = 0.0f; su->ptTexMtx[i][14] = 0.0f; su->ptTexMtx[i][15] = 1.0f;
        }
    }
}

void Device::GetStateVtxUniformsLighting(gpu::StateVtxUniforms* su) {
    for (int i = 0; i < 8; i++) {
        const auto& ls = m_submitState.lights[i];
        su->lights[i].pos[0] = ls.posX;
        su->lights[i].pos[1] = ls.posY;
        su->lights[i].pos[2] = ls.posZ;
        f32 dx = ls.dirX, dy = ls.dirY, dz = ls.dirZ;
        f32 mag = dx * dx + dy * dy + dz * dz;
        if (mag != 0.0f) mag = 1.0f / sqrtf(mag);
        su->lights[i].dir[0] = dx * mag;
        su->lights[i].dir[1] = dy * mag;
        su->lights[i].dir[2] = dz * mag;
        su->lights[i].color[0] = ls.color.r;
        su->lights[i].color[1] = ls.color.g;
        su->lights[i].color[2] = ls.color.b;
        su->lights[i].color[3] = ls.color.a;
        su->lights[i].cosAtt[0] = ls.a0;
        su->lights[i].cosAtt[1] = ls.a1;
        su->lights[i].cosAtt[2] = ls.a2;
        su->lights[i].distAtt[0] = ls.k0;
        su->lights[i].distAtt[1] = ls.k1;
        su->lights[i].distAtt[2] = ls.k2;
    }
    for (int i = 0; i < 2; i++) {
        su->matColor[i][0] = m_submitState.chanMatColor[i * 2].r * (1.0f / 255.0f);
        su->matColor[i][1] = m_submitState.chanMatColor[i * 2].g * (1.0f / 255.0f);
        su->matColor[i][2] = m_submitState.chanMatColor[i * 2].b * (1.0f / 255.0f);
        su->matColor[i][3] = m_submitState.chanMatColor[i * 2 + 1].a * (1.0f / 255.0f);
    }
    for (int i = 0; i < 2; i++) {
        su->ambColor[i][0] = m_submitState.chanAmbColor[i * 2].r * (1.0f / 255.0f);
        su->ambColor[i][1] = m_submitState.chanAmbColor[i * 2].g * (1.0f / 255.0f);
        su->ambColor[i][2] = m_submitState.chanAmbColor[i * 2].b * (1.0f / 255.0f);
        su->ambColor[i][3] = m_submitState.chanAmbColor[i * 2 + 1].a * (1.0f / 255.0f);
    }
}

void Device::GetViewportScissor(gpu::Viewport* viewport, gpu::Scissor* scissor) {
    viewport->x = m_submitState.vpLeft;
    viewport->y = m_submitState.vpTop;
    viewport->w = m_submitState.vpWidth;
    viewport->h = m_submitState.vpHeight;
    viewport->minDepth = m_submitState.vpNearZ;
    viewport->maxDepth = m_submitState.vpFarZ;

    scissor->x = (s32)m_submitState.scissorLeft;
    scissor->y = (s32)m_submitState.scissorTop;
    scissor->w = (s32)m_submitState.scissorWidth;
    scissor->h = (s32)m_submitState.scissorHeight;
}

} // namespace rainfall::gx
