#include "rainfall/render/gx_internal/submit_state.h"
#include "rainfall/render/gx_internal/device.hpp"
#include "rainfall/render/gx_internal/internal.h"
#include "rainfall/render/texture/texture_cache.h"

#include <string.h>

namespace {
    void applyFogCoefs(const RFFogState *fog) {
        f32 depthRange = fog->farZ - fog->nearZ;
        f32 fogRange = fog->endZ - fog->startZ;
        if (depthRange != 0.0f && fogRange != 0.0f) {
            rfDLSetFogCoefs((fog->farZ * fog->nearZ) / (depthRange * fogRange),
                            fog->farZ / depthRange, fog->startZ / fogRange);
        } else {
            rfDLSetFogCoefs(0.0f, 0.5f, 0.0f);
        }
    }
}

void rfGXSnapshotSubmitState(RFGXSubmitStateSnapshot *out) {
    const RFGXState *state = rainfall::gx::GetDevice().SubmitState();

    memcpy(out->tevStages, state->tevStages, sizeof(out->tevStages));
    out->numTevStages = state->numTevStages;

    memcpy(out->tevRegs, state->tevRegs, sizeof(out->tevRegs));
    memcpy(out->tevKColors, state->tevKColors, sizeof(out->tevKColors));
    memcpy(out->tevSwapTable, state->tevSwapTable, sizeof(out->tevSwapTable));

    memcpy(out->textures, state->textures, sizeof(out->textures));
    memcpy(out->texCoordGens, state->texCoordGens, sizeof(out->texCoordGens));
    out->numTexGens = state->numTexGens;

    memcpy(out->indStages, state->indStages, sizeof(out->indStages));
    memcpy(out->indTexMtx, state->indTexMtx, sizeof(out->indTexMtx));
    out->numIndStages = state->numIndStages;

    out->currentPnMtx = state->currentPnMtx;

    out->blend = state->blend;
    out->alphaCompare = state->alphaCompare;
    out->zMode = state->zMode;
    out->zCompLoc = state->zCompLoc;
    out->cullMode = state->cullMode;

    out->colorUpdate = state->colorUpdate;
    out->alphaUpdate = state->alphaUpdate;

    memcpy(out->channelConfig, state->channelConfig, sizeof(out->channelConfig));
    out->numChans = state->numChans;

    memcpy(out->chanMatColor, state->chanMatColor, sizeof(out->chanMatColor));
    memcpy(out->chanAmbColor, state->chanAmbColor, sizeof(out->chanAmbColor));

    out->fog = state->fog;

    out->textureGeneration = g_rfTextureCache.getGeneration();
}

GXBool rfGXRestoreSubmitState(const RFGXSubmitStateSnapshot *snapshot) {
    if (snapshot->textureGeneration != g_rfTextureCache.getGeneration())
        return GX_FALSE;
    for (int i = 0; i < GX_MAX_TEXMAP; i++) {
        void *tex = snapshot->textures[i].gpuTexture;
        if (!tex || !g_rfTextureCache.isValid(tex))
            return GX_FALSE;
    }

    RFGXState *state = rainfall::gx::GetDevice().SubmitState();
    u32 dirty = 0;

    if (state->numTevStages != snapshot->numTevStages ||
        memcmp(state->tevStages, snapshot->tevStages, sizeof(state->tevStages)) != 0 ||
        memcmp(state->tevSwapTable, snapshot->tevSwapTable, sizeof(state->tevSwapTable)) != 0)
        dirty |= RF_DIRTY_TEV | RF_DIRTY_INDIRECT;
    memcpy(state->tevStages, snapshot->tevStages, sizeof(state->tevStages));
    state->numTevStages = snapshot->numTevStages;

    if (memcmp(state->tevRegs, snapshot->tevRegs, sizeof(state->tevRegs)) != 0 ||
        memcmp(state->tevKColors, snapshot->tevKColors, sizeof(state->tevKColors)) != 0)
        dirty |= RF_DIRTY_TEVREG;
    for (int i = GX_TEVREG0; i < GX_MAX_TEVREG; i++)
        state->tevRegs[i] = snapshot->tevRegs[i];
    memcpy(state->tevKColors, snapshot->tevKColors, sizeof(state->tevKColors));
    memcpy(state->tevSwapTable, snapshot->tevSwapTable, sizeof(state->tevSwapTable));

    RFTexObjState prevTextures[GX_MAX_TEXMAP];
    memcpy(prevTextures, state->textures, sizeof(prevTextures));
    for (int i = 0; i < GX_MAX_TEXMAP; i++) {
        u8 biasClamp = state->textures[i].biasClamp;
        u8 doEdgeLod = state->textures[i].doEdgeLod;
        state->textures[i] = snapshot->textures[i];
        state->textures[i].biasClamp = biasClamp;
        state->textures[i].doEdgeLod = doEdgeLod;
    }
    if (memcmp(prevTextures, state->textures, sizeof(prevTextures)) != 0)
        dirty |= RF_DIRTY_TEXTURE | RF_DIRTY_TEXBIND;

    if (state->numTexGens != snapshot->numTexGens ||
        memcmp(state->texCoordGens, snapshot->texCoordGens, sizeof(state->texCoordGens)) != 0)
        dirty |= RF_DIRTY_TEXGEN;
    memcpy(state->texCoordGens, snapshot->texCoordGens, sizeof(state->texCoordGens));
    state->numTexGens = snapshot->numTexGens;

    if (state->numIndStages != snapshot->numIndStages ||
        memcmp(state->indStages, snapshot->indStages, sizeof(state->indStages)) != 0)
        dirty |= RF_DIRTY_INDIRECT;
    memcpy(state->indStages, snapshot->indStages, sizeof(state->indStages));
    for (int i = 0; i < 3; i++) {
        if (state->indTexMtx[i].scaleExp != snapshot->indTexMtx[i].scaleExp ||
            memcmp(state->indTexMtx[i].mtx, snapshot->indTexMtx[i].mtx,
                   sizeof(state->indTexMtx[i].mtx)) != 0)
            dirty |= RF_DIRTY_INDIRECT;
        memcpy(state->indTexMtx[i].mtx, snapshot->indTexMtx[i].mtx, sizeof(state->indTexMtx[i].mtx));
        state->indTexMtx[i].scaleExp = snapshot->indTexMtx[i].scaleExp;
    }
    state->numIndStages = snapshot->numIndStages;

    if (state->currentPnMtx != snapshot->currentPnMtx)
        dirty |= RF_DIRTY_POSMTX;
    state->currentPnMtx = snapshot->currentPnMtx;

    if (memcmp(&state->blend, &snapshot->blend, sizeof(state->blend)) != 0 ||
        state->colorUpdate != snapshot->colorUpdate || state->alphaUpdate != snapshot->alphaUpdate)
        dirty |= RF_DIRTY_BLEND;
    if (memcmp(&state->alphaCompare, &snapshot->alphaCompare, sizeof(state->alphaCompare)) != 0)
        dirty |= RF_DIRTY_ALPHA;
    if (memcmp(&state->zMode, &snapshot->zMode, sizeof(state->zMode)) != 0)
        dirty |= RF_DIRTY_ZMODE;
    if (state->zCompLoc != snapshot->zCompLoc)
        dirty |= RF_DIRTY_ZTEX;
    if (state->cullMode != snapshot->cullMode)
        dirty |= RF_DIRTY_CULL;
    state->blend = snapshot->blend;
    state->alphaCompare = snapshot->alphaCompare;
    state->zMode = snapshot->zMode;
    state->zCompLoc = snapshot->zCompLoc;
    state->cullMode = snapshot->cullMode;

    state->colorUpdate = snapshot->colorUpdate;
    state->alphaUpdate = snapshot->alphaUpdate;

    if (state->numChans != snapshot->numChans ||
        memcmp(state->channelConfig, snapshot->channelConfig, sizeof(state->channelConfig)) != 0)
        dirty |= RF_DIRTY_LIGHTING;
    memcpy(state->channelConfig, snapshot->channelConfig, sizeof(state->channelConfig));
    state->numChans = snapshot->numChans;

    if (memcmp(state->chanMatColor, snapshot->chanMatColor, sizeof(state->chanMatColor)) != 0 ||
        memcmp(state->chanAmbColor, snapshot->chanAmbColor, sizeof(state->chanAmbColor)) != 0)
        dirty |= RF_DIRTY_LIGHTDATA;
    memcpy(state->chanMatColor, snapshot->chanMatColor, sizeof(state->chanMatColor));
    memcpy(state->chanAmbColor, snapshot->chanAmbColor, sizeof(state->chanAmbColor));

    if (memcmp(&state->fog, &snapshot->fog, sizeof(state->fog)) != 0)
        dirty |= RF_DIRTY_FOG;
    state->fog = snapshot->fog;
    applyFogCoefs(&snapshot->fog);

    if (dirty)
        rainfall::gx::state::setDirty(state, dirty);
    return GX_TRUE;
}
