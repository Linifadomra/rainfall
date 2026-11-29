#pragma once

#ifndef RF_DEV_CONSOLE_H
#define RF_DEV_CONSOLE_H

#include "dolphin/types.h"

namespace rainfall::dev {
inline constexpr int kConsoleMaxInput = 256;
inline constexpr int kConsoleMaxHistory = 64;
inline constexpr int kConsoleMaxOutput = 512;
inline constexpr int kConsoleMaxCommands = 128;
} // namespace rainfall::dev

namespace rainfall {
using ConsoleCommandFn = void (*)(int argc, const char** argv);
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

void consoleInit();
void consoleShutdown();
void consoleToggle();
bool consoleIsOpen();

void consoleRegisterCommand(const char* name, const char* help, rainfall::ConsoleCommandFn fn);
void consolePrint(rainfall::dev::ConsoleOutputType type, const char* fmt, ...);
void consoleExec(const char* cmdLine);

bool consoleWantsInput();

#ifdef RAINFALL_HAS_IMGUI
void consoleDrawImGui();
#endif

} // namespace rainfall::dev

#else

namespace rainfall::dev {

static inline void consoleInit() {}
static inline void consoleShutdown() {}
static inline void consoleToggle() {}
static inline bool consoleIsOpen() { return false; }
static inline void consoleRegisterCommand(const char* n, const char* h, rainfall::ConsoleCommandFn f) { (void)n; (void)h; (void)f; }
static inline void consolePrint(rainfall::dev::ConsoleOutputType t, const char* fmt, ...) { (void)t; (void)fmt; }
static inline void consoleExec(const char* c) { (void)c; }
static inline bool consoleWantsInput() { return false; }

} // namespace rainfall::dev

#endif

#endif
