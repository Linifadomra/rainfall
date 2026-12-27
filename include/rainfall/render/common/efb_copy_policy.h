#pragma once

#include "dolphin/types.h"

#include <cmath>

namespace rainfall::efb {
static inline int copyUseNearestFilter(u8 nearestFilter) {
    return nearestFilter ? 1 : 0;
}

static inline int copyBloomBlurRadius(int enabled, u8 isCtf, u16 dstW, u16 dstH, u16 capW) {
    if (!enabled || isCtf || dstW == 0 || dstW > 160 || dstH > 112)
        return 0;
    int radius = (int)lroundf((float)capW / (float)dstW);
    return radius > 32 ? 32 : radius;
}

static inline int copySoftBlurRadius(u8 softBlur, u16 dstW, u16 capW) {
    if (!softBlur || dstW == 0)
        return 0;
    int radius = (int)lroundf((float)capW / (float)dstW);
    return radius > 32 ? 32 : radius;
}
} // namespace rainfall::efb

namespace rainfall::efb {
struct ScaledSrcRect {
    int x;
    int yTop;
    int yBottom;
    int w;
    int h;
};
} // namespace rainfall::efb

namespace rainfall::efb {
static inline void copyScaleSrcRect(u16 srcX, u16 srcY, u16 srcW, u16 srcH, int renderW,
                                         int renderH, int gameW, int gameH,
                                         ScaledSrcRect* out) {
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

static inline void applyTexSamplerPolicy(int applySmallEfbLod, u16 bindingWidth,
                                              int gameWidth, f32 baseLodBias, u8 minFilter,
                                              u8 magFilter, f32* outLodBias, u8* outMinFilter,
                                              u8* outMagFilter) {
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

static inline void copyComputeExtent(u8 isDepth, u16 logicalW, u16 logicalH, int renderW,
                                          int renderH, int gameW, int gameH, int maxDim, u16* outW,
                                          u16* outH) {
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

static inline void copyComputeExtentScaled(u8 isDepth, u16 logicalW, u16 logicalH,
                                                int renderW, int renderH, int gameW, int gameH,
                                                int maxDim, u16* outW, u16* outH) {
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
} // namespace rainfall::efb
