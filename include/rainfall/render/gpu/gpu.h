#pragma once

#ifndef RAINFALL_GPU_H
#define RAINFALL_GPU_H

#include "dolphin/types.h"
#include "rainfall/render/gx_internal/shader.h"
#include <cstring>

#if PLATFORM_ANDROID || PLATFORM_IOS
#define RF_GPU_RING_BUFFER_SIZE    (8 * 1024 * 1024)
#define RF_GPU_MAX_DRAW_COMMANDS   16384
#else
#define RF_GPU_RING_BUFFER_SIZE    (32 * 1024 * 1024)
#define RF_GPU_MAX_DRAW_COMMANDS   65536
#endif
#define RF_GPU_UNIFORM_BUFFER_SIZE (4 * 1024 * 1024)
#define RF_GPU_RENDER_COMMAND_BUFFER_SIZE (4 * 1024 * 1024)
#define RF_GPU_MAX_EFB_COPIES      64
#define RF_GPU_FRAME_QUEUE_DEPTH   3
#define RF_GPU_TEXTURE_DESTROY_DELAY (2 * RF_GPU_FRAME_QUEUE_DEPTH + 2)
#define RF_GPU_PEEKZ_MAX           64

#define RF_PIPELINE_CACHE_VERSION 21

#define RF_GPU_FIXED_VERTEX_STRIDE 60
#define RF_VTX_BONE_MASK           0xFFu
#define RF_VTX_TEXMTX_SHIFT        8
#define RF_VTX_TEXMTX_SLOTS        6
#define RF_MAX_TEXMTX_SLOTS        10
#define RF_VTX_TEXMTX_IDENTITY     0xFu
#define RF_GPU_MAX_BONE_MATRICES   20
#define RF_GPU_STATE_VTX_DEDUP_MAX 64

#if defined(__APPLE__)
#define RF_GPU_MOTION_VECTORS 1
#else
#define RF_GPU_MOTION_VECTORS 0
#endif

#define RF_GPU_STRINGIFY_INNER(x) #x
#define RF_GPU_STRINGIFY(x) RF_GPU_STRINGIFY_INNER(x)

#define RF_GPU_DRAW_UNIFORM_BLOCK_LIMIT 16384
#if RF_GPU_MOTION_VECTORS
#define RF_GPU_MAX_DRAW_INSTANCES 64
#else
#define RF_GPU_MAX_DRAW_INSTANCES 128
#endif

#define RF_GPU_ATTR_POSITION  0
#define RF_GPU_ATTR_NORMAL    1
#define RF_GPU_ATTR_COLOR0    2
#define RF_GPU_ATTR_COLOR1    3
#define RF_GPU_ATTR_TEX0      4
#define RF_GPU_ATTR_TEX1      5
#define RF_GPU_ATTR_TEX2      6
#define RF_GPU_ATTR_TEX3      7
#define RF_GPU_ATTR_TEX4      8
#define RF_GPU_ATTR_TEX5      9
#define RF_GPU_ATTR_TEX6      10
#define RF_GPU_ATTR_TEX7      11

namespace rainfall::gpu {
struct LightData {
    float pos[4];
    float dir[4];
    float color[4];
    float cosAtt[4];
    float distAtt[4];
};
} // namespace rainfall::gpu

namespace rainfall::gpu {
struct VertUniforms {
    float projection[16];
    float modelView[16];
    float texMtx[10][16];
    float ptTexMtx[10][16];
    rainfall::gpu::LightData lights[8];
    float matColor[2][4];
    float ambColor[2][4];
    u32 lightMask[4];
    float normalMatrix[16];
};
} // namespace rainfall::gpu

namespace rainfall::gpu {
struct DrawVtxUniforms {
    float modelView[16];
#if RF_GPU_MOTION_VECTORS
    float prevModelView[16];
#endif
    float normalMtx[3][4];
};
} // namespace rainfall::gpu

namespace rainfall::gpu {
struct BoneVtxUniforms {
    float boneMtx[RF_GPU_MAX_BONE_MATRICES][16];
#if RF_GPU_MOTION_VECTORS
    float prevBoneMtx[RF_GPU_MAX_BONE_MATRICES][16];
    float prevProjection[16];
#endif
    u32   hasBones;
    u32   _pad[3];
    float boneNrmMtx[RF_GPU_MAX_BONE_MATRICES][3][4];
};
} // namespace rainfall::gpu

namespace rainfall::gpu {
struct StateVtxUniforms {
    float projection[16];
    float texMtx[10][16];
    float ptTexMtx[10][16];
    rainfall::gpu::LightData lights[8];
    float matColor[2][4];
    float ambColor[2][4];
    u32 lightMask[4];
    float time;
    float resolutionX;
    float resolutionY;
    float _timePad;
};
} // namespace rainfall::gpu

namespace rainfall::gpu {
struct FragUniforms {
    float tevReg[4][4];
    float kColor[4][4];
    float matColor[2][4];
    float ambColor[2][4];
    float fogColor[4];
    float fogParams[4];
    float indTexMtx[3][4];
    float indTexMtxScale[3][4];
    float texCoordManual[4];
    float texSize[8][4];
    float time;
    float _timePad[3];
    float texCoordScale[8][4];
    float fogRangeK[3][4];
};
} // namespace rainfall::gpu

namespace rainfall::gpu {
struct FragPaletteUniforms {
    float palette[256][4];
};
} // namespace rainfall::gpu

namespace rainfall::gpu {
struct RenderState {
    u8 blendMode;
    u8 srcFactor;
    u8 dstFactor;
    u8 logicOp;
    u8 depthTest;
    u8 depthFunc;
    u8 depthWrite;
    u8 cullMode;
    u8 colorWrite;
    u8 alphaWrite;
    u8 dstAlphaEnabled;
    u8 depthClip;
};
} // namespace rainfall::gpu

#define RF_GPU_PALETTE_SNAPSHOT_NONE 0xFFFFu

namespace rainfall::gpu {
struct TexBinding {
    void* texture;
    void* sampler;
    const void* sourceData;
    u16 width;
    u16 height;
    u8 wrapS;
    u8 wrapT;
    u8 minFilter;
    u8 magFilter;
    u8 format;
    u8 maxAniso;
    u16 tlutIdx;
    u16 paletteSnapshotIdx;
    u8 maxLOD;
    u8 biasClamp;
    u8 doEdgeLod;
    u8 _pad;
    f32 minLOD;
    f32 maxLODFloat;
    f32 lodBias;
};
} // namespace rainfall::gpu

namespace rainfall::gpu {
struct PaletteSnapshotHeader {
    u64 contentHash;
    u32 rgbaOffset;
    u16 numEntries;
    u8  format;
    u8  _pad;
};
} // namespace rainfall::gpu

namespace rainfall::gpu {
struct Viewport {
    float x, y, w, h;
    float minDepth, maxDepth;
};
} // namespace rainfall::gpu

namespace rainfall::gpu {
struct Scissor {
    s32 x, y, w, h;
};
} // namespace rainfall::gpu

#define RF_DRAW_FLAG_CLONED_FROM_PREV  0x01u
#define RF_DRAW_FLAG_HASH_FINALIZED    0x02u
#define RF_DRAW_FLAG_SCENE_DEPTH       0x04u
#define RF_GPU_TEXBINDINGS_OFFSET_NONE  0xFFFFFFFFu
#define RF_GPU_TEXBINDINGS_SLOT_STRIDE  ((u32)(8u * sizeof(rainfall::gpu::TexBinding)))

namespace rainfall::gpu {
struct DrawCommand {
    u32 vertexOffset;
    u32 vertexCount;
    u32 indexOffset;
    u32 indexCount;
    u64 vertexBufferHandle;
    u8 primitiveType;
    u8 numTexBindings;
    u8 orthographicProjection;
    u8 flags;
    u64 shaderHash;
    u32 shaderConfigOffset;
    u32 drawVtxUniformOffset;
    u32 boneVtxUniformOffset;
    u32 stateVtxUniformOffset;
    u32 fragUniformOffset;
    u32 fragPaletteUniformOffset;
    u32 texBindingsOffset;
    u64 pipelineKey;
    u64 texBindingsHash;
    void* resolvedPipeline;
    rainfall::gpu::RenderState renderState;
    rainfall::gpu::Viewport viewport;
    rainfall::gpu::Scissor scissor;
};
} // namespace rainfall::gpu

namespace rainfall::gpu {
struct EFBCopyCmd {
    u32 afterCommandIndex;
    u16 srcX, srcY, srcW, srcH;
    u16 dstW, dstH;
    const void* destPtr;
    u8 clear;
    u8 isDepth;
    u8 nearestFilter;
    u8 isCtf;
    u8 clearR, clearG, clearB, clearA;
    u8 kind;
};
} // namespace rainfall::gpu

#define RF_EFB_COPY_KIND_TEXTURE      0
#define RF_EFB_COPY_KIND_SAVE_COLOR   1
#define RF_EFB_COPY_KIND_RESTORE_COLOR 2

typedef enum RFGPURenderCommandOpcode {
    RF_GPU_CMD_INVALID = 0,
    RF_GPU_CMD_GX_SET_ZMODE,
    RF_GPU_CMD_GX_SET_ZCOMPLOC,
    RF_GPU_CMD_GX_SET_ZTEXTURE,
    RF_GPU_CMD_GX_SET_BLEND_MODE,
    RF_GPU_CMD_GX_SET_COLOR_UPDATE,
    RF_GPU_CMD_GX_SET_ALPHA_UPDATE,
    RF_GPU_CMD_GX_SET_DST_ALPHA,
    RF_GPU_CMD_GX_SET_CULL_MODE,
    RF_GPU_CMD_GX_SET_TEX_COPY_SRC,
    RF_GPU_CMD_GX_SET_TEX_COPY_DST,
    RF_GPU_CMD_GX_SET_COPY_CLEAR,
    RF_GPU_CMD_GX_SET_VTX_DESC,
    RF_GPU_CMD_GX_SET_VTX_DESCV,
    RF_GPU_CMD_GX_CLEAR_VTX_DESC,
    RF_GPU_CMD_GX_SET_VTX_ATTR_FMT,
    RF_GPU_CMD_GX_SET_VTX_ATTR_FMTV,
    RF_GPU_CMD_GX_SET_ARRAY,
    RF_GPU_CMD_GX_SET_ARRAY_NATIVE_ENDIAN,
    RF_GPU_CMD_GX_SET_TEX_COORD_GEN2,
    RF_GPU_CMD_GX_SET_NUM_TEX_GENS,
    RF_GPU_CMD_GX_SET_PROJECTION,
    RF_GPU_CMD_GX_LOAD_POS_MTX_IMM,
    RF_GPU_CMD_GX_LOAD_NRM_MTX_IMM,
    RF_GPU_CMD_GX_LOAD_NRM_MTX_IMM_3X3,
    RF_GPU_CMD_GX_SET_CURRENT_MTX,
    RF_GPU_CMD_GX_LOAD_TEX_MTX_IMM,
    RF_GPU_CMD_GX_SET_VIEWPORT,
    RF_GPU_CMD_GX_SET_SCISSOR,
    RF_GPU_CMD_GX_SET_CLIP_MODE,
    RF_GPU_CMD_GX_SET_NUM_CHANS,
    RF_GPU_CMD_GX_SET_CHAN_CTRL,
    RF_GPU_CMD_GX_SET_CHAN_AMB_COLOR,
    RF_GPU_CMD_GX_SET_CHAN_MAT_COLOR,
    RF_GPU_CMD_GX_LOAD_LIGHT_OBJ_IMM,
    RF_GPU_CMD_GX_SET_FOG,
    RF_GPU_CMD_GX_SET_FOG_COLOR,
    RF_GPU_CMD_GX_SET_FOG_RANGE_ADJ,
    RF_GPU_CMD_GX_SET_TEV_COLOR_IN,
    RF_GPU_CMD_GX_SET_TEV_ALPHA_IN,
    RF_GPU_CMD_GX_SET_TEV_COLOR_OP,
    RF_GPU_CMD_GX_SET_TEV_ALPHA_OP,
    RF_GPU_CMD_GX_SET_TEV_COLOR,
    RF_GPU_CMD_GX_SET_TEV_COLOR_S10,
    RF_GPU_CMD_GX_SET_TEV_KCOLOR,
    RF_GPU_CMD_GX_SET_TEV_KCOLOR_SEL,
    RF_GPU_CMD_GX_SET_TEV_KALPHA_SEL,
    RF_GPU_CMD_GX_SET_TEV_SWAP_MODE,
    RF_GPU_CMD_GX_SET_TEV_SWAP_MODE_TABLE,
    RF_GPU_CMD_GX_SET_TEV_ORDER,
    RF_GPU_CMD_GX_SET_NUM_TEV_STAGES,
    RF_GPU_CMD_GX_SET_ALPHA_COMPARE,
    RF_GPU_CMD_GX_SET_NUM_IND_STAGES,
    RF_GPU_CMD_GX_SET_IND_TEX_ORDER,
    RF_GPU_CMD_GX_SET_IND_TEX_COORD_SCALE,
    RF_GPU_CMD_GX_SET_IND_TEX_MTX,
    RF_GPU_CMD_GX_SET_TEV_DIRECT,
    RF_GPU_CMD_GX_SET_TEV_INDIRECT,
    RF_GPU_CMD_GX_LOAD_TEX_OBJ,
    RF_GPU_CMD_GX_LOAD_TLUT,
    RF_GPU_CMD_GX_CALL_DISPLAY_LIST,
} RFGPURenderCommandOpcode;

namespace rainfall::gpu {
struct FrameData {
    u8* cpuBuffer;
    u32 cpuBufferCapacity;
    u32 cpuWriteOffset;

    u8* cpuIndexBuffer;
    u32 indexBufferCapacity;
    u32 indexWriteOffset;

    u8* uniformBuffer;
    u32 uniformBufferCapacity;
    u32 uniformWriteOffset;

    rainfall::gpu::DrawCommand* commands;
    u32 commandCapacity;
    u32 commandCount;
    u32 preMergeCommandCount;
    u32 postMergeCommandCount;

    rainfall::gpu::EFBCopyCmd efbCopies[RF_GPU_MAX_EFB_COPIES];
    u32 efbCopyCount;

    u8* renderCommandBuffer;
    u32 renderCommandBufferCapacity;
    u32 renderCommandWriteOffset;

    u8* texBindingsPool;
    u32 texBindingsPoolCapacity;
    u32 texBindingsPoolWriteOffset;
    u32 cachedTexBindingsOffset;
    u8  cachedTexBindingsCount;
    u8  _texBindingsPad[3];

    u8* paletteArena;
    u32 paletteArenaCapacity;
    u32 paletteArenaWriteOffset;
    rainfall::gpu::PaletteSnapshotHeader* paletteSnapshots;
    u32 paletteSnapshotCount;
    u32 paletteSnapshotCapacity;

    u32 cachedDrawVtxOffset;
    u32 cachedBoneVtxOffset;
    u32 cachedStateVtxOffset;
    u32 stateVtxDedupOffsets[RF_GPU_STATE_VTX_DEDUP_MAX];
    u64 stateVtxDedupHashes[RF_GPU_STATE_VTX_DEDUP_MAX];
    u32 stateVtxDedupCount;
    u32 cachedFragOffset;
    u32 cachedShaderConfigOffset;
    u64 cachedShaderConfigHash;
    float clearColor[4];
    u8 needsDepthReadback;
    u8 peekZRequestCount;
    u8 _peekZPad[3];
    s16 peekZRequestX[RF_GPU_PEEKZ_MAX];
    s16 peekZRequestY[RF_GPU_PEEKZ_MAX];
    void* imguiDrawData;
    u8 mirrorMode;
};
} // namespace rainfall::gpu

namespace rainfall::gpu {
struct FrameTripleBuffer {
    rainfall::gpu::FrameData frames[RF_GPU_FRAME_QUEUE_DEPTH];
    u32 cpuWriteIndex;
    u32 submitIndex;
    u32 gpuReadIndex;
};
} // namespace rainfall::gpu

namespace rainfall::gpu {

u64  hashBytes64(const void* data, u32 size, u64 seed);

int asyncPipelinePending(void);

void setMotionXformKey(u64 key);
u64  getMotionXformKey(void);
void motionXformBeginFrame(void);
void setMotionVelocityMRT(int enabled);
int  motionVelocityMRTEnabled(void);

u64 hashTexBindings(const TexBinding* texBindings, u8 numTexBindings);

} // namespace rainfall::gpu

namespace rainfall::frame {

void init(gpu::FrameData* frame, u32 ringSize, u32 uniformSize, u32 maxCommands);
void shutdown(gpu::FrameData* frame);
void reset(gpu::FrameData* frame);
void setClearColor(gpu::FrameData* frame, float r, float g, float b, float a);
u8* allocRenderCommandBytes(gpu::FrameData* frame, u32 size);
void growRenderCommand(gpu::FrameData* frame, u32 needed);

static inline void pushByte(gpu::FrameData* frame, u8 value) {
    if (!frame || !frame->renderCommandBuffer) return;
    if (frame->renderCommandWriteOffset + 1 > frame->renderCommandBufferCapacity) {
        growRenderCommand(frame, frame->renderCommandWriteOffset + 1);
        if (!frame->renderCommandBuffer ||
            frame->renderCommandWriteOffset + 1 > frame->renderCommandBufferCapacity) {
            return;
        }
    }
    frame->renderCommandBuffer[frame->renderCommandWriteOffset++] = value;
}

static inline void pushBytes(gpu::FrameData* frame, const void* data, u32 size) {
    if (!frame || !frame->renderCommandBuffer || !data || size == 0) return;
    if (frame->renderCommandWriteOffset + size > frame->renderCommandBufferCapacity) {
        growRenderCommand(frame, frame->renderCommandWriteOffset + size);
        if (!frame->renderCommandBuffer ||
            frame->renderCommandWriteOffset + size > frame->renderCommandBufferCapacity) {
            return;
        }
    }
    memcpy(frame->renderCommandBuffer + frame->renderCommandWriteOffset, data, size);
    frame->renderCommandWriteOffset += size;
}

u8*  allocVertices(gpu::FrameData* frame, u32 numVerts, u32* outOffset);
void trimVertices(gpu::FrameData* frame, u32 reservedVerts, u32 actualVerts);
u32* allocIndices(gpu::FrameData* frame, u32 numIndices, u32* outByteOffset);
void trimIndices(gpu::FrameData* frame, u32 reservedIndices, u32 actualIndices);
void setLastDrawIndexed(gpu::FrameData* frame, u32 indexByteOffset, u32 indexCount);
void addDrawCommand(gpu::FrameData* frame,
                               u64 vertexBufferHandle,
                               u32 vertexOffset, u32 vertexCount, u8 primitiveType,
                               u64 shaderHash,
                               const shader::Config* shaderConfig,
                               const gpu::DrawVtxUniforms* drawVtxUniforms,
                               const gpu::BoneVtxUniforms* boneVtxUniforms,
                               int boneVtxDirty,
                               const gpu::StateVtxUniforms* stateVtxUniforms,
                               int stateVtxDirty,
                               const gpu::FragUniforms* fragUniforms,
                               int fragDirty,
                               const gpu::FragPaletteUniforms* fragPaletteUniforms,
                               const gpu::RenderState* renderState,
                               const gpu::TexBinding* texBindings, u8 numTexBindings,
                               const gpu::Viewport* viewport, const gpu::Scissor* scissor,
                               u8 orthographicProjection,
                               u64 cachedPipelineKey);

void addDrawCommandClone(gpu::FrameData* frame,
                                    u64 vertexBufferHandle,
                                    u32 vertexOffset, u32 vertexCount,
                                    u8 primitiveType);

u16 snapshotPalette(gpu::FrameData* frame, const u8* rgba, u16 numEntries, u8 format);
const u8* getPaletteSnapshot(const gpu::FrameData* frame, u16 idx,
                                       u8* outFormat, u16* outEntries, u64* outHash);

void finalizeCommands(gpu::FrameData* frame);

gpu::FrameData* getData(gpu::FrameData* frame);
u32 mergeCommands(gpu::FrameData* frame);
void tripleBufferInit(gpu::FrameTripleBuffer* tripleBuffer,
                                 u32 ringSize, u32 uniformSize, u32 maxCommands);
void tripleBufferShutdown(gpu::FrameTripleBuffer* tripleBuffer);

} // namespace rainfall::frame

#endif
