#define TP_NO_MATH_OVERRIDE
#include "rainfall/render/gx_internal/device.hpp"
#include "rainfall/render/common/fog_coefs.h"

namespace rainfall::gx {

#define LT_COLOR(obj) (*(GXColor*)((u8*)(obj) + 0x0C))
#define LT_A0(obj)    (*(f32*)((u8*)(obj) + 0x10))
#define LT_A1(obj)    (*(f32*)((u8*)(obj) + 0x14))
#define LT_A2(obj)    (*(f32*)((u8*)(obj) + 0x18))
#define LT_K0(obj)    (*(f32*)((u8*)(obj) + 0x1C))
#define LT_K1(obj)    (*(f32*)((u8*)(obj) + 0x20))
#define LT_K2(obj)    (*(f32*)((u8*)(obj) + 0x24))
#define LT_POSX(obj)  (*(f32*)((u8*)(obj) + 0x28))
#define LT_POSY(obj)  (*(f32*)((u8*)(obj) + 0x2C))
#define LT_POSZ(obj)  (*(f32*)((u8*)(obj) + 0x30))
#define LT_DIRX(obj)  (*(f32*)((u8*)(obj) + 0x34))
#define LT_DIRY(obj)  (*(f32*)((u8*)(obj) + 0x38))
#define LT_DIRZ(obj)  (*(f32*)((u8*)(obj) + 0x3C))
#define LT_CUTOFF(obj)  (*(f32*)((u8*)(obj) + 0x00))
#define LT_REFDIST(obj) (*(f32*)((u8*)(obj) + 0x04))
#define LT_REFBR(obj)   (*(f32*)((u8*)(obj) + 0x08))
#define LT_SPOTFN(obj)  (*((u8*)(obj) + 0x00))
#define LT_DISTFN(obj)  (*((u8*)(obj) + 0x04))

void Device::GXSetNumChans(u8 nChans) {
    rainfall::gx::cmdWriteOpcode(rainfall::gpu::RenderCommandOpcode::GxSetNumChans);
    rainfall::gx::cmdWriteU8(nChans);
    m_submitState.numChans = nChans;
    state::setDirty(&m_submitState, rainfall::gx::dirty::Lighting);
}

void Device::GXSetChanCtrl(GXChannelID chan, GXBool enable, GXColorSrc amb_src, GXColorSrc mat_src, u32 light_mask, GXDiffuseFn diff_fn, GXAttnFn attn_fn) {
    if (chan == GX_COLOR0A0) {
        GXSetChanCtrl(GX_COLOR0, enable, amb_src, mat_src, light_mask, diff_fn, attn_fn);
        GXSetChanCtrl(GX_ALPHA0, enable, amb_src, mat_src, light_mask, diff_fn, attn_fn);
        return;
    } else if (chan == GX_COLOR1A1) {
        GXSetChanCtrl(GX_COLOR1, enable, amb_src, mat_src, light_mask, diff_fn, attn_fn);
        GXSetChanCtrl(GX_ALPHA1, enable, amb_src, mat_src, light_mask, diff_fn, attn_fn);
        return;
    }
    int idx = -1;
    switch (chan) {
        case GX_COLOR0: idx = 0; break;
        case GX_ALPHA0: idx = 1; break;
        case GX_COLOR1: idx = 2; break;
        case GX_ALPHA1: idx = 3; break;
        default: return;
    }
    rainfall::gx::cmdWriteOpcode(rainfall::gpu::RenderCommandOpcode::GxSetChanCtrl);
    rainfall::gx::cmdWriteU8((u8)chan);
    rainfall::gx::cmdWriteU8((u8)enable);
    rainfall::gx::cmdWriteU8((u8)amb_src);
    rainfall::gx::cmdWriteU8((u8)mat_src);
    rainfall::gx::cmdWriteU32(light_mask);
    rainfall::gx::cmdWriteU8((u8)diff_fn);
    rainfall::gx::cmdWriteU8((u8)attn_fn);
    m_submitState.channelConfig[idx].lightingEnabled = enable;
    m_submitState.channelConfig[idx].ambSrc = amb_src;
    m_submitState.channelConfig[idx].matSrc = mat_src;
    m_submitState.channelConfig[idx].lightMask = light_mask;
    m_submitState.channelConfig[idx].diffFn = diff_fn;
    m_submitState.channelConfig[idx].attnFn = attn_fn;
    state::setDirty(&m_submitState, rainfall::gx::dirty::Lighting);
}

void Device::GXSetChanAmbColor(GXChannelID chan, GXColor amb_color) {
    if (chan == GX_COLOR0A0) { GXSetChanAmbColor(GX_COLOR0, amb_color); GXSetChanAmbColor(GX_ALPHA0, amb_color); return; }
    if (chan == GX_COLOR1A1) { GXSetChanAmbColor(GX_COLOR1, amb_color); GXSetChanAmbColor(GX_ALPHA1, amb_color); return; }
    int idx = -1;
    switch (chan) {
        case GX_COLOR0: idx = 0; break;
        case GX_ALPHA0: idx = 1; break;
        case GX_COLOR1: idx = 2; break;
        case GX_ALPHA1: idx = 3; break;
        default: return;
    }
    rainfall::gx::cmdWriteOpcode(rainfall::gpu::RenderCommandOpcode::GxSetChanAmbColor);
    rainfall::gx::cmdWriteU8((u8)chan);
    rainfall::gx::cmdWriteData(&amb_color, sizeof(amb_color));
    m_submitState.chanAmbColor[idx] = amb_color;
    state::setDirty(&m_submitState, rainfall::gx::dirty::Lighting);
}

void Device::GXSetChanMatColor(GXChannelID chan, GXColor mat_color) {
    if (chan == GX_COLOR0A0) { GXSetChanMatColor(GX_COLOR0, mat_color); GXSetChanMatColor(GX_ALPHA0, mat_color); return; }
    if (chan == GX_COLOR1A1) { GXSetChanMatColor(GX_COLOR1, mat_color); GXSetChanMatColor(GX_ALPHA1, mat_color); return; }
    int idx = -1;
    switch (chan) {
        case GX_COLOR0: idx = 0; break;
        case GX_ALPHA0: idx = 1; break;
        case GX_COLOR1: idx = 2; break;
        case GX_ALPHA1: idx = 3; break;
        default: return;
    }
    rainfall::gx::cmdWriteOpcode(rainfall::gpu::RenderCommandOpcode::GxSetChanMatColor);
    rainfall::gx::cmdWriteU8((u8)chan);
    rainfall::gx::cmdWriteData(&mat_color, sizeof(mat_color));
    m_submitState.chanMatColor[idx] = mat_color;
    state::setDirty(&m_submitState, rainfall::gx::dirty::Lighting);
}

void Device::GXInitLightAttn(GXLightObj* lt_obj, f32 a0, f32 a1, f32 a2, f32 k0, f32 k1, f32 k2) {
    if (!lt_obj) return;
    LT_A0(lt_obj) = a0; LT_A1(lt_obj) = a1; LT_A2(lt_obj) = a2;
    LT_K0(lt_obj) = k0; LT_K1(lt_obj) = k1; LT_K2(lt_obj) = k2;
}

void Device::GXInitLightAttnA(GXLightObj* lt_obj, f32 a0, f32 a1, f32 a2) {
    if (!lt_obj) return;
    LT_A0(lt_obj) = a0; LT_A1(lt_obj) = a1; LT_A2(lt_obj) = a2;
}

void Device::GXInitLightAttnK(GXLightObj* lt_obj, f32 k0, f32 k1, f32 k2) {
    if (!lt_obj) return;
    LT_K0(lt_obj) = k0; LT_K1(lt_obj) = k1; LT_K2(lt_obj) = k2;
}

void Device::GXInitLightSpot(GXLightObj* lt_obj, f32 cutoff, GXSpotFn spot_func) {
    if (!lt_obj) return;
    if (cutoff <= 0.0f || cutoff > 90.0f) spot_func = GX_SP_OFF;
    f32 cr = cosf((cutoff * 3.14159265f) / 180.0f);
    f32 a0 = 1.0f, a1 = 0.0f, a2 = 0.0f;
    switch (spot_func) {
        case GX_SP_OFF: break;
        case GX_SP_FLAT: a0 = -1000.0f * cr; a1 = 1000.0f; break;
        case GX_SP_COS: a0 = -cr / (1.0f - cr); a1 = 1.0f / (1.0f - cr); break;
        case GX_SP_COS2: a1 = -cr / (1.0f - cr); a2 = 1.0f / (1.0f - cr); a0 = 0.0f; break;
        case GX_SP_SHARP: { f32 d = (1.0f-cr)*(1.0f-cr); a0 = cr*(cr-2.0f); a1 = 2.0f/d; a2 = -1.0f/d; break; }
        case GX_SP_RING1: { f32 d = (1.0f-cr)*(1.0f-cr); a0 = 4.0f*cr/d; a1 = 4.0f*(1.0f+cr)/d; a2 = -4.0f/d; break; }
        case GX_SP_RING2: { f32 d = (1.0f-cr)*(1.0f-cr); a0 = 1.0f-2.0f*cr*cr/d; a1 = 4.0f*cr/d; a2 = -2.0f/d; break; }
        default: break;
    }
    LT_A0(lt_obj) = a0; LT_A1(lt_obj) = a1; LT_A2(lt_obj) = a2;
    LT_CUTOFF(lt_obj) = cutoff; LT_SPOTFN(lt_obj) = (u8)spot_func;
}

void Device::GXInitLightDistAttn(GXLightObj* lt_obj, f32 ref_dist, f32 ref_br, GXDistAttnFn dist_func) {
    if (!lt_obj) return;
    if (ref_dist < 0.0f || ref_br < 0.0f || ref_br >= 1.0f) dist_func = GX_DA_OFF;
    f32 k0 = 1.0f, k1 = 0.0f, k2 = 0.0f;
    switch (dist_func) {
        case GX_DA_GENTLE: k1 = (1.0f-ref_br)/(ref_br*ref_dist); break;
        case GX_DA_MEDIUM: k1 = 0.5f*(1.0f-ref_br)/(ref_br*ref_dist); k2 = 0.5f*(1.0f-ref_br)/(ref_br*ref_dist*ref_dist); break;
        case GX_DA_STEEP: k2 = (1.0f-ref_br)/(ref_br*ref_dist*ref_dist); break;
        default: break;
    }
    LT_K0(lt_obj) = k0; LT_K1(lt_obj) = k1; LT_K2(lt_obj) = k2;
    LT_REFDIST(lt_obj) = ref_dist; LT_REFBR(lt_obj) = ref_br; LT_DISTFN(lt_obj) = (u8)dist_func;
}

void Device::GXInitLightPos(GXLightObj* lt_obj, f32 x, f32 y, f32 z) {
    if (!lt_obj) return;
    LT_POSX(lt_obj) = x; LT_POSY(lt_obj) = y; LT_POSZ(lt_obj) = z;
}

void Device::GXInitLightDir(GXLightObj* lt_obj, f32 nx, f32 ny, f32 nz) {
    if (!lt_obj) return;
    LT_DIRX(lt_obj) = -nx; LT_DIRY(lt_obj) = -ny; LT_DIRZ(lt_obj) = -nz;
}

void Device::GXInitSpecularDir(GXLightObj* lt_obj, f32 nx, f32 ny, f32 nz) {
    if (!lt_obj) return;
    f32 hx = -nx, hy = -ny, hz = (-nz + 1.0f);
    f32 mag = hx*hx + hy*hy + hz*hz;
    if (mag != 0.0f) mag = 1.0f / sqrtf(mag);
    LT_POSX(lt_obj) = nx * (-1048576.0f);
    LT_POSY(lt_obj) = ny * (-1048576.0f);
    LT_POSZ(lt_obj) = nz * (-1048576.0f);
    LT_DIRX(lt_obj) = hx * mag; LT_DIRY(lt_obj) = hy * mag; LT_DIRZ(lt_obj) = hz * mag;
}

void Device::GXInitSpecularDirHA(GXLightObj* lt_obj, f32 nx, f32 ny, f32 nz, f32 hx, f32 hy, f32 hz) {
    if (!lt_obj) return;
    LT_POSX(lt_obj) = nx * (-1048576.0f);
    LT_POSY(lt_obj) = ny * (-1048576.0f);
    LT_POSZ(lt_obj) = nz * (-1048576.0f);
    LT_DIRX(lt_obj) = hx; LT_DIRY(lt_obj) = hy; LT_DIRZ(lt_obj) = hz;
}

void Device::GXInitLightColor(GXLightObj* lt_obj, GXColor color) {
    if (!lt_obj) return;
    LT_COLOR(lt_obj) = color;
}

void Device::GXLoadLightObjImm(const GXLightObj* lt_obj, GXLightID light) {
    if (!lt_obj) return;
    u32 idx = 0;
    u32 id = (u32)light;
    while (id > 1) { id >>= 1; idx++; }
    if (idx >= rainfall::gx::kLights) return;
    rainfall::gx::cmdWriteOpcode(rainfall::gpu::RenderCommandOpcode::GxLoadLightObjImm);
    rainfall::gx::cmdWriteU8((u8)light);
    rainfall::gx::cmdWriteF32(LT_POSX(lt_obj)); rainfall::gx::cmdWriteF32(LT_POSY(lt_obj)); rainfall::gx::cmdWriteF32(LT_POSZ(lt_obj));
    rainfall::gx::cmdWriteF32(LT_DIRX(lt_obj)); rainfall::gx::cmdWriteF32(LT_DIRY(lt_obj)); rainfall::gx::cmdWriteF32(LT_DIRZ(lt_obj));
    GXColor color = LT_COLOR(lt_obj);
    rainfall::gx::cmdWriteData(&color, sizeof(color));
    rainfall::gx::cmdWriteF32(LT_A0(lt_obj)); rainfall::gx::cmdWriteF32(LT_A1(lt_obj)); rainfall::gx::cmdWriteF32(LT_A2(lt_obj));
    rainfall::gx::cmdWriteF32(LT_K0(lt_obj)); rainfall::gx::cmdWriteF32(LT_K1(lt_obj)); rainfall::gx::cmdWriteF32(LT_K2(lt_obj));
    rainfall::LightState* ls = &m_submitState.lights[idx];
    ls->posX = LT_POSX(lt_obj);
    ls->posY = LT_POSY(lt_obj);
    ls->posZ = LT_POSZ(lt_obj);
    ls->dirX = LT_DIRX(lt_obj);
    ls->dirY = LT_DIRY(lt_obj);
    ls->dirZ = LT_DIRZ(lt_obj);
    ls->color.r = color.r / 255.0f;
    ls->color.g = color.g / 255.0f;
    ls->color.b = color.b / 255.0f;
    ls->color.a = color.a / 255.0f;
    ls->a0 = LT_A0(lt_obj);
    ls->a1 = LT_A1(lt_obj);
    ls->a2 = LT_A2(lt_obj);
    ls->k0 = LT_K0(lt_obj);
    ls->k1 = LT_K1(lt_obj);
    ls->k2 = LT_K2(lt_obj);
    state::setDirty(&m_submitState, rainfall::gx::dirty::Lighting);
}

void Device::GXLoadLightObjIndx(u32 lt_obj_indx, GXLightID light) {
    if (lt_obj_indx == 0) return;
    const GXLightObj* lt_obj = (const GXLightObj*)(uintptr_t)lt_obj_indx;
    GXLoadLightObjImm(lt_obj, light);
}

void Device::GXSetFog(GXFogType type, f32 startz, f32 endz, f32 nearz, f32 farz, GXColor color) {
    rainfall::gx::cmdWriteOpcode(rainfall::gpu::RenderCommandOpcode::GxSetFog);
    rainfall::gx::cmdWriteU8((u8)type);
    rainfall::gx::cmdWriteF32(startz);
    rainfall::gx::cmdWriteF32(endz);
    rainfall::gx::cmdWriteF32(nearz);
    rainfall::gx::cmdWriteF32(farz);
    rainfall::gx::cmdWriteData(&color, sizeof(color));
    m_submitState.fog.type = type;
    m_submitState.fog.startZ = startz;
    m_submitState.fog.endZ = endz;
    m_submitState.fog.nearZ = nearz;
    m_submitState.fog.farZ = farz;
    m_submitState.fog.color.r = color.r / 255.0f;
    m_submitState.fog.color.g = color.g / 255.0f;
    m_submitState.fog.color.b = color.b / 255.0f;
    m_submitState.fog.color.a = color.a / 255.0f;
    f32 coef[3];
    rainfall::render::fog::computeCoefs((u8)type, startz, endz, nearz, farz, coef);
    rainfall::dl::setFogCoefs(coef[0], coef[1], coef[2]);
    state::setDirty(&m_submitState, rainfall::gx::dirty::Fog);
}

void Device::GXSetFogColor(GXColor color) {
    rainfall::gx::cmdWriteOpcode(rainfall::gpu::RenderCommandOpcode::GxSetFogColor);
    rainfall::gx::cmdWriteData(&color, sizeof(color));
    m_submitState.fog.color.r = color.r / 255.0f;
    m_submitState.fog.color.g = color.g / 255.0f;
    m_submitState.fog.color.b = color.b / 255.0f;
    m_submitState.fog.color.a = color.a / 255.0f;
    state::setDirty(&m_submitState, rainfall::gx::dirty::Fog);
}

void Device::GXInitFogAdjTable(GXFogAdjTable* table, u16 width, const f32 projmtx[4][4]) {
    if (!table) return;
    bool isPerspective = (projmtx && (projmtx[3][3] == 0.0f || projmtx[3][2] != 0.0f));
    if (!isPerspective || width == 0) {
        for (int i = 0; i < 10; i++) table->r[i] = 256;
        return;
    }
    f32 p00 = projmtx[0][0];
    if (fabsf(p00) < 1e-6f) p00 = 1.0f;
    f32 p02 = projmtx[0][2];
    for (int i = 0; i < 10; i++) {
        f32 s = (f32)(i + 1) / 10.0f;
        f32 x = (s - p02) / p00;
        f32 dist = sqrtf(x * x + 1.0f);
        u32 val = (u32)(dist * 256.0f + 0.5f);
        if (val > 4095) val = 4095;
        table->r[i] = (u16)val;
    }
}

void Device::GXSetFogRangeAdj(GXBool enable, u16 center, const GXFogAdjTable* table) {
    rainfall::gx::cmdWriteOpcode(rainfall::gpu::RenderCommandOpcode::GxSetFogRangeAdj);
    rainfall::gx::cmdWriteU8((u8)enable);
    rainfall::gx::cmdWriteU16(center);
    if (enable && table) {
        rainfall::gx::cmdWriteData(table->r, sizeof(table->r));
        m_submitState.fog.rangeAdjEnable = GX_TRUE;
        m_submitState.fog.rangeAdjCenter = center;
        memcpy(m_submitState.fog.rangeAdjTable, table->r, sizeof(table->r));
    } else {
        u16 dummyTable[10];
        for (int i = 0; i < 10; i++) dummyTable[i] = 256;
        rainfall::gx::cmdWriteData(dummyTable, sizeof(dummyTable));
        m_submitState.fog.rangeAdjEnable = GX_FALSE;
        m_submitState.fog.rangeAdjCenter = center;
        for (int i = 0; i < 10; i++) m_submitState.fog.rangeAdjTable[i] = 256;
    }
    state::setDirty(&m_submitState, rainfall::gx::dirty::Fog);
}

} // namespace rainfall::gx
