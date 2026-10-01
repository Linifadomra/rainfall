#include "rainfall/render/gx_state_memo.h"

#include "rainfall/phase.h"
#include "rainfall/render/gx_internal/device.hpp"
#include "rainfall/render/gx_internal/internal.h"
#include "rainfall/render/rf_host_alloc.h"

#include <stddef.h>
#include <string.h>

#include <functional>
#include <iterator>
#include <unordered_map>
#include <vector>

namespace {

static_assert(sizeof(RFGXState) <= 0xFFFFu, "state offsets must fit in 16 bits");
static_assert(sizeof(RFGXState) % 4u == 0, "state is scanned in 32-bit words");

constexpr u32 kMaxListBytes = 4096;
constexpr u32 kMaxEntries = 1536;
constexpr u32 kEvictAge = 60;
constexpr u8 kMaxMismatches = 3;
constexpr u32 kCompilesPerEpoch = 32;
constexpr u32 kSlotCount = 256;
constexpr u32 kBPCommandBytes = 5;
constexpr u32 kCPCommandBytes = 6;
constexpr u8 kBPMaskRegister = 0xFE;

enum class MemoKind : u8 {
    Pending,
    Compiled,
    Generic,
};

struct MemoRun {
    u16 offset;
    u16 length;
};

template <typename T>
using HostVector = std::vector<T, RFHostAllocator<T>>;

struct MemoEntry {
    HostVector<u8> source;
    HostVector<u8> residual;
    HostVector<u8> values;
    HostVector<MemoRun> runs;
    u32 nbytes = 0;
    u32 dirty = 0;
    u32 layoutGenDelta = 0;
    u32 lastEpoch = 0;
    u8 mismatches = 0;
    MemoKind kind = MemoKind::Pending;
};

using MemoMap = std::unordered_map<const void*, MemoEntry, std::hash<const void*>,
                                   std::equal_to<const void*>,
                                   RFHostAllocator<std::pair<const void* const, MemoEntry>>>;

struct MemoSlot {
    const void* list;
    MemoEntry* entry;
};

MemoMap s_entries;
MemoSlot s_slots[kSlotCount];
u32 s_evictBlockedEpoch = 0xFFFFFFFFu;
u32 s_budgetEpoch = 0xFFFFFFFFu;
u32 s_budgetUsed = 0;

RFGXState s_before;
RFGXState s_sentinel;
RFGXState s_work;
RFGXState s_workAlt;
HostVector<u8> s_core;
HostVector<u8> s_residual;

u32 s_hits = 0;
u32 s_compiles = 0;
u32 s_generic = 0;

u32 slotIndex(const void* list) {
    const uintptr_t p = reinterpret_cast<uintptr_t>(list);
    return (u32)((p >> 5) ^ (p >> 13)) & (kSlotCount - 1u);
}

void clearSlots() {
    memset(s_slots, 0, sizeof(s_slots));
}

bool isResidualRegister(u8 reg) {
    return reg == 0x00 || reg == 0x41 || reg == 0x43 || (reg >= 0xEE && reg <= 0xF1) ||
           (reg >= 0x88 && reg <= 0x8B) || (reg >= 0xA8 && reg <= 0xAB) ||
           (reg >= 0x94 && reg <= 0x97) || (reg >= 0xB4 && reg <= 0xB7);
}

bool isTrackedByte(u32 offset) {
    const u32 dirtyBegin = (u32)offsetof(RFGXState, dirtyFlags);
    const u32 genBegin = (u32)offsetof(RFGXState, vtxLayoutGen);
    if (offset >= dirtyBegin && offset < dirtyBegin + (u32)sizeof(u32)) return false;
    if (offset >= genBegin && offset < genBegin + (u32)sizeof(u32)) return false;
    return true;
}

bool splitList(const u8* data, u32 nbytes, HostVector<u8>& core, HostVector<u8>& residual) {
    core.clear();
    residual.clear();
    u32 pos = 0;
    u32 maskPos = 0;
    bool maskPending = false;
    while (pos < nbytes) {
        const u8 cmd = data[pos];
        if (cmd == GX_NOP) {
            pos++;
            continue;
        }

        u32 length = 0;
        if (cmd == GX_LOAD_BP_REG) {
            length = kBPCommandBytes;
        } else if (cmd == GX_LOAD_CP_REG) {
            length = kCPCommandBytes;
        } else if (cmd == GX_LOAD_XF_REG) {
            if (pos + 5 > nbytes) return false;
            const u32 count = (((u32)data[pos + 1] << 8) | (u32)data[pos + 2]) + 1u;
            length = 5u + count * 4u;
        } else {
            return false;
        }
        if (length > nbytes - pos) return false;

        if (cmd == GX_LOAD_BP_REG) {
            const u8 reg = data[pos + 1];
            if (reg == kBPMaskRegister) {
                maskPending = true;
                maskPos = pos;
                pos += length;
                continue;
            }
            if (maskPending || isResidualRegister(reg)) {
                if (maskPending) {
                    residual.insert(residual.end(), data + maskPos, data + maskPos + kBPCommandBytes);
                    maskPending = false;
                }
                residual.insert(residual.end(), data + pos, data + pos + length);
                pos += length;
                continue;
            }
        }

        core.insert(core.end(), data + pos, data + pos + length);
        pos += length;
    }
    return !maskPending;
}

void parseInto(RFGXState* state, const HostVector<u8>& list) {
    if (!list.empty()) {
        rfGXReplayDisplayListStateOnlyEx(state, GX_FALSE, list.data(), (u32)list.size());
    }
}

u32 loadWord(const u8* bytes, u32 offset) {
    u32 word;
    memcpy(&word, bytes + offset, sizeof(word));
    return word;
}

void makeSentinel(RFGXState* out, const RFGXState* src) {
    const u8* from = reinterpret_cast<const u8*>(src);
    u8* to = reinterpret_cast<u8*>(out);
    for (u32 i = 0; i < (u32)sizeof(RFGXState); i += 4u) {
        const u32 word = ~loadWord(from, i);
        memcpy(to + i, &word, sizeof(word));
    }
    out->dirtyFlags = 0;
    out->vtxLayoutGen = src->vtxLayoutGen;
    out->colorUpdate = src->colorUpdate ? GX_FALSE : GX_TRUE;
    out->alphaUpdate = src->alphaUpdate ? GX_FALSE : GX_TRUE;
}

bool buildRuns(MemoEntry& entry, const RFGXState* before, const RFGXState* after,
               const RFGXState* sentinel, const RFGXState* sentinelAfter) {
    const u8* b = reinterpret_cast<const u8*>(before);
    const u8* a = reinterpret_cast<const u8*>(after);
    const u8* s = reinterpret_cast<const u8*>(sentinel);
    const u8* t = reinterpret_cast<const u8*>(sentinelAfter);
    entry.runs.clear();
    entry.values.clear();
    u32 runStart = 0;
    bool inRun = false;
    for (u32 i = 0; i < (u32)sizeof(RFGXState);) {
        if (loadWord(a, i) == loadWord(b, i) && loadWord(t, i) == loadWord(s, i)) {
            if (inRun) {
                entry.runs.push_back({(u16)runStart, (u16)(i - runStart)});
                inRun = false;
            }
            i += 4u;
            continue;
        }
        for (const u32 end = i + 4u; i < end; i++) {
            bool written = false;
            if (isTrackedByte(i)) {
                written = a[i] != b[i] || t[i] != s[i];
                if (written && a[i] != t[i]) return false;
            }
            if (written) {
                if (!inRun) {
                    runStart = i;
                    inRun = true;
                }
                entry.values.push_back(a[i]);
            } else if (inRun) {
                entry.runs.push_back({(u16)runStart, (u16)(i - runStart)});
                inRun = false;
            }
        }
    }
    if (inRun) {
        entry.runs.push_back({(u16)runStart, (u16)((u32)sizeof(RFGXState) - runStart)});
    }
    return true;
}

void applyMemo(RFGXState* state, const MemoEntry& entry) {
    u8* base = reinterpret_cast<u8*>(state);
    const u8* src = entry.values.data();
    for (const MemoRun& run : entry.runs) {
        memcpy(base + run.offset, src, run.length);
        src += run.length;
    }
    state->dirtyFlags |= entry.dirty;
    state->vtxLayoutGen += entry.layoutGenDelta;
}

void replayEntry(const MemoEntry& entry) {
    if (!entry.residual.empty()) {
        rfGXReplayDisplayListStateOnly(entry.residual.data(), (u32)entry.residual.size());
    }
    applyMemo(rainfall::gx::GetDevice().SubmitState(), entry);
}

void markGeneric(MemoEntry& entry, u32 nbytes) {
    HostVector<u8>().swap(entry.source);
    HostVector<u8>().swap(entry.residual);
    HostVector<u8>().swap(entry.values);
    HostVector<MemoRun>().swap(entry.runs);
    entry.nbytes = nbytes;
    entry.kind = MemoKind::Generic;
}

bool compileEntry(MemoEntry& entry, const u8* data, u32 nbytes) {
    if (!splitList(data, nbytes, s_core, s_residual)) {
        GXCallDisplayList(data, nbytes);
        return false;
    }

    RFGXState* live = rainfall::gx::GetDevice().SubmitState();
    s_before = *live;
    rfGXReplayDisplayListStateOnly(data, nbytes);

    makeSentinel(&s_sentinel, &s_before);
    s_work = s_before;
    parseInto(&s_work, s_core);
    s_workAlt = s_sentinel;
    parseInto(&s_workAlt, s_core);
    if (!buildRuns(entry, &s_before, &s_work, &s_sentinel, &s_workAlt)) return false;
    entry.dirty = s_workAlt.dirtyFlags;
    entry.layoutGenDelta = s_workAlt.vtxLayoutGen - s_sentinel.vtxLayoutGen;
    if (s_work.vtxLayoutGen - s_before.vtxLayoutGen != entry.layoutGenDelta) return false;
    entry.residual.assign(s_residual.begin(), s_residual.end());

    s_work = s_before;
    parseInto(&s_work, entry.residual);
    applyMemo(&s_work, entry);
    if (memcmp(&s_work, live, sizeof(RFGXState)) != 0) return false;

    s_work = s_sentinel;
    rfGXReplayDisplayListStateOnlyEx(&s_work, GX_FALSE, data, nbytes);
    s_workAlt = s_sentinel;
    parseInto(&s_workAlt, entry.residual);
    applyMemo(&s_workAlt, entry);
    if (memcmp(&s_work, &s_workAlt, sizeof(RFGXState)) != 0) return false;

    entry.source.assign(data, data + nbytes);
    entry.nbytes = nbytes;
    entry.kind = MemoKind::Compiled;
    return true;
}

bool makeRoom(u32 epoch) {
    if (s_entries.size() < kMaxEntries) return true;
    if (s_evictBlockedEpoch == epoch) return false;
    s_evictBlockedEpoch = epoch;
    for (auto it = s_entries.begin(); it != s_entries.end();) {
        it = (epoch - it->second.lastEpoch > kEvictAge) ? s_entries.erase(it) : std::next(it);
    }
    clearSlots();
    return s_entries.size() < kMaxEntries;
}

bool takeCompileBudget(u32 epoch) {
    if (s_budgetEpoch != epoch) {
        s_budgetEpoch = epoch;
        s_budgetUsed = 0;
    }
    if (s_budgetUsed >= kCompilesPerEpoch) return false;
    s_budgetUsed++;
    return true;
}

MemoEntry* findEntry(const void* list, u32 epoch) {
    MemoSlot& slot = s_slots[slotIndex(list)];
    if (slot.list == list && slot.entry) return slot.entry;
    auto it = s_entries.find(list);
    if (it == s_entries.end()) {
        if (!makeRoom(epoch)) return nullptr;
        it = s_entries.emplace(list, MemoEntry()).first;
    }
    MemoSlot& target = s_slots[slotIndex(list)];
    target.list = list;
    target.entry = &it->second;
    return &it->second;
}

}

extern "C" void rfGXCallStateDisplayList(const void* list, u32 nbytes) {
    if (!list || nbytes == 0) return;
    if (nbytes > kMaxListBytes) {
        GXCallDisplayList(list, nbytes);
        return;
    }

    RFPhaseMark phaseMark("gx-statedl");
    const u32 epoch = rainfall::gx::GetDevice().FrameEpoch();
    MemoEntry* entry = findEntry(list, epoch);
    if (!entry) {
        s_generic++;
        GXCallDisplayList(list, nbytes);
        return;
    }
    entry->lastEpoch = epoch;

    const u8* data = static_cast<const u8*>(list);
    if (entry->kind == MemoKind::Compiled && entry->nbytes == nbytes &&
        memcmp(entry->source.data(), data, nbytes) == 0) {
        s_hits++;
        replayEntry(*entry);
        return;
    }
    if (entry->kind == MemoKind::Generic && entry->nbytes == nbytes) {
        s_generic++;
        GXCallDisplayList(list, nbytes);
        return;
    }

    if (!takeCompileBudget(epoch)) {
        s_generic++;
        GXCallDisplayList(list, nbytes);
        return;
    }
    if (entry->kind != MemoKind::Pending && entry->mismatches < kMaxMismatches) {
        entry->mismatches++;
    }
    if (entry->mismatches >= kMaxMismatches) {
        markGeneric(*entry, nbytes);
        s_generic++;
        GXCallDisplayList(list, nbytes);
        return;
    }

    s_compiles++;
    if (!compileEntry(*entry, data, nbytes)) {
        markGeneric(*entry, nbytes);
    }
}

extern "C" void rfGXStateMemoGetStats(u32* entries, u32* hits, u32* compiles, u32* generic) {
    if (entries) *entries = (u32)s_entries.size();
    if (hits) *hits = s_hits;
    if (compiles) *compiles = s_compiles;
    if (generic) *generic = s_generic;
}

extern "C" void rfGXStateMemoClear(void) {
    s_entries.clear();
    clearSlots();
    s_evictBlockedEpoch = 0xFFFFFFFFu;
}
