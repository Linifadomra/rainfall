#include "rainfall/log.h"
#include <rainfall/phase.h>

#include <cstdlib>

namespace rainfall::phase {
namespace {

 struct PhaseStat {
    unsigned count;
    double totalMillis;
    double worstMillis;
}; 

PhaseStat s_stats[RF_PHASE_STAT_COUNT] = {};

const char* const s_statNames[RF_PHASE_STAT_COUNT] = {
    "shader-compile",
    "  of which dxc",
    "pipeline-create",
    "texture-decode",
    "displist-capture",
    "ui-tick",
    "shape-load",
    "bundle-load",
};

double s_spikeThresholdMs = -1.0;

double spikeThresholdMs()
{
    if (s_spikeThresholdMs < 0.0) {
        const char* env = getenv("RF_SPIKE_MS");
        s_spikeThresholdMs = env ? atof(env) : 2.0;
        if (s_spikeThresholdMs <= 0.0) {
            s_spikeThresholdMs = 1e9;
        }
    }
    return s_spikeThresholdMs;
}

}

const char* volatile g_rfPhaseName = "idle";
} // namespace rainfall::phase


void rainfall::phase::set(const char* name)
{
    g_rfPhaseName = name ? name : "idle";
}

const char* rainfall::phase::current()
{
    const char* name = g_rfPhaseName;
    return name ? name : "idle";
}

const char* rainfall::phase::statName(int idx)
{
    if (idx < 0 || idx >= RF_PHASE_STAT_COUNT) {
        return "?";
    }
    return s_statNames[idx];
}

void rainfall::phase::statAdd(int idx, double millis)
{
    if (idx < 0 || idx >= RF_PHASE_STAT_COUNT) {
        return;
    }
    s_stats[idx].count++;
    s_stats[idx].totalMillis += millis;
    if (millis > s_stats[idx].worstMillis) {
        s_stats[idx].worstMillis = millis;
    }
    if (millis >= spikeThresholdMs()) {
        rainfall::logging::debug("perf", "hitch: %-16s %7.2f ms  (n=%u total=%.0f ms)", s_statNames[idx], millis,
                 s_stats[idx].count, s_stats[idx].totalMillis);
    }
}

void rainfall::phase::statSnapshot(int idx, unsigned* outCount, double* outMillis, double* outWorstMillis)
{
    if (idx < 0 || idx >= RF_PHASE_STAT_COUNT) {
        if (outCount) *outCount = 0;
        if (outMillis) *outMillis = 0.0;
        if (outWorstMillis) *outWorstMillis = 0.0;
        return;
    }
    if (outCount) *outCount = s_stats[idx].count;
    if (outMillis) *outMillis = s_stats[idx].totalMillis;
    if (outWorstMillis) *outWorstMillis = s_stats[idx].worstMillis;
}
