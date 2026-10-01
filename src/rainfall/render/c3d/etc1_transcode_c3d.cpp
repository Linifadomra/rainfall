
#include "etc1_transcode_c3d.h"

#include <dolphin/gx/GXEnum.h>
#include <string.h>

static const int kEtc1Inten[8][4] = {
    {  -8,  -2,   2,   8 },
    { -17,  -5,   5,  17 },
    { -29,  -9,   9,  29 },
    { -42, -13,  13,  42 },
    { -60, -18,  18,  60 },
    { -80, -24,  24,  80 },
    {-106, -33,  33, 106 },
    {-183, -47,  47, 183 }
};

static const u8 kSelIdxToEtc1[4] = { 3, 2, 0, 1 };

static inline u8 clampByte(int v) {
    if (v < 0) return 0;
    if (v > 255) return 255;
    return (u8)v;
}

static inline u8 expand4(u8 v) {
    return (u8)((v << 4) | v);
}

static inline u8 expand5(u8 v) {
    return (u8)((v << 3) | (v >> 2));
}

static inline u8 expand6(u8 v) {
    return (u8)((v << 2) | (v >> 4));
}

static int rfPicaExactGray(const u8* rgba, u32 texelCount, int requireOpaque) {
    if (!rgba || texelCount == 0) return 0;
    for (u32 i = 0; i < texelCount; i++) {
        const u8* px = rgba + i * 4;
        if (px[0] != px[1] || px[1] != px[2]) return 0;
        if (requireOpaque && px[3] != 255) return 0;
    }
    return 1;
}

static int rfPicaExactRGB565(const u8* rgba, u32 texelCount) {
    if (!rgba || texelCount == 0) return 0;
    for (u32 i = 0; i < texelCount; i++) {
        const u8* px = rgba + i * 4;
        if (px[3] != 255 || expand5(px[0] >> 3) != px[0] ||
            expand6(px[1] >> 2) != px[1] || expand5(px[2] >> 3) != px[2]) {
            return 0;
        }
    }
    return 1;
}

static int rfPicaExactRGBA4(const u8* rgba, u32 texelCount) {
    if (!rgba || texelCount == 0) return 0;
    for (u32 i = 0; i < texelCount; i++) {
        const u8* px = rgba + i * 4;
        if (expand4(px[0] >> 4) != px[0] || expand4(px[1] >> 4) != px[1] ||
            expand4(px[2] >> 4) != px[2] || expand4(px[3] >> 4) != px[3]) {
            return 0;
        }
    }
    return 1;
}

static inline u8 quant5(int v8) {
    int q = (v8 * 31 + 127) / 255;
    if (q < 0) q = 0;
    if (q > 31) q = 31;
    return (u8)q;
}

static inline u32 mortonIndex8(u32 x, u32 y) {
    return (x & 1) | ((y & 1) << 1) | ((x & 2) << 1) | ((y & 2) << 2) |
           ((x & 4) << 2) | ((y & 4) << 3);
}

extern "C" RFPicaTexFormat rfPicaSelectFormat(u8 gxFormat, const u8* rgba,
                                              u32 texelCount, int uiQuality) {
    if (uiQuality) {
        return RF_PICA_RGBA8;
    }

    int anyAlpha = 0;
    if (rgba && texelCount) {
        for (u32 i = 0; i < texelCount; i++) {
            if (rgba[i * 4 + 3] != 255) { anyAlpha = 1; break; }
        }
    }

    switch (gxFormat) {
        case GX_TF_I4:
            return anyAlpha ? RF_PICA_LA4 : RF_PICA_L4;
        case GX_TF_I8:
            return anyAlpha ? RF_PICA_LA8 : RF_PICA_L8;
        case GX_TF_IA4:
            return RF_PICA_LA4;
        case GX_TF_IA8:
            return RF_PICA_LA8;
        case GX_TF_RGB565:
            return RF_PICA_RGB565;
        case GX_TF_CMPR:
            return anyAlpha ? RF_PICA_RGBA4 : RF_PICA_ETC1;
        case GX_TF_RGB5A3:
        case GX_TF_RGBA8:
        case GX_TF_C4:
        case GX_TF_C8:
        case GX_TF_C14X2:
            return anyAlpha ? RF_PICA_RGBA4 : RF_PICA_RGB565;
        default:
            return RF_PICA_RGBA8;
    }
}

extern "C" u32 rfPicaTiledByteSize(RFPicaTexFormat fmt, u16 potW, u16 potH) {
    u32 texels = (u32)potW * (u32)potH;
    switch (fmt) {
        case RF_PICA_ETC1:   return texels / 2;
        case RF_PICA_ETC1A4: return texels;
        case RF_PICA_L4:     return texels / 2;
        case RF_PICA_LA4:    return texels;
        case RF_PICA_L8:     return texels;
        case RF_PICA_LA8:    return texels * 2;
        case RF_PICA_RGB565: return texels * 2;
        case RF_PICA_RGBA4:  return texels * 2;
        case RF_PICA_RGBA8:  return texels * 4;
        default:             return texels * 4;
    }
}

extern "C" int rfPicaFormatHasAlpha(RFPicaTexFormat fmt) {
    return fmt == RF_PICA_LA8 || fmt == RF_PICA_LA4 || fmt == RF_PICA_RGBA4 ||
           fmt == RF_PICA_RGBA8 || fmt == RF_PICA_ETC1A4;
}

static void subblockAvg(const u8* block, const u8 coords[8][2], int avgOut[3]) {
    int sumR = 0, sumG = 0, sumB = 0;
    for (int i = 0; i < 8; i++) {
        const u8* px = block + ((int)coords[i][1] * 4 + (int)coords[i][0]) * 4;
        sumR += px[0]; sumG += px[1]; sumB += px[2];
    }
    avgOut[0] = sumR / 8;
    avgOut[1] = sumG / 8;
    avgOut[2] = sumB / 8;
}

static void fitBase(const u8* block, const u8 coords[8][2],
                    int base8R, int base8G, int base8B,
                    int* tableOut, u8 selOut[8], long* errOut) {
    int pr[8], pg[8], pb[8];
    long dsum[8], dsq[8];
    for (int i = 0; i < 8; i++) {
        const u8* px = block + ((int)coords[i][1] * 4 + (int)coords[i][0]) * 4;
        pr[i] = px[0];
        pg[i] = px[1];
        pb[i] = px[2];
        const long dr = pr[i] - base8R;
        const long dg = pg[i] - base8G;
        const long db = pb[i] - base8B;
        dsum[i] = dr + dg + db;
        dsq[i] = dr * dr + dg * dg + db * db;
    }

    int baseLo = base8R < base8G ? base8R : base8G;
    if (base8B < baseLo) baseLo = base8B;
    int baseHi = base8R > base8G ? base8R : base8G;
    if (base8B > baseHi) baseHi = base8B;

    long bestErr = 0x7FFFFFFFL;
    int bestTable = 0;
    u8 bestSel[8];

    for (int t = 0; t < 8; t++) {
        long err = 0;
        u8 sel[8];
        const int reach = kEtc1Inten[t][3];
        if (baseLo - reach >= 0 && baseHi + reach <= 255) {
            long mod[4], modSq3[4];
            for (int s = 0; s < 4; s++) {
                mod[s] = 2L * kEtc1Inten[t][s];
                modSq3[s] = 3L * kEtc1Inten[t][s] * kEtc1Inten[t][s];
            }
            for (int i = 0; i < 8; i++) {
                long pixBest = 0x7FFFFFFFL;
                int pixSel = 0;
                for (int s = 0; s < 4; s++) {
                    long e = dsq[i] - mod[s] * dsum[i] + modSq3[s];
                    if (e < pixBest) { pixBest = e; pixSel = s; }
                }
                sel[i] = (u8)pixSel;
                err += pixBest;
            }
        } else {
            int qr[4], qg[4], qb[4];
            for (int s = 0; s < 4; s++) {
                const int m = kEtc1Inten[t][s];
                qr[s] = clampByte(base8R + m);
                qg[s] = clampByte(base8G + m);
                qb[s] = clampByte(base8B + m);
            }
            for (int i = 0; i < 8; i++) {
                long pixBest = 0x7FFFFFFFL;
                int pixSel = 0;
                for (int s = 0; s < 4; s++) {
                    int dr = pr[i] - qr[s];
                    int dg = pg[i] - qg[s];
                    int db = pb[i] - qb[s];
                    long e = (long)dr * dr + (long)dg * dg + (long)db * db;
                    if (e < pixBest) { pixBest = e; pixSel = s; }
                }
                sel[i] = (u8)pixSel;
                err += pixBest;
            }
        }
        if (err < bestErr) {
            bestErr = err;
            bestTable = t;
            memcpy(bestSel, sel, 8);
        }
    }

    *tableOut = bestTable;
    *errOut = bestErr;
    memcpy(selOut, bestSel, 8);
}

static void fillCoords(int flip, int sub, u8 coords[8][2]) {
    int n = 0;
    for (int a = 0; a < 4; a++) {
        for (int b = 0; b < 2; b++) {
            if (flip == 0) {
                coords[n][0] = (u8)(sub * 2 + b);
                coords[n][1] = (u8)a;
            } else {
                coords[n][0] = (u8)a;
                coords[n][1] = (u8)(sub * 2 + b);
            }
            n++;
        }
    }
}

extern "C" u64 rfEtc1EncodeBlockIndividual(const u8* block) {
    u64 best = 0;
    long bestTotal = 0x7FFFFFFFL;

    for (int flip = 0; flip < 2; flip++) {
        u8 c1[8][2], c2[8][2];
        fillCoords(flip, 0, c1);
        fillCoords(flip, 1, c2);

        int avg1[3], avg2[3];
        subblockAvg(block, c1, avg1);
        subblockAvg(block, c2, avg2);

        u8 ind1[3], ind2[3];
        int it1 = 0, it2 = 0;
        u8 isel1[8], isel2[8];
        long ie1 = 0, ie2 = 0;
        for (int c = 0; c < 3; c++) {
            ind1[c] = (u8)(avg1[c] >> 4);
            ind2[c] = (u8)(avg2[c] >> 4);
        }
        fitBase(block, c1, expand4(ind1[0]), expand4(ind1[1]), expand4(ind1[2]),
                &it1, isel1, &ie1);
        fitBase(block, c2, expand4(ind2[0]), expand4(ind2[1]), expand4(ind2[2]),
                &it2, isel2, &ie2);
        long indTotal = ie1 + ie2;

        u8 dif1[3], dif2[3];
        for (int c = 0; c < 3; c++) {
            dif1[c] = quant5(avg1[c]);
            int ideal2 = quant5(avg2[c]);
            int lo = (int)dif1[c] - 4;
            int hi = (int)dif1[c] + 3;
            if (lo < 0) lo = 0;
            if (hi > 31) hi = 31;
            int b2 = ideal2;
            if (b2 < lo) b2 = lo;
            if (b2 > hi) b2 = hi;
            dif2[c] = (u8)b2;
        }
        int dt1 = 0, dt2 = 0;
        u8 dsel1[8], dsel2[8];
        long de1 = 0, de2 = 0;
        fitBase(block, c1, expand5(dif1[0]), expand5(dif1[1]), expand5(dif1[2]),
                &dt1, dsel1, &de1);
        fitBase(block, c2, expand5(dif2[0]), expand5(dif2[1]), expand5(dif2[2]),
                &dt2, dsel2, &de2);
        long difTotal = de1 + de2;

        int useDiff = difTotal < indTotal;
        long total = useDiff ? difTotal : indTotal;
        if (total >= bestTotal) continue;
        bestTotal = total;

        int t1 = useDiff ? dt1 : it1;
        int t2 = useDiff ? dt2 : it2;
        const u8* sel1 = useDiff ? dsel1 : isel1;
        const u8* sel2 = useDiff ? dsel2 : isel2;

        u8 selGrid[4][4];
        for (int i = 0; i < 8; i++) {
            selGrid[c1[i][0]][c1[i][1]] = sel1[i];
            selGrid[c2[i][0]][c2[i][1]] = sel2[i];
        }

        u64 blk = 0;
        if (useDiff) {
            int dR = (int)dif2[0] - (int)dif1[0];
            int dG = (int)dif2[1] - (int)dif1[1];
            int dB = (int)dif2[2] - (int)dif1[2];
            blk |= (u64)(dif1[0] & 0x1F) << 59;
            blk |= (u64)(dR & 7) << 56;
            blk |= (u64)(dif1[1] & 0x1F) << 51;
            blk |= (u64)(dG & 7) << 48;
            blk |= (u64)(dif1[2] & 0x1F) << 43;
            blk |= (u64)(dB & 7) << 40;
        } else {
            blk |= (u64)(ind1[0] & 0xF) << 60;
            blk |= (u64)(ind2[0] & 0xF) << 56;
            blk |= (u64)(ind1[1] & 0xF) << 52;
            blk |= (u64)(ind2[1] & 0xF) << 48;
            blk |= (u64)(ind1[2] & 0xF) << 44;
            blk |= (u64)(ind2[2] & 0xF) << 40;
        }
        blk |= (u64)(t1 & 7) << 37;
        blk |= (u64)(t2 & 7) << 34;
        blk |= (u64)(useDiff & 1) << 33;
        blk |= (u64)(flip & 1) << 32;

        for (int x = 0; x < 4; x++) {
            for (int y = 0; y < 4; y++) {
                int p = x * 4 + y;
                u8 v = kSelIdxToEtc1[selGrid[x][y]];
                blk |= (u64)(v & 1) << p;
                blk |= (u64)((v >> 1) & 1) << (p + 16);
            }
        }
        best = blk;
    }

    return best;
}

static void gatherBlock(const u8* rgba, u16 srcW, u16 srcH,
                        u32 bx, u32 by, u8 out[16 * 4]) {
    for (int y = 0; y < 4; y++) {
        u32 sy = by + y;
        if (sy >= srcH) sy = srcH - 1;
        for (int x = 0; x < 4; x++) {
            u32 sx = bx + x;
            if (sx >= srcW) sx = srcW - 1;
            const u8* px = rgba + (sy * srcW + sx) * 4;
            u8* d = out + (y * 4 + x) * 4;
            d[0] = px[0]; d[1] = px[1]; d[2] = px[2]; d[3] = px[3];
        }
    }
}

extern "C" void rfEtc1EncodeImage(const u8* rgba, u16 srcW, u16 srcH,
                                  u16 potW, u16 potH, int withAlpha, u8* out) {
    const u32 tilesPerRow = potW >> 3;
    const u32 blockBytes = withAlpha ? 16u : 8u;

    for (u32 ty = 0; ty < (u32)(potH >> 3); ty++) {
        for (u32 tx = 0; tx < tilesPerRow; tx++) {
            for (u32 idx = 0; idx < 4; idx++) {
                u32 bx = (idx & 1);
                u32 by = (idx >> 1) & 1;
                u32 blockPixX = tx * 8 + bx * 4;
                u32 blockPixY = ty * 8 + by * 4;

                u8 blk[16 * 4];
                gatherBlock(rgba, srcW, srcH, blockPixX, blockPixY, blk);

                u32 blockIndex = (ty * tilesPerRow + tx) * 4 + idx;
                u8* dst = out + (u64)blockIndex * blockBytes;

                if (withAlpha) {
                    for (int i = 0; i < 8; i++) {
                        u8 a0 = blk[(i * 2 + 0) * 4 + 3] >> 4;
                        u8 a1 = blk[(i * 2 + 1) * 4 + 3] >> 4;
                        dst[i] = (u8)(a0 | (a1 << 4));
                    }
                    dst += 8;
                }

                u64 encoded = rfEtc1EncodeBlockIndividual(blk);
                for (int i = 0; i < 8; i++) {
                    dst[i] = (u8)((encoded >> (8 * i)) & 0xFF);
                }
            }
        }
    }
}

extern "C" void rfPicaPackNative(const u8* rgba, u16 srcW, u16 srcH,
                                 u16 potW, u16 potH, RFPicaTexFormat fmt, u8* out) {
    const u32 tilesPerRow = potW >> 3;

    for (u32 y = 0; y < potH; y++) {
        u32 sy = y < srcH ? y : (u32)(srcH - 1);
        for (u32 x = 0; x < potW; x++) {
            u32 sx = x < srcW ? x : (u32)(srcW - 1);
            const u8* px = rgba + (sy * srcW + sx) * 4;

            u32 tile = (y >> 3) * tilesPerRow + (x >> 3);
            u32 elem = tile * 64 + mortonIndex8(x & 7, y & 7);

            switch (fmt) {
                case RF_PICA_L4:
                    if (elem & 1) out[elem >> 1] |= (u8)(px[0] & 0xF0);
                    else out[elem >> 1] = (u8)(px[0] >> 4);
                    break;
                case RF_PICA_LA4:
                    out[elem] = (u8)((px[0] & 0xF0) | (px[3] >> 4));
                    break;
                case RF_PICA_L8:
                    out[elem] = px[0];
                    break;
                case RF_PICA_LA8:
                    ((u16*)out)[elem] = (u16)((px[0] << 8) | px[3]);
                    break;
                case RF_PICA_RGB565:
                    ((u16*)out)[elem] = (u16)(((px[0] & 0xF8) << 8) |
                                              ((px[1] & 0xFC) << 3) |
                                              (px[2] >> 3));
                    break;
                case RF_PICA_RGBA4: {
                    const u16 r4 = (u16)((px[0] * 15 + 127) / 255);
                    const u16 g4 = (u16)((px[1] * 15 + 127) / 255);
                    const u16 b4 = (u16)((px[2] * 15 + 127) / 255);
                    const u16 a4 = (u16)((px[3] * 15 + 127) / 255);
                    ((u16*)out)[elem] = (u16)((r4 << 12) | (g4 << 8) |
                                              (b4 << 4) | a4);
                    break;
                }
                case RF_PICA_RGBA8:
                    ((u32*)out)[elem] = ((u32)px[0] << 24) | ((u32)px[1] << 16) |
                                        ((u32)px[2] << 8) | (u32)px[3];
                    break;
                default:
                    break;
            }
        }
    }
}

extern "C" void rfPicaBuildTiled(const u8* rgba, u16 srcW, u16 srcH,
                                 u16 potW, u16 potH, RFPicaTexFormat fmt, u8* out) {
    if (fmt == RF_PICA_ETC1) {
        rfEtc1EncodeImage(rgba, srcW, srcH, potW, potH, 0, out);
    } else if (fmt == RF_PICA_ETC1A4) {
        rfEtc1EncodeImage(rgba, srcW, srcH, potW, potH, 1, out);
    } else {
        rfPicaPackNative(rgba, srcW, srcH, potW, potH, fmt, out);
    }
}

extern "C" u32 rfPicaHashDecoded(const u8* rgba, u16 srcW, u16 srcH,
                                 u8 gxFormat, RFPicaTexFormat picaFmt) {
    u32 h = 2166136261u;
    h = (h ^ 2u) * 16777619u;
    h = (h ^ srcW) * 16777619u;
    h = (h ^ srcH) * 16777619u;
    h = (h ^ gxFormat) * 16777619u;
    h = (h ^ (u32)picaFmt) * 16777619u;
    u32 bytes = (u32)srcW * (u32)srcH * 4u;
    u32 step = bytes > 4096u ? (bytes / 4096u) & ~3u : 4u;
    if (step == 0) step = 4;
    for (u32 i = 0; i < bytes; i += step) {
        h = (h ^ rgba[i]) * 16777619u;
    }
    return h;
}

extern "C" int rfPicaHalfResDims(u16 w, u16 h, u16* outW, u16* outH) {
    if (!outW || !outH) return 0;
    if (w <= 32 && h <= 32) { *outW = w; *outH = h; return 0; }
    u16 nw = (u16)(w >> 1);
    u16 nh = (u16)(h >> 1);
    if (nw < 8) nw = 8;
    if (nh < 8) nh = 8;
    if (nw >= w && nh >= h) { *outW = w; *outH = h; return 0; }
    *outW = nw;
    *outH = nh;
    return 1;
}

extern "C" void rfPicaDownscaleRGBA8(const u8* src, u16 srcW, u16 srcH,
                                     u8* dst, u16 dstW, u16 dstH) {
    for (u32 y = 0; y < (u32)dstH; y++) {
        u32 sy0 = (u32)(((u64)y * srcH) / dstH);
        u32 sy1 = sy0 + 1;
        if (sy1 >= srcH) sy1 = (u32)srcH - 1;
        for (u32 x = 0; x < (u32)dstW; x++) {
            u32 sx0 = (u32)(((u64)x * srcW) / dstW);
            u32 sx1 = sx0 + 1;
            if (sx1 >= srcW) sx1 = (u32)srcW - 1;
            const u8* p00 = src + (sy0 * srcW + sx0) * 4;
            const u8* p01 = src + (sy0 * srcW + sx1) * 4;
            const u8* p10 = src + (sy1 * srcW + sx0) * 4;
            const u8* p11 = src + (sy1 * srcW + sx1) * 4;
            u8* d = dst + (y * dstW + x) * 4;
            for (int c = 0; c < 4; c++) {
                u32 sum = (u32)p00[c] + p01[c] + p10[c] + p11[c];
                d[c] = (u8)((sum + 2) >> 2);
            }
        }
    }
}

extern "C" u16 rfPicaPotDim(u16 v) {
    u16 pot = (u16)RF_C3D_TEX_MIN_DIM;
    while (pot < v && pot < (u16)RF_C3D_TEX_MAX_DIM) pot = (u16)(pot << 1);
    return pot;
}

static void rfPicaPlanFinish(RFC3DTexturePlan* plan) {
    plan->potW = rfPicaPotDim(plan->srcW);
    plan->potH = rfPicaPotDim(plan->srcH);
    plan->hasAlpha =
        (u8)rfPicaFormatHasAlpha((RFPicaTexFormat)plan->fmt);
    plan->byteSize =
        rfPicaTiledByteSize((RFPicaTexFormat)plan->fmt, plan->potW, plan->potH);
    plan->uScale = (f32)plan->srcW / (f32)plan->potW;
    plan->vScale = (f32)plan->srcH / (f32)plan->potH;
}

extern "C" bool rfC3DTexturePlanBuild(u16 width, u16 height, const u8* rgba,
                                      u8 gxFormat, int dynamic, int halfRes,
                                      RFC3DTexturePlan* out) {
    if (!out || !rgba || width == 0 || height == 0) return false;

    memset(out, 0, sizeof(*out));
    out->srcW = width;
    out->srcH = height;

    if (halfRes) return false;

    const bool paletted = (gxFormat == GX_TF_C4 || gxFormat == GX_TF_C8 ||
                           gxFormat == GX_TF_C14X2);
    const int uiQuality = (paletted && width <= 64 && height <= 64) ? 1 : 0;
    RFPicaTexFormat fmt = rfPicaSelectFormat(gxFormat, rgba,
                                             (u32)width * (u32)height, uiQuality);
    if (dynamic) {
        if (fmt == RF_PICA_ETC1)   fmt = RF_PICA_RGB565;
        if (fmt == RF_PICA_ETC1A4) fmt = RF_PICA_RGBA4;
    }
    out->fmt = (u8)fmt;
    out->ladderStep = 0;
    rfPicaPlanFinish(out);
    return true;
}

extern "C" bool rfC3DTexturePlanDowngrade(RFC3DTexturePlan* plan,
                                          const u8* rgba) {
    (void)plan;
    (void)rgba;
    return false;
}
