#ifndef RAINFALL_RF_PHASE_H
#define RAINFALL_RF_PHASE_H

enum {
    RF_PHASE_SHADER_COMPILE = 0,
    RF_PHASE_DXC_COMPILE,
    RF_PHASE_PIPELINE_CREATE,
    RF_PHASE_TEXTURE_DECODE,
    RF_PHASE_DL_CAPTURE,
    RF_PHASE_UI_TICK,
    RF_PHASE_SHAPE_LOAD,
    RF_PHASE_BUNDLE_LOAD,
    RF_PHASE_STAT_COUNT
};

extern const char* volatile g_rfPhaseName;

namespace rainfall::phase {

void set(const char* name);
const char* current(void);
const char* statName(int idx);
void statAdd(int idx, double millis);
void statSnapshot(int idx, unsigned* outCount, double* outMillis, double* outWorstMillis);

} // namespace rainfall::phase

#ifdef __cplusplus
#include <chrono>

namespace rainfall {
struct PhaseScope {
    int idx;
    const char* prev;
    std::chrono::steady_clock::time_point t0;

    PhaseScope(int statIdx, const char* name)
        : idx(statIdx)
        , prev(rainfall::phase::current())
        , t0(std::chrono::steady_clock::now())
    {
        rainfall::phase::set(name);
    }

    ~PhaseScope()
    {
        const double ms = std::chrono::duration<double, std::milli>(
                              std::chrono::steady_clock::now() - t0)
                              .count();
        rainfall::phase::statAdd(idx, ms);
        rainfall::phase::set(prev);
    }
};
} // namespace rainfall
#endif

#endif
