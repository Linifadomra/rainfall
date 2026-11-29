#pragma once

#ifndef RAINFALL_LOG_H
#define RAINFALL_LOG_H

#include "rainfall/rf_export.h"

namespace rainfall {
enum class LogLevel {
    Debug,
    Info,
    Warn,
    Error,
    Fatal,
};
} // namespace rainfall

#if defined(__GNUC__) || defined(__clang__)
#define RF_LOG_PRINTF_FMT __attribute__((format(printf, 3, 4)))
#else
#define RF_LOG_PRINTF_FMT
#endif

namespace rainfall::logging {

RF_EXPORT void       write(rainfall::LogLevel level, const char* tag, const char* fmt, ...)
    RF_LOG_PRINTF_FMT;
RF_EXPORT void       setMinLevel(rainfall::LogLevel level);
RF_EXPORT rainfall::LogLevel getMinLevel(void);

} // namespace rainfall::logging

#define RF_DEBUG(tag, ...) rainfall::logging::write(rainfall::LogLevel::Debug, tag, __VA_ARGS__)
#define RF_INFO(tag, ...)  rainfall::logging::write(rainfall::LogLevel::Info,  tag, __VA_ARGS__)
#define RF_WARN(tag, ...)  rainfall::logging::write(rainfall::LogLevel::Warn,  tag, __VA_ARGS__)
#define RF_ERROR(tag, ...) rainfall::logging::write(rainfall::LogLevel::Error, tag, __VA_ARGS__)
#define RF_FATAL(tag, ...) rainfall::logging::write(rainfall::LogLevel::Fatal, tag, __VA_ARGS__)

#define RF_STUB() \
    do { \
        static bool rfStubReported = false; \
        if (!rfStubReported) { \
            rfStubReported = true; \
            rainfall::logging::write(rainfall::LogLevel::Warn, "stub", "%s is a stub PLEASE FIX ME!!!", __func__); \
        } \
    } while (0)

#endif
