#include "rainfall/log.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <atomic>
#include <mutex>
#include <string>
#include <unordered_set>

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

namespace {

void vwrite(rainfall::LogLevel level, const char* tag, const char* fmt, va_list args) {
    if (level < s_minLevel) return;

    char stackBuf[1024];
    char* msg = stackBuf;

    va_list copy;
    va_copy(copy, args);
    int needed = vsnprintf(stackBuf, sizeof(stackBuf), fmt, args);

    if (needed < 0) {
        va_end(copy);
        return;
    }

    std::string heapMsg;
    if (static_cast<size_t>(needed) >= sizeof(stackBuf)) {
        heapMsg.resize(static_cast<size_t>(needed) + 1);
        vsnprintf(heapMsg.data(), heapMsg.size(), fmt, copy);
        heapMsg.resize(static_cast<size_t>(needed));
        msg = heapMsg.data();
    }
    va_end(copy);

    FILE* stream = (level >= rainfall::LogLevel::Warn) ? stderr : stdout;
    std::lock_guard<std::mutex> lock(s_mutex);
    fprintf(stream, "[rf.%s] %s%s\n", tag ? tag : "?", levelPrefix(level), msg);
    fflush(stream);
}

}

void rainfall::logging::write(rainfall::LogLevel level, const char* tag, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vwrite(level, tag, fmt, args);
    va_end(args);
}

void rainfall::logging::debug(const char* tag, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vwrite(rainfall::LogLevel::Debug, tag, fmt, args);
    va_end(args);
}

void rainfall::logging::info(const char* tag, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vwrite(rainfall::LogLevel::Info, tag, fmt, args);
    va_end(args);
}

void rainfall::logging::warn(const char* tag, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vwrite(rainfall::LogLevel::Warn, tag, fmt, args);
    va_end(args);
}

void rainfall::logging::error(const char* tag, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vwrite(rainfall::LogLevel::Error, tag, fmt, args);
    va_end(args);
}

void rainfall::logging::fatal(const char* tag, const char* fmt, ...) {
    va_list args;
    va_start(args, fmt);
    vwrite(rainfall::LogLevel::Fatal, tag, fmt, args);
    va_end(args);
}

void rainfall::logging::stub(std::source_location where) {
    static std::unordered_set<std::string> reported;
    static std::mutex reportedMutex;
    {
        std::lock_guard<std::mutex> lock(reportedMutex);
        if (!reported.insert(where.function_name()).second) return;
    }
    write(rainfall::LogLevel::Warn, "stub", "%s is a stub PLEASE FIX ME!!!", where.function_name());
}

void rainfall::logging::setMinLevel(rainfall::LogLevel level) {
    s_minLevel.store(level, std::memory_order_relaxed);
}

rainfall::LogLevel rainfall::logging::getMinLevel() {
    return s_minLevel.load(std::memory_order_relaxed);
}
