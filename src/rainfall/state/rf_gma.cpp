#include "rainfall/state/rf_gma.h"
#include "rainfall/log.h"

#include <cstring>
#include <cstdlib>
#include <cstdio>
#include <mutex>

#if defined(_WIN32)
#include <windows.h>
#if defined(RAINFALL_DEV_MODE)
#include <dbghelp.h>
#endif
#else
#include <sys/mman.h>
#include <unistd.h>
#endif

uintptr_t rfGmaBeginAddr = 0;
uintptr_t rfGmaEndAddr = 0;

namespace rainfall::gma {
namespace {

const uint64_t kFreeBit = 1u;
const uint64_t kSizeMask = ~(uint64_t)0xF;
const size_t kAlignment = 16;
const size_t kHeaderSize = 16;
const size_t kMinBlock = 32;
const size_t kCommitGranule = (size_t)1 << 20;
const int kNumClasses = 48;
const int kClassShift = 5;
const int kScanLimit = 64;

struct Blk {
    uint64_t sizeAndFlag;
    uint64_t prevSize;
};

struct FreeNode {
    Blk hdr;
    FreeNode* next;
    FreeNode* prev;
};

inline uint64_t blkSize(const Blk* b) { return b->sizeAndFlag & kSizeMask; }
inline bool blkFree(const Blk* b) { return (b->sizeAndFlag & kFreeBit) != 0; }
inline void blkSet(Blk* b, uint64_t size, bool isFree) {
    b->sizeAndFlag = size | (isFree ? kFreeBit : 0);
}
inline uint8_t* blkPayload(Blk* b) { return (uint8_t*)b + kHeaderSize; }
inline Blk* payloadBlk(void* p) { return (Blk*)((uint8_t*)p - kHeaderSize); }
inline size_t alignUp(size_t v, size_t a) { return (v + a - 1) & ~(a - 1); }

int highestBit(uint64_t v) {
    int b = 0;
    if (v >> 32) { b += 32; v >>= 32; }
    if (v >> 16) { b += 16; v >>= 16; }
    if (v >> 8) { b += 8; v >>= 8; }
    if (v >> 4) { b += 4; v >>= 4; }
    if (v >> 2) { b += 2; v >>= 2; }
    if (v >> 1) { b += 1; }
    return b;
}

int classOf(uint64_t size) {
    int hb = highestBit(size);
    int c = hb - kClassShift;
    if (c < 0) c = 0;
    if (c >= kNumClasses) c = kNumClasses - 1;
    return c;
}

struct alignas(4096) GmaState {
    FreeNode* classes[kNumClasses];
    uint64_t classMask;
    size_t committed;
    size_t used;
    size_t peak;
    size_t live;
    Blk* epilogue;
};

GmaState gs;

struct Gma {
    uint8_t* base;
    size_t reserveSize;
    bool enabled;
    bool externallyHeld;
    std::mutex lock;
};

Gma g;

void* osReserve(size_t size, void* preferred) {
#if defined(_WIN32)
    void* p = VirtualAlloc(preferred, size, MEM_RESERVE | MEM_WRITE_WATCH, PAGE_READWRITE);
    if (!p && preferred) {
        p = VirtualAlloc(nullptr, size, MEM_RESERVE | MEM_WRITE_WATCH, PAGE_READWRITE);
    }
    return p;
#else
    (void)preferred;
    void* p = mmap(nullptr, size, PROT_NONE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    return (p == MAP_FAILED) ? nullptr : p;
#endif
}

bool osCommit(void* p, size_t size) {
#if defined(_WIN32)
    return VirtualAlloc(p, size, MEM_COMMIT, PAGE_READWRITE) != nullptr;
#else
    return mprotect(p, size, PROT_READ | PROT_WRITE) == 0;
#endif
}

void osRelease(void* p, size_t size) {
#if defined(_WIN32)
    (void)size;
    VirtualFree(p, 0, MEM_RELEASE);
#else
    munmap(p, size);
#endif
}

size_t osPageSize() {
#if defined(_WIN32)
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    return si.dwPageSize;
#else
    return (size_t)sysconf(_SC_PAGESIZE);
#endif
}

inline Blk* nextBlk(Blk* b) { return (Blk*)((uint8_t*)b + blkSize(b)); }
inline Blk* prevBlk(Blk* b) {
    return b->prevSize ? (Blk*)((uint8_t*)b - (size_t)b->prevSize) : nullptr;
}

void listInsert(Blk* b) {
    int c = classOf(blkSize(b));
    FreeNode* n = (FreeNode*)b;
    n->prev = nullptr;
    n->next = gs.classes[c];
    if (n->next) n->next->prev = n;
    gs.classes[c] = n;
    gs.classMask |= ((uint64_t)1 << c);
}

void listRemove(Blk* b) {
    int c = classOf(blkSize(b));
    FreeNode* n = (FreeNode*)b;
    if (n->prev) n->prev->next = n->next;
    else gs.classes[c] = n->next;
    if (n->next) n->next->prev = n->prev;
    n->next = nullptr;
    n->prev = nullptr;
    if (!gs.classes[c]) gs.classMask &= ~((uint64_t)1 << c);
}

void makeFree(Blk* b, uint64_t size) {
    blkSet(b, size, true);
    Blk* n = nextBlk(b);
    n->prevSize = size;
    listInsert(b);
}

bool growArena(size_t needBytes) {
    size_t pageSz = osPageSize();
    size_t want = alignUp(needBytes + kHeaderSize, kCommitGranule);
    if (want < kCommitGranule) want = kCommitGranule;
    if (gs.committed + want > g.reserveSize) {
        want = g.reserveSize - gs.committed;
        want = want & ~(pageSz - 1);
        if (want < kMinBlock + kHeaderSize) return false;
    }
    if (!osCommit(g.base + gs.committed, want)) return false;

    Blk* oldEpi = gs.epilogue;
    size_t oldCommitted = gs.committed;
    gs.committed += want;

    Blk* nb = oldEpi;
    uint64_t nbSize = (uint64_t)(gs.committed - (oldCommitted - kHeaderSize) - kHeaderSize);
    blkSet(nb, nbSize, false);

    gs.epilogue = (Blk*)(g.base + gs.committed - kHeaderSize);
    blkSet(gs.epilogue, kHeaderSize, false);
    gs.epilogue->prevSize = nbSize;

    Blk* p = prevBlk(nb);
    if (p && blkFree(p)) {
        listRemove(p);
        nbSize += blkSize(p);
        nb = p;
    }
    makeFree(nb, nbSize);
    return true;
}

void gmaPrintBacktrace(const char* tag) {
#if defined(_WIN32) && defined(RAINFALL_DEV_MODE)
    static bool s_symInit = false;
    HANDLE proc = GetCurrentProcess();
    if (!s_symInit) {
        SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
        SymInitialize(proc, nullptr, TRUE);
        s_symInit = true;
    }
    void* frames[32];
    USHORT n = CaptureStackBackTrace(1, 32, frames, nullptr);
    char buf[sizeof(SYMBOL_INFO) + 256];
    SYMBOL_INFO* sym = (SYMBOL_INFO*)buf;
    memset(buf, 0, sizeof(buf));
    sym->SizeOfStruct = sizeof(SYMBOL_INFO);
    sym->MaxNameLen = 255;
    rainfall::logging::error("gma", "%s backtrace:", tag);
    for (USHORT i = 0; i < n; ++i) {
        DWORD64 disp = 0;
        DWORD lineDisp = 0;
        IMAGEHLP_LINE64 line;
        memset(&line, 0, sizeof(line));
        line.SizeOfStruct = sizeof(line);
        DWORD64 addr = (DWORD64)(uintptr_t)frames[i];
        if (SymFromAddr(proc, addr, &disp, sym)) {
            if (SymGetLineFromAddr64(proc, addr, &lineDisp, &line)) {
                rainfall::logging::error("gma", "  #%-2d %s+0x%llX (%s:%lu)", i, sym->Name,
                         (unsigned long long)disp, line.FileName, line.LineNumber);
            } else {
                rainfall::logging::error("gma", "  #%-2d %s+0x%llX", i, sym->Name, (unsigned long long)disp);
            }
        } else {
            rainfall::logging::error("gma", "  #%-2d 0x%016llX", i, (unsigned long long)addr);
        }
    }
#else
    (void)tag;
#endif
}

void gmaReportCorruption(const char* what) {
    static int s_reported = 0;
    if (s_reported++ < 8) {
        rainfall::logging::error("gma", "CORRUPTION: %s (used=%zu live=%zu committed=%zu)", what, gs.used,
                 gs.live, gs.committed);
    }
}

Blk* findFit(uint64_t need) {
    int c = classOf(need);
    int scanned = 0;
    for (FreeNode* n = gs.classes[c]; n && scanned < kScanLimit; n = n->next, ++scanned) {
        if (blkSize((Blk*)n) >= need) return (Blk*)n;
    }
    uint64_t mask = gs.classMask & ~(((uint64_t)1 << (c + 1)) - 1);
    if (mask) {
        int hc = 0;
        uint64_t m = mask;
        while (!(m & 1)) { m >>= 1; ++hc; }
        FreeNode* n = gs.classes[hc];
        if (n) return (Blk*)n;
    }
    int guard = 0;
    for (FreeNode* n = gs.classes[c]; n; n = n->next) {
        if (++guard > 1000000) {
            gmaReportCorruption("findFit: free list cycle or runaway scan");
            return nullptr;
        }
        if (blkSize((Blk*)n) >= need) return (Blk*)n;
    }
    return nullptr;
}

void splitTail(Blk* b, uint64_t need) {
    uint64_t size = blkSize(b);
    if (size - need >= kMinBlock) {
        Blk* rest = (Blk*)((uint8_t*)b + need);
        blkSet(b, need, false);
        rest->prevSize = need;
        uint64_t restSize = size - need;
        Blk* rn = (Blk*)((uint8_t*)rest + restSize);
        if (rn != gs.epilogue && blkFree(rn)) {
            listRemove(rn);
            restSize += blkSize(rn);
        }
        makeFree(rest, restSize);
    } else {
        blkSet(b, size, false);
    }
}

Blk* takeBlock(uint64_t need) {
    Blk* b = findFit(need);
    if (!b) {
        if (!growArena((size_t)need)) return nullptr;
        b = findFit(need);
        if (!b) return nullptr;
    }
    listRemove(b);
    splitTail(b, need);
    Blk* n = nextBlk(b);
    n->prevSize = blkSize(b);
    return b;
}

void releaseBlock(Blk* b) {
    uint64_t size = blkSize(b);
    Blk* n = nextBlk(b);
    if (n != gs.epilogue && blkFree(n)) {
        listRemove(n);
        size += blkSize(n);
    }
    Blk* p = prevBlk(b);
    if (p && blkFree(p)) {
        listRemove(p);
        size += blkSize(p);
        b = p;
    }
    makeFree(b, size);
}

}
} // namespace rainfall::gma



int rainfall::gma::init(size_t reserveBytes, void* preferredBase) {
    if (g.enabled) return 1;
    size_t pageSz = osPageSize();
    reserveBytes = alignUp(reserveBytes, kCommitGranule);
    if (reserveBytes < kCommitGranule * 4) reserveBytes = kCommitGranule * 4;

    uint8_t* base = (uint8_t*)osReserve(reserveBytes, preferredBase);
    while (!base && reserveBytes > kCommitGranule * 16) {
        reserveBytes /= 2;
        reserveBytes = alignUp(reserveBytes, kCommitGranule);
        base = (uint8_t*)osReserve(reserveBytes, nullptr);
    }
    if (!base) return 0;

    memset(gs.classes, 0, sizeof(gs.classes));
    g.base = base;
    g.reserveSize = reserveBytes;
    gs.committed = 0;
    gs.classMask = 0;
    gs.used = 0;
    gs.peak = 0;
    gs.live = 0;

    size_t initial = kCommitGranule;
    if (initial > reserveBytes) initial = reserveBytes;
    initial = initial & ~(pageSz - 1);
    if (!osCommit(base, initial)) {
        osRelease(base, reserveBytes);
        return 0;
    }
    gs.committed = initial;

    Blk* first = (Blk*)base;
    uint64_t firstSize = (uint64_t)(initial - kHeaderSize);
    blkSet(first, firstSize, false);
    first->prevSize = 0;
    gs.epilogue = (Blk*)(base + initial - kHeaderSize);
    blkSet(gs.epilogue, kHeaderSize, false);
    gs.epilogue->prevSize = firstSize;
    makeFree(first, firstSize);

    rfGmaBeginAddr = (uintptr_t)base;
    rfGmaEndAddr = (uintptr_t)base + reserveBytes;
    g.enabled = true;
    return 1;
}

void rainfall::gma::shutdown() {
    if (!g.enabled) return;
    g.enabled = false;
    rfGmaBeginAddr = 0;
    rfGmaEndAddr = 0;
    osRelease(g.base, g.reserveSize);
    g.base = nullptr;
    gs.committed = 0;
}

int rainfall::gma::isEnabled() { return g.enabled ? 1 : 0; }

void rainfall::gma::lock() {
    if (!g.enabled) return;
    g.lock.lock();
    g.externallyHeld = true;
}

void rainfall::gma::unlock() {
    if (!g.enabled) return;
    g.externallyHeld = false;
    g.lock.unlock();
}

namespace rainfall::gma {
int gmaReentryCheck(const char* what) {
    if (g.enabled && g.externallyHeld) {
        gmaReportCorruption(what);
        rainfall::logging::fatal("gma", "%s called while the snapshot holds the arena lock. "
                 "This would deadlock or corrupt a capture.",
                 what);
        return 1;
    }
    return 0;
}
} // namespace rainfall::gma


void rainfall::gma::stateRegion(void** base, size_t* size) {
    if (base) *base = &gs;
    if (size) *size = sizeof(gs);
}

void* rainfall::gma::base() { return g.base; }
size_t rainfall::gma::reserveSize() { return g.reserveSize; }
size_t rainfall::gma::usedBytes() { return gs.used; }
size_t rainfall::gma::peakBytes() { return gs.peak; }
size_t rainfall::gma::liveBlocks() { return gs.live; }
size_t rainfall::gma::highWaterOffset() { return gs.committed; }

void* rainfall::gma::alloc(size_t size, size_t align) {
    if (!g.enabled) return nullptr;
    if (rainfall::gma::gmaReentryCheck("gma::alloc")) return nullptr;
    if (align < kAlignment) align = kAlignment;
    if (align & (align - 1)) return nullptr;

    uint64_t need = (uint64_t)alignUp(size + kHeaderSize, kAlignment);
    if (need < kMinBlock) need = kMinBlock;

    std::lock_guard<std::mutex> guard(g.lock);

    if (align == kAlignment) {
        Blk* b = takeBlock(need);
        if (!b) return nullptr;
        gs.used += (size_t)blkSize(b);
        gs.live++;
        if (gs.used > gs.peak) gs.peak = gs.used;
        return blkPayload(b);
    }

    uint64_t padded = need + (uint64_t)align + kMinBlock;
    Blk* b = takeBlock(padded);
    if (!b) return nullptr;

    uintptr_t payload = (uintptr_t)blkPayload(b);
    uintptr_t aligned = alignUp((size_t)payload, align);
    while (aligned - payload != 0 && aligned - payload < kMinBlock) {
        aligned += align;
    }

    if (aligned != payload) {
        uint64_t frontSize = (uint64_t)((aligned - kHeaderSize) - (uintptr_t)b);
        uint64_t total = blkSize(b);
        Blk* mid = (Blk*)(aligned - kHeaderSize);
        blkSet(b, frontSize, false);
        mid->prevSize = frontSize;
        blkSet(mid, total - frontSize, false);
        Blk* after = nextBlk(mid);
        after->prevSize = total - frontSize;
        releaseBlock(b);
        b = mid;
    }

    splitTail(b, need);
    Blk* n = nextBlk(b);
    n->prevSize = blkSize(b);
    gs.used += (size_t)blkSize(b);
    gs.live++;
    if (gs.used > gs.peak) gs.peak = gs.used;
    return blkPayload(b);
}

void* rainfall::gma::allocZ(size_t size, size_t align) {
    void* p = rainfall::gma::alloc(size, align);
    if (p) memset(p, 0, size);
    return p;
}

int rainfall::gma::blockLooksValid(const void* ptr) {
    if (!ptr || !g.enabled) return 0;
    uintptr_t a = (uintptr_t)ptr;
    if (a < (uintptr_t)g.base + kHeaderSize) return 0;
    if (a >= (uintptr_t)g.base + gs.committed) return 0;
    if (a & (kAlignment - 1)) return 0;
    const Blk* b = (const Blk*)((const uint8_t*)ptr - kHeaderSize);
    uint64_t sz = blkSize(b);
    if (sz < kMinBlock || (sz & 0xF)) return 0;
    if ((const uint8_t*)b + sz > g.base + gs.committed) return 0;
    const Blk* n = (const Blk*)((const uint8_t*)b + sz);
    if (n->prevSize != sz) return 0;
    return 1;
}

void rainfall::gma::release(void* ptr) {
    if (!ptr || !g.enabled) return;
    if (rainfall::gma::gmaReentryCheck("gma::release")) return;
    std::lock_guard<std::mutex> guard(g.lock);
    if (!rainfall::gma::blockLooksValid(ptr)) {
        static int s_dumped = 0;
        if (s_dumped++ < 8) {
            uint8_t* p = (uint8_t*)ptr;
            bool inArena = p >= g.base && p < g.base + g.reserveSize;
            char detail[128] = {};
            if (inArena) {
                Blk* b = payloadBlk(ptr);
                snprintf(detail, sizeof(detail),
                         " off=0x%llX size=%llu free=%d prevSize=%llu",
                         (unsigned long long)(p - g.base), (unsigned long long)blkSize(b),
                         blkFree(b) ? 1 : 0, (unsigned long long)b->prevSize);
            }
            rainfall::logging::error("gma", "bad free ptr=%p inArena=%d%s", ptr, inArena ? 1 : 0, detail);
            gmaPrintBacktrace("bad free");
        }
        gmaReportCorruption("gma::release on a pointer that is not a live block header");
        return;
    }
    Blk* b = payloadBlk(ptr);
    if (blkFree(b)) return;
    gs.used -= (size_t)blkSize(b);
    gs.live--;
    releaseBlock(b);
}

size_t rainfall::gma::blockSize(const void* ptr) {
    if (!ptr || !g.enabled) return 0;
    const Blk* b = (const Blk*)((const uint8_t*)ptr - kHeaderSize);
    return (size_t)blkSize(b) - kHeaderSize;
}

void* rainfall::gma::resize(void* ptr, size_t size) {
    if (!ptr) return rainfall::gma::alloc(size, kAlignment);
    if (!g.enabled) return nullptr;
    if (size == 0) { rainfall::gma::release(ptr); return nullptr; }

    uint64_t need = (uint64_t)alignUp(size + kHeaderSize, kAlignment);
    if (need < kMinBlock) need = kMinBlock;

    {
        std::lock_guard<std::mutex> guard(g.lock);
        Blk* b = payloadBlk(ptr);
        uint64_t cur = blkSize(b);
        if (need <= cur) {
            gs.used -= (size_t)cur;
            splitTail(b, need);
            Blk* n = nextBlk(b);
            n->prevSize = blkSize(b);
            gs.used += (size_t)blkSize(b);
            return ptr;
        }
        Blk* n = nextBlk(b);
        if (n != gs.epilogue && blkFree(n) && cur + blkSize(n) >= need) {
            listRemove(n);
            uint64_t merged = cur + blkSize(n);
            gs.used -= (size_t)cur;
            blkSet(b, merged, false);
            Blk* after = nextBlk(b);
            after->prevSize = merged;
            splitTail(b, need);
            Blk* n2 = nextBlk(b);
            n2->prevSize = blkSize(b);
            gs.used += (size_t)blkSize(b);
            return ptr;
        }
    }

    size_t oldPayload = rainfall::gma::blockSize(ptr);
    void* np = rainfall::gma::alloc(size, kAlignment);
    if (!np) return nullptr;
    memcpy(np, ptr, oldPayload < size ? oldPayload : size);
    rainfall::gma::release(ptr);
    return np;
}

int rainfall::gma::validate() {
    if (!g.enabled) return 1;
    if (rainfall::gma::gmaReentryCheck("gma::validate")) return 1;
    std::lock_guard<std::mutex> guard(g.lock);
    Blk* b = (Blk*)g.base;
    uint64_t prev = 0;
    size_t liveCount = 0;
    size_t usedBytes = 0;
    while (b < gs.epilogue) {
        uint64_t sz = blkSize(b);
        if (sz < kMinBlock) return 0;
        if (sz & 0xF) return 0;
        if ((uint8_t*)b + sz > (uint8_t*)gs.epilogue + kHeaderSize) return 0;
        if (b->prevSize != prev) return 0;
        if (blkFree(b)) {
            Blk* n = (Blk*)((uint8_t*)b + sz);
            if (n != gs.epilogue && blkFree(n)) return 0;
        } else {
            liveCount++;
            usedBytes += (size_t)sz;
        }
        prev = sz;
        b = (Blk*)((uint8_t*)b + sz);
    }
    if (b != gs.epilogue) return 0;
    if (gs.epilogue->prevSize != prev) return 0;
    if (liveCount != gs.live) return 0;
    if (usedBytes != gs.used) return 0;
    return 1;
}

int rainfall::gma::selfTest() {
    if (!g.enabled) return 0;
    enum { kSlots = 512, kIters = 20000 };
    void** slots = (void**)calloc(kSlots, sizeof(void*));
    size_t* sizes = (size_t*)calloc(kSlots, sizeof(size_t));
    if (!slots || !sizes) { free(slots); free(sizes); return 0; }

    uint32_t rng = 0x12345678u;
    int ok = 1;
    for (int i = 0; i < kIters && ok; ++i) {
        rng = rng * 1664525u + 1013904223u;
        int slot = (int)((rng >> 8) % kSlots);
        int op = (int)((rng >> 20) % 10);

        if (slots[slot] && op < 4) {
            uint8_t* p = (uint8_t*)slots[slot];
            for (size_t k = 0; k < sizes[slot]; ++k) {
                if (p[k] != (uint8_t)(slot & 0xFF)) { ok = 0; break; }
            }
            rainfall::gma::release(slots[slot]);
            slots[slot] = nullptr;
            sizes[slot] = 0;
        } else if (slots[slot] && op < 6) {
            rng = rng * 1664525u + 1013904223u;
            size_t ns = 1 + (rng % 8192);
            void* np = rainfall::gma::resize(slots[slot], ns);
            if (!np) { ok = 0; break; }
            size_t keep = sizes[slot] < ns ? sizes[slot] : ns;
            uint8_t* p = (uint8_t*)np;
            for (size_t k = 0; k < keep; ++k) {
                if (p[k] != (uint8_t)(slot & 0xFF)) { ok = 0; break; }
            }
            memset(np, (uint8_t)(slot & 0xFF), ns);
            slots[slot] = np;
            sizes[slot] = ns;
        } else {
            if (slots[slot]) { rainfall::gma::release(slots[slot]); slots[slot] = nullptr; sizes[slot] = 0; }
            rng = rng * 1664525u + 1013904223u;
            size_t ns = 1 + (rng % 16384);
            size_t align = kAlignment;
            if ((rng >> 16) % 8 == 0) align = 32;
            if ((rng >> 16) % 16 == 0) align = 64;
            void* p = rainfall::gma::alloc(ns, align);
            if (!p) { ok = 0; break; }
            if (((uintptr_t)p & (align - 1)) != 0) { ok = 0; break; }
            memset(p, (uint8_t)(slot & 0xFF), ns);
            slots[slot] = p;
            sizes[slot] = ns;
        }

        if ((i & 0x3FF) == 0 && !rainfall::gma::validate()) { ok = 0; break; }
    }

    for (int s = 0; s < kSlots; ++s) {
        if (slots[s]) rainfall::gma::release(slots[s]);
    }
    if (ok && !rainfall::gma::validate()) ok = 0;
    free(slots);
    free(sizes);
    return ok;
}

