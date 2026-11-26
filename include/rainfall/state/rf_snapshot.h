#ifndef RAINFALL_STATE_RF_SNAPSHOT_H
#define RAINFALL_STATE_RF_SNAPSHOT_H

#include <stddef.h>
#include <stdint.h>

#if defined(__cplusplus)
#define RF_SNAP_TLS thread_local
#else
#define RF_SNAP_TLS _Thread_local
#endif

#define RF_SNAP_MAX_REGIONS 8
#define RF_SNAP_MAX_SLOTS 10

#define RF_SNAP_WRITE_WATCH 1u
#define RF_SNAP_SHADOW_DIFF 2u
#define RF_SNAP_SPARSE 4u

typedef size_t (*RFSnapCompressFn)(const void* src, size_t srcBytes, void* dst, size_t dstCapacity);
typedef int (*RFSnapDecompressFn)(const void* src, size_t srcBytes, void* dst, size_t dstBytes);

typedef struct RFSnapConfig {
    size_t ringBudgetBytes;
    size_t stagingBytes;
    int captureEveryNTicks;
    int useCompression;
    RFSnapCompressFn compressFn;
    RFSnapDecompressFn decompressFn;
} RFSnapConfig;

typedef struct RFSnapStats {
    uint32_t tickCount;
    uint32_t oldestTick;
    uint32_t newestTick;
    uint32_t currentTick;
    double seconds;
    size_t ringBytes;
    size_t ringBudgetBytes;
    size_t floorBytes;
    size_t lastCaptureRawBytes;
    size_t lastCaptureStoredBytes;
    double lastCaptureMs;
    double lastRestoreMs;
    double avgRatio;
    uint32_t lastCapturePages;
    uint32_t droppedTicks;
    int baselineDone;
    double baselineProgress;
    uint32_t lastRestoreSkipped;
} RFSnapStats;

namespace rainfall::snapshot {

void defaultConfig(RFSnapConfig* out);
int init(const RFSnapConfig* cfg);
void shutdown(void);
int isReady(void);
void setBudget(size_t ringBudgetBytes);
void setCaptureInterval(int everyNTicks);

int registerRegion(const char* name, void* base, size_t size, unsigned flags);
void setRegionExtent(int region, size_t bytes);
void setRestoreMask(unsigned mask);
unsigned getRestoreMask(void);
const char* regionName(int region);
int regionCount(void);
int diffAgainstTick(uint32_t tick, unsigned regionMask, uintptr_t* outAddrs, int maxOut);
void notifyCommit(int region, void* addr, size_t len);
void notifyDecommit(int region, void* addr, size_t len);
void markDirty(int region, const void* addr, size_t len);

uint32_t captureTick(void);
int restoreTick(uint32_t tick);
uint32_t oldestTick(void);
uint32_t newestTick(void);
uint32_t currentTick(void);
uint32_t tickCount(void);
void truncateAfter(uint32_t tick);
void resetTimeline(void);
void resetTimelineEx(const char* reason);

int saveSlot(int slot);
int loadSlot(int slot);
int slotValid(int slot);
void clearSlot(int slot);

void getStats(RFSnapStats* out);
uint64_t hashRegions(void);
uint64_t hashRegionsMasked(uint32_t includeFlags, int restorableOnly);
uint64_t hashRegionIndex(int region);
int regionIsRestorable(int region);
int selfTest(void);

} // namespace rainfall::snapshot

extern RF_SNAP_TLS int rfSnapPhaseDepth;

#if defined(RAINFALL_HAS_STATE) && RAINFALL_HAS_STATE

namespace rainfall::snapshot {

static inline void phaseEnter(void) { ++rfSnapPhaseDepth; }
static inline void phaseLeave(void) { --rfSnapPhaseDepth; }
static inline int inPhase(void) { return rfSnapPhaseDepth > 0; }

} // namespace rainfall::snapshot

#else

namespace rainfall::snapshot {

static inline void phaseEnter(void) {}
static inline void phaseLeave(void) {}
static inline int inPhase(void) { return 0; }

} // namespace rainfall::snapshot

#endif

#ifdef __cplusplus

struct RFSnapPhaseScope {
    RFSnapPhaseScope() { rainfall::snapshot::phaseEnter(); }
    ~RFSnapPhaseScope() { rainfall::snapshot::phaseLeave(); }
    RFSnapPhaseScope(const RFSnapPhaseScope&) = delete;
    RFSnapPhaseScope& operator=(const RFSnapPhaseScope&) = delete;
};

#define RF_SNAP_PHASE_CAT2(a, b) a##b
#define RF_SNAP_PHASE_CAT(a, b) RF_SNAP_PHASE_CAT2(a, b)
#define RF_SNAP_PHASE() RFSnapPhaseScope RF_SNAP_PHASE_CAT(rfSnapPhaseScope_, __LINE__)

struct RFSnapHostScope {
#if defined(RAINFALL_HAS_STATE) && RAINFALL_HAS_STATE
    int saved;
    RFSnapHostScope() : saved(rfSnapPhaseDepth) { rfSnapPhaseDepth = 0; }
    ~RFSnapHostScope() { rfSnapPhaseDepth = saved; }
#else
    RFSnapHostScope() {}
#endif
    RFSnapHostScope(const RFSnapHostScope&) = delete;
    RFSnapHostScope& operator=(const RFSnapHostScope&) = delete;
};

#define RF_SNAP_HOST() RFSnapHostScope RF_SNAP_PHASE_CAT(rfSnapHostScope_, __LINE__)

#endif

#endif
