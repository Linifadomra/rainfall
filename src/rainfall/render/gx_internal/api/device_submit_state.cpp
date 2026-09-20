#include "rainfall/render/gx_internal/submit_state.h"
#include "rainfall/render/gx_internal/device.hpp"
#include "rainfall/render/gx_internal/internal.h"
#include "rainfall/render/texture/texture_cache.h"

#include <string.h>

namespace {
    const u32 kSubmitStateRestoreDirty =
            RF_DIRTY_TEV | RF_DIRTY_TEXTURE | RF_DIRTY_BLEND | RF_DIRTY_LIGHTING | RF_DIRTY_FOG |
            RF_DIRTY_ALPHA | RF_DIRTY_ZMODE | RF_DIRTY_CULL | RF_DIRTY_TEXGEN | RF_DIRTY_INDIRECT |
            RF_DIRTY_POSMTX | RF_DIRTY_ZTEX | RF_DIRTY_TEVREG | RF_DIRTY_TEXBIND;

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

    memcpy(state->tevStages, snapshot->tevStages, sizeof(state->tevStages));
    state->numTevStages = snapshot->numTevStages;

    for (int i = GX_TEVREG0; i < GX_MAX_TEVREG; i++)
        state->tevRegs[i] = snapshot->tevRegs[i];
    memcpy(state->tevKColors, snapshot->tevKColors, sizeof(state->tevKColors));
    memcpy(state->tevSwapTable, snapshot->tevSwapTable, sizeof(state->tevSwapTable));

    for (int i = 0; i < GX_MAX_TEXMAP; i++) {
        u8 biasClamp = state->textures[i].biasClamp;
        u8 doEdgeLod = state->textures[i].doEdgeLod;
        state->textures[i] = snapshot->textures[i];
        state->textures[i].biasClamp = biasClamp;
        state->textures[i].doEdgeLod = doEdgeLod;
    }
    memcpy(state->texCoordGens, snapshot->texCoordGens, sizeof(state->texCoordGens));
    state->numTexGens = snapshot->numTexGens;

    memcpy(state->indStages, snapshot->indStages, sizeof(state->indStages));
    for (int i = 0; i < 3; i++) {
        memcpy(state->indTexMtx[i].mtx, snapshot->indTexMtx[i].mtx, sizeof(state->indTexMtx[i].mtx));
        state->indTexMtx[i].scaleExp = snapshot->indTexMtx[i].scaleExp;
    }
    state->numIndStages = snapshot->numIndStages;

    state->currentPnMtx = snapshot->currentPnMtx;

    state->blend = snapshot->blend;
    state->alphaCompare = snapshot->alphaCompare;
    state->zMode = snapshot->zMode;
    state->zCompLoc = snapshot->zCompLoc;
    state->cullMode = snapshot->cullMode;

    state->colorUpdate = snapshot->colorUpdate;
    state->alphaUpdate = snapshot->alphaUpdate;

    memcpy(state->channelConfig, snapshot->channelConfig, sizeof(state->channelConfig));
    state->numChans = snapshot->numChans;

    memcpy(state->chanMatColor, snapshot->chanMatColor, sizeof(state->chanMatColor));
    memcpy(state->chanAmbColor, snapshot->chanAmbColor, sizeof(state->chanAmbColor));

    state->fog = snapshot->fog;
    applyFogCoefs(&snapshot->fog);

    rainfall::gx::state::setDirty(state, kSubmitStateRestoreDirty);
    return GX_TRUE;
}
