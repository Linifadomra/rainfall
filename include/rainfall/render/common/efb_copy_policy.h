#pragma once

#include "dolphin/types.h"

#include <math.h>

namespace rainfall::render::efb {

inline int useNearestFilter(u8 nearestFilter) {
    return nearestFilter ? 1 : 0;
}

inline int bloomBlurRadius(int enabled, u8 isCtf, u16 dstW, u16 dstH, u16 capW) {
    if (!enabled || isCtf || dstW == 0 || dstW > 160 || dstH > 112)
        return 0;
    int radius = (int)lroundf((float)capW / (float)dstW);
    return radius > 32 ? 32 : radius;
}

struct ScaledSrcRect {
    int x;
    int yTop;
    int yBottom;
    int w;
    int h;
};

inline void scaleSrcRect(u16 srcX, u16 srcY, u16 srcW, u16 srcH, int renderW, int renderH,
                         int gameW, int gameH, ScaledSrcRect* out) {
    if (!out)
        return;
    if (gameW <= 0)
        gameW = 640;
    if (gameH <= 0)
        gameH = 480;
    float scX = (float)renderW / (float)gameW;
    float scY = (float)renderH / (float)gameH;
    out->x = (int)(srcX * scX);
    out->yTop = (int)(srcY * scY);
    out->w = (int)(srcW * scX);
    out->h = (int)(srcH * scY);
    out->yBottom = renderH - (out->yTop + out->h);
}

inline void applyTexSamplerPolicy(int applySmallEfbLod, u16 bindingWidth, int gameWidth,
                                  f32 baseLodBias, u8 minFilter, u8 magFilter, f32* outLodBias,
                                  u8* outMinFilter, u8* outMagFilter) {
    if (outLodBias)
        *outLodBias = baseLodBias;
    if (outMinFilter)
        *outMinFilter = minFilter;
    if (outMagFilter)
        *outMagFilter = magFilter;

    if (!applySmallEfbLod || bindingWidth == 0)
        return;
    if (gameWidth <= 0)
        gameWidth = 640;
    if ((int)bindingWidth * 4 <= gameWidth) {
        if (outLodBias)
            *outLodBias = baseLodBias + log2f((float)gameWidth / (float)bindingWidth);
        if (outMinFilter)
            *outMinFilter = 5;
    }
}

inline void computeExtent(u8 isDepth, u16 logicalW, u16 logicalH, int renderW, int renderH,
                          int gameW, int gameH, int maxDim, u16* outW, u16* outH) {
    if (!outW || !outH)
        return;
    if (isDepth || renderW <= 0 || renderH <= 0) {
        *outW = logicalW;
        *outH = logicalH;
        return;
    }
    if (gameW <= 0)
        gameW = 640;
    if (gameH <= 0)
        gameH = 480;

    int efbCapW = gameW;
    int efbCapH = gameH;
    float ratioW = (float)logicalW / (float)gameW;
    float ratioH = (float)logicalH / (float)gameH;
    if (ratioW > 0.0f && ratioH > 0.0f) {
        efbCapW = (int)(renderW * ratioW + 0.5f);
        efbCapH = (int)(renderH * ratioH + 0.5f);
    } else {
        efbCapW = renderW;
        efbCapH = renderH;
    }

    if (maxDim > 0) {
        int maxAxis = efbCapW > efbCapH ? efbCapW : efbCapH;
        if (maxAxis > maxDim) {
            efbCapW = efbCapW * maxDim / maxAxis;
            efbCapH = efbCapH * maxDim / maxAxis;
        }
        if (efbCapW < gameW) {
            efbCapW = gameW;
            efbCapH = gameH;
        }
    }

    *outW = (u16)efbCapW;
    *outH = (u16)efbCapH;
}

inline void computeExtentScaled(u8 isDepth, u16 logicalW, u16 logicalH, int renderW, int renderH,
                                int gameW, int gameH, int maxDim, u16* outW, u16* outH) {
    if (!outW || !outH)
        return;
    if (isDepth || renderW <= 0 || renderH <= 0) {
        *outW = logicalW;
        *outH = logicalH;
        return;
    }
    if (gameW <= 0)
        gameW = 640;
    if (gameH <= 0)
        gameH = 480;

    float scX = (float)renderW / (float)gameW;
    float scY = (float)renderH / (float)gameH;
    if (maxDim > 0) {
        int maxAxis = renderW > renderH ? renderW : renderH;
        if (maxAxis > maxDim) {
            scX = scX * (float)maxDim / (float)maxAxis;
            scY = scY * (float)maxDim / (float)maxAxis;
        }
    }

    int efbCapW = (int)(logicalW * scX);
    int efbCapH = (int)(logicalH * scY);
    if (efbCapW < logicalW)
        efbCapW = logicalW;
    if (efbCapH < logicalH)
        efbCapH = logicalH;

    *outW = (u16)efbCapW;
    *outH = (u16)efbCapH;
}

struct CopyBlitPlan {
    int srcX, srcY, srcW, srcH;
    int dstX, dstY, dstW, dstH;
    int clearDst;
    int forceLinear;
};

inline void planBlit(int scaledSrcX, int scaledSrcY, int scaledSrcW, int scaledSrcH, u16 srcW,
                     u16 srcH, u16 dstW, u16 dstH, u8 halfScale, int dstCapW, int dstCapH,
                     CopyBlitPlan* out) {
    if (!out)
        return;
    out->srcX = scaledSrcX;
    out->srcY = scaledSrcY;
    out->srcW = scaledSrcW;
    out->srcH = scaledSrcH;
    out->dstX = 0;
    out->dstY = 0;
    out->dstW = dstCapW;
    out->dstH = dstCapH;
    out->clearDst = 0;
    out->forceLinear = 0;
    if (scaledSrcW <= 0 || scaledSrcH <= 0 || dstCapW <= 0 || dstCapH <= 0)
        return;

    if (halfScale) {
        out->clearDst = 1;
        out->forceLinear = 1;
        out->dstW = dstCapW > 1 ? dstCapW / 2 : 1;
        out->dstH = dstCapH > 1 ? dstCapH / 2 : 1;
        return;
    }

    if (srcW > 0 && srcH > 0 && (dstW < srcW || dstH < srcH)) {
        const u16 cropW = dstW < srcW ? dstW : srcW;
        const u16 cropH = dstH < srcH ? dstH : srcH;
        out->srcW = (int)((float)scaledSrcW * ((float)cropW / (float)srcW));
        out->srcH = (int)((float)scaledSrcH * ((float)cropH / (float)srcH));
        if (out->srcW < 1)
            out->srcW = 1;
        if (out->srcH < 1)
            out->srcH = 1;
    }
}

inline u8 mipLevels(u16 w, u16 h) {
    u16 s = w > h ? w : h;
    u8 levels = 1;
    while (s > 1) {
        s = (u16)(s >> 1);
        levels++;
    }
    return levels;
}

} // namespace rainfall::render::efb
