#ifndef RAINFALL_STATE_RF_SNAPSHOT_H
#define RAINFALL_STATE_RF_SNAPSHOT_H

#include <cstddef>
#include <cstdint>

namespace rainfall::snapshot {
inline constexpr int kMaxRegions = 8;
inline constexpr int kMaxSlots = 10;
} // namespace rainfall::snapshot

namespace rainfall::snapshot {
inline constexpr std::uint32_t kWriteWatch = 1u;
inline constexpr std::uint32_t kShadowDiff = 2u;
inline constexpr std::uint32_t kSparse = 4u;
} // namespace rainfall::snapshot

namespace rainfall {
using SnapCompressFn = size_t (*)(const void* src, size_t srcBytes, void* dst, size_t dstCapacity);
using SnapDecompressFn = int (*)(const void* src, size_t srcBytes, void* dst, size_t dstBytes);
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
void shutdown();
int isReady();
void setBudget(size_t ringBudgetBytes);
void setCaptureInterval(int everyNTicks);

int registerRegion(const char* name, void* base, size_t size, unsigned flags);
void setRegionExtent(int region, size_t bytes);
void setRestoreMask(unsigned mask);
unsigned getRestoreMask();
const char* regionName(int region);
int regionCount();
int diffAgainstTick(uint32_t tick, unsigned regionMask, uintptr_t* outAddrs, int maxOut);
void notifyCommit(int region, void* addr, size_t len);
void notifyDecommit(int region, void* addr, size_t len);
void markDirty(int region, const void* addr, size_t len);

uint32_t captureTick();
int restoreTick(uint32_t tick);
uint32_t oldestTick();
uint32_t newestTick();
uint32_t currentTick();
uint32_t tickCount();
void truncateAfter(uint32_t tick);
void resetTimeline();
void resetTimelineEx(const char* reason);

int saveSlot(int slot);
int loadSlot(int slot);
int slotValid(int slot);
void clearSlot(int slot);

void getStats(SnapStats* out);
uint64_t hashRegions();
uint64_t hashRegionsMasked(uint32_t includeFlags, int restorableOnly);
uint64_t hashRegionIndex(int region);
int regionIsRestorable(int region);
int selfTest();

} // namespace rainfall::snapshot

extern thread_local int rfSnapPhaseDepth;

#if defined(RAINFALL_HAS_STATE) && RAINFALL_HAS_STATE

namespace rainfall::snapshot {

static inline void phaseEnter() { ++rfSnapPhaseDepth; }
static inline void phaseLeave() { --rfSnapPhaseDepth; }
static inline int inPhase() { return rfSnapPhaseDepth > 0; }

} // namespace rainfall::snapshot

#else

namespace rainfall::snapshot {

static inline void phaseEnter() {}
static inline void phaseLeave() {}
static inline int inPhase() { return 0; }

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
