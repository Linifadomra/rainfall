#include "rainfall/render/gpu/gpu.h"
#include "rainfall/render/backend.h"
#include "rainfall/render/gpu/rf_overflow_log.h"
#include "rainfall/heap_diag.h"
#include "rainfall/log.h"
#ifdef __3DS__
#include "rainfall/platform/ctru_compat.h"
#endif
#include <string.h>
#include <thread>
#include <chrono>
#include <stdlib.h>
#include <atomic>
#include <algorithm>
#include <vector>
#include <mutex>
#include <condition_variable>
#include <chrono>
#include "cpu_track.h"
#include "rainfall/render/gx_internal/device.hpp"

#ifdef RF_GPU_FRAME_TEST_ALLOCATOR
static int s_rfGPUFrameFailAfter = -1;

extern "C" void rfGPUFrameTestSetFailAfter(int count) {
    s_rfGPUFrameFailAfter = count;
}

static void* rfGPUFrameMalloc(size_t size) {
    if (s_rfGPUFrameFailAfter == 0) return NULL;
    if (s_rfGPUFrameFailAfter > 0) s_rfGPUFrameFailAfter--;
    return malloc(size);
}
#else
static void* rfGPUFrameMalloc(size_t size) {
    return malloc(size);
}
#endif

#ifndef RF_GPU_STATE_VTX_DEDUP
#define RF_GPU_STATE_VTX_DEDUP 0
#endif
#include "rainfall/render/common/gpu_threaded_internal.h"

static u8* rfGPUFrameAllocCpuBuffer(u32 size) {
#ifdef __3DS__
    return (u8*)linearAlloc(size);
#else
    return (u8*)rfGPUFrameMalloc(size);
#endif
}

static void rfGPUFrameFreeCpuBuffer(u8* buffer) {
    if (!buffer) return;
#ifdef __3DS__
    linearFree(buffer);
#else
    free(buffer);
#endif
}

static u8* rfGPUFrameGrowCpuBuffer(u8* oldBuffer, u32 oldSize, u32 newSize) {
#ifdef __3DS__
    u8* newBuffer = (u8*)linearAlloc(newSize);
    if (!newBuffer) return NULL;
    if (oldBuffer && oldSize) memcpy(newBuffer, oldBuffer, oldSize);
    if (oldBuffer) linearFree(oldBuffer);
    return newBuffer;
#else
    (void)oldSize;
    return (u8*)realloc(oldBuffer, newSize);
#endif
}

RFOverflowStats g_rfOverflowStats = {};

std::atomic<unsigned int> g_rfAsyncPipelineBuilds { 0 };

static int s_motionVelocityMRT = 0;

namespace rainfall::gpu {

int asyncPipelinePending(void) {
    return g_rfAsyncPipelineBuilds.load(std::memory_order_relaxed) != 0 ? 1 : 0;
}

void setMotionVelocityMRT(int enabled) { s_motionVelocityMRT = enabled ? 1 : 0; }
int motionVelocityMRTEnabled(void) { return s_motionVelocityMRT; }

} // namespace rainfall::gpu

std::atomic<unsigned int> g_rfRenderThreadFramesDone { 0 };
std::atomic<unsigned int> g_rfRenderThreadFramesSubmitted { 0 };

static std::mutex s_rfRenderThreadIdleMutex;
static std::condition_variable s_rfRenderThreadIdleCv;

extern "C" unsigned int rfRenderThreadFramesDone(void) {
    return g_rfRenderThreadFramesDone.load(std::memory_order_acquire);
}

extern "C" unsigned int rfRenderThreadFramesSubmitted(void) {
    return g_rfRenderThreadFramesSubmitted.load(std::memory_order_acquire);
}

void rfRenderThreadNoteFrameSubmitted(void) {
    g_rfRenderThreadFramesSubmitted.fetch_add(1, std::memory_order_release);
}

void rfRenderThreadNoteFrameDone(void) {
    {
        std::lock_guard<std::mutex> lock(s_rfRenderThreadIdleMutex);
        g_rfRenderThreadFramesDone.fetch_add(1, std::memory_order_release);
    }
    s_rfRenderThreadIdleCv.notify_all();
}

extern "C" void rfRenderThreadWaitIdle(void) {
    const unsigned int target = g_rfRenderThreadFramesSubmitted.load(std::memory_order_acquire);
    if ((int)(g_rfRenderThreadFramesDone.load(std::memory_order_acquire) - target) >= 0) {
        return;
    }

    const std::chrono::steady_clock::time_point deadline =
        std::chrono::steady_clock::now() + std::chrono::milliseconds(500);
    while ((int)(g_rfRenderThreadFramesDone.load(std::memory_order_acquire) - target) < 0) {
        if (std::chrono::steady_clock::now() >= deadline) {
            static unsigned int s_timeoutCount = 0;
            if ((s_timeoutCount++ % 16) == 0) {
                RF_WARN("render", "rfRenderThreadWaitIdle TIMED OUT (submitted=%u done=%u); "
                        "proceeding while the render thread may still be reading game memory",
                        target, g_rfRenderThreadFramesDone.load(std::memory_order_acquire));
            }
            return;
        }
        std::this_thread::sleep_for(std::chrono::microseconds(200));
    }
}

namespace rainfall::gpu {

static inline u64 rfGPUHashMix64(u64 value) {
    value ^= value >> 33;
    value *= 0xff51afd7ed558ccdULL;
    value ^= value >> 33;
    value *= 0xc4ceb9fe1a85ec53ULL;
    value ^= value >> 33;
    return value;
}

u64 hashBytes64(const void* data, u32 size, u64 seed) {
    const u8* bytes = (const u8*)data;
    u64 hash = seed ^ size;

    const u32 chunkCount = size >> 3;
    const u64* chunks = (const u64*)bytes;
    for (u32 i = 0; i < chunkCount; i++) {
        hash ^= chunks[i];
        hash *= 0x100000001b3ULL;
    }

    const u32 tail = size & 7u;
    if (tail) {
        u64 tailValue = 0;
        memcpy(&tailValue, bytes + (chunkCount << 3), tail);
        hash ^= tailValue;
        hash *= 0x100000001b3ULL;
    }

    return rfGPUHashMix64(hash);
}

u64 hashTexBindings(const RFGPUTexBinding* texBindings, u8 numTexBindings) {
    if (!texBindings || numTexBindings == 0) {
        return 0;
    }
    return hashBytes64(texBindings,
                            (u32)numTexBindings * (u32)sizeof(RFGPUTexBinding),
                            0xcbf29ce484222325ULL ^ numTexBindings);
}

} // namespace rainfall::gpu

namespace rainfall::frame {

#define RF_GPU_TEXBINDINGS_POOL_INITIAL_CAPACITY  (256u * 1024u)

#define RF_GPU_PALETTE_ARENA_INITIAL_CAPACITY   (256u * 1024u)
#if defined(__SWITCH__)
#undef RF_GPU_TEXBINDINGS_POOL_INITIAL_CAPACITY
#undef RF_GPU_PALETTE_ARENA_INITIAL_CAPACITY
#define RF_GPU_TEXBINDINGS_POOL_INITIAL_CAPACITY  (64u * 1024u)
#define RF_GPU_PALETTE_ARENA_INITIAL_CAPACITY   (64u * 1024u)
#endif
#define RF_GPU_PALETTE_SNAPSHOTS_INITIAL_COUNT  256u
#define RF_GPU_PALETTE_MAX_ENTRIES              16384u

static void rfGPUFrameReleaseAllocations(RFGPUFrameData* frame) {
    if (!frame) return;
    rfGPUFrameFreeCpuBuffer(frame->cpuBuffer);
    free(frame->cpuIndexBuffer);
    free(frame->uniformBuffer);
    free(frame->commands);
    free(frame->renderCommandBuffer);
    free(frame->texBindingsPool);
    free(frame->paletteArena);
    free(frame->paletteSnapshots);
    memset(frame, 0, sizeof(*frame));
}

void init(RFGPUFrameData* frame, u32 ringSize, u32 uniformSize, u32 maxCommands) {
    memset(frame, 0, sizeof(*frame));

    frame->cpuBufferCapacity = ringSize;
    frame->cpuBuffer = rfGPUFrameAllocCpuBuffer(frame->cpuBufferCapacity);
    if (!frame->cpuBuffer) {
        frame->cpuBufferCapacity = 0;
        return;
    }

    frame->indexBufferCapacity = ringSize / 4;
    frame->cpuIndexBuffer = (u8*)rfGPUFrameMalloc(frame->indexBufferCapacity);
    if (!frame->cpuIndexBuffer) {
        rfGPUFrameFreeCpuBuffer(frame->cpuBuffer);
        frame->cpuBuffer = NULL;
        frame->cpuBufferCapacity = 0;
        return;
    }

    frame->uniformBufferCapacity = uniformSize;
    frame->uniformBuffer = (u8*)rfGPUFrameMalloc(frame->uniformBufferCapacity);
    if (!frame->uniformBuffer) {
        rfGPUFrameReleaseAllocations(frame);
        return;
    }

    frame->commandCapacity = maxCommands;
    frame->commands = (RFGPUDrawCommand*)rfGPUFrameMalloc(
        frame->commandCapacity * sizeof(RFGPUDrawCommand));
    if (!frame->commands) {
        rfGPUFrameReleaseAllocations(frame);
        return;
    }

    frame->renderCommandBufferCapacity = RF_GPU_RENDER_COMMAND_BUFFER_SIZE;
    frame->renderCommandBuffer = (u8*)rfGPUFrameMalloc(frame->renderCommandBufferCapacity);
    if (!frame->renderCommandBuffer) {
        rfGPUFrameReleaseAllocations(frame);
        return;
    }

    frame->texBindingsPoolCapacity = RF_GPU_TEXBINDINGS_POOL_INITIAL_CAPACITY;
    frame->texBindingsPool = (u8*)rfGPUFrameMalloc(frame->texBindingsPoolCapacity);
    if (!frame->texBindingsPool) {
        rfGPUFrameReleaseAllocations(frame);
        return;
    }
    frame->texBindingsPoolWriteOffset = 0;
    frame->cachedTexBindingsOffset = RF_GPU_TEXBINDINGS_OFFSET_NONE;
    frame->cachedTexBindingsCount = 0;
    frame->cachedDrawVtxOffset = 0xFFFFFFFF;
    frame->cachedBoneVtxOffset = 0xFFFFFFFF;
    frame->cachedStateVtxOffset = 0xFFFFFFFF;
    frame->cachedFragOffset = 0xFFFFFFFF;
    frame->cachedFragPaletteOffset = 0xFFFFFFFF;
    frame->cachedShaderConfigOffset = 0xFFFFFFFF;

    frame->paletteArenaCapacity = RF_GPU_PALETTE_ARENA_INITIAL_CAPACITY;
    frame->paletteArena = (u8*)rfGPUFrameMalloc(frame->paletteArenaCapacity);
    frame->paletteArenaWriteOffset = 0;
    frame->paletteSnapshotCapacity = RF_GPU_PALETTE_SNAPSHOTS_INITIAL_COUNT;
    frame->paletteSnapshots = (RFGPUPaletteSnapshotHeader*)rfGPUFrameMalloc(
        frame->paletteSnapshotCapacity * sizeof(RFGPUPaletteSnapshotHeader));
    frame->paletteSnapshotCount = 0;
    if (!frame->paletteArena || !frame->paletteSnapshots) {
        rfGPUFrameReleaseAllocations(frame);
        return;
    }
}

void shutdown(RFGPUFrameData* frame) {
    rfGPUFrameReleaseAllocations(frame);
}

void reset(RFGPUFrameData* frame) {
    frame->cpuWriteOffset = 0;
    frame->indexWriteOffset = 0;
    frame->uniformWriteOffset = 0;
    frame->commandCount = 0;
    frame->preMergeCommandCount = 0;
    frame->postMergeCommandCount = 0;
    frame->efbCopyCount = 0;
    frame->renderCommandWriteOffset = 0;
    frame->texBindingsPoolWriteOffset = 0;
    frame->cachedTexBindingsOffset = RF_GPU_TEXBINDINGS_OFFSET_NONE;
    frame->cachedTexBindingsCount = 0;
    frame->cachedDrawVtxOffset = 0xFFFFFFFF;
    frame->cachedBoneVtxOffset = 0xFFFFFFFF;
    frame->cachedStateVtxOffset = 0xFFFFFFFF;
    frame->cachedStateVtxVersion = 0;
    frame->stateVtxDedupCount = 0;
    frame->cachedFragOffset = 0xFFFFFFFF;
    frame->cachedFragPaletteOffset = 0xFFFFFFFF;
    frame->cachedShaderConfigOffset = 0xFFFFFFFF;
    frame->cachedShaderConfigHash = 0;
    frame->paletteArenaWriteOffset = 0;
    frame->paletteSnapshotCount = 0;
    memset(frame->paletteHashSlots, 0, sizeof(frame->paletteHashSlots));
    frame->clearColor[0] = 0.0f;
    frame->clearColor[1] = 0.0f;
    frame->clearColor[2] = 0.0f;
    frame->clearColor[3] = 1.0f;
    frame->needsDepthReadback = 0;
    frame->peekZRequestCount = 0;
    frame->imguiDrawData = NULL;
    frame->mirrorMode = 0;
}

#if RF_GPU_STATE_VTX_DEDUP
static u32 rfGPUFrameFindStateVtx(const RFGPUFrameData* frame, const void* src, u64 hash) {
    for (u32 i = 0; i < frame->stateVtxDedupCount; i++) {
        if (frame->stateVtxDedupHashes[i] != hash) continue;
        const u32 off = frame->stateVtxDedupOffsets[i];
        if (memcmp(frame->uniformBuffer + off, src, sizeof(RFGPUStateVtxUniforms)) == 0) {
            return off;
        }
    }
    return 0xFFFFFFFF;
}

static void rfGPUFrameRecordStateVtx(RFGPUFrameData* frame, u32 offset, u64 hash) {
    if (frame->stateVtxDedupCount >= RF_GPU_STATE_VTX_DEDUP_MAX) return;
    frame->stateVtxDedupOffsets[frame->stateVtxDedupCount] = offset;
    frame->stateVtxDedupHashes[frame->stateVtxDedupCount] = hash;
    frame->stateVtxDedupCount++;
}
#endif

static u32 rfGPUFrameAllocTexBindings(RFGPUFrameData* frame,
                                      const RFGPUTexBinding* src,
                                      u8 numTexBindings) {
    if (!frame || !src || numTexBindings == 0) {
        return RF_GPU_TEXBINDINGS_OFFSET_NONE;
    }

    if (frame->cachedTexBindingsOffset != RF_GPU_TEXBINDINGS_OFFSET_NONE &&
        frame->cachedTexBindingsCount == numTexBindings) {
        const u8* prev = frame->texBindingsPool + frame->cachedTexBindingsOffset;
        if (memcmp(prev, src, (size_t)numTexBindings * sizeof(RFGPUTexBinding)) == 0) {
            return frame->cachedTexBindingsOffset;
        }
    }

    if (frame->texBindingsPoolWriteOffset + RF_GPU_TEXBINDINGS_SLOT_STRIDE >
        frame->texBindingsPoolCapacity) {
        u32 newCap = frame->texBindingsPoolCapacity;
        while (newCap < frame->texBindingsPoolWriteOffset + RF_GPU_TEXBINDINGS_SLOT_STRIDE) {
            newCap *= 2;
        }
        u8* newBuf = (u8*)realloc(frame->texBindingsPool, newCap);
        if (!newBuf) {
            g_rfOverflowStats.texBindingsAllocFail++;
            RF_OVERFLOW_WARN("texBindings pool realloc failed: newCap=%u (textures unbound)", newCap);
            return RF_GPU_TEXBINDINGS_OFFSET_NONE;
        }
        frame->texBindingsPool = newBuf;
        frame->texBindingsPoolCapacity = newCap;
    }

    const u32 offset = frame->texBindingsPoolWriteOffset;
    u8* dst = frame->texBindingsPool + offset;
    const u32 activeBytes = (u32)numTexBindings * (u32)sizeof(RFGPUTexBinding);
    memcpy(dst, src, activeBytes);
    if (activeBytes < RF_GPU_TEXBINDINGS_SLOT_STRIDE) {
        memset(dst + activeBytes, 0, RF_GPU_TEXBINDINGS_SLOT_STRIDE - activeBytes);
    }

    frame->texBindingsPoolWriteOffset += RF_GPU_TEXBINDINGS_SLOT_STRIDE;
    frame->cachedTexBindingsOffset = offset;
    frame->cachedTexBindingsCount = numTexBindings;
    return offset;
}

u16 snapshotPalette(RFGPUFrameData* frame, const u8* rgba, u16 numEntries, u8 format,
                    u64 contentHash) {
    if (!frame || !frame->paletteArena || !frame->paletteSnapshots || !rgba || numEntries == 0) {
        return RF_GPU_PALETTE_SNAPSHOT_NONE;
    }
    if (numEntries > RF_GPU_PALETTE_MAX_ENTRIES) {
        numEntries = (u16)RF_GPU_PALETTE_MAX_ENTRIES;
    }

    const u32 bytes = (u32)numEntries * 4u;
    if (contentHash == 0) {
        contentHash = rainfall::gpu::hashBytes64(rgba, bytes, 0x9e3779b97f4a7c15ULL ^ numEntries);
    }

    u32 insertSlot = RF_GPU_PALETTE_HASH_SLOTS;
    if (frame->paletteSnapshotCount < (RF_GPU_PALETTE_HASH_SLOTS / 2u)) {
        u32 slot = (u32)(contentHash & (RF_GPU_PALETTE_HASH_SLOTS - 1u));
        for (u32 probe = 0; probe < RF_GPU_PALETTE_HASH_SLOTS; probe++) {
            const u16 stored = frame->paletteHashSlots[slot];
            if (stored == 0) {
                insertSlot = slot;
                break;
            }
            const u32 storedIdx = (u32)stored - 1u;
            if (frame->paletteHashKeys[slot] == contentHash &&
                storedIdx < frame->paletteSnapshotCount) {
                const RFGPUPaletteSnapshotHeader& h = frame->paletteSnapshots[storedIdx];
                if (h.numEntries == numEntries && h.format == format) {
                    return (u16)storedIdx;
                }
            }
            slot = (slot + 1u) & (RF_GPU_PALETTE_HASH_SLOTS - 1u);
        }
    } else {
        for (u32 i = 0; i < frame->paletteSnapshotCount; i++) {
            const RFGPUPaletteSnapshotHeader& h = frame->paletteSnapshots[i];
            if (h.contentHash == contentHash && h.numEntries == numEntries && h.format == format) {
                return (u16)i;
            }
        }
    }

    if (frame->paletteSnapshotCount >= RF_GPU_PALETTE_SNAPSHOT_NONE) {
        return RF_GPU_PALETTE_SNAPSHOT_NONE;
    }

    if (frame->paletteArenaWriteOffset + bytes > frame->paletteArenaCapacity) {
        u32 newCap = frame->paletteArenaCapacity ? frame->paletteArenaCapacity : bytes;
        while (newCap < frame->paletteArenaWriteOffset + bytes) newCap *= 2;
        u8* newBuf = (u8*)realloc(frame->paletteArena, newCap);
        if (!newBuf) {
            return RF_GPU_PALETTE_SNAPSHOT_NONE;
        }
        frame->paletteArena = newBuf;
        frame->paletteArenaCapacity = newCap;
    }

    if (frame->paletteSnapshotCount >= frame->paletteSnapshotCapacity) {
        u32 newCap = frame->paletteSnapshotCapacity ? frame->paletteSnapshotCapacity * 2 : 64u;
        RFGPUPaletteSnapshotHeader* newArr = (RFGPUPaletteSnapshotHeader*)realloc(
            frame->paletteSnapshots, newCap * sizeof(RFGPUPaletteSnapshotHeader));
        if (!newArr) {
            return RF_GPU_PALETTE_SNAPSHOT_NONE;
        }
        frame->paletteSnapshots = newArr;
        frame->paletteSnapshotCapacity = newCap;
    }

    const u32 rgbaOffset = frame->paletteArenaWriteOffset;
    memcpy(frame->paletteArena + rgbaOffset, rgba, bytes);
    frame->paletteArenaWriteOffset += bytes;

    const u16 idx = (u16)frame->paletteSnapshotCount;
    RFGPUPaletteSnapshotHeader& h = frame->paletteSnapshots[idx];
    h.contentHash = contentHash;
    h.rgbaOffset = rgbaOffset;
    h.numEntries = numEntries;
    h.format = format;
    h._pad = 0;
    frame->paletteSnapshotCount++;
    if (insertSlot < RF_GPU_PALETTE_HASH_SLOTS) {
        frame->paletteHashKeys[insertSlot] = contentHash;
        frame->paletteHashSlots[insertSlot] = (u16)(idx + 1);
    }
    return idx;
}

const u8* getPaletteSnapshot(const RFGPUFrameData* frame, u16 idx,
                                       u8* outFormat, u16* outEntries, u64* outHash) {
    if (!frame || !frame->paletteSnapshots || idx >= frame->paletteSnapshotCount) {
        return NULL;
    }
    const RFGPUPaletteSnapshotHeader& h = frame->paletteSnapshots[idx];
    if (outFormat) *outFormat = h.format;
    if (outEntries) *outEntries = h.numEntries;
    if (outHash) *outHash = h.contentHash;
    return frame->paletteArena + h.rgbaOffset;
}

void setClearColor(RFGPUFrameData* frame, float r, float g, float b, float a) {
    if (!frame) return;
    frame->clearColor[0] = r;
    frame->clearColor[1] = g;
    frame->clearColor[2] = b;
    frame->clearColor[3] = a;
}

void growRenderCommand(RFGPUFrameData* frame, u32 needed) {
    if (!frame || needed == 0) {
        return;
    }
    if (needed > (256u * 1024 * 1024)) {
        g_rfOverflowStats.renderCommandGrowFail++;
        RF_OVERFLOW_WARN("renderCommandBuffer grow refused: needed=%u > 256MB cap", needed);
        return;
    }
    u32 newCap = frame->renderCommandBufferCapacity;
    if (newCap == 0) {
        newCap = RF_GPU_RENDER_COMMAND_BUFFER_SIZE;
    }
    u32 prevCap = 0;
    while (newCap < needed) {
        if (newCap <= prevCap) {
            g_rfOverflowStats.renderCommandGrowFail++;
            RF_OVERFLOW_WARN("renderCommandBuffer grow stuck: needed=%u cap=%u",
                             needed, frame->renderCommandBufferCapacity);
            return;
        }
        prevCap = newCap;
        newCap *= 2;
    }
    u8* newBuf = (u8*)realloc(frame->renderCommandBuffer, newCap);
    if (!newBuf) {
        g_rfOverflowStats.renderCommandGrowFail++;
        RF_OVERFLOW_WARN("renderCommandBuffer realloc failed: newCap=%u", newCap);
        return;
    }
    frame->renderCommandBuffer = newBuf;
    frame->renderCommandBufferCapacity = newCap;
}

u8* allocRenderCommandBytes(RFGPUFrameData* frame, u32 size) {
    if (!frame || !frame->renderCommandBuffer || size == 0) {
        return NULL;
    }
    if (frame->renderCommandWriteOffset + size > frame->renderCommandBufferCapacity) {
        growRenderCommand(frame, frame->renderCommandWriteOffset + size);
        if (!frame->renderCommandBuffer ||
            frame->renderCommandWriteOffset + size > frame->renderCommandBufferCapacity) {
            return NULL;
        }
    }
    u8* ptr = frame->renderCommandBuffer + frame->renderCommandWriteOffset;
    frame->renderCommandWriteOffset += size;
    return ptr;
}

u8* allocVertices(RFGPUFrameData* frame, u32 numVerts, u32* outOffset) {
    u32 size = numVerts * RF_GPU_FIXED_VERTEX_STRIDE;

    if (frame->cpuWriteOffset + size > frame->cpuBufferCapacity) {
        const u32 kMaxVertexRing = RF_GPU_RING_BUFFER_SIZE;
        u32 need = frame->cpuWriteOffset + size;
        if (need > kMaxVertexRing) {
            g_rfOverflowStats.vertexRingExhausted++;
            RF_OVERFLOW_WARN("vertex ring exhausted: used=%u cap=%u need=%u (draw dropped)",
                             frame->cpuWriteOffset, frame->cpuBufferCapacity, size);
            return NULL;
        }
        u32 newCap = frame->cpuBufferCapacity ? frame->cpuBufferCapacity : (1024u * 1024u);
        while (newCap < need) {
            if (newCap >= kMaxVertexRing / 2u) {
                newCap = kMaxVertexRing;
                break;
            }
            newCap *= 2u;
        }
        u8* newBuf = rfGPUFrameGrowCpuBuffer(frame->cpuBuffer,
                                             frame->cpuWriteOffset, newCap);
        if (!newBuf) {
            g_rfOverflowStats.vertexRingGrowFail++;
            RF_OVERFLOW_WARN("vertex ring grow failed: need=%u newCap=%u", size, newCap);
            return NULL;
        }
        frame->cpuBuffer = newBuf;
        frame->cpuBufferCapacity = newCap;
    }

    *outOffset = frame->cpuWriteOffset;
    u8* ptr = frame->cpuBuffer + frame->cpuWriteOffset;

    frame->cpuWriteOffset += size;
    return ptr;
}

void trimVertices(RFGPUFrameData* frame, u32 reservedVerts, u32 actualVerts) {
    u32 trimBytes = (reservedVerts - actualVerts) * RF_GPU_FIXED_VERTEX_STRIDE;
    if (trimBytes > 0 && frame->cpuWriteOffset >= trimBytes)
        frame->cpuWriteOffset -= trimBytes;
}

u32* allocIndices(RFGPUFrameData* frame, u32 numIndices, u32* outByteOffset) {
    u32 size = numIndices * 4;

    if (frame->indexWriteOffset + size > frame->indexBufferCapacity) {
        if (frame->indexWriteOffset == 0) {
            u32 newCap = frame->indexBufferCapacity;
            while (newCap < size) newCap *= 2;
            u8* newBuf = (u8*)realloc(frame->cpuIndexBuffer, newCap);
            if (!newBuf) {
                g_rfOverflowStats.vertexRingGrowFail++;
                RF_OVERFLOW_WARN("index ring grow failed: need=%u newCap=%u", size, newCap);
                return NULL;
            }
            frame->cpuIndexBuffer = newBuf;
            frame->indexBufferCapacity = newCap;
        } else {
            g_rfOverflowStats.vertexRingExhausted++;
            RF_OVERFLOW_WARN("index ring exhausted mid-frame: used=%u cap=%u need=%u (draw dropped)",
                             frame->indexWriteOffset, frame->indexBufferCapacity, size);
            return NULL;
        }
    }

    *outByteOffset = frame->indexWriteOffset;
    u32* ptr = (u32*)(frame->cpuIndexBuffer + frame->indexWriteOffset);

    frame->indexWriteOffset += size;
    return ptr;
}

void trimIndices(RFGPUFrameData* frame, u32 reservedIndices, u32 actualIndices) {
    u32 trimBytes = (reservedIndices - actualIndices) * 4;
    if (trimBytes > 0 && frame->indexWriteOffset >= trimBytes)
        frame->indexWriteOffset -= trimBytes;
}

void setLastDrawIndexed(RFGPUFrameData* frame, u32 indexByteOffset, u32 indexCount) {
    if (!frame || frame->commandCount == 0) return;
    RFGPUDrawCommand& cmd = frame->commands[frame->commandCount - 1];
    cmd.indexBufferHandle = 0;
    cmd.indexOffset = indexByteOffset;
    cmd.indexCount = indexCount;
}

void setLastDrawIndexedPersistent(RFGPUFrameData* frame, u32 indexBufferHandle,
                                  u32 indexByteOffset, u32 indexCount) {
    if (!frame || frame->commandCount == 0) return;
    RFGPUDrawCommand& cmd = frame->commands[frame->commandCount - 1];
    cmd.indexBufferHandle = indexBufferHandle;
    cmd.indexOffset = indexByteOffset;
    cmd.indexCount = indexCount;
}

static u32 rfGPUFrameAllocUniform(RFGPUFrameData* frame, u32 size) {
    u32 aligned = (size + 15) & ~15u;
    if (frame->uniformWriteOffset + aligned > frame->uniformBufferCapacity) {
        u32 newCap = frame->uniformBufferCapacity;
        while (newCap < frame->uniformWriteOffset + aligned) newCap *= 2;
        u8* newBuf = (u8*)realloc(frame->uniformBuffer, newCap);
        if (!newBuf) {
            g_rfOverflowStats.uniformAllocFail++;
            RF_OVERFLOW_WARN("uniform buffer realloc failed: newCap=%u (draw dropped)", newCap);
            return 0xFFFFFFFF;
        }
        frame->uniformBuffer = newBuf;
        frame->uniformBufferCapacity = newCap;
    }
    u32 offset = frame->uniformWriteOffset;
    frame->uniformWriteOffset += aligned;
    return offset;
}

static bool rfGPUFrameEnsureDrawCommandCapacity(RFGPUFrameData* frame) {
    if (!frame) {
        return false;
    }
    if (frame->commandCount < frame->commandCapacity) {
        return true;
    }
    constexpr u32 kMaxDrawCommands = 131072u;
    if (frame->commandCapacity >= kMaxDrawCommands) {
        g_rfOverflowStats.drawCommandArrayFull++;
        RF_OVERFLOW_WARN("draw command array full: cap=%u (draw dropped)",
                         frame->commandCapacity);
        return false;
    }
    u32 newCap = frame->commandCapacity ? frame->commandCapacity * 2u : 1024u;
    if (newCap > kMaxDrawCommands) {
        newCap = kMaxDrawCommands;
    }
    RFGPUDrawCommand* grown =
        (RFGPUDrawCommand*)realloc(frame->commands, newCap * sizeof(RFGPUDrawCommand));
    if (!grown) {
        g_rfOverflowStats.drawCommandArrayFull++;
        RF_OVERFLOW_WARN("draw command array grow failed: cap=%u (draw dropped)",
                         frame->commandCapacity);
        return false;
    }
    frame->commands = grown;
    frame->commandCapacity = newCap;
    return true;
}

void addDrawCommand(RFGPUFrameData* frame,
                               u64 vertexBufferHandle,
                               u32 vertexOffset, u32 vertexCount, u8 primitiveType,
                               u64 shaderHash,
                               const RFShaderConfig* shaderConfig,
                               const RFGPUDrawVtxUniforms* drawVtxUniforms,
                               const RFGPUBoneVtxUniforms* boneVtxUniforms,
                               int boneVtxDirty,
                               const RFGPUStateVtxUniforms* stateVtxUniforms,
                               int stateVtxDirty,
                               u64 stateVtxVersion,
                               const RFGPUFragUniforms* fragUniforms,
                               int fragDirty,
                               const RFGPUFragPaletteUniforms* fragPaletteUniforms,
                               const RFGPURenderState* renderState,
                               const RFGPUTexBinding* texBindings, u8 numTexBindings,
                               const RFGPUViewport* viewport, const RFGPUScissor* scissor,
                               u8 orthographicProjection,
                               u64 cachedPipelineKey) {
    if (!rfGPUFrameEnsureDrawCommandCapacity(frame)) {
        return;
    }

    u32 shaderConfigOff = 0xFFFFFFFF;
    if (shaderHash != 0 && shaderConfig) {
        if (frame->cachedShaderConfigOffset != 0xFFFFFFFF &&
            frame->cachedShaderConfigHash == shaderHash) {
            shaderConfigOff = frame->cachedShaderConfigOffset;
        } else {
            shaderConfigOff = rfGPUFrameAllocUniform(frame, sizeof(RFShaderConfig));
            if (shaderConfigOff == 0xFFFFFFFF) return;
            memcpy(frame->uniformBuffer + shaderConfigOff, shaderConfig, sizeof(RFShaderConfig));
            frame->cachedShaderConfigOffset = shaderConfigOff;
            frame->cachedShaderConfigHash = shaderHash;
        }
    }

    u32 drawOff;
    if (drawVtxUniforms && frame->cachedDrawVtxOffset != 0xFFFFFFFF) {
        const void* prev = frame->uniformBuffer + frame->cachedDrawVtxOffset;
        if (memcmp(prev, drawVtxUniforms, sizeof(RFGPUDrawVtxUniforms)) == 0) {
            drawOff = frame->cachedDrawVtxOffset;
        } else {
            drawOff = rfGPUFrameAllocUniform(frame, sizeof(RFGPUDrawVtxUniforms));
            if (drawOff == 0xFFFFFFFF) return;
            memcpy(frame->uniformBuffer + drawOff, drawVtxUniforms, sizeof(RFGPUDrawVtxUniforms));
            frame->cachedDrawVtxOffset = drawOff;
        }
    } else {
        drawOff = rfGPUFrameAllocUniform(frame, sizeof(RFGPUDrawVtxUniforms));
        if (drawOff == 0xFFFFFFFF) return;
        if (drawVtxUniforms) {
            memcpy(frame->uniformBuffer + drawOff, drawVtxUniforms, sizeof(RFGPUDrawVtxUniforms));
        } else {
            RFGPUDrawVtxUniforms* du = (RFGPUDrawVtxUniforms*)(frame->uniformBuffer + drawOff);
            memset(du, 0, sizeof(RFGPUDrawVtxUniforms));
            du->modelView[0] = du->modelView[5] = du->modelView[10] = du->modelView[15] = 1.0f;
        }
        frame->cachedDrawVtxOffset = drawOff;
    }

    u32 boneOff = 0xFFFFFFFFu;
    if (boneVtxUniforms) {
        if (!boneVtxDirty && frame->cachedBoneVtxOffset != 0xFFFFFFFFu) {
            boneOff = frame->cachedBoneVtxOffset;
        } else {
            boneOff = rfGPUFrameAllocUniform(frame, sizeof(RFGPUBoneVtxUniforms));
            if (boneOff == 0xFFFFFFFFu) return;
            memcpy(frame->uniformBuffer + boneOff, boneVtxUniforms, sizeof(RFGPUBoneVtxUniforms));
            frame->cachedBoneVtxOffset = boneOff;
        }
    }

    u32 stateOff = 0xFFFFFFFF;
#if RF_GPU_STATE_VTX_DEDUP
    u64 stateHash = 0;
#endif
    if (frame->cachedStateVtxOffset != 0xFFFFFFFF && stateVtxVersion != 0 &&
        frame->cachedStateVtxVersion == stateVtxVersion) {
        stateOff = frame->cachedStateVtxOffset;
    }
    else if (!stateVtxDirty && frame->cachedStateVtxOffset != 0xFFFFFFFF) {
        stateOff = frame->cachedStateVtxOffset;
        frame->cachedStateVtxVersion = stateVtxVersion;
    }
    else if (stateVtxUniforms && stateVtxVersion == 0 &&
               frame->cachedStateVtxOffset != 0xFFFFFFFF &&
               memcmp(frame->uniformBuffer + frame->cachedStateVtxOffset,
                      stateVtxUniforms, sizeof(RFGPUStateVtxUniforms)) == 0) {
        stateOff = frame->cachedStateVtxOffset;
    }
#if RF_GPU_STATE_VTX_DEDUP
    else if (stateVtxUniforms) {
        stateHash = hashBytes64(stateVtxUniforms, sizeof(RFGPUStateVtxUniforms),
                                     0x9e3779b97f4a7c15ULL);
        stateOff = rfGPUFrameFindStateVtx(frame, stateVtxUniforms, stateHash);
        if (stateOff != 0xFFFFFFFF) {
            frame->cachedStateVtxOffset = stateOff;
        }
    }
#endif

    if (stateOff == 0xFFFFFFFF) {
        stateOff = rfGPUFrameAllocUniform(frame, sizeof(RFGPUStateVtxUniforms));
        if (stateOff == 0xFFFFFFFF) return;
        if (stateVtxUniforms) {
            memcpy(frame->uniformBuffer + stateOff, stateVtxUniforms, sizeof(RFGPUStateVtxUniforms));
#if RF_GPU_STATE_VTX_DEDUP
            rfGPUFrameRecordStateVtx(frame, stateOff, stateHash);
#endif
        } else {
            RFGPUStateVtxUniforms* su = (RFGPUStateVtxUniforms*)(frame->uniformBuffer + stateOff);
            memset(su, 0, sizeof(RFGPUStateVtxUniforms));
            su->projection[0] = su->projection[5] = su->projection[10] = su->projection[15] = 1.0f;
            for (int i = 0; i < 10; i++) {
                su->texMtx[i][0] = su->texMtx[i][5] = su->texMtx[i][10] = su->texMtx[i][15] = 1.0f;
            }
        }
        frame->cachedStateVtxOffset = stateOff;
        frame->cachedStateVtxVersion = stateVtxVersion;
    }

    u32 fragOff;
    if (!fragDirty && frame->cachedFragOffset != 0xFFFFFFFF) {
        fragOff = frame->cachedFragOffset;
    }
    else if (fragUniforms && frame->cachedFragOffset != 0xFFFFFFFF &&
               memcmp(frame->uniformBuffer + frame->cachedFragOffset,
                      fragUniforms, sizeof(RFGPUFragUniforms)) == 0) {
        fragOff = frame->cachedFragOffset;
    }
    else {
        fragOff = rfGPUFrameAllocUniform(frame, sizeof(RFGPUFragUniforms));
        if (fragOff == 0xFFFFFFFF) return;
        if (fragUniforms) {
            memcpy(frame->uniformBuffer + fragOff, fragUniforms, sizeof(RFGPUFragUniforms));
        } else {
            memset(frame->uniformBuffer + fragOff, 0, sizeof(RFGPUFragUniforms));
        }
        frame->cachedFragOffset = fragOff;
    }

    u32 palOff = 0xFFFFFFFF;
    if (fragPaletteUniforms) {
        if (frame->cachedFragPaletteOffset != 0xFFFFFFFF &&
            memcmp(frame->uniformBuffer + frame->cachedFragPaletteOffset, fragPaletteUniforms,
                   sizeof(RFGPUFragPaletteUniforms)) == 0) {
            palOff = frame->cachedFragPaletteOffset;
        } else {
            palOff = rfGPUFrameAllocUniform(frame, sizeof(RFGPUFragPaletteUniforms));
            if (palOff == 0xFFFFFFFF) return;
            memcpy(frame->uniformBuffer + palOff, fragPaletteUniforms,
                   sizeof(RFGPUFragPaletteUniforms));
            frame->cachedFragPaletteOffset = palOff;
        }
    }

    RFGPUDrawCommand& cmd = frame->commands[frame->commandCount++];
    cmd.vertexBufferHandle = vertexBufferHandle;
    cmd.vertexOffset = vertexOffset;
    cmd.vertexCount = vertexCount;
    cmd.indexOffset = 0;
    cmd.indexCount = 0;
    cmd.indexBufferHandle = 0;
    cmd.primitiveType = primitiveType;
    cmd.orthographicProjection  = orthographicProjection;
    cmd.flags = 0;
    cmd.shaderHash = shaderHash;
    cmd.shaderConfigOffset = shaderConfigOff;
    cmd.drawVtxUniformOffset = drawOff;
    cmd.boneVtxUniformOffset = boneOff;
    cmd.stateVtxUniformOffset = stateOff;
    cmd.fragUniformOffset = fragOff;
    cmd.fragPaletteUniformOffset = palOff;
    if (cachedPipelineKey != 0) {
        cmd.pipelineKey = cachedPipelineKey;
    } else {
        cmd.pipelineKey = g_rfBackend
            ? g_rfBackend->hashPipelineKey(shaderHash, primitiveType, renderState)
            : 0;
    }
    cmd.resolvedPipeline = nullptr;

    if (renderState) {
        memcpy(&cmd.renderState, renderState, sizeof(RFGPURenderState));
    } else {
        memset(&cmd.renderState, 0, sizeof(RFGPURenderState));
        cmd.renderState.depthFunc = 3;
        cmd.renderState.depthTest = 1;
        cmd.renderState.depthWrite = 1;
        cmd.renderState.colorWrite = 1;
        cmd.renderState.alphaWrite = 1;
    }
    cmd.numTexBindings = numTexBindings;
    if (texBindings && cmd.numTexBindings > 0) {
        cmd.texBindingsOffset = rfGPUFrameAllocTexBindings(frame, texBindings, cmd.numTexBindings);
    } else {
        cmd.texBindingsOffset = RF_GPU_TEXBINDINGS_OFFSET_NONE;
    }
    if (viewport) {
        cmd.viewport = *viewport;
    } else {
        memset(&cmd.viewport, 0, sizeof(cmd.viewport));
    }
    if (scissor) {
        cmd.scissor = *scissor;
    } else {
        memset(&cmd.scissor, 0, sizeof(cmd.scissor));
    }

    cmd.texBindingsHash = 0;
}

void addDrawCommandClone(RFGPUFrameData* frame,
                                    u64 vertexBufferHandle,
                                    u32 vertexOffset, u32 vertexCount,
                                    u8 primitiveType) {
    if (!frame) return;
    if (frame->commandCount == 0) return;
    if (!rfGPUFrameEnsureDrawCommandCapacity(frame)) return;

    const RFGPUDrawCommand& src = frame->commands[frame->commandCount - 1];
    RFGPUDrawCommand& cmd = frame->commands[frame->commandCount];

    cmd = src;
    cmd.vertexBufferHandle = vertexBufferHandle;
    cmd.vertexOffset = vertexOffset;
    cmd.vertexCount = vertexCount;
    cmd.resolvedPipeline = nullptr;
    cmd.flags = (u8)(src.flags | RF_DRAW_FLAG_CLONED_FROM_PREV);

    if (primitiveType != src.primitiveType) {
        cmd.primitiveType = primitiveType;
        cmd.pipelineKey = g_rfBackend
            ? g_rfBackend->hashPipelineKey(cmd.shaderHash,
                                           primitiveType, &cmd.renderState)
            : src.pipelineKey;
    }

    frame->commandCount++;
}

void finalizeCommands(RFGPUFrameData* frame) {
    if (!frame) return;
    RFGPUDrawCommand* cmds = frame->commands;
    const u32 count = frame->commandCount;
    if (count == 0) return;

    u32 lastHashedOffset = RF_GPU_TEXBINDINGS_OFFSET_NONE - 1;
    u64 lastHash = 0;
    for (u32 i = 0; i < count; i++) {
        RFGPUDrawCommand& cmd = cmds[i];
        if (cmd.numTexBindings == 0 ||
            cmd.texBindingsOffset == RF_GPU_TEXBINDINGS_OFFSET_NONE) {
            cmd.texBindingsHash = 0;
            } else if (cmd.texBindingsOffset == lastHashedOffset) {
                cmd.texBindingsHash = lastHash;
            } else {
                const RFGPUTexBinding* bindings =
                    (const RFGPUTexBinding*)(frame->texBindingsPool + cmd.texBindingsOffset);
                lastHash = rainfall::gpu::hashTexBindings(bindings, cmd.numTexBindings);
                lastHashedOffset = cmd.texBindingsOffset;
                cmd.texBindingsHash = lastHash;
            }
        cmd.flags |= RF_DRAW_FLAG_HASH_FINALIZED;
    }
}

RFGPUFrameData* getData(RFGPUFrameData* frame) {
    return frame;
}

extern "C" u32 rfGPUFrameLiveCommandCount(void) {
    const RFGPUFrameData* f = rainfall::gx::GetDevice().GPUFrameData();
    return f ? f->commandCount : 0u;
}


u32 mergeCommands(RFGPUFrameData* frame) {
    u32 cmdCount = frame->commandCount;
    if (cmdCount < 2) return 0;

    RFGPUDrawCommand* cmds = frame->commands;
    u32 merged = 0;
    u32 copyIdx = 0;

    for (u32 i = 0; i < cmdCount - 1; ) {
        RFGPUDrawCommand& base = cmds[i];
        if (base.vertexCount == 0 || base.primitiveType != 0 || base.indexBufferHandle != 0) {
            i++;
            continue;
        }

        while (copyIdx < frame->efbCopyCount &&
               frame->efbCopies[copyIdx].afterCommandIndex <= i) {
            copyIdx++;
        }
        u32 mergeLimit = (copyIdx < frame->efbCopyCount)
            ? frame->efbCopies[copyIdx].afterCommandIndex : cmdCount;

        u32 j = i + 1;
        while (j < mergeLimit) {
            RFGPUDrawCommand& next = cmds[j];
            if (next.vertexCount == 0) { j++; continue; }

            if (next.indexBufferHandle != 0) break;
            if (next.pipelineKey != base.pipelineKey) break;
            if (next.shaderHash != base.shaderHash) break;
            if (next.vertexBufferHandle != base.vertexBufferHandle) break;
            if (next.drawVtxUniformOffset != base.drawVtxUniformOffset) break;
            if (next.boneVtxUniformOffset != base.boneVtxUniformOffset) break;
            if (next.stateVtxUniformOffset != base.stateVtxUniformOffset) break;
            if (next.fragUniformOffset != base.fragUniformOffset) break;
            if (next.fragPaletteUniformOffset != base.fragPaletteUniformOffset) break;
            if (memcmp(&next.renderState, &base.renderState, sizeof(RFGPURenderState)) != 0) break;
            if (next.numTexBindings != base.numTexBindings) break;
            if (next.numTexBindings > 0) {
                if (next.texBindingsOffset == RF_GPU_TEXBINDINGS_OFFSET_NONE ||
                    base.texBindingsOffset == RF_GPU_TEXBINDINGS_OFFSET_NONE) break;
                if ((base.flags & RF_DRAW_FLAG_HASH_FINALIZED) &&
                    (next.flags & RF_DRAW_FLAG_HASH_FINALIZED) &&
                    next.texBindingsHash != base.texBindingsHash) {
                    break;
                }
                if (next.texBindingsOffset != base.texBindingsOffset) {
                    const RFGPUTexBinding* nextBindings =
                        (const RFGPUTexBinding*)(frame->texBindingsPool + next.texBindingsOffset);
                    const RFGPUTexBinding* baseBindings =
                        (const RFGPUTexBinding*)(frame->texBindingsPool + base.texBindingsOffset);
                    const size_t bindingBytes =
                        (size_t)next.numTexBindings * sizeof(RFGPUTexBinding);
                    if (memcmp(nextBindings, baseBindings, bindingBytes) != 0) break;
                }
            } else {
                if (next.texBindingsOffset != base.texBindingsOffset &&
                    next.texBindingsOffset != RF_GPU_TEXBINDINGS_OFFSET_NONE &&
                    base.texBindingsOffset != RF_GPU_TEXBINDINGS_OFFSET_NONE) {
                    break;
                }
            }
            if (memcmp(&next.viewport, &base.viewport, sizeof(RFGPUViewport)) != 0) break;
            if (memcmp(&next.scissor, &base.scissor, sizeof(RFGPUScissor)) != 0) break;
            if (next.orthographicProjection != base.orthographicProjection) break;

            if ((base.indexCount > 0) != (next.indexCount > 0)) break;
            if (base.indexCount > 0) {
                if (next.indexOffset != base.indexOffset + base.indexCount * 4) break;
            } else {
                u32 expectedOffset = base.vertexOffset + base.vertexCount * RF_GPU_FIXED_VERTEX_STRIDE;
                if (next.vertexOffset != expectedOffset) break;
            }

            base.vertexCount += next.vertexCount;
            base.indexCount += next.indexCount;
            next.vertexCount = 0;
            next.indexCount = 0;
            merged++;
            j++;
        }
        i = j;
    }

    return merged;
}

void tripleBufferInit(RFGPUFrameTripleBuffer* tripleBuffer,
                                 u32 ringSize, u32 uniformSize, u32 maxCommands) {
    if (!tripleBuffer) return;
    memset(tripleBuffer, 0, sizeof(*tripleBuffer));
    for (u32 i = 0; i < RF_GPU_FRAME_QUEUE_DEPTH; i++) {
        init(&tripleBuffer->frames[i], ringSize, uniformSize, maxCommands);
    }
}

void tripleBufferShutdown(RFGPUFrameTripleBuffer* tripleBuffer) {
    if (!tripleBuffer) return;
    for (u32 i = 0; i < RF_GPU_FRAME_QUEUE_DEPTH; i++) {
        shutdown(&tripleBuffer->frames[i]);
    }
    memset(tripleBuffer, 0, sizeof(*tripleBuffer));
}

} // namespace rainfall::frame
