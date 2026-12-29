#include "rainfall/dev/crash.h"
#include "rainfall/dev/core.h"
#include "rainfall/dev/stats.h"
#include "rainfall/log.h"

#if RAINFALL_DEV_MODE

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dbghelp.h>
#pragma comment(lib, "dbghelp.lib")
#endif

namespace rainfall::dev {
static char s_dumpPath[512] = {};
static bool s_installed = false;

#ifdef _WIN32
static LPTOP_LEVEL_EXCEPTION_FILTER s_prevHandler = nullptr;
static PVOID s_vehHandle = nullptr;

static const char* exceptionName(DWORD code) {
    switch (code) {
        case EXCEPTION_ACCESS_VIOLATION:      return "ACCESS_VIOLATION";
        case EXCEPTION_ARRAY_BOUNDS_EXCEEDED: return "ARRAY_BOUNDS_EXCEEDED";
        case EXCEPTION_BREAKPOINT:            return "BREAKPOINT";
        case EXCEPTION_DATATYPE_MISALIGNMENT: return "DATATYPE_MISALIGNMENT";
        case EXCEPTION_FLT_DIVIDE_BY_ZERO:    return "FLT_DIVIDE_BY_ZERO";
        case EXCEPTION_FLT_OVERFLOW:          return "FLT_OVERFLOW";
        case EXCEPTION_ILLEGAL_INSTRUCTION:   return "ILLEGAL_INSTRUCTION";
        case EXCEPTION_INT_DIVIDE_BY_ZERO:    return "INT_DIVIDE_BY_ZERO";
        case EXCEPTION_INT_OVERFLOW:          return "INT_OVERFLOW";
        case EXCEPTION_STACK_OVERFLOW:        return "STACK_OVERFLOW";
        default: return "UNKNOWN";
    }
}

static void writeStackTrace(FILE* f, CONTEXT* ctx) {
    HANDLE process = GetCurrentProcess();
    HANDLE thread = GetCurrentThread();

    SymSetOptions(SYMOPT_UNDNAME | SYMOPT_DEFERRED_LOADS | SYMOPT_LOAD_LINES);
    SymInitialize(process, nullptr, TRUE);

    STACKFRAME64 frame = {};
#ifdef _WIN64
    frame.AddrPC.Offset    = ctx->Rip;
    frame.AddrStack.Offset = ctx->Rsp;
    frame.AddrFrame.Offset = ctx->Rbp;
    DWORD machineType = IMAGE_FILE_MACHINE_AMD64;
#else
    frame.AddrPC.Offset    = ctx->Eip;
    frame.AddrStack.Offset = ctx->Esp;
    frame.AddrFrame.Offset = ctx->Ebp;
    DWORD machineType = IMAGE_FILE_MACHINE_I386;
#endif
    frame.AddrPC.Mode    = AddrModeFlat;
    frame.AddrStack.Mode = AddrModeFlat;
    frame.AddrFrame.Mode = AddrModeFlat;

    char symbolBuffer[sizeof(SYMBOL_INFO) + 256];
    SYMBOL_INFO* symbol = (SYMBOL_INFO*)symbolBuffer;
    symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
    symbol->MaxNameLen = 255;

    IMAGEHLP_LINE64 line = {};
    line.SizeOfStruct = sizeof(IMAGEHLP_LINE64);

    fprintf(f, "\nCALL STACK:\n");
    for (int i = 0; i < 64; i++) {
        if (!StackWalk64(machineType, process, thread, &frame,
                         ctx, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr))
            break;
        if (frame.AddrPC.Offset == 0) break;

        DWORD64 displacement64 = 0;
        DWORD displacement32 = 0;

        if (SymFromAddr(process, frame.AddrPC.Offset, &displacement64, symbol)) {
            if (SymGetLineFromAddr64(process, frame.AddrPC.Offset, &displacement32, &line)) {
                fprintf(f, "  #%-2d 0x%016llX %s+0x%llX (%s:%lu)\n",
                        i, (unsigned long long)frame.AddrPC.Offset, symbol->Name,
                        (unsigned long long)displacement64, line.FileName, line.LineNumber);
            } else {
                fprintf(f, "  #%-2d 0x%016llX %s+0x%llX\n",
                        i, (unsigned long long)frame.AddrPC.Offset, symbol->Name,
                        (unsigned long long)displacement64);
            }
        } else {
            fprintf(f, "  #%-2d 0x%016llX (unknown)\n", i, (unsigned long long)frame.AddrPC.Offset);
        }
    }

    SymCleanup(process);
}
} // namespace rainfall::dev


namespace rainfall::dev {
static LONG WINAPI crashHandler(EXCEPTION_POINTERS* exInfo) {
    if (exInfo->ExceptionRecord->ExceptionCode == EXCEPTION_BREAKPOINT)
        return EXCEPTION_CONTINUE_SEARCH;

    char path[512];
    time_t now = time(nullptr);
    struct tm* t = localtime(&now);
    snprintf(path, sizeof(path), "%s/rf_crash_%04d%02d%02d_%02d%02d%02d.txt",
             s_dumpPath, t->tm_year+1900, t->tm_mon+1, t->tm_mday,
             t->tm_hour, t->tm_min, t->tm_sec);

    FILE* f = fopen(path, "w");
    if (f) {
        fprintf(f, "=== RAINFALL CRASH DUMP ===\n");
        fprintf(f, "Time: %s", ctime(&now));
        fprintf(f, "Frame: %u\n", rainfall::dev::getFrameNumber());
        fprintf(f, "Draw index: %u\n", rainfall::dev::getDrawIndex());
        fprintf(f, "\nException: %s (0x%08lX)\n",
                exceptionName(exInfo->ExceptionRecord->ExceptionCode),
                exInfo->ExceptionRecord->ExceptionCode);
        fprintf(f, "Address: 0x%016llX\n", (unsigned long long)(uintptr_t)exInfo->ExceptionRecord->ExceptionAddress);

        if (exInfo->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION &&
            exInfo->ExceptionRecord->NumberParameters >= 2) {
            const char* rw = exInfo->ExceptionRecord->ExceptionInformation[0] ? "write" : "read";
            fprintf(f, "Attempted %s of address: 0x%016llX\n", rw,
                    (unsigned long long)exInfo->ExceptionRecord->ExceptionInformation[1]);
        }

        writeStackTrace(f, exInfo->ContextRecord);

        fprintf(f, "\nREGISTERS:\n");
#ifdef _WIN64
        fprintf(f, "  RAX=0x%016llX RBX=0x%016llX RCX=0x%016llX RDX=0x%016llX\n",
                (unsigned long long)exInfo->ContextRecord->Rax,
                (unsigned long long)exInfo->ContextRecord->Rbx,
                (unsigned long long)exInfo->ContextRecord->Rcx,
                (unsigned long long)exInfo->ContextRecord->Rdx);
        fprintf(f, "  RSI=0x%016llX RDI=0x%016llX RBP=0x%016llX RSP=0x%016llX\n",
                (unsigned long long)exInfo->ContextRecord->Rsi,
                (unsigned long long)exInfo->ContextRecord->Rdi,
                (unsigned long long)exInfo->ContextRecord->Rbp,
                (unsigned long long)exInfo->ContextRecord->Rsp);
        fprintf(f, "  RIP=0x%016llX\n", (unsigned long long)exInfo->ContextRecord->Rip);
        fprintf(f, "  R8 =0x%016llX R9 =0x%016llX R10=0x%016llX R11=0x%016llX\n",
                (unsigned long long)exInfo->ContextRecord->R8,
                (unsigned long long)exInfo->ContextRecord->R9,
                (unsigned long long)exInfo->ContextRecord->R10,
                (unsigned long long)exInfo->ContextRecord->R11);
#else
        fprintf(f, "  EAX=0x%08lX EBX=0x%08lX ECX=0x%08lX EDX=0x%08lX\n",
                exInfo->ContextRecord->Eax, exInfo->ContextRecord->Ebx,
                exInfo->ContextRecord->Ecx, exInfo->ContextRecord->Edx);
        fprintf(f, "  ESI=0x%08lX EDI=0x%08lX EBP=0x%08lX ESP=0x%08lX\n",
                exInfo->ContextRecord->Esi, exInfo->ContextRecord->Edi,
                exInfo->ContextRecord->Ebp, exInfo->ContextRecord->Esp);
        fprintf(f, "  EIP=0x%08lX\n", exInfo->ContextRecord->Eip);
#endif

        const dev::Stats* stats = rainfall::dev::statsGet();
        if (stats) {
            fprintf(f, "\nFRAME STATS:\n");
            fprintf(f, "  draws: %u (mid-frame)\n", stats->drawCalls);
            fprintf(f, "  shader switches: %u\n", stats->shaderSwitches);
            fprintf(f, "  validation errors: %u, warnings: %u\n",
                    stats->validationErrors, stats->validationWarnings);
        }

        fprintf(f, "\nLAST LOG ENTRIES:\n");
        u32 logCount = 0, logHead = 0;
        const dev::LogEntry* ring = rainfall::dev::getLogRing(&logCount, &logHead);
        u32 showCount = logCount < 50 ? logCount : 50;
        u32 start = logHead >= showCount ? logHead - showCount : 0;
        for (u32 i = start; i < logHead && i < start + showCount; i++) {
            u32 cap = 0;
            rainfall::dev::getLogRing(&cap, nullptr);
            u32 idx = i % cap;
            const dev::LogEntry* e = &ring[idx];
            fprintf(f, "  [F%u D%u] %s\n", e->frameNumber, e->drawCallIndex, e->message);
        }

        fclose(f);
        rainfall::logging::info("dev", "Crash dump written: %s", path);
    }

    rainfall::dev::flushLogToFile(path);

    const dev::Config* cfg = rainfall::dev::getConfig();
    if (cfg && cfg->crashCallback)
        cfg->crashCallback(path);

    return s_prevHandler ? s_prevHandler(exInfo) : EXCEPTION_CONTINUE_SEARCH;
}
}

namespace rainfall::dev {

#endif

#ifdef _WIN32
} // namespace rainfall::dev

namespace rainfall::dev {
static LONG CALLBACK vectoredFaultLogger(EXCEPTION_POINTERS* info) {
    DWORD code = info->ExceptionRecord->ExceptionCode;
    if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_ILLEGAL_INSTRUCTION &&
        code != EXCEPTION_STACK_OVERFLOW && code != EXCEPTION_INT_DIVIDE_BY_ZERO) {
        return EXCEPTION_CONTINUE_SEARCH;
    }
    static int s_logged = 0;
    if (s_logged++ >= 3) return EXCEPTION_CONTINUE_SEARCH;

    rainfall::logging::error("dev", "FAULT code=0x%08lX addr=%p", (unsigned long)code,
             info->ExceptionRecord->ExceptionAddress);
    if (code == EXCEPTION_ACCESS_VIOLATION) {
        rainfall::logging::error("dev", "%s address %p",
                 info->ExceptionRecord->ExceptionInformation[0] ? "writing" : "reading",
                 (void*)info->ExceptionRecord->ExceptionInformation[1]);
    }

    void* frames[40];
    USHORT n = CaptureStackBackTrace(0, 40, frames, nullptr);
    for (USHORT i = 0; i < n; ++i) {
        const DWORD64 addr = (DWORD64)(uintptr_t)frames[i];
        HMODULE mod = nullptr;
        if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                                   GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                               (LPCWSTR)frames[i], &mod) && mod) {
            wchar_t wide[MAX_PATH];
            if (GetModuleFileNameW(mod, wide, MAX_PATH)) {
                const wchar_t* base = wcsrchr(wide, L'\\');
                base = base ? base + 1 : wide;
                char name[128];
                const int written = WideCharToMultiByte(CP_UTF8, 0, base, -1, name,
                                                        (int)sizeof(name), nullptr, nullptr);
                if (written > 0) {
                    rainfall::logging::error("dev", "#%-2d %s+0x%llX", i, name,
                             (unsigned long long)(addr - (DWORD64)(uintptr_t)mod));
                    continue;
                }
            }
        }
        rainfall::logging::error("dev", "#%-2d 0x%016llX", i, (unsigned long long)addr);
    }
    return EXCEPTION_CONTINUE_SEARCH;
}
}

namespace rainfall::dev {

#endif
} // namespace rainfall::dev


void rainfall::dev::crashHandlerInstall(const char* dumpPath) {
    if (s_installed) return;
    strncpy(s_dumpPath, dumpPath ? dumpPath : ".", sizeof(s_dumpPath) - 1);
    s_dumpPath[sizeof(s_dumpPath) - 1] = '\0';

#ifdef _WIN32
    s_prevHandler = SetUnhandledExceptionFilter(rainfall::dev::crashHandler);
    s_vehHandle = AddVectoredExceptionHandler(1, rainfall::dev::vectoredFaultLogger);
#endif

    s_installed = true;
    rainfall::logging::info("dev", "Crash handler installed (dump path: %s)", s_dumpPath);
}

void rainfall::dev::crashHandlerRemove() {
    if (!s_installed) return;

#ifdef _WIN32
    if (s_vehHandle) {
        RemoveVectoredExceptionHandler(s_vehHandle);
        s_vehHandle = nullptr;
    }
    SetUnhandledExceptionFilter(s_prevHandler);
    s_prevHandler = nullptr;
#endif

    s_installed = false;
}

void rainfall::dev::crashDumpState(const char* reason) {
    char path[512];
    time_t now = time(nullptr);
    struct tm* t = localtime(&now);
    snprintf(path, sizeof(path), "%s/rf_manual_dump_%04d%02d%02d_%02d%02d%02d.txt",
             s_dumpPath, t->tm_year+1900, t->tm_mon+1, t->tm_mday,
             t->tm_hour, t->tm_min, t->tm_sec);

    FILE* f = fopen(path, "w");
    if (f) {
        fprintf(f, "=== RAINFALL MANUAL DUMP ===\n");
        fprintf(f, "Reason: %s\n", reason ? reason : "(none)");
        fprintf(f, "Frame: %u, Draw: %u\n", rainfall::dev::getFrameNumber(), rainfall::dev::getDrawIndex());

        const rainfall::dev::Stats* stats = rainfall::dev::statsGet();
        if (stats) {
            fprintf(f, "Draws: %u, Shader switches: %u\n", stats->drawCalls, stats->shaderSwitches);
            fprintf(f, "Validation: %u errors, %u warnings\n",
                    stats->validationErrors, stats->validationWarnings);
        }

        fclose(f);
    }

    rainfall::dev::flushLogToFile(path);
    rainfall::logging::info("dev", "Manual dump written: %s", path);
}

#endif
