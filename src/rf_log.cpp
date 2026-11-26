#include "rainfall/log.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <atomic>
#include <mutex>

namespace {

#if RAINFALL_DEV_MODE
std::atomic<RFLogLevel> s_minLevel{RF_LOG_DEBUG};
#else
std::atomic<RFLogLevel> s_minLevel{RF_LOG_WARN};
#endif

std::mutex s_mutex;

const char* levelPrefix(RFLogLevel level) {
    switch (level) {
        case RF_LOG_DEBUG: return "debug: ";
        case RF_LOG_WARN:  return "warning: ";
        case RF_LOG_ERROR: return "error: ";
        case RF_LOG_FATAL: return "fatal: ";
        default:           return "";
    }
}

}

void rainfall::logging::write(RFLogLevel level, const char* tag, const char* fmt, ...) {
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

    FILE* stream = (level >= RF_LOG_WARN) ? stderr : stdout;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        fprintf(stream, "[rf.%s] %s%s\n", tag ? tag : "?", levelPrefix(level), msg);
        fflush(stream);
    }

    if (msg != stackBuf) free(msg);
}

void rainfall::logging::setMinLevel(RFLogLevel level) {
    s_minLevel.store(level, std::memory_order_relaxed);
}

RFLogLevel rainfall::logging::getMinLevel(void) {
    return s_minLevel.load(std::memory_order_relaxed);
}
