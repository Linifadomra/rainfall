#ifndef RAINFALL_RF_PHASE_H
#define RAINFALL_RF_PHASE_H

#ifdef __cplusplus
extern "C" {
#endif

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

void rfPhaseSet(const char* name);
const char* rfPhaseCurrent(void);
const char* rfPhaseStatName(int idx);
void rfPhaseStatAdd(int idx, double millis);
void rfPhaseStatSnapshot(int idx, unsigned* outCount, double* outMillis, double* outWorstMillis);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include <chrono>

struct RFPhaseScope {
    int idx;
    const char* prev;
    std::chrono::steady_clock::time_point t0;

    RFPhaseScope(int statIdx, const char* name)
        : idx(statIdx)
        , prev(rfPhaseCurrent())
        , t0(std::chrono::steady_clock::now())
    {
        rfPhaseSet(name);
    }

    ~RFPhaseScope()
    {
        const double ms = std::chrono::duration<double, std::milli>(
                              std::chrono::steady_clock::now() - t0)
                              .count();
        rfPhaseStatAdd(idx, ms);
        rfPhaseSet(prev);
    }
};

struct RFPhaseMark {
    const char* prev;

    explicit RFPhaseMark(const char* name)
        : prev(g_rfPhaseName)
    {
        g_rfPhaseName = name;
    }

    ~RFPhaseMark()
    {
        g_rfPhaseName = prev;
    }
};
#endif

#endif
