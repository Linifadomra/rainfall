#pragma once

#ifndef RAINFALL_LOG_H
#define RAINFALL_LOG_H

#include "rainfall/rf_export.h"

#include <source_location>

namespace rainfall {
enum class LogLevel {
    Debug,
    Info,
    Warn,
    Error,
    Fatal,
};
} // namespace rainfall

namespace rainfall::logging {

[[gnu::format(printf, 3, 4)]] RF_EXPORT void write(rainfall::LogLevel level, const char* tag, const char* fmt, ...);
[[gnu::format(printf, 2, 3)]] RF_EXPORT void debug(const char* tag, const char* fmt, ...);
[[gnu::format(printf, 2, 3)]] RF_EXPORT void info(const char* tag, const char* fmt, ...);
[[gnu::format(printf, 2, 3)]] RF_EXPORT void warn(const char* tag, const char* fmt, ...);
[[gnu::format(printf, 2, 3)]] RF_EXPORT void error(const char* tag, const char* fmt, ...);
[[gnu::format(printf, 2, 3)]] RF_EXPORT void fatal(const char* tag, const char* fmt, ...);
RF_EXPORT void stub(std::source_location where = std::source_location::current());
RF_EXPORT void setMinLevel(rainfall::LogLevel level);
RF_EXPORT rainfall::LogLevel getMinLevel();

} // namespace rainfall::logging

#endif
