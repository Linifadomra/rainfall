#pragma once

#ifndef RF_DEV_CORE_H
#define RF_DEV_CORE_H

#include "rainfall/log.h"
#include "dolphin/types.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum RFDevLogCategory {
    RF_LOG_CAT_GX,
    RF_LOG_CAT_TEV,
    RF_LOG_CAT_TEXTURE,
    RF_LOG_CAT_PIPELINE,
    RF_LOG_CAT_DRAW,
    RF_LOG_CAT_PERF,
    RF_LOG_CAT_VALIDATE,
    RF_LOG_CAT_CRASH,
    RF_LOG_CAT_CAPTURE,
    RF_LOG_CAT_TWEAKER,
    RF_LOG_CAT_COUNT
} RFDevLogCategory;

typedef RFLogLevel RFDevLogLevel;

typedef struct RFDevConfig {
    const char* dumpPath;
    u32 logRingSize;
    bool enableValidation;
    bool enableCapture;
    bool enableOverlay;
    bool enableCrashHandler;
    bool enableStats;
    bool dumpOnValidationError;
    void (*crashCallback)(const char* dumpPath);
} RFDevConfig;

#define RF_DEV_LOG_MSG_SIZE    256
#define RF_DEV_LOG_FILE_SIZE    64

typedef struct RFDevLogEntry {
    RFDevLogCategory category;
    RFDevLogLevel level;
    u32 frameNumber;
    u32 drawCallIndex;
    char file[RF_DEV_LOG_FILE_SIZE];
    u32 line;
    char message[RF_DEV_LOG_MSG_SIZE];
} RFDevLogEntry;

#if RAINFALL_DEV_MODE

void rfDevInit(const RFDevConfig* config);
void rfDevShutdown(void);
void rfDevBeginFrame(void);
void rfDevEndFrame(void);

bool rfDevCommonInit(void);
void rfDevCommonShutdown(void);

u32  rfDevGetFrameNumber(void);
u32  rfDevGetDrawIndex(void);
void rfDevIncrementDrawIndex(void);

void rfDevLogImpl(RFDevLogCategory cat, RFDevLogLevel level,
                  const char* file, u32 line, const char* fmt, ...);
void rfDevAssertImpl(bool cond, const char* file, u32 line,
                     const char* func, const char* fmt, ...);

const RFDevConfig* rfDevGetConfig(void);
const RFDevLogEntry* rfDevGetLogRing(u32* outCount, u32* outHead);
void rfDevFlushLogToFile(const char* path);

void rfDevSetCategoryEnabled(RFDevLogCategory cat, bool enabled);
bool rfDevIsCategoryEnabled(RFDevLogCategory cat);
void rfDevSetMinLogLevel(RFDevLogLevel level);

#define RF_ASSERT(cond, fmt, ...) \
    rfDevAssertImpl(!!(cond), __FILE__, __LINE__, __func__, fmt, ##__VA_ARGS__)

#define RF_CHECK(cond, fmt, ...) \
    do { if (!(cond)) rfDevLogImpl(RF_LOG_CAT_VALIDATE, RF_LOG_WARN, __FILE__, __LINE__, fmt, ##__VA_ARGS__); } while(0)

#define RF_LOG(cat, level, fmt, ...) \
    rfDevLogImpl(cat, level, __FILE__, __LINE__, fmt, ##__VA_ARGS__)

#define RF_LOG_GX(fmt, ...)       RF_LOG(RF_LOG_CAT_GX,       RF_LOG_INFO, fmt, ##__VA_ARGS__)
#define RF_LOG_TEV(fmt, ...)      RF_LOG(RF_LOG_CAT_TEV,      RF_LOG_INFO, fmt, ##__VA_ARGS__)
#define RF_LOG_TEXTURE(fmt, ...)  RF_LOG(RF_LOG_CAT_TEXTURE,  RF_LOG_INFO, fmt, ##__VA_ARGS__)
#define RF_LOG_PIPELINE(fmt, ...) RF_LOG(RF_LOG_CAT_PIPELINE, RF_LOG_INFO, fmt, ##__VA_ARGS__)
#define RF_LOG_DRAW(fmt, ...)     RF_LOG(RF_LOG_CAT_DRAW,     RF_LOG_INFO, fmt, ##__VA_ARGS__)
#define RF_LOG_PERF(fmt, ...)     RF_LOG(RF_LOG_CAT_PERF,     RF_LOG_INFO, fmt, ##__VA_ARGS__)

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

static inline void rfDevInit(const void* c)  { (void)c; }
static inline void rfDevShutdown(void)       {}
static inline void rfDevBeginFrame(void)     {}
static inline void rfDevEndFrame(void)       {}
static inline bool rfDevCommonInit(void)     { return false; }
static inline void rfDevCommonShutdown(void) {}
static inline u32  rfDevGetFrameNumber(void) { return 0; }
static inline u32  rfDevGetDrawIndex(void)   { return 0; }
static inline void rfDevIncrementDrawIndex(void) {}

#endif

#ifdef __cplusplus
}
#endif

#endif
