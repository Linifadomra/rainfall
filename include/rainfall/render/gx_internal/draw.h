#pragma once

#ifndef RAINFALL_GX_DRAW_H
#define RAINFALL_GX_DRAW_H

#include "dolphin/types.h"
#include "dolphin/gx/GXEnum.h"

namespace rainfall::draw {
inline constexpr int kMaxVerts = 65536;
inline constexpr int kMaxTexcoords = 8;
inline constexpr int kMaxColors = 2;
} // namespace rainfall::draw

namespace rainfall {
struct DrawState {
    GXPrimitive primitive;
    u16 vertexCount;
    GXVtxFmt vertexFormat;

    bool inBegin;
    u32 currentVertex;

    f32* positions;
    f32* normals;
    u8* colors[draw::kMaxColors];
    f32* texcoords[draw::kMaxTexcoords];

    bool hasPosition;
    bool hasNormal;
    bool hasColor[draw::kMaxColors];
    bool hasTexCoord[draw::kMaxTexcoords];

    bool curHasPosition;
    bool curHasNormal;
    bool curHasColor[draw::kMaxColors];
    bool curHasTexCoord[draw::kMaxTexcoords];

    u8 curTexCoordChannel;
    u8 curColorChannel;

    u32 capacity;
};
} // namespace rainfall

namespace rainfall {
struct VertexBuffer {
    u8* data;
    u32 dataSize;

    u32 vertexSize;
    u32 vertexCount;

    struct {
        GXAttr attr;
        u32 offset;
        u32 size;
        u32 components;
        GXCompType compType;
        bool normalized;
    } layout[16];
    u32 layoutCount;
};
} // namespace rainfall

namespace rainfall::draw {

void init();
void shutdown();
DrawState* getState();

void begin(GXPrimitive prim, GXVtxFmt vtxfmt, u16 nverts);
void end();

void position3f32(f32 x, f32 y, f32 z);
void position3s16(s16 x, s16 y, s16 z, u8 frac);

void normal3f32(f32 x, f32 y, f32 z);
void normal3s16(s16 x, s16 y, s16 z, u8 frac);
void normal3s8(s8 x, s8 y, s8 z, u8 frac);

void color1u32(u32 rgba);
void color4u8(u8 r, u8 g, u8 b, u8 a);
void color1u16(u16 rgb);

void texCoord2f32(f32 s, f32 t);
void texCoord2s16(s16 s, s16 t, u8 frac);
void texCoord2u16(u16 s, u16 t, u8 frac);
void texCoord1f32(f32 s);

void finishVertex();

bool vertexBufferBuild(const DrawState* state, VertexBuffer* vb);
void vertexBufferFree(VertexBuffer* vb);

void writeFixedVertex(u8* dst, const DrawState* state, u32 v);

u32 convertQuadsToTriangles(const u8* srcData, u32 vertexSize, u32 quadCount, u8* dstData);
u32 convertFanToTriangles(const u8* srcData, u32 vertexSize, u32 srcVertCount, u8* dstData);

u32 computeOutputVertexCount(GXPrimitive prim, u32 srcVertCount);

}

#endif
