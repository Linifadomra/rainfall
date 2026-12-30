#include "deko_device.h"

#include <stratus/log.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

namespace rainfall::stratusgpu::deko {
namespace {

constexpr uint32_t kHeapBytes = 8 * 1024 * 1024;
constexpr uint32_t kCommandChunkBytes = 512 * 1024;
constexpr uint32_t kCommandFlags = DkMemBlockFlags_CpuUncached | DkMemBlockFlags_GpuCached;

}  // namespace

int Allocator::addHeap(uint32_t size, uint32_t flags, bool dedicated) {
    size = alignUp(size, DK_MEMBLOCK_ALIGNMENT);
    void* storage = std::aligned_alloc(DK_MEMBLOCK_ALIGNMENT, size);
    if (!storage) {
        stratus::logging::error("deko3d", "out of memory for %u KiB", size >> 10);
        return -1;
    }
    std::memset(storage, 0, size);
    DkMemBlockMaker maker;
    dkMemBlockMakerDefaults(&maker, m_device, size);
    maker.flags = flags;
    maker.storage = storage;
    const DkMemBlock block = dkMemBlockCreate(&maker);
    if (!block) {
        std::free(storage);
        stratus::logging::error("deko3d", "could not create a %u KiB memory block", size >> 10);
        return -1;
    }
    auto slot = std::find_if(m_heaps.begin(), m_heaps.end(),
                             [](const Heap& heap) { return !heap.block; });
    if (slot == m_heaps.end())
        slot = m_heaps.insert(m_heaps.end(), Heap{});
    *slot = {block, storage, flags, dedicated, {{0, size}}};
    return static_cast<int>(slot - m_heaps.begin());
}

void Allocator::destroyHeap(Heap& heap) {
    if (!heap.block)
        return;
    dkMemBlockDestroy(heap.block);
    std::free(heap.storage);
    heap = {};
}

Memory Allocator::allocate(uint32_t size, uint32_t alignment, uint32_t flags) {
    if (!size)
        return {};
    const std::lock_guard lock(m_mutex);
    const auto carve = [&](int index) -> Memory {
        Heap& heap = m_heaps[index];
        for (size_t i = 0; i < heap.free.size(); i++) {
            const Range range = heap.free[i];
            const uint32_t start = alignUp(range.offset, alignment);
            const uint32_t padding = start - range.offset;
            if (padding > range.size || range.size - padding < size)
                continue;
            const Range tail = {start + size, range.size - padding - size};
            heap.free.erase(heap.free.begin() + i);
            if (tail.size)
                heap.free.insert(heap.free.begin() + i, tail);
            if (padding)
                heap.free.insert(heap.free.begin() + i, Range{range.offset, padding});
            return {heap.block, start, size, index};
        }
        return {};
    };

    const bool dedicated = size > kHeapBytes / 2;
    if (!dedicated) {
        for (size_t i = 0; i < m_heaps.size(); i++) {
            if (!m_heaps[i].block || m_heaps[i].dedicated || m_heaps[i].flags != flags)
                continue;
            if (Memory memory = carve(static_cast<int>(i)))
                return memory;
        }
    }
    const int index = addHeap(dedicated ? size : kHeapBytes, flags, dedicated);
    return index < 0 ? Memory{} : carve(index);
}

void Allocator::free(Memory& memory) {
    if (!memory)
        return;
    const std::lock_guard lock(m_mutex);
    Heap& heap = m_heaps[memory.heap];
    if (heap.dedicated) {
        destroyHeap(heap);
    } else {
        auto next = std::find_if(heap.free.begin(), heap.free.end(), [&](const Range& range) {
            return range.offset > memory.offset;
        });
        next = heap.free.insert(next, {memory.offset, memory.size});
        if (next + 1 != heap.free.end() && next->offset + next->size == (next + 1)->offset) {
            next->size += (next + 1)->size;
            heap.free.erase(next + 1);
        }
        if (next != heap.free.begin() && (next - 1)->offset + (next - 1)->size == next->offset) {
            (next - 1)->size += next->size;
            heap.free.erase(next);
        }
    }
    memory = {};
}

void Allocator::shutdown() {
    for (Heap& heap : m_heaps)
        destroyHeap(heap);
    m_heaps.clear();
}

bool CommandStream::create(DkDevice device, Allocator& memory) {
    allocator = &memory;
    DkCmdBufMaker maker;
    dkCmdBufMakerDefaults(&maker, device);
    maker.userData = this;
    maker.cbAddMem = &CommandStream::grow;
    buffer = dkCmdBufCreate(&maker);
    if (!buffer)
        return false;
    grow(this, buffer, kCommandChunkBytes);
    return !chunks.empty();
}

void CommandStream::grow(void* userData, DkCmdBuf buffer, size_t required) {
    CommandStream& stream = *static_cast<CommandStream*>(userData);
    while (stream.used < stream.chunks.size()) {
        const Memory& chunk = stream.chunks[stream.used++];
        if (chunk.size >= required) {
            dkCmdBufAddMemory(buffer, chunk.block, chunk.offset, chunk.size);
            return;
        }
    }
    const uint32_t size = std::max(
        kCommandChunkBytes, alignUp(static_cast<uint32_t>(required), DK_MEMBLOCK_ALIGNMENT));
    const Memory chunk = stream.allocator->allocate(size, DK_MEMBLOCK_ALIGNMENT, kCommandFlags);
    if (!chunk)
        return;
    stream.chunks.push_back(chunk);
    stream.used = stream.chunks.size();
    dkCmdBufAddMemory(buffer, chunk.block, chunk.offset, chunk.size);
}

void CommandStream::reset() {
    dkCmdBufClear(buffer);
    used = 0;
    grow(this, buffer, 0);
}

void CommandStream::destroy() {
    if (buffer)
        dkCmdBufDestroy(buffer);
    buffer = nullptr;
    for (Memory& chunk : chunks)
        allocator->free(chunk);
    chunks.clear();
    used = 0;
}

}  // namespace rainfall::stratusgpu::deko
