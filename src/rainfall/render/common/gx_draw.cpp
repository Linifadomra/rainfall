#define TP_NO_MATH_OVERRIDE
#include "rainfall/render/gx_internal/draw.h"
#include "rainfall/render/gpu/gpu.h"
#include "rainfall/heap_diag.h"
#include <stdlib.h>
#include <string.h>
#include "cpu_track.h"

static RFDrawState s_drawState;
static bool s_initialized = false;

namespace rainfall::draw {

void init(void) {
    if (s_initialized) return;

    memset(&s_drawState, 0, sizeof(s_drawState));

    s_drawState.capacity = 4096;

    s_drawState.positions = (f32*)malloc(s_drawState.capacity * 3 * sizeof(f32));
    s_drawState.normals = (f32*)malloc(s_drawState.capacity * 3 * sizeof(f32));

    for (int i = 0; i < RF_DRAW_MAX_COLORS; i++) {
        s_drawState.colors[i] = (u8*)malloc(s_drawState.capacity * 4);
    }

    for (int i = 0; i < RF_DRAW_MAX_TEXCOORDS; i++) {
        s_drawState.texcoords[i] = (f32*)malloc(s_drawState.capacity * 2 * sizeof(f32));
    }

    s_initialized = true;
}

void shutdown(void) {
    if (!s_initialized) return;

    free(s_drawState.positions);
    free(s_drawState.normals);

    for (int i = 0; i < RF_DRAW_MAX_COLORS; i++) {
        free(s_drawState.colors[i]);
    }

    for (int i = 0; i < RF_DRAW_MAX_TEXCOORDS; i++) {
        free(s_drawState.texcoords[i]);
    }

    memset(&s_drawState, 0, sizeof(s_drawState));
    s_initialized = false;
}

RFDrawState* getState(void) {
    return &s_drawState;
}

static void rfDrawEnsureCapacity(u32 minCapacity) {
    if (s_drawState.capacity >= minCapacity) return;

    u32 newCapacity = s_drawState.capacity;
    while (newCapacity < minCapacity) {
        newCapacity *= 2;
    }

    s_drawState.positions = (f32*)realloc(s_drawState.positions, newCapacity * 3 * sizeof(f32));
    s_drawState.normals = (f32*)realloc(s_drawState.normals, newCapacity * 3 * sizeof(f32));

    for (int i = 0; i < RF_DRAW_MAX_COLORS; i++) {
        s_drawState.colors[i] = (u8*)realloc(s_drawState.colors[i], newCapacity * 4);
    }

    for (int i = 0; i < RF_DRAW_MAX_TEXCOORDS; i++) {
        s_drawState.texcoords[i] = (f32*)realloc(s_drawState.texcoords[i], newCapacity * 2 * sizeof(f32));
    }

    s_drawState.capacity = newCapacity;
}

void begin(GXPrimitive prim, GXVtxFmt vtxfmt, u16 nverts) {
    if (!s_initialized) {
        init();
    }

    rfDrawEnsureCapacity(nverts);

    s_drawState.primitive = prim;
    s_drawState.vertexFormat = vtxfmt;
    s_drawState.vertexCount = nverts;
    s_drawState.inBegin = true;
    s_drawState.currentVertex = 0;

    s_drawState.hasPosition = false;
    s_drawState.hasNormal = false;
    for (int i = 0; i < RF_DRAW_MAX_COLORS; i++) {
        s_drawState.hasColor[i] = false;
    }
    for (int i = 0; i < RF_DRAW_MAX_TEXCOORDS; i++) {
        s_drawState.hasTexCoord[i] = false;
    }

    s_drawState.curHasPosition = false;
    s_drawState.curHasNormal = false;
    for (int i = 0; i < RF_DRAW_MAX_COLORS; i++) {
        s_drawState.curHasColor[i] = false;
    }
    for (int i = 0; i < RF_DRAW_MAX_TEXCOORDS; i++) {
        s_drawState.curHasTexCoord[i] = false;
    }
    s_drawState.curTexCoordChannel = 0;
    s_drawState.curColorChannel = 0;
}

void end(void) {
    if (!s_drawState.inBegin) return;
    s_drawState.inBegin = false;
}

void position3f32(f32 x, f32 y, f32 z) {
    if (!s_drawState.inBegin) return;
    if (s_drawState.currentVertex >= s_drawState.capacity) return;

    u32 idx = s_drawState.currentVertex;
    s_drawState.positions[idx * 3 + 0] = x;
    s_drawState.positions[idx * 3 + 1] = y;
    s_drawState.positions[idx * 3 + 2] = z;

    s_drawState.hasPosition = true;
    s_drawState.curHasPosition = true;
}

void position3s16(s16 x, s16 y, s16 z, u8 frac) {
    f32 scale = 1.0f / (f32)(1 << frac);
    position3f32((f32)x * scale, (f32)y * scale, (f32)z * scale);
}

void normal3f32(f32 x, f32 y, f32 z) {
    if (!s_drawState.inBegin) return;
    if (s_drawState.currentVertex >= s_drawState.capacity) return;

    u32 idx = s_drawState.currentVertex;
    s_drawState.normals[idx * 3 + 0] = x;
    s_drawState.normals[idx * 3 + 1] = y;
    s_drawState.normals[idx * 3 + 2] = z;

    s_drawState.hasNormal = true;
    s_drawState.curHasNormal = true;
}

void normal3s16(s16 x, s16 y, s16 z, u8 frac) {
    f32 scale = (frac > 0) ? (f32)(1 << frac) : 32767.0f;
    normal3f32((f32)x / scale, (f32)y / scale, (f32)z / scale);
}

void normal3s8(s8 x, s8 y, s8 z, u8 frac) {
    f32 scale = (frac > 0) ? (f32)(1 << frac) : 127.0f;
    normal3f32((f32)x / scale, (f32)y / scale, (f32)z / scale);
}

void color1u32(u32 rgba) {
    u8 r = (rgba >> 24) & 0xFF;
    u8 g = (rgba >> 16) & 0xFF;
    u8 b = (rgba >> 8) & 0xFF;
    u8 a = rgba & 0xFF;
    color4u8(r, g, b, a);
}

void color4u8(u8 r, u8 g, u8 b, u8 a) {
    if (!s_drawState.inBegin) return;
    if (s_drawState.currentVertex >= s_drawState.capacity) return;

    u8 channel = s_drawState.curColorChannel;
    if (channel >= RF_DRAW_MAX_COLORS) channel = 0;

    u32 idx = s_drawState.currentVertex;
    s_drawState.colors[channel][idx * 4 + 0] = r;
    s_drawState.colors[channel][idx * 4 + 1] = g;
    s_drawState.colors[channel][idx * 4 + 2] = b;
    s_drawState.colors[channel][idx * 4 + 3] = a;

    s_drawState.hasColor[channel] = true;
    s_drawState.curHasColor[channel] = true;

    s_drawState.curColorChannel++;
}

void color1u16(u16 rgb) {
    u8 r = ((rgb >> 11) & 0x1F) << 3;
    u8 g = ((rgb >> 5) & 0x3F) << 2;
    u8 b = (rgb & 0x1F) << 3;
    color4u8(r, g, b, 255);
}

void texCoord2f32(f32 s, f32 t) {
    if (!s_drawState.inBegin) return;
    if (s_drawState.currentVertex >= s_drawState.capacity) return;

    u8 channel = s_drawState.curTexCoordChannel;
    if (channel >= RF_DRAW_MAX_TEXCOORDS) channel = 0;

    u32 idx = s_drawState.currentVertex;
    s_drawState.texcoords[channel][idx * 2 + 0] = s;
    s_drawState.texcoords[channel][idx * 2 + 1] = t;

    s_drawState.hasTexCoord[channel] = true;
    s_drawState.curHasTexCoord[channel] = true;

    s_drawState.curTexCoordChannel++;
}

void texCoord2s16(s16 s, s16 t, u8 frac) {
    f32 scale = 1.0f / (f32)(1 << frac);
    texCoord2f32((f32)s * scale, (f32)t * scale);
}

void texCoord2u16(u16 s, u16 t, u8 frac) {
    f32 scale = 1.0f / (f32)(1 << frac);
    texCoord2f32((f32)s * scale, (f32)t * scale);
}

void texCoord1f32(f32 s) {
    texCoord2f32(s, 0.0f);
}

void finishVertex(void) {
    if (!s_drawState.inBegin) return;

    s_drawState.currentVertex++;

    s_drawState.curHasPosition = false;
    s_drawState.curHasNormal = false;
    for (int i = 0; i < RF_DRAW_MAX_COLORS; i++) {
        s_drawState.curHasColor[i] = false;
    }
    for (int i = 0; i < RF_DRAW_MAX_TEXCOORDS; i++) {
        s_drawState.curHasTexCoord[i] = false;
    }
    s_drawState.curTexCoordChannel = 0;
    s_drawState.curColorChannel = 0;

    if (s_drawState.currentVertex >= s_drawState.vertexCount) {
        end();
    }
}

bool vertexBufferBuild(const RFDrawState* state, RFVertexBuffer* vb) {
    if (!state || !vb) return false;
    if (state->currentVertex == 0) return false;

    u32 vertCount = state->currentVertex;

    u32 vertexSize = 0;
    vb->layoutCount = 0;

    if (state->hasPosition) {
        vb->layout[vb->layoutCount].attr = GX_VA_POS;
        vb->layout[vb->layoutCount].offset = vertexSize;
        vb->layout[vb->layoutCount].size = 12;
        vb->layout[vb->layoutCount].components = 3;
        vb->layout[vb->layoutCount].compType = GX_F32;
        vb->layout[vb->layoutCount].normalized = false;
        vb->layoutCount++;
        vertexSize += 12;
    }

    if (state->hasNormal) {
        vb->layout[vb->layoutCount].attr = GX_VA_NRM;
        vb->layout[vb->layoutCount].offset = vertexSize;
        vb->layout[vb->layoutCount].size = 12;
        vb->layout[vb->layoutCount].components = 3;
        vb->layout[vb->layoutCount].compType = GX_F32;
        vb->layout[vb->layoutCount].normalized = false;
        vb->layoutCount++;
        vertexSize += 12;
    }

    for (int i = 0; i < RF_DRAW_MAX_COLORS; i++) {
        if (state->hasColor[i]) {
            vb->layout[vb->layoutCount].attr = (GXAttr)(GX_VA_CLR0 + i);
            vb->layout[vb->layoutCount].offset = vertexSize;
            vb->layout[vb->layoutCount].size = 4;
            vb->layout[vb->layoutCount].components = 4;
            vb->layout[vb->layoutCount].compType = GX_RGBA8;
            vb->layout[vb->layoutCount].normalized = true;
            vb->layoutCount++;
            vertexSize += 4;
        }
    }

    for (int i = 0; i < RF_DRAW_MAX_TEXCOORDS; i++) {
        if (state->hasTexCoord[i]) {
            vb->layout[vb->layoutCount].attr = (GXAttr)(GX_VA_TEX0 + i);
            vb->layout[vb->layoutCount].offset = vertexSize;
            vb->layout[vb->layoutCount].size = 8;
            vb->layout[vb->layoutCount].components = 2;
            vb->layout[vb->layoutCount].compType = GX_F32;
            vb->layout[vb->layoutCount].normalized = false;
            vb->layoutCount++;
            vertexSize += 8;
        }
    }

    vb->vertexSize = vertexSize;
    vb->vertexCount = vertCount;
    vb->dataSize = vertexSize * vertCount;

    vb->data = (u8*)malloc(vb->dataSize);
    if (!vb->data) return false;

    for (u32 v = 0; v < vertCount; v++) {
        u8* dst = vb->data + v * vertexSize;
        u32 offset = 0;

        if (state->hasPosition) {
            memcpy(dst + offset, &state->positions[v * 3], 12);
            offset += 12;
        }

        if (state->hasNormal) {
            memcpy(dst + offset, &state->normals[v * 3], 12);
            offset += 12;
        }

        for (int i = 0; i < RF_DRAW_MAX_COLORS; i++) {
            if (state->hasColor[i]) {
                memcpy(dst + offset, &state->colors[i][v * 4], 4);
                offset += 4;
            }
        }

        for (int i = 0; i < RF_DRAW_MAX_TEXCOORDS; i++) {
            if (state->hasTexCoord[i]) {
                memcpy(dst + offset, &state->texcoords[i][v * 2], 8);
                offset += 8;
            }
        }
    }

    return true;
}

void vertexBufferFree(RFVertexBuffer* vb) {
    if (!vb) return;

    if (vb->data) {
        free(vb->data);
    }

    memset(vb, 0, sizeof(*vb));
}

void writeFixedVertex(u8* dst, const RFDrawState* state, u32 v) {
    float* fDst;

    fDst = (float*)(dst + 0);
    if (state->hasPosition) {
        fDst[0] = state->positions[v * 3 + 0];
        fDst[1] = state->positions[v * 3 + 1];
        fDst[2] = state->positions[v * 3 + 2];
    }

    fDst = (float*)(dst + 12);
    if (state->hasNormal) {
        fDst[0] = state->normals[v * 3 + 0];
        fDst[1] = state->normals[v * 3 + 1];
        fDst[2] = state->normals[v * 3 + 2];
    }

    for (int c = 0; c < RF_DRAW_MAX_COLORS; c++) {
        u8* cDst = dst + 24 + c * 4;
        if (state->hasColor[c]) {
            cDst[0] = state->colors[c][v * 4 + 0];
            cDst[1] = state->colors[c][v * 4 + 1];
            cDst[2] = state->colors[c][v * 4 + 2];
            cDst[3] = state->colors[c][v * 4 + 3];
        } else {
            cDst[0] = cDst[1] = cDst[2] = cDst[3] = 255;
        }
    }

    for (int t = 0; t < 3; t++) {
        u32 texByteOff = (t < 2) ? (32 + t * 8) : 52;
        fDst = (float*)(dst + texByteOff);
        if (state->hasTexCoord[t]) {
            fDst[0] = state->texcoords[t][v * 2 + 0];
            fDst[1] = state->texcoords[t][v * 2 + 1];
        }
    }

}

u32 convertQuadsToTriangles(const u8* srcData, u32 vertexSize, u32 quadCount, u8* dstData) {
    u32 outputVerts = 0;

    for (u32 q = 0; q < quadCount; q++) {
        const u8* v0 = srcData + (q * 4 + 0) * vertexSize;
        const u8* v1 = srcData + (q * 4 + 1) * vertexSize;
        const u8* v2 = srcData + (q * 4 + 2) * vertexSize;
        const u8* v3 = srcData + (q * 4 + 3) * vertexSize;

        memcpy(dstData + (outputVerts + 0) * vertexSize, v0, vertexSize);
        memcpy(dstData + (outputVerts + 1) * vertexSize, v1, vertexSize);
        memcpy(dstData + (outputVerts + 2) * vertexSize, v2, vertexSize);

        memcpy(dstData + (outputVerts + 3) * vertexSize, v0, vertexSize);
        memcpy(dstData + (outputVerts + 4) * vertexSize, v2, vertexSize);
        memcpy(dstData + (outputVerts + 5) * vertexSize, v3, vertexSize);

        outputVerts += 6;
    }

    return outputVerts;
}

u32 convertFanToTriangles(const u8* srcData, u32 vertexSize, u32 srcVertCount, u8* dstData) {
    if (srcVertCount < 3) return 0;

    u32 outputVerts = 0;
    const u8* v0 = srcData;

    for (u32 i = 2; i < srcVertCount; i++) {
        const u8* v1 = srcData + (i - 1) * vertexSize;
        const u8* v2 = srcData + i * vertexSize;

        memcpy(dstData + (outputVerts + 0) * vertexSize, v0, vertexSize);
        memcpy(dstData + (outputVerts + 1) * vertexSize, v1, vertexSize);
        memcpy(dstData + (outputVerts + 2) * vertexSize, v2, vertexSize);

        outputVerts += 3;
    }

    return outputVerts;
}

u32 computeOutputVertexCount(GXPrimitive prim, u32 srcVertCount) {
    switch (prim) {
        case GX_QUADS:
            return (srcVertCount / 4) * 6;
        case GX_TRIANGLEFAN:
            return (srcVertCount >= 3) ? (srcVertCount - 2) * 3 : 0;
        default:
            return srcVertCount;
    }
}

} // namespace rainfall::draw
