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

#ifdef __cplusplus
extern "C" {
#endif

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

void rfSnapDefaultConfig(RFSnapConfig* out);
int rfSnapInit(const RFSnapConfig* cfg);
void rfSnapShutdown(void);
int rfSnapIsReady(void);
void rfSnapSetBudget(size_t ringBudgetBytes);
void rfSnapSetCaptureInterval(int everyNTicks);

int rfSnapRegisterRegion(const char* name, void* base, size_t size, unsigned flags);
void rfSnapSetRegionExtent(int region, size_t bytes);
void rfSnapSetRestoreMask(unsigned mask);
unsigned rfSnapGetRestoreMask(void);
const char* rfSnapRegionName(int region);
int rfSnapRegionCount(void);
int rfSnapDiffAgainstTick(uint32_t tick, unsigned regionMask, uintptr_t* outAddrs, int maxOut);
void rfSnapNotifyCommit(int region, void* addr, size_t len);
void rfSnapNotifyDecommit(int region, void* addr, size_t len);
void rfSnapMarkDirty(int region, const void* addr, size_t len);

uint32_t rfSnapCaptureTick(void);
int rfSnapRestoreTick(uint32_t tick);
uint32_t rfSnapOldestTick(void);
uint32_t rfSnapNewestTick(void);
uint32_t rfSnapCurrentTick(void);
uint32_t rfSnapTickCount(void);
void rfSnapTruncateAfter(uint32_t tick);
void rfSnapResetTimeline(void);
void rfSnapResetTimelineEx(const char* reason);

int rfSnapSaveSlot(int slot);
int rfSnapLoadSlot(int slot);
int rfSnapSlotValid(int slot);
void rfSnapClearSlot(int slot);

void rfSnapGetStats(RFSnapStats* out);
uint64_t rfSnapHashRegions(void);
uint64_t rfSnapHashRegionsMasked(uint32_t includeFlags, int restorableOnly);
uint64_t rfSnapHashRegionIndex(int region);
int rfSnapRegionIsRestorable(int region);
int rfSnapSelfTest(void);

#if defined(RAINFALL_HAS_STATE) && RAINFALL_HAS_STATE

extern RF_SNAP_TLS int rfSnapPhaseDepth;

static inline void rfSnapPhaseEnter(void) { ++rfSnapPhaseDepth; }
static inline void rfSnapPhaseLeave(void) { --rfSnapPhaseDepth; }
static inline int rfSnapInPhase(void) { return rfSnapPhaseDepth > 0; }

#else

static inline void rfSnapPhaseEnter(void) {}
static inline void rfSnapPhaseLeave(void) {}
static inline int rfSnapInPhase(void) { return 0; }

#endif

#ifdef __cplusplus
}

struct RFSnapPhaseScope {
    RFSnapPhaseScope() { rfSnapPhaseEnter(); }
    ~RFSnapPhaseScope() { rfSnapPhaseLeave(); }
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
