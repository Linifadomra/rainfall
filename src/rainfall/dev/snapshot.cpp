#include "rainfall/dev/snapshot.h"
#include "rainfall/dev/tweaker.h"
#include "rainfall/render/rf_host_alloc.h"

#if RAINFALL_DEV_MODE

#include <cstring>
#include <vector>
#include <string>

namespace rainfall::dev {
namespace {

using ByteVec = std::vector<u8, rainfall::HostAllocator<u8> >;

struct Snapshot {
    gpu::FrameData frame;
    ByteVec cpuBuffer;
    ByteVec cpuIndexBuffer;
    ByteVec uniformBuffer;
    ByteVec commands;
    ByteVec renderCommandBuffer;
    ByteVec texBindingsPool;
    ByteVec paletteArena;
    ByteVec paletteSnapshots;
    ByteVec pokeZData;
};

Snapshot s_snapshot;
bool s_hasSnapshot = false;
bool s_pending = false;
bool s_replayRequested = false;
FrameReplayResult s_replayResult;
std::string s_exportPath;

void copyIn(ByteVec& dst, const void* src, size_t bytes) {
    dst.resize(bytes);
    if (bytes) memcpy(dst.data(), src, bytes);
}

void capture(const gpu::FrameData* frame) {
    Snapshot& s = s_snapshot;
    s.frame = *frame;
    copyIn(s.cpuBuffer, frame->cpuBuffer, frame->cpuWriteOffset);
    copyIn(s.cpuIndexBuffer, frame->cpuIndexBuffer, frame->indexWriteOffset);
    copyIn(s.uniformBuffer, frame->uniformBuffer, frame->uniformWriteOffset);
    copyIn(s.commands, frame->commands, (size_t)frame->commandCount * sizeof(gpu::DrawCommand));
    copyIn(s.renderCommandBuffer, frame->renderCommandBuffer, frame->renderCommandWriteOffset);
    copyIn(s.texBindingsPool, frame->texBindingsPool, frame->texBindingsPoolWriteOffset);
    copyIn(s.paletteArena, frame->paletteArena, frame->paletteArenaWriteOffset);
    copyIn(s.paletteSnapshots, frame->paletteSnapshots,
           (size_t)frame->paletteSnapshotCount * sizeof(gpu::PaletteSnapshotHeader));
    const size_t pokeZBytes = frame->pokeZData
        ? (size_t)frame->pokeZW * (size_t)frame->pokeZH * sizeof(u32)
        : 0;
    copyIn(s.pokeZData, frame->pokeZData, pokeZBytes);
    s_hasSnapshot = true;
}

bool fits(const gpu::FrameData* dst) {
    const gpu::FrameData& f = s_snapshot.frame;
    return dst->cpuBufferCapacity >= f.cpuWriteOffset && dst->indexBufferCapacity >= f.indexWriteOffset &&
           dst->uniformBufferCapacity >= f.uniformWriteOffset && dst->commandCapacity >= f.commandCount &&
           dst->renderCommandBufferCapacity >= f.renderCommandWriteOffset &&
           dst->texBindingsPoolCapacity >= f.texBindingsPoolWriteOffset &&
           dst->paletteArenaCapacity >= f.paletteArenaWriteOffset &&
           dst->paletteSnapshotCapacity >= f.paletteSnapshotCount;
}

void restore(gpu::FrameData* dst) {
    const Snapshot& s = s_snapshot;
    const gpu::FrameData keep = *dst;

    *dst = s.frame;
    dst->cpuBuffer = keep.cpuBuffer;
    dst->cpuIndexBuffer = keep.cpuIndexBuffer;
    dst->uniformBuffer = keep.uniformBuffer;
    dst->commands = keep.commands;
    dst->renderCommandBuffer = keep.renderCommandBuffer;
    dst->texBindingsPool = keep.texBindingsPool;
    dst->paletteArena = keep.paletteArena;
    dst->paletteSnapshots = keep.paletteSnapshots;
    dst->imguiDrawData = keep.imguiDrawData;
    dst->cpuBufferCapacity = keep.cpuBufferCapacity;
    dst->indexBufferCapacity = keep.indexBufferCapacity;
    dst->uniformBufferCapacity = keep.uniformBufferCapacity;
    dst->commandCapacity = keep.commandCapacity;
    dst->renderCommandBufferCapacity = keep.renderCommandBufferCapacity;
    dst->texBindingsPoolCapacity = keep.texBindingsPoolCapacity;
    dst->paletteArenaCapacity = keep.paletteArenaCapacity;
    dst->paletteSnapshotCapacity = keep.paletteSnapshotCapacity;
    dst->pokeZData = keep.pokeZData;
    dst->pokeZCapacity = keep.pokeZCapacity;

    if (!s.cpuBuffer.empty()) memcpy(dst->cpuBuffer, s.cpuBuffer.data(), s.cpuBuffer.size());
    if (!s.cpuIndexBuffer.empty()) memcpy(dst->cpuIndexBuffer, s.cpuIndexBuffer.data(), s.cpuIndexBuffer.size());
    if (!s.uniformBuffer.empty()) memcpy(dst->uniformBuffer, s.uniformBuffer.data(), s.uniformBuffer.size());
    if (!s.commands.empty()) memcpy(dst->commands, s.commands.data(), s.commands.size());
    if (!s.renderCommandBuffer.empty())
        memcpy(dst->renderCommandBuffer, s.renderCommandBuffer.data(), s.renderCommandBuffer.size());
    if (!s.texBindingsPool.empty()) memcpy(dst->texBindingsPool, s.texBindingsPool.data(), s.texBindingsPool.size());
    if (!s.paletteArena.empty()) memcpy(dst->paletteArena, s.paletteArena.data(), s.paletteArena.size());
    if (!s.paletteSnapshots.empty())
        memcpy(dst->paletteSnapshots, s.paletteSnapshots.data(), s.paletteSnapshots.size());
    const u32 pokeZCount = (u32)dst->pokeZW * (u32)dst->pokeZH;
    if (pokeZCount > 0 && s.pokeZData.size() == (size_t)pokeZCount * sizeof(u32) &&
        rainfall::frame::reservePokeZ(dst, pokeZCount)) {
        memcpy(dst->pokeZData, s.pokeZData.data(), s.pokeZData.size());
    } else {
        dst->pokeZW = 0;
        dst->pokeZH = 0;
    }
}

} // namespace

const char* frameExportPath() {
    return s_exportPath.empty() ? nullptr : s_exportPath.c_str();
}

void frameReplayRequest(const char* exportPath) {
    s_exportPath = exportPath ? exportPath : "";
    s_replayRequested = true;
    s_replayResult = {};
}

FrameReplayResult* frameReplayBegin() {
    if (!s_replayRequested) return nullptr;
    s_replayRequested = false;
    return &s_replayResult;
}

const FrameReplayResult& frameReplayResult() {
    return s_replayResult;
}

} // namespace rainfall::dev

void rainfall::dev::frameSnapshotRequest() {
    s_pending = true;
}

void rainfall::dev::frameSnapshotRelease() {
    s_pending = false;
    s_hasSnapshot = false;
    Snapshot empty;
    s_snapshot = empty;
}

bool rainfall::dev::frameSnapshotPending() {
    return s_pending;
}

bool rainfall::dev::frameSnapshotActive() {
    return s_hasSnapshot;
}

u32 rainfall::dev::frameSnapshotDrawCount() {
    return s_hasSnapshot ? s_snapshot.frame.commandCount : 0;
}

bool rainfall::dev::frameSnapshotGetDraw(u32 index, gpu::DrawCommand* out) {
    if (!s_hasSnapshot || index >= s_snapshot.frame.commandCount || !out) return false;
    memcpy(out, s_snapshot.commands.data() + (size_t)index * sizeof(gpu::DrawCommand), sizeof(gpu::DrawCommand));
    return true;
}

void rainfall::dev::frameSnapshotShutdown() {
    s_replayRequested = false;
    s_exportPath.clear();
    frameSnapshotRelease();
}

void rainfall::dev::frameSnapshotApply(gpu::FrameData* frame) {
    if (!frame) return;

    if (s_pending) {
        capture(frame);
        s_pending = false;
        return;
    }
    if (!s_hasSnapshot) return;
    if (!fits(frame)) {
        s_replayRequested = false;
        return;
    }

    restore(frame);
    if (s_replayRequested && frameExportPath()) return;

    GXOverrides* ov = tweakerGetOverrides();
    if (!ov) return;
    gpu::DrawCommand* cmds = frame->commands;
    for (u32 i = 0; i < frame->commandCount; i++) {
        const bool hiddenByStop = ov->stopAfterDraw != -1 && (s32)i > ov->stopAfterDraw;
        const bool hiddenByOnly = ov->onlyDraw >= 0 && (s32)i != ov->onlyDraw;
        if (hiddenByStop || hiddenByOnly) cmds[i].vertexCount = 0;
    }
}

#endif
