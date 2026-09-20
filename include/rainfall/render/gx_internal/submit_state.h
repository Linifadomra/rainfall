#pragma once

#ifndef RAINFALL_GX_SUBMIT_STATE_H
#define RAINFALL_GX_SUBMIT_STATE_H

#include "dolphin/types.h"
#include "rainfall/render/gx_internal/state.h"

typedef struct RFGXSubmitStateSnapshot {
    RFTevStage tevStages[GX_MAX_TEVSTAGE];
    u8 numTevStages;

    GXColorS10 tevRegs[GX_MAX_TEVREG];
    GXColor tevKColors[GX_MAX_KCOLOR];
    RFTevSwap tevSwapTable[GX_MAX_TEVSWAP];

    RFTexObjState textures[GX_MAX_TEXMAP];
    RFTexCoordGen texCoordGens[GX_MAX_TEXCOORD];
    u8 numTexGens;

    RFIndStage indStages[GX_MAX_INDTEXSTAGE];
    RFIndTexMtxInfo indTexMtx[3];
    u8 numIndStages;

    u32 currentPnMtx;

    RFBlendState blend;
    RFAlphaCompareState alphaCompare;
    RFZModeState zMode;
    GXBool zCompLoc;
    GXCullMode cullMode;

    GXBool colorUpdate;
    GXBool alphaUpdate;

    RFChannelConfig channelConfig[4];
    u8 numChans;

    GXColor chanMatColor[4];
    GXColor chanAmbColor[4];

    RFFogState fog;

    u32 textureGeneration;
} RFGXSubmitStateSnapshot;

void rfGXSnapshotSubmitState(RFGXSubmitStateSnapshot *out);

GXBool rfGXRestoreSubmitState(const RFGXSubmitStateSnapshot *snapshot);

#endif
