#pragma once
#include <stdlib.h>

#if defined(_MSC_VER)
    #define DEBUG_TRAP() __debugbreak();
#elif defined(_WIN32) && (defined(__GNUC__) || defined(__clang__))
    #define DEBUG_TRAP() __asm__ volatile("int3");
#elif defined(__has_builtin)
    #if __has_builtin(__builtin_debugtrap)
        #define DEBUG_TRAP() __builtin_debugtrap();
    #else
        #include <signal.h>
        #define DEBUG_TRAP() raise(SIGTRAP);
    #endif
#else
    #include <signal.h>
    #define DEBUG_TRAP() raise(SIGTRAP);
#endif
