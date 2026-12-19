#pragma once

#include "rainfall/render/gpu/gpu.h"

#include <cstring>

namespace rainfall::gpu {

inline bool drawCommandsShareInstanceBatch(const DrawCommand& a, const DrawCommand& b) {
    if (b.vertexCount == 0 || b.vertexCount == 1) return false;
    if (a.orthographicProjection || b.orthographicProjection) return false;
    if (a.vertexBufferHandle != b.vertexBufferHandle) return false;
    if (a.vertexOffset != b.vertexOffset) return false;
    if (a.vertexCount != b.vertexCount) return false;
    if (a.indexOffset != b.indexOffset) return false;
    if (a.indexCount != b.indexCount) return false;
    if (a.primitiveType != b.primitiveType) return false;
    if (a.pipelineKey != b.pipelineKey) return false;
    if (a.shaderHash != b.shaderHash) return false;
    if (a.boneVtxUniformOffset != b.boneVtxUniformOffset) return false;
    if (a.stateVtxUniformOffset != b.stateVtxUniformOffset) return false;
    if (a.fragUniformOffset != b.fragUniformOffset) return false;
    if (a.fragPaletteUniformOffset != b.fragPaletteUniformOffset) return false;
    if (a.numTexBindings != b.numTexBindings) return false;
    if (a.texBindingsOffset != b.texBindingsOffset) return false;
    if (a.texBindingsHash != b.texBindingsHash) return false;
    if (memcmp(&a.viewport, &b.viewport, sizeof(Viewport)) != 0) return false;
    if (memcmp(&a.scissor, &b.scissor, sizeof(Scissor)) != 0) return false;
    return true;
}

struct InstanceBatch {
    u32 instanceCount;
    u32 cmdSpan;
    bool uniformsContiguous;
};

inline InstanceBatch scanInstanceBatch(const DrawCommand* commands, u32 first, u32 endCmd,
                                       u32 maxInstances, bool instancingEnabled,
                                       u32 drawUniformStride) {
    InstanceBatch batch = {1, 1, true};
    const DrawCommand& head = commands[first];
    while (first + batch.cmdSpan < endCmd) {
        const DrawCommand& next = commands[first + batch.cmdSpan];
        if (next.vertexCount == 0) {
            batch.cmdSpan++;
            continue;
        }
        if (batch.instanceCount >= maxInstances) break;
        if (!instancingEnabled || !drawCommandsShareInstanceBatch(head, next)) break;
        if (next.drawVtxUniformOffset !=
            head.drawVtxUniformOffset + batch.instanceCount * drawUniformStride) {
            batch.uniformsContiguous = false;
        }
        batch.instanceCount++;
        batch.cmdSpan++;
    }
    return batch;
}

inline bool drawSamplesSceneDepth(const DrawCommand& cmd) {
    return (cmd.flags & kSceneDepth) != 0 && cmd.vertexCount != 0 &&
           cmd.shaderConfigOffset != 0xFFFFFFFFu && cmd.renderState.depthTest &&
           cmd.renderState.depthFunc != GX_ALWAYS;
}

inline int commandRangeSamplesSceneDepth(const FrameData* frame, u32 startCmd, u32 endCmd) {
    if (!frame) return 0;
    for (u32 i = startCmd; i < endCmd && i < frame->commandCount; i++) {
        if (drawSamplesSceneDepth(frame->commands[i])) return 1;
    }
    return 0;
}

} // namespace rainfall::gpu
