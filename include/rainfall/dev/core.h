#pragma once

#ifndef RF_DEV_CORE_H
#define RF_DEV_CORE_H

#include "rainfall/log.h"
#include "dolphin/types.h"

namespace rainfall::dev {
enum class LogCategory {
    Gx,
    Tev,
    Texture,
    Pipeline,
    Draw,
    Perf,
    Validate,
    Crash,
    Capture,
    Tweaker,
    Count,
};
} // namespace rainfall::dev

namespace rainfall::dev {
using LogLevel = rainfall::LogLevel;
} // namespace rainfall::dev

namespace rainfall::dev {
struct Config {
    const char* dumpPath;
    u32 logRingSize;
    bool enableValidation;
    bool enableCapture;
    bool enableOverlay;
    bool enableCrashHandler;
    bool enableStats;
    bool dumpOnValidationError;
    void (*crashCallback)(const char* dumpPath);
};
} // namespace rainfall::dev

namespace rainfall::dev {
inline constexpr int kLogMsgSize = 256;
inline constexpr int kLogFileSize = 64;
} // namespace rainfall::dev

namespace rainfall::dev {
struct LogEntry {
    LogCategory category;
    rainfall::dev::LogLevel level;
    u32 frameNumber;
    u32 drawCallIndex;
    char file[kLogFileSize];
    u32 line;
    char message[kLogMsgSize];
};
} // namespace rainfall::dev

#if RAINFALL_DEV_MODE

namespace rainfall::dev {

void init(const rainfall::dev::Config* config);
void shutdown();
void beginFrame();
void endFrame();

bool commonInit(bool enableCrashHandler = true);
void commonShutdown();

u32  getFrameNumber();
u32  getDrawIndex();
void incrementDrawIndex();

void logImpl(rainfall::dev::LogCategory cat, rainfall::dev::LogLevel level,
                  const char* file, u32 line, const char* fmt, ...);
void assertImpl(bool cond, const char* file, u32 line,
                     const char* func, const char* fmt, ...);

const rainfall::dev::Config* getConfig();
const rainfall::dev::LogEntry* getLogRing(u32* outCount, u32* outHead);
void flushLogToFile(const char* path);

void setCategoryEnabled(rainfall::dev::LogCategory cat, bool enabled);
bool isCategoryEnabled(rainfall::dev::LogCategory cat);
void setMinLogLevel(rainfall::dev::LogLevel level);

#define RF_ASSERT(cond, fmt, ...) \
    rainfall::dev::assertImpl(!!(cond), __FILE__, __LINE__, __func__, fmt, ##__VA_ARGS__)

#define RF_CHECK(cond, fmt, ...) \
    do { if (!(cond)) rainfall::dev::logImpl(rainfall::dev::LogCategory::Validate, rainfall::LogLevel::Warn, __FILE__, __LINE__, fmt, ##__VA_ARGS__); } while(0)

#define RF_LOG(cat, level, fmt, ...) \
    rainfall::dev::logImpl(cat, level, __FILE__, __LINE__, fmt, ##__VA_ARGS__)

#define RF_LOG_GX(fmt, ...)       RF_LOG(rainfall::dev::LogCategory::Gx,       rainfall::LogLevel::Info, fmt, ##__VA_ARGS__)
#define RF_LOG_TEV(fmt, ...)      RF_LOG(rainfall::dev::LogCategory::Tev,      rainfall::LogLevel::Info, fmt, ##__VA_ARGS__)
#define RF_LOG_TEXTURE(fmt, ...)  RF_LOG(rainfall::dev::LogCategory::Texture,  rainfall::LogLevel::Info, fmt, ##__VA_ARGS__)
#define RF_LOG_PIPELINE(fmt, ...) RF_LOG(rainfall::dev::LogCategory::Pipeline, rainfall::LogLevel::Info, fmt, ##__VA_ARGS__)
#define RF_LOG_DRAW(fmt, ...)     RF_LOG(rainfall::dev::LogCategory::Draw,     rainfall::LogLevel::Info, fmt, ##__VA_ARGS__)
#define RF_LOG_PERF(fmt, ...)     RF_LOG(rainfall::dev::LogCategory::Perf,     rainfall::LogLevel::Info, fmt, ##__VA_ARGS__)

} // namespace rainfall::dev

#else

#define RF_ASSERT(cond, fmt, ...)       ((void)0)
#define RF_CHECK(cond, fmt, ...)        ((void)0)
#define RF_LOG(cat, level, fmt, ...)    ((void)0)
#define RF_LOG_GX(fmt, ...)             ((void)0)
#define RF_LOG_TEV(fmt, ...)            ((void)0)
#define RF_LOG_TEXTURE(fmt, ...)        ((void)0)
#define RF_LOG_PIPELINE(fmt, ...)       ((void)0)
#define RF_LOG_DRAW(fmt, ...)           ((void)0)
#define RF_LOG_PERF(fmt, ...)           ((void)0)

namespace rainfall::dev {

static inline void init(const void* c)  { (void)c; }
static inline void shutdown()       {}
static inline void beginFrame()     {}
static inline void endFrame()       {}
static inline bool commonInit(bool e = true) { (void)e; return false; }
static inline void commonShutdown() {}
static inline u32  getFrameNumber() { return 0; }
static inline u32  getDrawIndex()   { return 0; }
static inline void incrementDrawIndex() {}

} // namespace rainfall::dev

#endif

#endif
