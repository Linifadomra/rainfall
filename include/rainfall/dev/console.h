#pragma once

#ifndef RF_DEV_CONSOLE_H
#define RF_DEV_CONSOLE_H

#include "dolphin/types.h"

#define RF_CONSOLE_MAX_INPUT     256
#define RF_CONSOLE_MAX_HISTORY    64
#define RF_CONSOLE_MAX_OUTPUT    512
#define RF_CONSOLE_MAX_COMMANDS  128

namespace rainfall {
typedef void (*ConsoleCommandFn)(int argc, const char** argv);
} // namespace rainfall

namespace rainfall {
struct ConsoleCommand {
    char name[64];
    char help[128];
    rainfall::ConsoleCommandFn fn;
};
} // namespace rainfall

namespace rainfall::dev {
enum class ConsoleOutputType {
    Text,
    Info,
    Warn,
    Error,
    Success,
    Cmd,
};
} // namespace rainfall::dev

#if RAINFALL_DEV_MODE

namespace rainfall::dev {

void consoleInit(void);
void consoleShutdown(void);
void consoleToggle(void);
bool consoleIsOpen(void);

void consoleRegisterCommand(const char* name, const char* help, rainfall::ConsoleCommandFn fn);
void consolePrint(rainfall::dev::ConsoleOutputType type, const char* fmt, ...);
void consoleExec(const char* cmdLine);

bool consoleWantsInput(void);

#ifdef RAINFALL_HAS_IMGUI
void consoleDrawImGui(void);
#endif

} // namespace rainfall::dev

#else

namespace rainfall::dev {

static inline void consoleInit(void) {}
static inline void consoleShutdown(void) {}
static inline void consoleToggle(void) {}
static inline bool consoleIsOpen(void) { return false; }
static inline void consoleRegisterCommand(const char* n, const char* h, rainfall::ConsoleCommandFn f) { (void)n; (void)h; (void)f; }
static inline void consolePrint(rainfall::dev::ConsoleOutputType t, const char* fmt, ...) { (void)t; (void)fmt; }
static inline void consoleExec(const char* c) { (void)c; }
static inline bool consoleWantsInput(void) { return false; }

} // namespace rainfall::dev

#endif

#endif
