#include "rainfall/log.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <atomic>
#include <mutex>

namespace {

#if RAINFALL_DEV_MODE
std::atomic<rainfall::LogLevel> s_minLevel{rainfall::LogLevel::Debug};
#else
std::atomic<rainfall::LogLevel> s_minLevel{rainfall::LogLevel::Warn};
#endif

std::mutex s_mutex;

const char* levelPrefix(rainfall::LogLevel level) {
    switch (level) {
        case rainfall::LogLevel::Debug: return "debug: ";
        case rainfall::LogLevel::Warn:  return "warning: ";
        case rainfall::LogLevel::Error: return "error: ";
        case rainfall::LogLevel::Fatal: return "fatal: ";
        default:           return "";
    }
}

}

void rainfall::logging::write(rainfall::LogLevel level, const char* tag, const char* fmt, ...) {
    if (level < s_minLevel) return;

    char stackBuf[1024];
    char* msg = stackBuf;

    va_list args;
    va_start(args, fmt);
    int needed = vsnprintf(stackBuf, sizeof(stackBuf), fmt, args);
    va_end(args);

    if (needed < 0) return;

    if ((size_t)needed >= sizeof(stackBuf)) {
        char* heapBuf = (char*)malloc((size_t)needed + 1);
        if (heapBuf) {
            va_start(args, fmt);
            vsnprintf(heapBuf, (size_t)needed + 1, fmt, args);
            va_end(args);
            msg = heapBuf;
        }
    }

    FILE* stream = (level >= rainfall::LogLevel::Warn) ? stderr : stdout;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        fprintf(stream, "[rf.%s] %s%s\n", tag ? tag : "?", levelPrefix(level), msg);
        fflush(stream);
    }

    if (msg != stackBuf) free(msg);
}

void rainfall::logging::setMinLevel(rainfall::LogLevel level) {
    s_minLevel.store(level, std::memory_order_relaxed);
}

rainfall::LogLevel rainfall::logging::getMinLevel(void) {
    return s_minLevel.load(std::memory_order_relaxed);
}
