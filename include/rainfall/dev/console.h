#pragma once

#ifndef RF_DEV_CONSOLE_H
#define RF_DEV_CONSOLE_H

#include "dolphin/types.h"

#ifdef __cplusplus
extern "C" {
#endif

#define RF_CONSOLE_MAX_INPUT     256
#define RF_CONSOLE_MAX_HISTORY    64
#define RF_CONSOLE_MAX_OUTPUT    512
#define RF_CONSOLE_MAX_COMMANDS  128

typedef void (*RFConsoleCommandFn)(int argc, const char** argv);

typedef struct RFConsoleCommand {
    char name[64];
    char help[128];
    RFConsoleCommandFn fn;
} RFConsoleCommand;

typedef enum RFConsoleOutputType {
    RF_CON_TEXT,
    RF_CON_INFO,
    RF_CON_WARN,
    RF_CON_ERROR,
    RF_CON_SUCCESS,
    RF_CON_CMD
} RFConsoleOutputType;

#if RAINFALL_DEV_MODE

void rfDevConsoleInit(void);
void rfDevConsoleShutdown(void);
void rfDevConsoleToggle(void);
bool rfDevConsoleIsOpen(void);

void rfDevConsoleRegisterCommand(const char* name, const char* help, RFConsoleCommandFn fn);
void rfDevConsolePrint(RFConsoleOutputType type, const char* fmt, ...);
void rfDevConsoleExec(const char* cmdLine);

bool rfDevConsoleWantsInput(void);

#ifdef RAINFALL_HAS_IMGUI
void rfDevConsoleDrawImGui(void);
#endif

#else

static inline void rfDevConsoleInit(void) {}
static inline void rfDevConsoleShutdown(void) {}
static inline void rfDevConsoleToggle(void) {}
static inline bool rfDevConsoleIsOpen(void) { return false; }
static inline void rfDevConsoleRegisterCommand(const char* n, const char* h, RFConsoleCommandFn f) { (void)n; (void)h; (void)f; }
static inline void rfDevConsolePrint(RFConsoleOutputType t, const char* fmt, ...) { (void)t; (void)fmt; }
static inline void rfDevConsoleExec(const char* c) { (void)c; }
static inline bool rfDevConsoleWantsInput(void) { return false; }

#endif

#ifdef __cplusplus
}
#endif

#endif
