#ifndef GXT_TEX_H
#define GXT_TEX_H

#include "api.h"

typedef u16 (*GxtTexel16)(int x, int y);
typedef u8 (*GxtTexel8)(int x, int y);
typedef void (*GxtTexelRgba)(int x, int y, u8 rgba[4]);

#define GXT_MIP_COLOR(level) ((u16)(((24 + (level)) << 11) | ((20 + (level) * 2) << 5) | (8 + (level))))

static inline int gxt_tiles(int size, int tile) {
    return (size + tile - 1) / tile;
}

static inline u32 gxt_size_16bit(int w, int h) {
    return gxt_tiles(w, 4) * gxt_tiles(h, 4) * 32;
}

static inline void gxt_build_16bit(u8* out, int w, int h, GxtTexel16 texel) {
    for (int ty = 0; ty < gxt_tiles(h, 4); ty++)
        for (int tx = 0; tx < gxt_tiles(w, 4); tx++)
            for (int y = 0; y < 4; y++)
                for (int x = 0; x < 4; x++) {
                    int px = tx * 4 + x;
                    int py = ty * 4 + y;
                    u16 v = (px < w && py < h) ? texel(px, py) : 0;
                    u8* p = out + ((ty * gxt_tiles(w, 4) + tx) * 16 + y * 4 + x) * 2;
                    p[0] = (u8)(v >> 8);
                    p[1] = (u8)v;
                }
}

static inline u32 gxt_size_8bit(int w, int h) {
    return gxt_tiles(w, 8) * gxt_tiles(h, 4) * 32;
}

static inline void gxt_build_8bit(u8* out, int w, int h, GxtTexel8 texel) {
    for (int ty = 0; ty < gxt_tiles(h, 4); ty++)
        for (int tx = 0; tx < gxt_tiles(w, 8); tx++)
            for (int y = 0; y < 4; y++)
                for (int x = 0; x < 8; x++) {
                    int px = tx * 8 + x;
                    int py = ty * 4 + y;
                    out[(ty * gxt_tiles(w, 8) + tx) * 32 + y * 8 + x] = (px < w && py < h) ? texel(px, py) : 0;
                }
}

static inline u32 gxt_size_4bit(int w, int h) {
    return gxt_tiles(w, 8) * gxt_tiles(h, 8) * 32;
}

static inline void gxt_build_4bit(u8* out, int w, int h, GxtTexel8 texel) {
    for (int ty = 0; ty < gxt_tiles(h, 8); ty++)
        for (int tx = 0; tx < gxt_tiles(w, 8); tx++)
            for (int y = 0; y < 8; y++)
                for (int x = 0; x < 8; x += 2) {
                    int px = tx * 8 + x;
                    int py = ty * 8 + y;
                    u8 hi = (px < w && py < h) ? (texel(px, py) & 15) : 0;
                    u8 lo = (px + 1 < w && py < h) ? (texel(px + 1, py) & 15) : 0;
                    out[(ty * gxt_tiles(w, 8) + tx) * 32 + y * 4 + x / 2] = (u8)((hi << 4) | lo);
                }
}

static inline u32 gxt_size_rgba8(int w, int h) {
    return gxt_tiles(w, 4) * gxt_tiles(h, 4) * 64;
}

static inline void gxt_build_rgba8(u8* out, int w, int h, GxtTexelRgba texel) {
    for (int ty = 0; ty < gxt_tiles(h, 4); ty++)
        for (int tx = 0; tx < gxt_tiles(w, 4); tx++)
            for (int y = 0; y < 4; y++)
                for (int x = 0; x < 4; x++) {
                    u8 c[4] = {0, 0, 0, 0};
                    if (tx * 4 + x < w && ty * 4 + y < h) {
                        texel(tx * 4 + x, ty * 4 + y, c);
                    }
                    u8* tile = out + (ty * gxt_tiles(w, 4) + tx) * 64 + (y * 4 + x) * 2;
                    tile[0] = c[3];
                    tile[1] = c[0];
                    tile[32] = c[1];
                    tile[33] = c[2];
                }
}

static inline u32 gxt_size_cmpr(int w, int h) {
    return gxt_tiles(w, 8) * gxt_tiles(h, 8) * 32;
}

static inline u32 gxt_cmpr_hash(u32 v) {
    v ^= v >> 16;
    v *= 0x7FEB352Du;
    v ^= v >> 15;
    v *= 0x846CA68Bu;
    v ^= v >> 16;
    return v;
}

static inline void gxt_build_cmpr(u8* out, int w, int h, u32 seed) {
    const int blocks = gxt_tiles(w, 8) * gxt_tiles(h, 8) * 4;
    for (int i = 0; i < blocks; i++) {
        u32 a = gxt_cmpr_hash(seed * 977u + (u32)i * 3u + 1u);
        u32 b = gxt_cmpr_hash(seed * 977u + (u32)i * 3u + 2u);
        u32 c = gxt_cmpr_hash(seed * 977u + (u32)i * 3u + 3u);
        u16 c0 = (u16)a;
        u16 c1 = (u16)(a >> 16);
        const int punch = (b & 3) == 0;
        if (punch ? c0 > c1 : c0 <= c1) {
            u16 t = c0;
            c0 = c1;
            c1 = t;
        }
        u8* p = out + i * 8;
        p[0] = (u8)(c0 >> 8);
        p[1] = (u8)c0;
        p[2] = (u8)(c1 >> 8);
        p[3] = (u8)c1;
        p[4] = (u8)c;
        p[5] = (u8)(c >> 8);
        p[6] = (u8)(c >> 16);
        p[7] = (u8)(c >> 24);
    }
}

#endif
