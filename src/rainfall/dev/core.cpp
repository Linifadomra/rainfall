#include "rainfall/utility/enum_utils.h"
#include "rainfall/dev/core.h"
#include "rainfall/dev/stats.h"
#include "rainfall/dev/capture.h"
#include "rainfall/dev/tweaker.h"
#include "rainfall/dev/snapshot.h"
#include "rainfall/dev/crash.h"
#include "rainfall/dev/console.h"
#include "rainfall/dev/overlay.h"
#include "rainfall/platform.h"
#include "rainfall/dbg.h"
#include "rainfall/log.h"

#if RAINFALL_DEV_MODE

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdarg>
#include <ctime>

#ifdef _WIN32
#include <direct.h>
#define RF_DEV_MKDIR(p) _mkdir(p)
#else
#include <sys/stat.h>
#define RF_DEV_MKDIR(p) mkdir((p), 0777)
#endif

namespace rainfall::dev {
static rainfall::dev::Config s_config = {};
static bool s_initialized = false;
static bool s_commonInitialized = false;

static u32 s_frameNumber = 0;
static u32 s_drawIndex = 0;

static rainfall::dev::LogEntry* s_logRing = nullptr;
static u32 s_logRingCapacity = 0;
static u32 s_logRingHead = 0;
static u32 s_logRingCount = 0;
} // namespace rainfall::dev


static bool s_categoryEnabled[rainfall::toUnderlying(rainfall::dev::LogCategory::Count)];
namespace rainfall::dev {
static rainfall::dev::LogLevel s_minLogLevel = rainfall::LogLevel::Debug;

static const char* s_catNames[] = {
    "GX", "TEV", "TEXTURE", "PIPELINE", "DRAW",
    "PERF", "VALIDATE", "CRASH", "CAPTURE", "TWEAKER"
};

static const char* s_levelNames[] = {
    "DEBUG", "INFO", "WARN", "ERROR", "FATAL"
};
} // namespace rainfall::dev


void rainfall::dev::init(const rainfall::dev::Config* config) {
    if (s_initialized) return;
    if (config) s_config = *config;

    u32 ringSize = s_config.logRingSize > 0 ? s_config.logRingSize : 4096;
    s_logRing = (rainfall::dev::LogEntry*)calloc(ringSize, sizeof(rainfall::dev::LogEntry));
    s_logRingCapacity = ringSize;
    s_logRingHead = 0;
    s_logRingCount = 0;

    for (int i = 0; i < rainfall::toUnderlying(rainfall::dev::LogCategory::Count); i++)
        s_categoryEnabled[i] = true;

    s_frameNumber = 0;
    s_drawIndex = 0;
    s_initialized = true;

    rainfall::logging::info("dev", "dev mode initialized (ring=%u entries, validation=%s, capture=%s)",
            ringSize,
            s_config.enableValidation ? "ON" : "OFF",
            s_config.enableCapture ? "ON" : "OFF");
}

void rainfall::dev::shutdown() {
    if (!s_initialized) return;

    free(s_logRing);
    s_logRing = nullptr;
    s_logRingCapacity = 0;
    s_initialized = false;
}

bool rainfall::dev::commonInit(bool enableCrashHandler) {
    if (s_commonInitialized) return s_config.enableOverlay;

    static char devDumpPath[512];
    devDumpPath[0] = '\0';
    const char* devPref = rainfall::platform::getPrefPath("Linifadomra", "Rainfall");
    if (devPref && devPref[0]) {
        snprintf(devDumpPath, sizeof(devDumpPath), "%sdev", devPref);
        RF_DEV_MKDIR(devDumpPath);
    } else {
        snprintf(devDumpPath, sizeof(devDumpPath), "%s", "rainfall_dev");
        RF_DEV_MKDIR(devDumpPath);
    }
    if (devPref)
        rainfall::platform::freePath(devPref);

    rainfall::dev::Config devCfg = {};
    devCfg.dumpPath = devDumpPath;
    devCfg.enableValidation = false;
    devCfg.enableCapture = true;
    devCfg.enableOverlay = true;
    devCfg.enableCrashHandler = enableCrashHandler;
    devCfg.enableStats = true;
    devCfg.dumpOnValidationError = false;

    rainfall::dev::init(&devCfg);
    rainfall::dev::statsInit();
    rainfall::dev::captureInit(8192);
    rainfall::dev::tweakerInit();
    if (devCfg.enableCrashHandler)
        rainfall::dev::crashHandlerInstall(devCfg.dumpPath);
    rainfall::dev::consoleInit();

    s_commonInitialized = true;
    return devCfg.enableOverlay;
}

void rainfall::dev::commonShutdown() {
    if (!s_commonInitialized) return;

    rainfall::dev::consoleShutdown();
    rainfall::dev::overlayShutdown();
    rainfall::dev::crashHandlerRemove();
    rainfall::dev::frameSnapshotShutdown();
    rainfall::dev::tweakerShutdown();
    rainfall::dev::captureShutdown();
    rainfall::dev::statsShutdown();
    rainfall::dev::shutdown();

    s_commonInitialized = false;
}

void rainfall::dev::beginFrame() {
    s_drawIndex = 0;
}

void rainfall::dev::endFrame() {
    s_frameNumber++;

    if ((s_frameNumber % 300) == 0) {
        const rainfall::dev::Stats* st = rainfall::dev::statsGet();
        if (st) {
            RF_LOG(rainfall::dev::LogCategory::Perf, rainfall::LogLevel::Info, "F%u: %u draws, %u shaders, VB %.0f%%, UB %.0f%%",
                   s_frameNumber, st->drawCalls, st->shaderSwitches,
                   st->ringBufferUsagePercent, st->uniformBufferUsagePercent);
        }
    }
}

u32 rainfall::dev::getFrameNumber() { return s_frameNumber; }
u32 rainfall::dev::getDrawIndex()   { return s_drawIndex; }
void rainfall::dev::incrementDrawIndex() { s_drawIndex++; }

void rainfall::dev::logImpl(rainfall::dev::LogCategory cat, rainfall::dev::LogLevel level,
                            const char* file, u32 line, const char* fmt, ...) {
    if (!s_initialized) return;
    if (level < s_minLogLevel) return;
    if (cat < rainfall::dev::LogCategory::Count && !s_categoryEnabled[rainfall::toUnderlying(cat)]) return;

    u32 idx = s_logRingHead % s_logRingCapacity;
    rainfall::dev::LogEntry* entry = &s_logRing[idx];

    entry->category = cat;
    entry->level = level;
    entry->frameNumber = s_frameNumber;
    entry->drawCallIndex = s_drawIndex;
    entry->line = line;

    const char* fileShort = file;
    const char* sep = strrchr(file, '/');
    if (!sep) sep = strrchr(file, '\\');
    if (sep) fileShort = sep + 1;
    strncpy(entry->file, fileShort, rainfall::dev::kLogFileSize - 1);
    entry->file[rainfall::dev::kLogFileSize - 1] = '\0';

    va_list args;
    va_start(args, fmt);
    vsnprintf(entry->message, rainfall::dev::kLogMsgSize, fmt, args);
    va_end(args);

    s_logRingHead++;
    if (s_logRingCount < s_logRingCapacity) s_logRingCount++;

    if (level >= rainfall::LogLevel::Error) {
        static u32 s_lastPrintFrame = 0xFFFFFFFF;
        static u32 s_printCountThisFrame = 0;
        if (s_frameNumber != s_lastPrintFrame) {
            s_lastPrintFrame = s_frameNumber;
            s_printCountThisFrame = 0;
        }
        if (s_printCountThisFrame < 10) {
            const char* catName = (cat < rainfall::dev::LogCategory::Count) ? s_catNames[rainfall::toUnderlying(cat)] : "???";
            rainfall::logging::write(level, catName, "F%u D%u: %s",
                       s_frameNumber, s_drawIndex, entry->message);
            s_printCountThisFrame++;
        }
    }
}

void rainfall::dev::assertImpl(bool cond, const char* file, u32 line,
                               const char* func, const char* fmt, ...) {
    if (cond) return;

    char msg[512];
    va_list args;
    va_start(args, fmt);
    vsnprintf(msg, sizeof(msg), fmt, args);
    va_end(args);

    rainfall::dev::logImpl(rainfall::dev::LogCategory::Crash, rainfall::LogLevel::Fatal, file, line,
                 "ASSERT FAILED in %s: %s", func, msg);

    rainfall::logging::fatal("dev", "assertion failed: %s:%u (%s): %s", file, line, func, msg);
    DEBUG_TRAP();
}

const rainfall::dev::Config* rainfall::dev::getConfig() {
    return &s_config;
}

const rainfall::dev::LogEntry* rainfall::dev::getLogRing(u32* outCount, u32* outHead) {
    if (outCount) *outCount = s_logRingCount;
    if (outHead)  *outHead  = s_logRingHead;
    return s_logRing;
}

void rainfall::dev::flushLogToFile(const char* path) {
    if (!s_logRing || s_logRingCount == 0) return;

    FILE* f = fopen(path, "w");
    if (!f) return;

    time_t now = time(nullptr);
    fprintf(f, "=== RAINFALL DEV LOG DUMP ===\n");
    fprintf(f, "Time: %s", ctime(&now));
    fprintf(f, "Frame: %u\n", s_frameNumber);
    fprintf(f, "Entries: %u\n\n", s_logRingCount);

    u32 start = (s_logRingCount < s_logRingCapacity) ? 0 : (s_logRingHead % s_logRingCapacity);
    for (u32 i = 0; i < s_logRingCount; i++) {
        u32 idx = (start + i) % s_logRingCapacity;
        const rainfall::dev::LogEntry* e = &s_logRing[idx];
        const char* catName = (e->category < rainfall::dev::LogCategory::Count) ? s_catNames[rainfall::toUnderlying(e->category)] : "???";
        const char* lvlName = (e->level <= rainfall::LogLevel::Fatal) ? s_levelNames[rainfall::toUnderlying(e->level)] : "???";
        fprintf(f, "[F%05u D%04u] [%-8s] [%-5s] %s:%u: %s\n",
                e->frameNumber, e->drawCallIndex, catName, lvlName,
                e->file, e->line, e->message);
    }

    fclose(f);
}

void rainfall::dev::setCategoryEnabled(rainfall::dev::LogCategory cat, bool enabled) {
    if (cat < rainfall::dev::LogCategory::Count) s_categoryEnabled[rainfall::toUnderlying(cat)] = enabled;
}

bool rainfall::dev::isCategoryEnabled(rainfall::dev::LogCategory cat) {
    return (cat < rainfall::dev::LogCategory::Count) ? s_categoryEnabled[rainfall::toUnderlying(cat)] : false;
}

void rainfall::dev::setMinLogLevel(rainfall::dev::LogLevel level) {
    s_minLogLevel = level;
}

#endif
