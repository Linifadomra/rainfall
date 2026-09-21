#include "dolphin/gf/GFGeometry.h"
#include "dolphin/gf/GFPixel.h"
#include "dolphin/gf/GFTev.h"

void GFSetFog(GXFogType type, f32 startz, f32 endz, f32 nearz, f32 farz, GXColor color) {
    GXSetFog(type, startz, endz, nearz, farz, color);
}

void GFSetBlendModeEtc(GXBlendMode type, GXBlendFactor src_factor, GXBlendFactor dst_factor,
                       GXLogicOp logic_op, u8 color_update_enable, u8 alpha_update_enable,
                       u8 dither_enable) {
    GXSetBlendMode(type, src_factor, dst_factor, logic_op);
    GXSetColorUpdate(color_update_enable ? GX_TRUE : GX_FALSE);
    GXSetAlphaUpdate(alpha_update_enable ? GX_TRUE : GX_FALSE);
    GXSetDither(dither_enable ? GX_TRUE : GX_FALSE);
}

void GFSetZMode(u8 compare_enable, GXCompare func, u8 update_enable) {
    GXSetZMode(compare_enable ? GX_TRUE : GX_FALSE, func, update_enable ? GX_TRUE : GX_FALSE);
}

void GFSetTevColorS10(GXTevRegID id, GXColorS10 color) {
    GXSetTevColorS10(id, color);
}

void GFSetGenMode2(u8 nTexGens, u8 nChans, u8 nTevs, u8 nInds, GXCullMode cullMode) {
    GXSetNumTexGens(nTexGens);
    GXSetNumChans(nChans);
    GXSetNumTevStages(nTevs);
    GXSetNumIndStages(nInds);
    GXSetCullMode(cullMode);
}

void GFSetChanAmbColor(GXChannelID chan, GXColor color) {
    GXSetChanAmbColor(chan, color);
}
