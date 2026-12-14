#include "rainfall/state/rf_snapshot.h"
#include "rainfall/log.h"

#include <cstring>
#include <cstdlib>
#include <deque>
#include <unordered_map>
#include <vector>
#include <mutex>
#include <chrono>

#if defined(_WIN32)
#include <windows.h>
#else
#include <sys/mman.h>
#include <unistd.h>
#endif

thread_local int rfSnapPhaseDepth = 0;

namespace rainfall::snapshot {
namespace {

const uint64_t kNoRec = ~(uint64_t)0;
const uint32_t kRegionShift = 29;
const uint32_t kPageMask = (1u << kRegionShift) - 1u;
const size_t kBaselineBytesPerTick = 4u << 20;
const size_t kWatchChunkPages = 65536;

inline uint32_t makeKey(int region, size_t page) {
    return ((uint32_t)region << kRegionShift) | (uint32_t)page;
}
inline int keyRegion(uint32_t key) { return (int)(key >> kRegionShift); }
inline size_t keyPage(uint32_t key) { return (size_t)(key & kPageMask); }

struct PageRec {
    uint32_t key;
    uint32_t tickId;
    uint64_t prevRec;
    const uint8_t* data;
    uint32_t storedSize;
    uint32_t rawSize;
};

struct TickRec {
    uint32_t tickId;
    uint64_t firstRec;
    uint32_t recCount;
    uint8_t* blob;
    size_t blobBytes;
};

struct FloorEntry {
    uint8_t* data;
    uint32_t storedSize;
    uint32_t rawSize;
};

struct Region {
    char name[32];
    uint8_t* base;
    size_t size;
    unsigned flags;
    size_t pageCount;
    size_t activePages;
    uint8_t* shadow;
    size_t baselineCursor;
    bool valid;
};

struct SlotPage {
    uint32_t key;
    uint32_t storedSize;
    uint32_t rawSize;
    size_t blobOfs;
};

struct Slot {
    bool valid;
    uint8_t* blob;
    size_t blobBytes;
    std::vector<SlotPage> pages;
};

struct Engine {
    bool ready;
    rainfall::SnapConfig cfg;
    size_t pageSize;

    Region regions[rainfall::snapshot::kMaxRegions];
    int regionCount;

    std::deque<PageRec> recs;
    uint64_t recBase;
    std::deque<TickRec> ticks;
    std::unordered_map<uint32_t, uint64_t> chainHeads;
    std::unordered_map<uint32_t, FloorEntry> floor;

    uint32_t nextTickId;
    uint32_t currentTick;
    uint32_t baselineCompleteTick;
    bool baselineDone;
    int baselineRegion;

    size_t ringBytes;
    size_t floorBytes;
    int captureSkipCounter;
    unsigned restoreMask;

    Slot slots[rainfall::snapshot::kMaxSlots];

    rainfall::SnapStats stats;
    double ratioAccum;
    uint32_t ratioCount;

    std::vector<uint32_t> scratchKeys;
    std::vector<void*> watchAddrs;
    std::vector<uint8_t> scratchPage;
    std::mutex lock;
};

Engine e;

struct PhaseGuard {
    int saved;
    PhaseGuard() : saved(rfSnapPhaseDepth) { rfSnapPhaseDepth = 0; }
    ~PhaseGuard() { rfSnapPhaseDepth = saved; }
};

double nowMs() {
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

PageRec* recAt(uint64_t gidx) {
    if (gidx < e.recBase) return nullptr;
    size_t idx = (size_t)(gidx - e.recBase);
    if (idx >= e.recs.size()) return nullptr;
    return &e.recs[idx];
}

size_t rleCompress(const void* src, size_t srcBytes, void* dst, size_t dstCapacity) {
    const uint8_t* s = (const uint8_t*)src;
    uint8_t* d = (uint8_t*)dst;
    size_t si = 0;
    size_t di = 0;
    while (si < srcBytes) {
        size_t runStart = si;
        uint8_t v = s[si];
        while (si < srcBytes && s[si] == v && (si - runStart) < 0xFFFF) ++si;
        size_t runLen = si - runStart;
        if (runLen >= 4) {
            if (di + 4 > dstCapacity) return 0;
            d[di++] = 0;
            d[di++] = v;
            d[di++] = (uint8_t)(runLen & 0xFF);
            d[di++] = (uint8_t)(runLen >> 8);
        } else {
            si = runStart;
            size_t litStart = si;
            while (si < srcBytes && (si - litStart) < 0xFFFF) {
                if (si + 3 < srcBytes && s[si] == s[si + 1] && s[si] == s[si + 2] && s[si] == s[si + 3]) break;
                ++si;
            }
            size_t litLen = si - litStart;
            if (litLen == 0) { ++si; litLen = si - litStart; }
            if (di + 3 + litLen > dstCapacity) return 0;
            d[di++] = 1;
            d[di++] = (uint8_t)(litLen & 0xFF);
            d[di++] = (uint8_t)(litLen >> 8);
            memcpy(d + di, s + litStart, litLen);
            di += litLen;
        }
    }
    return di;
}

int rleDecompress(const void* src, size_t srcBytes, void* dst, size_t dstBytes) {
    const uint8_t* s = (const uint8_t*)src;
    uint8_t* d = (uint8_t*)dst;
    size_t si = 0;
    size_t di = 0;
    while (si < srcBytes) {
        uint8_t tag = s[si++];
        if (tag == 0) {
            if (si + 3 > srcBytes) return 0;
            uint8_t v = s[si++];
            size_t len = (size_t)s[si] | ((size_t)s[si + 1] << 8);
            si += 2;
            if (di + len > dstBytes) return 0;
            memset(d + di, v, len);
            di += len;
        } else if (tag == 1) {
            if (si + 2 > srcBytes) return 0;
            size_t len = (size_t)s[si] | ((size_t)s[si + 1] << 8);
            si += 2;
            if (si + len > srcBytes || di + len > dstBytes) return 0;
            memcpy(d + di, s + si, len);
            si += len;
            di += len;
        } else {
            return 0;
        }
    }
    return di == dstBytes ? 1 : 0;
}

size_t doCompress(const void* src, size_t srcBytes, void* dst, size_t cap) {
    if (!e.cfg.useCompression) return 0;
    if (e.cfg.compressFn) return e.cfg.compressFn(src, srcBytes, dst, cap);
    return rleCompress(src, srcBytes, dst, cap);
}

int doDecompress(const void* src, size_t srcBytes, void* dst, size_t dstBytes) {
    if (e.cfg.compressFn) {
        return e.cfg.decompressFn ? e.cfg.decompressFn(src, srcBytes, dst, dstBytes) : 0;
    }
    return rleDecompress(src, srcBytes, dst, dstBytes);
}

int decompressToPage(const void* src, size_t srcBytes, uint8_t* dst) {
    if (e.scratchPage.size() < e.pageSize) e.scratchPage.resize(e.pageSize * 2);
    if (!doDecompress(src, srcBytes, e.scratchPage.data(), e.pageSize)) return 0;
    memcpy(dst, e.scratchPage.data(), e.pageSize);
    return 1;
}

bool pageCommitted(const Region& r, size_t page) {
#if defined(_WIN32)
    if (!(r.flags & rainfall::snapshot::kSparse)) return page < r.activePages;
    MEMORY_BASIC_INFORMATION mbi;
    void* addr = r.base + page * e.pageSize;
    if (VirtualQuery(addr, &mbi, sizeof(mbi)) == 0) return false;
    return (mbi.State == MEM_COMMIT) && !(mbi.Protect & PAGE_NOACCESS);
#else
    (void)r;
    (void)page;
    return true;
#endif
}

void collectWriteWatch(int ri, bool reset, std::vector<uint32_t>& out) {
#if defined(_WIN32)
    Region& r = e.regions[ri];
    if (e.watchAddrs.size() < kWatchChunkPages) e.watchAddrs.resize(kWatchChunkPages);
    size_t chunkBytes = kWatchChunkPages * e.pageSize;
    size_t scanBytes = r.activePages * e.pageSize;
    for (size_t ofs = 0; ofs < scanBytes; ofs += chunkBytes) {
        size_t span = scanBytes - ofs;
        if (span > chunkBytes) span = chunkBytes;
        ULONG_PTR count = (ULONG_PTR)kWatchChunkPages;
        ULONG granularity = 0;
        UINT rc = GetWriteWatch(reset ? WRITE_WATCH_FLAG_RESET : 0,
                                r.base + ofs, span, e.watchAddrs.data(), &count, &granularity);
        if (rc != 0) continue;
        for (ULONG_PTR i = 0; i < count; ++i) {
            size_t page = ((uint8_t*)e.watchAddrs[i] - r.base) / e.pageSize;
            out.push_back(makeKey(ri, page));
        }
    }
#else
    (void)reset;
    Region& r = e.regions[ri];
    if (!r.shadow) return;
    for (size_t p = 0; p < r.activePages; ++p) {
        const uint8_t* src = r.base + p * e.pageSize;
        if (memcmp(src, r.shadow + p * e.pageSize, e.pageSize) != 0) out.push_back(makeKey(ri, p));
    }
#endif
}

void collectShadowDiff(int ri, std::vector<uint32_t>& out, bool syncOnDirty) {
    Region& r = e.regions[ri];
    if (!r.shadow) return;
    for (size_t p = 0; p < r.activePages; ++p) {
        const uint8_t* src = r.base + p * e.pageSize;
        uint8_t* shadow = r.shadow + p * e.pageSize;
        if (memcmp(src, shadow, e.pageSize) != 0) {
            if (syncOnDirty) memcpy(shadow, src, e.pageSize);
            out.push_back(makeKey(ri, p));
        }
    }
}

void collectDirty(bool reset, std::vector<uint32_t>& out) {
    for (int i = 0; i < e.regionCount; ++i) {
        Region& r = e.regions[i];
        if (!r.valid) continue;
        if (r.flags & rainfall::snapshot::kShadowDiff) collectShadowDiff(i, out, reset);
        else collectWriteWatch(i, reset, out);
    }
}

void resetWatches() {
#if defined(_WIN32)
    for (int i = 0; i < e.regionCount; ++i) {
        Region& r = e.regions[i];
        if (!r.valid || (r.flags & rainfall::snapshot::kShadowDiff)) continue;
        if (!r.activePages) continue;
        ResetWriteWatch(r.base, r.activePages * e.pageSize);
    }
#endif
}

void syncShadow(uint32_t key) {
    Region& r = e.regions[keyRegion(key)];
    if (!r.shadow) return;
    size_t ofs = keyPage(key) * e.pageSize;
    memcpy(r.shadow + ofs, r.base + ofs, e.pageSize);
}

void floorStore(uint32_t key, const uint8_t* data, uint32_t storedSize, uint32_t rawSize, bool overwrite) {
    auto it = e.floor.find(key);
    if (it != e.floor.end()) {
        if (!overwrite) return;
        e.floorBytes -= it->second.storedSize;
        free(it->second.data);
        e.floor.erase(it);
    }
    FloorEntry fe;
    fe.data = (uint8_t*)malloc(storedSize ? storedSize : 1);
    if (!fe.data) return;
    memcpy(fe.data, data, storedSize);
    fe.storedSize = storedSize;
    fe.rawSize = rawSize;
    e.floor[key] = fe;
    e.floorBytes += storedSize;
}

void floorClear() {
    for (auto& kv : e.floor) free(kv.second.data);
    e.floor.clear();
    e.floorBytes = 0;
}

void evictOldestTick() {
    if (e.ticks.empty()) return;
    TickRec t = e.ticks.front();
    for (uint32_t i = 0; i < t.recCount; ++i) {
        uint64_t gidx = t.firstRec + i;
        PageRec* prp = recAt(gidx);
        if (!prp) continue;
        PageRec& pr = *prp;
        floorStore(pr.key, pr.data, pr.storedSize, pr.rawSize, true);
    }
    size_t drop = 0;
    while (drop < t.recCount && !e.recs.empty() && e.recBase == t.firstRec + drop) {
        e.recs.pop_front();
        e.recBase++;
        drop++;
    }
    free(t.blob);
    e.ringBytes -= t.blobBytes;
    e.ticks.pop_front();
    e.stats.droppedTicks++;
}

size_t skipUncommittedRun(const Region& r, size_t page) {
#if defined(_WIN32)
    if (r.flags & rainfall::snapshot::kShadowDiff) return 0;
    MEMORY_BASIC_INFORMATION mbi;
    uint8_t* addr = r.base + page * e.pageSize;
    if (VirtualQuery(addr, &mbi, sizeof(mbi)) == 0) return r.pageCount - page;
    if (mbi.State == MEM_COMMIT && !(mbi.Protect & PAGE_NOACCESS)) return 0;
    uint8_t* regionEnd = (uint8_t*)mbi.BaseAddress + mbi.RegionSize;
    if (regionEnd <= addr) return 1;
    size_t skip = (size_t)(regionEnd - addr) / e.pageSize;
    return skip ? skip : 1;
#else
    (void)r;
    (void)page;
    return 0;
#endif
}

bool baselineComplete() {
    for (int i = 0; i < e.regionCount; ++i) {
        const Region& r = e.regions[i];
        if (r.valid && r.baselineCursor < r.activePages) return false;
    }
    return true;
}

void advanceBaseline() {
    size_t budget = kBaselineBytesPerTick;
    while (budget > 0) {
        if (e.baselineRegion >= e.regionCount) {
            if (baselineComplete()) break;
            e.baselineRegion = 0;
        }
        Region& r = e.regions[e.baselineRegion];
        if (!r.valid) { e.baselineRegion++; continue; }
        if (r.baselineCursor >= r.activePages) { e.baselineRegion++; continue; }

        size_t skip = skipUncommittedRun(r, r.baselineCursor);
        if (skip) {
            r.baselineCursor += skip;
            if (r.baselineCursor > r.activePages) r.baselineCursor = r.activePages;
            continue;
        }

        size_t page = r.baselineCursor++;
        budget = budget > e.pageSize ? budget - e.pageSize : 0;

        uint32_t key = makeKey(e.baselineRegion, page);
        if (e.floor.find(key) != e.floor.end()) continue;

        const uint8_t* src = r.base + page * e.pageSize;
        if (e.scratchPage.size() < e.pageSize * 2) e.scratchPage.resize(e.pageSize * 2);
        size_t cs = doCompress(src, e.pageSize, e.scratchPage.data(), e.pageSize * 2);
        if (cs == 0 || cs >= e.pageSize) {
            floorStore(key, src, (uint32_t)e.pageSize, (uint32_t)e.pageSize, false);
        } else {
            floorStore(key, e.scratchPage.data(), (uint32_t)cs, (uint32_t)e.pageSize, false);
        }
    }
    if (!e.baselineDone && baselineComplete()) {
        e.baselineDone = true;
        e.baselineCompleteTick = e.nextTickId;
    }
}

uint64_t findRecordAtOrBefore(uint32_t key, uint32_t tick) {
    auto it = e.chainHeads.find(key);
    if (it == e.chainHeads.end()) return kNoRec;
    uint64_t r = it->second;
    while (r != kNoRec && r >= e.recBase) {
        PageRec* prp = recAt(r);
        if (!prp) return kNoRec;
        PageRec& pr = *prp;
        if (pr.tickId <= tick) return r;
        r = pr.prevRec;
    }
    return kNoRec;
}

bool resolvePage(uint32_t key, uint32_t tick, bool apply) {
    const int ri = keyRegion(key);
    if (!(e.restoreMask & (1u << ri))) return true;
    Region& r = e.regions[ri];
    if (!r.valid) return false;
    size_t page = keyPage(key);
    if (page >= r.pageCount) return false;
    uint8_t* dst = r.base + page * e.pageSize;

    if (!(r.flags & rainfall::snapshot::kShadowDiff) && !pageCommitted(r, page)) return false;

    uint64_t rec = findRecordAtOrBefore(key, tick);
    if (rec != kNoRec) {
        PageRec* prp = recAt(rec);
        if (!prp) return false;
        PageRec& pr = *prp;
        if (pr.storedSize == pr.rawSize) {
            if (apply) memcpy(dst, pr.data, e.pageSize);
            return true;
        }
        if (e.scratchPage.size() < e.pageSize) e.scratchPage.resize(e.pageSize * 2);
        if (!doDecompress(pr.data, pr.storedSize, e.scratchPage.data(), e.pageSize)) return false;
        if (apply) memcpy(dst, e.scratchPage.data(), e.pageSize);
        return true;
    }
    auto it = e.floor.find(key);
    if (it != e.floor.end()) {
        if (it->second.storedSize == it->second.rawSize) {
            if (apply) memcpy(dst, it->second.data, e.pageSize);
            return true;
        }
        if (e.scratchPage.size() < e.pageSize) e.scratchPage.resize(e.pageSize * 2);
        if (!doDecompress(it->second.data, it->second.storedSize, e.scratchPage.data(), e.pageSize))
            return false;
        if (apply) memcpy(dst, e.scratchPage.data(), e.pageSize);
        return true;
    }
    if (page < r.baselineCursor) {
        if (apply) memset(dst, 0, e.pageSize);
        return true;
    }
    return false;
}

uint32_t oldestRestorable() {
    uint32_t ringOldest = e.ticks.empty() ? e.currentTick : e.ticks.front().tickId;
    if (!e.baselineDone) return e.nextTickId;
    return ringOldest > e.baselineCompleteTick ? ringOldest : e.baselineCompleteTick;
}

void freeSlot(int slot) {
    Slot& s = e.slots[slot];
    if (s.blob) free(s.blob);
    s.blob = nullptr;
    s.blobBytes = 0;
    s.pages.clear();
    s.valid = false;
}

}
} // namespace rainfall::snapshot



void rainfall::snapshot::defaultConfig(rainfall::SnapConfig* out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    out->ringBudgetBytes = (size_t)256 << 20;
    out->stagingBytes = (size_t)8 << 20;
    out->captureEveryNTicks = 1;
    out->useCompression = 1;
}

int rainfall::snapshot::init(const rainfall::SnapConfig* cfg) {
    if (e.ready) return 1;
    PhaseGuard pg;
    rainfall::SnapConfig defaults;
    rainfall::snapshot::defaultConfig(&defaults);
    e.cfg = cfg ? *cfg : defaults;
    if (e.cfg.captureEveryNTicks < 1) e.cfg.captureEveryNTicks = 1;
    if (e.cfg.ringBudgetBytes < ((size_t)16 << 20)) e.cfg.ringBudgetBytes = (size_t)16 << 20;

#if defined(_WIN32)
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    e.pageSize = si.dwPageSize;
#else
    e.pageSize = (size_t)sysconf(_SC_PAGESIZE);
#endif

    e.regionCount = 0;
    e.recBase = 0;
    e.nextTickId = 1;
    e.currentTick = 0;
    e.baselineCompleteTick = 0;
    e.baselineDone = false;
    e.baselineRegion = 0;
    e.ringBytes = 0;
    e.floorBytes = 0;
    e.captureSkipCounter = 0;
    e.restoreMask = ~0u;
    e.ratioAccum = 0.0;
    e.ratioCount = 0;
    memset(&e.stats, 0, sizeof(e.stats));
    e.scratchPage.resize(e.pageSize * 2);
    e.ready = true;
    return 1;
}

namespace rainfall::snapshot {
static void resetTimelineLocked();
} // namespace rainfall::snapshot


void rainfall::snapshot::shutdown() {
    if (!e.ready) return;
    PhaseGuard pg;
    std::lock_guard<std::mutex> guard(e.lock);
    resetTimelineLocked();
    for (int i = 0; i < rainfall::snapshot::kMaxSlots; ++i) freeSlot(i);
    for (int i = 0; i < e.regionCount; ++i) {
        if (e.regions[i].shadow) free(e.regions[i].shadow);
        e.regions[i].shadow = nullptr;
        e.regions[i].valid = false;
    }
    e.regionCount = 0;
    e.ready = false;
}

int rainfall::snapshot::isReady() { return e.ready ? 1 : 0; }

void rainfall::snapshot::setBudget(size_t ringBudgetBytes) {
    if (ringBudgetBytes < ((size_t)16 << 20)) ringBudgetBytes = (size_t)16 << 20;
    e.cfg.ringBudgetBytes = ringBudgetBytes;
}

void rainfall::snapshot::setCaptureInterval(int everyNTicks) {
    e.cfg.captureEveryNTicks = everyNTicks < 1 ? 1 : everyNTicks;
}

int rainfall::snapshot::registerRegion(const char* name, void* base, size_t size, unsigned flags) {
    if (!e.ready || e.regionCount >= rainfall::snapshot::kMaxRegions || !base || !size) return -1;
    PhaseGuard pg;
    std::lock_guard<std::mutex> guard(e.lock);
    int idx = e.regionCount;
    Region& r = e.regions[idx];
    memset(&r, 0, sizeof(r));
    strncpy(r.name, name ? name : "region", sizeof(r.name) - 1);
    r.base = (uint8_t*)base;
    r.size = size - (size % e.pageSize);
    r.flags = flags;
    r.pageCount = r.size / e.pageSize;
    r.activePages = (flags & rainfall::snapshot::kWriteWatch) ? 0 : r.pageCount;
    r.baselineCursor = 0;
    r.valid = true;
    if (flags & rainfall::snapshot::kShadowDiff) {
        r.shadow = (uint8_t*)malloc(r.size);
        if (!r.shadow) { r.valid = false; return -1; }
        memcpy(r.shadow, r.base, r.size);
    }
    e.regionCount++;
    return idx;
}

void rainfall::snapshot::setRegionExtent(int region, size_t bytes) {
    if (!e.ready || region < 0 || region >= e.regionCount) return;
    Region& r = e.regions[region];
    size_t pages = (bytes + e.pageSize - 1) / e.pageSize;
    if (pages > r.pageCount) pages = r.pageCount;
    if (pages > r.activePages) r.activePages = pages;
}

int rainfall::snapshot::diffAgainstTick(uint32_t tick, unsigned regionMask, uintptr_t* outAddrs, int maxOut) {
    if (!e.ready || !e.baselineDone) return -1;
    PhaseGuard pg;
    std::lock_guard<std::mutex> guard(e.lock);
    if (tick < oldestRestorable() || tick > e.currentTick) return -1;

    std::vector<uint8_t> tmp(e.pageSize);
    int found = 0;
    for (int ri = 0; ri < e.regionCount; ++ri) {
        if (!(regionMask & (1u << ri))) continue;
        Region& r = e.regions[ri];
        if (!r.valid) continue;
        for (size_t p = 0; p < r.activePages; ++p) {
            uint32_t key = makeKey(ri, p);
            const uint8_t* live = r.base + p * e.pageSize;
            bool have = false;
            uint64_t rec = findRecordAtOrBefore(key, tick);
            if (rec != kNoRec) {
                PageRec* prp = recAt(rec);
                if (!prp) continue;
                PageRec& pr = *prp;
                if (pr.storedSize == pr.rawSize) memcpy(tmp.data(), pr.data, e.pageSize);
                else if (!doDecompress(pr.data, pr.storedSize, tmp.data(), e.pageSize)) continue;
                have = true;
            } else {
                auto it = e.floor.find(key);
                if (it != e.floor.end()) {
                    if (it->second.storedSize == it->second.rawSize)
                        memcpy(tmp.data(), it->second.data, e.pageSize);
                    else if (!doDecompress(it->second.data, it->second.storedSize, tmp.data(),
                                           e.pageSize))
                        continue;
                    have = true;
                }
            }
            if (!have) continue;
            if (memcmp(live, tmp.data(), e.pageSize) != 0) {
                if (outAddrs && found < maxOut) outAddrs[found] = (uintptr_t)live;
                found++;
            }
        }
    }
    return found;
}

void rainfall::snapshot::setRestoreMask(unsigned mask) { e.restoreMask = mask; }

unsigned rainfall::snapshot::getRestoreMask() { return e.restoreMask; }

int rainfall::snapshot::regionCount() { return e.ready ? e.regionCount : 0; }

const char* rainfall::snapshot::regionName(int region) {
    if (!e.ready || region < 0 || region >= e.regionCount) return "";
    return e.regions[region].name;
}

void rainfall::snapshot::notifyCommit(int region, void* addr, size_t len) {
    (void)region;
    (void)addr;
    (void)len;
}

void rainfall::snapshot::notifyDecommit(int region, void* addr, size_t len) {
    (void)region;
    (void)addr;
    (void)len;
    rainfall::snapshot::resetTimelineEx("solid-heap decommit");
}

void rainfall::snapshot::markDirty(int region, const void* addr, size_t len) {
    (void)region;
    (void)addr;
    (void)len;
}

uint32_t rainfall::snapshot::captureTick() {
    if (!e.ready || e.regionCount == 0) return 0;
    PhaseGuard pg;
    std::lock_guard<std::mutex> guard(e.lock);

    if (++e.captureSkipCounter < e.cfg.captureEveryNTicks) return 0;
    e.captureSkipCounter = 0;

    double t0 = nowMs();

    e.scratchKeys.clear();
    collectDirty(true, e.scratchKeys);

    size_t pageCount = e.scratchKeys.size();
    size_t cap = pageCount * (e.pageSize + 8) + 64;
    uint8_t* blob = pageCount ? (uint8_t*)malloc(cap) : nullptr;
    if (pageCount && !blob) return 0;

    uint32_t tickId = e.nextTickId++;

    TickRec tr;
    tr.tickId = tickId;
    tr.firstRec = e.recBase + e.recs.size();
    tr.recCount = 0;
    tr.blob = blob;
    tr.blobBytes = 0;

    size_t ofs = 0;
    size_t rawBytes = 0;
    for (size_t i = 0; i < pageCount; ++i) {
        uint32_t key = e.scratchKeys[i];
        Region& r = e.regions[keyRegion(key)];
        if (!r.valid) continue;
        size_t page = keyPage(key);
        if (page >= r.pageCount) continue;
        const uint8_t* src = (r.flags & rainfall::snapshot::kShadowDiff) && r.shadow
                                 ? r.shadow + page * e.pageSize
                                 : r.base + page * e.pageSize;

        size_t cs = doCompress(src, e.pageSize, blob + ofs, cap - ofs);
        uint32_t storedSize;
        if (cs == 0 || cs >= e.pageSize) {
            memcpy(blob + ofs, src, e.pageSize);
            storedSize = (uint32_t)e.pageSize;
        } else {
            storedSize = (uint32_t)cs;
        }

        PageRec pr;
        pr.key = key;
        pr.tickId = tickId;
        pr.data = blob + ofs;
        pr.storedSize = storedSize;
        pr.rawSize = (uint32_t)e.pageSize;

        auto it = e.chainHeads.find(key);
        pr.prevRec = (it == e.chainHeads.end()) ? kNoRec : it->second;
        uint64_t gidx = e.recBase + e.recs.size();
        e.recs.push_back(pr);
        e.chainHeads[key] = gidx;
        tr.recCount++;

        ofs += storedSize;
        rawBytes += e.pageSize;
    }

    tr.blobBytes = ofs;
    if (blob && ofs == 0) { free(blob); tr.blob = nullptr; }
    e.ticks.push_back(tr);
    e.ringBytes += ofs;
    e.currentTick = tickId;

    advanceBaseline();

    while (e.ringBytes > e.cfg.ringBudgetBytes && e.ticks.size() > 1) {
        evictOldestTick();
    }

    e.stats.lastCaptureRawBytes = rawBytes;
    e.stats.lastCaptureStoredBytes = ofs;
    e.stats.lastCapturePages = (uint32_t)tr.recCount;
    e.stats.lastCaptureMs = nowMs() - t0;
    if (rawBytes) {
        e.ratioAccum += (double)ofs / (double)rawBytes;
        e.ratioCount++;
    }
    return tickId;
}

int rainfall::snapshot::restoreTick(uint32_t tick) {
    if (!e.ready || e.regionCount == 0) return 0;
    PhaseGuard pg;
    std::lock_guard<std::mutex> guard(e.lock);

    if (!e.baselineDone) return 0;
    if (tick < oldestRestorable() || tick > e.currentTick) return 0;

    double t0 = nowMs();

    std::unordered_map<uint32_t, uint8_t> affected;
    affected.reserve(4096);

    const uint32_t fromTick = tick < e.currentTick ? tick : e.currentTick;
    for (size_t ti = 0; ti < e.ticks.size(); ++ti) {
        const TickRec& t = e.ticks[ti];
        if (t.tickId <= fromTick) continue;
        for (uint32_t i = 0; i < t.recCount; ++i) {
            uint64_t gidx = t.firstRec + i;
            PageRec* prp = recAt(gidx);
            if (!prp) continue;
            affected[prp->key] = 1;
        }
    }

    e.scratchKeys.clear();
    collectDirty(false, e.scratchKeys);
    for (size_t i = 0; i < e.scratchKeys.size(); ++i) affected[e.scratchKeys[i]] = 1;

    uint32_t unresolved = 0;
    for (auto& kv : affected) {
        if (!resolvePage(kv.first, tick, false)) unresolved++;
    }
    e.stats.lastRestoreSkipped = unresolved;
    if (unresolved) {
        rainfall::logging::error("rewind", "snap: REFUSED restore to tick %u: %u of %zu affected pages have no "
                 "resolvable history; state left untouched",
                 tick, unresolved, affected.size());
        return 0;
    }

    rainfall::logging::info("rewind", "snap: affected=%zu pages, applying...", affected.size());
    for (auto& kv : affected) {
        resolvePage(kv.first, tick, true);
    }
    rainfall::logging::info("rewind", "snap: applied");

    resetWatches();
    for (auto& kv : affected) {
        Region& r = e.regions[keyRegion(kv.first)];
        if (r.flags & rainfall::snapshot::kShadowDiff) syncShadow(kv.first);
    }
    rainfall::logging::info("rewind", "snap: watches reset, shadows synced");

    e.currentTick = tick;
    e.stats.lastRestoreMs = nowMs() - t0;
    return 1;
}

uint32_t rainfall::snapshot::oldestTick() {
    if (!e.ready) return 0;
    return oldestRestorable();
}

uint32_t rainfall::snapshot::newestTick() { return e.ready ? e.currentTick : 0; }
uint32_t rainfall::snapshot::currentTick() { return e.ready ? e.currentTick : 0; }

uint32_t rainfall::snapshot::tickCount() {
    if (!e.ready || !e.baselineDone) return 0;
    uint32_t oldest = oldestRestorable();
    if (e.currentTick < oldest) return 0;
    return e.currentTick - oldest + 1;
}

void rainfall::snapshot::truncateAfter(uint32_t tick) {
    if (!e.ready) return;
    PhaseGuard pg;
    std::lock_guard<std::mutex> guard(e.lock);

    while (!e.ticks.empty() && e.ticks.back().tickId > tick) {
        TickRec t = e.ticks.back();
        for (uint32_t i = t.recCount; i > 0; --i) {
            uint64_t gidx = t.firstRec + (i - 1);
            PageRec* prp = recAt(gidx);
            if (!prp) continue;
            PageRec& pr = *prp;
            if (pr.prevRec == kNoRec) e.chainHeads.erase(pr.key);
            else e.chainHeads[pr.key] = pr.prevRec;
        }
        for (uint32_t i = 0; i < t.recCount; ++i) {
            if (e.recs.empty()) break;
            e.recs.pop_back();
        }
        if (t.blob) free(t.blob);
        e.ringBytes -= t.blobBytes;
        e.ticks.pop_back();
    }
    if (e.currentTick > tick) e.currentTick = tick;
    e.nextTickId = e.currentTick + 1;
}

namespace rainfall::snapshot {
static void resetTimelineLocked() {

    for (size_t i = 0; i < e.ticks.size(); ++i) {
        if (e.ticks[i].blob) free(e.ticks[i].blob);
    }
    e.ticks.clear();
    e.recs.clear();
    e.recBase = 0;
    e.chainHeads.clear();
    floorClear();
    e.ringBytes = 0;
    e.baselineDone = false;
    e.baselineRegion = 0;
    for (int i = 0; i < e.regionCount; ++i) e.regions[i].baselineCursor = 0;
    e.currentTick = e.nextTickId;
    e.baselineCompleteTick = 0;
    e.captureSkipCounter = 0;
    resetWatches();
    for (int i = 0; i < e.regionCount; ++i) {
        Region& r = e.regions[i];
        if (r.valid && r.shadow) memcpy(r.shadow, r.base, r.size);
    }
}
} // namespace rainfall::snapshot


void rainfall::snapshot::resetTimelineEx(const char* reason) {
    if (!e.ready) return;
    PhaseGuard pg;
    std::lock_guard<std::mutex> guard(e.lock);
    uint32_t lost = 0;
    if (e.baselineDone) {
        uint32_t oldest = oldestRestorable();
        if (e.currentTick >= oldest) lost = e.currentTick - oldest + 1;
    }
    if (lost > 1) {
        rainfall::logging::info("rewind", "timeline reset: %s (discarded %u ticks / %.1fs of rewind)",
                reason ? reason : "unspecified", lost, (double)lost / 30.0);
    }
    resetTimelineLocked();
}

void rainfall::snapshot::resetTimeline() { rainfall::snapshot::resetTimelineEx("unspecified"); }

int rainfall::snapshot::saveSlot(int slot) {
    if (!e.ready || slot < 0 || slot >= rainfall::snapshot::kMaxSlots) return 0;
    PhaseGuard pg;
    std::lock_guard<std::mutex> guard(e.lock);
    freeSlot(slot);

    Slot& s = e.slots[slot];
    size_t totalPages = 0;
    for (int i = 0; i < e.regionCount; ++i) {
        if (e.regions[i].valid) totalPages += e.regions[i].pageCount;
    }
    size_t cap = totalPages * (e.pageSize / 4 + 16) + (1u << 20);
    s.blob = (uint8_t*)malloc(cap);
    if (!s.blob) return 0;

    size_t ofs = 0;
    for (int ri = 0; ri < e.regionCount; ++ri) {
        Region& r = e.regions[ri];
        if (!r.valid) continue;
        for (size_t p = 0; p < r.activePages; ++p) {
            if (!(r.flags & rainfall::snapshot::kShadowDiff) && !pageCommitted(r, p)) continue;
            const uint8_t* src = r.base + p * e.pageSize;
            if (ofs + e.pageSize + 16 > cap) {
                size_t ncap = cap * 2;
                uint8_t* nb = (uint8_t*)realloc(s.blob, ncap);
                if (!nb) { freeSlot(slot); return 0; }
                s.blob = nb;
                cap = ncap;
            }
            size_t cs = doCompress(src, e.pageSize, s.blob + ofs, cap - ofs);
            SlotPage sp;
            sp.key = makeKey(ri, p);
            sp.blobOfs = ofs;
            sp.rawSize = (uint32_t)e.pageSize;
            if (cs == 0 || cs >= e.pageSize) {
                memcpy(s.blob + ofs, src, e.pageSize);
                sp.storedSize = (uint32_t)e.pageSize;
            } else {
                sp.storedSize = (uint32_t)cs;
            }
            ofs += sp.storedSize;
            s.pages.push_back(sp);
        }
    }
    s.blobBytes = ofs;
    s.valid = true;
    return 1;
}

int rainfall::snapshot::loadSlot(int slot) {
    if (!e.ready || slot < 0 || slot >= rainfall::snapshot::kMaxSlots) return 0;
    Slot& s = e.slots[slot];
    if (!s.valid) return 0;
    PhaseGuard pg;
    std::lock_guard<std::mutex> guard(e.lock);

    uint32_t unresolved = 0;
    for (size_t i = 0; i < s.pages.size(); ++i) {
        const SlotPage& sp = s.pages[i];
        Region& r = e.regions[keyRegion(sp.key)];
        if (!r.valid) { unresolved++; continue; }
        size_t page = keyPage(sp.key);
        if (page >= r.pageCount) { unresolved++; continue; }
        if (!(r.flags & rainfall::snapshot::kShadowDiff) && !pageCommitted(r, page)) { unresolved++; continue; }
        if (sp.storedSize != sp.rawSize) {
            if (e.scratchPage.size() < e.pageSize) e.scratchPage.resize(e.pageSize * 2);
            if (!doDecompress(s.blob + sp.blobOfs, sp.storedSize, e.scratchPage.data(), e.pageSize))
                unresolved++;
        }
    }
    if (unresolved) {
        rainfall::logging::error("rewind", "snap: REFUSED slot load: %u of %zu pages unresolvable; state left untouched",
                 unresolved, s.pages.size());
        return 0;
    }
    for (size_t i = 0; i < s.pages.size(); ++i) {
        const SlotPage& sp = s.pages[i];
        Region& r = e.regions[keyRegion(sp.key)];
        size_t page = keyPage(sp.key);
        uint8_t* dst = r.base + page * e.pageSize;
        if (sp.storedSize == sp.rawSize) memcpy(dst, s.blob + sp.blobOfs, e.pageSize);
        else doDecompress(s.blob + sp.blobOfs, sp.storedSize, dst, e.pageSize);
    }
    resetTimelineLocked();
    return 1;
}

int rainfall::snapshot::slotValid(int slot) {
    if (!e.ready || slot < 0 || slot >= rainfall::snapshot::kMaxSlots) return 0;
    return e.slots[slot].valid ? 1 : 0;
}

void rainfall::snapshot::clearSlot(int slot) {
    if (!e.ready || slot < 0 || slot >= rainfall::snapshot::kMaxSlots) return;
    PhaseGuard pg;
    std::lock_guard<std::mutex> guard(e.lock);
    freeSlot(slot);
}

void rainfall::snapshot::getStats(rainfall::SnapStats* out) {
    if (!out) return;
    memset(out, 0, sizeof(*out));
    if (!e.ready) return;
    out->tickCount = rainfall::snapshot::tickCount();
    out->oldestTick = oldestRestorable();
    out->newestTick = e.currentTick;
    out->currentTick = e.currentTick;
    out->seconds = (double)out->tickCount * (double)e.cfg.captureEveryNTicks / 30.0;
    out->ringBytes = e.ringBytes;
    out->ringBudgetBytes = e.cfg.ringBudgetBytes;
    out->floorBytes = e.floorBytes;
    out->lastCaptureRawBytes = e.stats.lastCaptureRawBytes;
    out->lastCaptureStoredBytes = e.stats.lastCaptureStoredBytes;
    out->lastCaptureMs = e.stats.lastCaptureMs;
    out->lastRestoreMs = e.stats.lastRestoreMs;
    out->lastCapturePages = e.stats.lastCapturePages;
    out->droppedTicks = e.stats.droppedTicks;
    out->avgRatio = e.ratioCount ? (e.ratioAccum / (double)e.ratioCount) : 0.0;
    out->baselineDone = e.baselineDone ? 1 : 0;
    out->lastRestoreSkipped = e.stats.lastRestoreSkipped;
    {
        size_t total = 0;
        size_t done = 0;
        for (int i = 0; i < e.regionCount; ++i) {
            if (!e.regions[i].valid) continue;
            total += e.regions[i].activePages;
            done += e.regions[i].baselineCursor < e.regions[i].activePages
                        ? e.regions[i].baselineCursor
                        : e.regions[i].activePages;
        }
        out->baselineProgress = total ? (double)done / (double)total : 0.0;
        if (e.baselineDone) out->baselineProgress = 1.0;
    }
}

uint64_t rainfall::snapshot::hashRegionsMasked(uint32_t includeFlags, int restorableOnly) {
    if (!e.ready) return 0;
    uint64_t h = 1469598103934665603ull;
    for (int ri = 0; ri < e.regionCount; ++ri) {
        Region& r = e.regions[ri];
        if (!r.valid) continue;
        if (includeFlags && !(r.flags & includeFlags)) continue;
        if (restorableOnly && !(e.restoreMask & (1u << ri))) continue;
        for (size_t p = 0; p < r.activePages; ++p) {
            if (!(r.flags & rainfall::snapshot::kShadowDiff) && !pageCommitted(r, p)) continue;
            const uint64_t* w = (const uint64_t*)(r.base + p * e.pageSize);
            size_t words = e.pageSize / 8;
            for (size_t i = 0; i < words; ++i) {
                h ^= w[i];
                h *= 1099511628211ull;
            }
        }
    }
    return h;
}

uint64_t rainfall::snapshot::hashRegions() { return rainfall::snapshot::hashRegionsMasked(0, 0); }

uint64_t rainfall::snapshot::hashRegionIndex(int region) {
    if (!e.ready || region < 0 || region >= e.regionCount) return 0;
    Region& r = e.regions[region];
    if (!r.valid) return 0;
    uint64_t h = 1469598103934665603ull;
    for (size_t p = 0; p < r.activePages; ++p) {
        if (!(r.flags & rainfall::snapshot::kShadowDiff) && !pageCommitted(r, p)) continue;
        const uint64_t* w = (const uint64_t*)(r.base + p * e.pageSize);
        size_t words = e.pageSize / 8;
        for (size_t i = 0; i < words; ++i) {
            h ^= w[i];
            h *= 1099511628211ull;
        }
    }
    return h;
}

int rainfall::snapshot::regionIsRestorable(int region) {
    if (!e.ready || region < 0 || region >= e.regionCount) return 0;
    return (e.restoreMask & (1u << region)) ? 1 : 0;
}

int rainfall::snapshot::selfTest() {
    if (!e.ready || e.regionCount == 0) return 0;

    for (int i = 0; i < 4096; ++i) {
        size_t n = 1 + (size_t)(i % (int)e.pageSize);
        if (n > e.pageSize) n = e.pageSize;
    }

    std::vector<uint8_t> src(e.pageSize);
    std::vector<uint8_t> comp(e.pageSize * 2);
    std::vector<uint8_t> back(e.pageSize);
    uint32_t rng = 0xC0FFEEu;
    for (int trial = 0; trial < 64; ++trial) {
        for (size_t i = 0; i < e.pageSize; ++i) {
            rng = rng * 1664525u + 1013904223u;
            if (trial < 16) src[i] = 0;
            else if (trial < 32) src[i] = (uint8_t)((rng >> 24) & 1 ? 0 : 0xFF);
            else if (trial < 48) src[i] = (uint8_t)(i & 0xFF);
            else src[i] = (uint8_t)(rng >> 24);
        }
        size_t cs = rleCompress(src.data(), e.pageSize, comp.data(), comp.size());
        if (cs == 0) continue;
        memset(back.data(), 0xAB, e.pageSize);
        if (!rleDecompress(comp.data(), cs, back.data(), e.pageSize)) return 0;
        if (memcmp(src.data(), back.data(), e.pageSize) != 0) return 0;
    }

    if (!e.baselineDone) return 2;

    uint64_t before = rainfall::snapshot::hashRegionsMasked(0, 1);
    uint32_t tick = rainfall::snapshot::captureTick();
    if (tick == 0) return 0;
    if (!rainfall::snapshot::restoreTick(tick)) return 0;
    uint64_t after = rainfall::snapshot::hashRegionsMasked(0, 1);
    return before == after ? 1 : 0;
}

