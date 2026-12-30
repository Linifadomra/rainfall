#pragma once

#ifndef RAINFALL_PROFILING_H
#define RAINFALL_PROFILING_H

#if defined(RAINFALL_USE_TRACY)
#include <tracy/Tracy.hpp>
#define RF_FRAME_MARK FrameMark
#define RF_FRAME_MARK_NAMED(name) FrameMarkNamed(name)
#define RF_ZONE_SCOPED ZoneScoped
#define RF_ZONE_NAMED(name) ZoneScopedN(name)
#define RF_ZONE_TEXT(txt, sz) ZoneText(txt, sz)
#define RF_ZONE_VALUE(v) ZoneValue(v)
#define RF_PLOT(name, v) TracyPlot(name, v)
#define RF_MESSAGE(txt) TracyMessageL(txt)
#elif defined(RAINFALL_USE_INSTRUMENTS) && defined(__APPLE__)
#include <cstdint>
#include <os/signpost.h>
#undef PLATFORM_IOS

static inline os_log_t _rf_prof_log() {
    static os_log_t handle = os_log_create("org.linifadomra.courage_reborn.rainfall", OS_LOG_CATEGORY_POINTS_OF_INTEREST);
    return handle;
}

struct _RfScopedSignpost {
    os_signpost_id_t id = OS_SIGNPOST_ID_INVALID;
    const char* name = nullptr;

    explicit _RfScopedSignpost(const char* n) : name(n) {
            os_log_t log = _rf_prof_log();
            if (os_signpost_enabled(log)) {
                id = os_signpost_id_generate(log);
                os_signpost_interval_begin(log, id, "RFZone", "%{public}s", name);
        }
    }

    ~_RfScopedSignpost() {
        if (id != OS_SIGNPOST_ID_INVALID) {
            os_signpost_interval_end(_rf_prof_log(), id, "RFZone", "%{public}s", name);
        }
    }

    _RfScopedSignpost(const _RfScopedSignpost&) = delete;
    _RfScopedSignpost& operator=(const _RfScopedSignpost&) = delete;
};

static inline void _rf_prof_frame_mark(const char* name = nullptr) {
    os_log_t log = _rf_prof_log();
    if (!os_signpost_enabled(log)) return;
    if (name) {
        os_signpost_event_emit(log, OS_SIGNPOST_ID_EXCLUSIVE, "RFFrame", "%{public}s", name);
        return;
    }
    static uint64_t frame_index = 0;
    static os_signpost_id_t active_id = OS_SIGNPOST_ID_INVALID;
    if (active_id != OS_SIGNPOST_ID_INVALID) {
        os_signpost_interval_end(log, active_id, "RFFrame", "Frame #%llu", frame_index);
    }
    ++frame_index;
    active_id = os_signpost_id_generate(log);
    os_signpost_interval_begin(log, active_id, "RFFrame", "Frame #%llu", frame_index);
}

static inline void _rf_prof_text(const char* txt, int len) {
    os_log_t log = _rf_prof_log();
    if (os_signpost_enabled(log)) {
        os_signpost_event_emit(log, OS_SIGNPOST_ID_EXCLUSIVE, "RFText", "%{public}.*s", len, txt);
    }
}

static inline void _rf_prof_value(uint64_t v) {
    os_log_t log = _rf_prof_log();
    if (os_signpost_enabled(log)) {
        os_signpost_event_emit(log, OS_SIGNPOST_ID_EXCLUSIVE, "RFValue", "%llu", static_cast<unsigned long long>(v));
    }
}

static inline void _rf_prof_plot(const char* name, double v) {
    os_log_t log = _rf_prof_log();
    if (os_signpost_enabled(log)) {
        os_signpost_event_emit(log, OS_SIGNPOST_ID_EXCLUSIVE, "RFPlot", "%{public}s=%f", name, v);
    }
}

static inline void _rf_prof_message(const char* txt) {
    os_log_t log = _rf_prof_log();
    if (os_signpost_enabled(log)) {
        os_signpost_event_emit(log, OS_SIGNPOST_ID_EXCLUSIVE, "RFMessage", "%{public}s", txt);
    }
}

#define _RF_PROF_CONCAT2(a, b) a##b
#define _RF_PROF_CONCAT(a, b) _RF_PROF_CONCAT2(a, b)

#define RF_FRAME_MARK _rf_prof_frame_mark()
#define RF_FRAME_MARK_NAMED(name) _rf_prof_frame_mark(name)
#define RF_ZONE_SCOPED _RfScopedSignpost _RF_PROF_CONCAT(_rf_prof_zone_, __LINE__)(__func__)
#define RF_ZONE_NAMED(name) _RfScopedSignpost _RF_PROF_CONCAT(_rf_prof_zone_, __LINE__)(name)
#define RF_ZONE_TEXT(txt, sz) _rf_prof_text((txt), static_cast<int>(sz))
#define RF_ZONE_VALUE(v) _rf_prof_value(static_cast<uint64_t>(v))
#define RF_PLOT(name, v) _rf_prof_plot((name), static_cast<double>(v))
#define RF_MESSAGE(txt) _rf_prof_message(txt)
#else
#define RF_FRAME_MARK
#define RF_FRAME_MARK_NAMED(name)
#define RF_ZONE_SCOPED
#define RF_ZONE_NAMED(name)
#define RF_ZONE_TEXT(txt, sz)
#define RF_ZONE_VALUE(v)
#define RF_PLOT(name, v)
#define RF_MESSAGE(txt)
#endif

#endif
