#pragma once

#ifndef RAINFALL_LOG_H
#define RAINFALL_LOG_H

#include "rainfall/rf_export.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum RFLogLevel {
    RF_LOG_DEBUG,
    RF_LOG_INFO,
    RF_LOG_WARN,
    RF_LOG_ERROR,
    RF_LOG_FATAL
} RFLogLevel;

#if defined(__GNUC__) || defined(__clang__)
#define RF_LOG_PRINTF_FMT __attribute__((format(printf, 3, 4)))
#else
#define RF_LOG_PRINTF_FMT
#endif

RF_EXPORT void       rfLogWrite(RFLogLevel level, const char* tag, const char* fmt, ...)
    RF_LOG_PRINTF_FMT;
RF_EXPORT void       rfLogSetMinLevel(RFLogLevel level);
RF_EXPORT RFLogLevel rfLogGetMinLevel(void);

#define RF_DEBUG(tag, ...) rfLogWrite(RF_LOG_DEBUG, tag, __VA_ARGS__)
#define RF_INFO(tag, ...)  rfLogWrite(RF_LOG_INFO,  tag, __VA_ARGS__)
#define RF_WARN(tag, ...)  rfLogWrite(RF_LOG_WARN,  tag, __VA_ARGS__)
#define RF_ERROR(tag, ...) rfLogWrite(RF_LOG_ERROR, tag, __VA_ARGS__)
#define RF_FATAL(tag, ...) rfLogWrite(RF_LOG_FATAL, tag, __VA_ARGS__)

#define RF_STUB() \
    do { \
        static bool rfStubReported = false; \
        if (!rfStubReported) { \
            rfStubReported = true; \
            rfLogWrite(RF_LOG_WARN, "stub", "%s is a stub PLEASE FIX ME!!!", __func__); \
        } \
    } while (0)

#ifdef __cplusplus
}
#endif

#endif
