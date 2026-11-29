#ifndef RAINFALL_STATE_RF_SNAPSHOT_H
#define RAINFALL_STATE_RF_SNAPSHOT_H

#include <cstddef>
#include <cstdint>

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

namespace rainfall {
typedef size_t (*SnapCompressFn)(const void* src, size_t srcBytes, void* dst, size_t dstCapacity);
} // namespace rainfall
namespace rainfall {
typedef int (*SnapDecompressFn)(const void* src, size_t srcBytes, void* dst, size_t dstBytes);
} // namespace rainfall

namespace rainfall {
struct SnapConfig {
    size_t ringBudgetBytes;
    size_t stagingBytes;
    int captureEveryNTicks;
    int useCompression;
    rainfall::SnapCompressFn compressFn;
    rainfall::SnapDecompressFn decompressFn;
};
} // namespace rainfall

namespace rainfall {
struct SnapStats {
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
};
} // namespace rainfall

namespace rainfall::snapshot {

void defaultConfig(SnapConfig* out);
int init(const SnapConfig* cfg);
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

void getStats(SnapStats* out);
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

namespace rainfall {
struct SnapPhaseScope {
    SnapPhaseScope() { rainfall::snapshot::phaseEnter(); }
    ~SnapPhaseScope() { rainfall::snapshot::phaseLeave(); }
    SnapPhaseScope(const rainfall::SnapPhaseScope&) = delete;
    rainfall::SnapPhaseScope& operator=(const rainfall::SnapPhaseScope&) = delete;
};
} // namespace rainfall

#define RF_SNAP_PHASE_CAT2(a, b) a##b
#define RF_SNAP_PHASE_CAT(a, b) RF_SNAP_PHASE_CAT2(a, b)
#define RF_SNAP_PHASE() rainfall::SnapPhaseScope RF_SNAP_PHASE_CAT(rfSnapPhaseScope_, __LINE__)

namespace rainfall {
struct SnapHostScope {
#if defined(RAINFALL_HAS_STATE) && RAINFALL_HAS_STATE
    int saved;
    SnapHostScope() : saved(rfSnapPhaseDepth) { rfSnapPhaseDepth = 0; }
    ~SnapHostScope() { rfSnapPhaseDepth = saved; }
#else
    SnapHostScope() {}
#endif
    SnapHostScope(const rainfall::SnapHostScope&) = delete;
    rainfall::SnapHostScope& operator=(const rainfall::SnapHostScope&) = delete;
};
} // namespace rainfall

#define RF_SNAP_HOST() rainfall::SnapHostScope RF_SNAP_PHASE_CAT(rfSnapHostScope_, __LINE__)

#endif

#endif
