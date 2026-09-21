#ifndef _DOLPHIN_OS_OSUTIL_H
#define _DOLPHIN_OS_OSUTIL_H

///// USEFUL MACROS/DEFINES //////

// Defines for cached and uncached memory.
#define OS_BASE_CACHED   (0x80000000)
#define OS_BASE_UNCACHED (0xC0000000)

//////////////////////////////////

#include <stdint.h>

// Macros for rounding to 32-alignment.
#if defined(PLATFORM_PC)
#define OSRoundUp32B(x)   (((uintptr_t)(x) + 32u - 1u) & ~(uintptr_t)(32u - 1u))
#define OSRoundDown32B(x) (((uintptr_t)(x)) & ~(uintptr_t)(32u - 1u))
#else
#define OSRoundUp32B(x)   (((u32)(x) + 0x1F) & ~(0x1F))
#define OSRoundDown32B(x) (((u32)(x)) & ~(0x1F))
#endif

// Address conversions.
#define OSCachedToUncached(caddr) ((void*)(caddr))
#define OSUncachedToCached(uaddr) ((void*)(uaddr))

void* OSPhysicalToCached(uintptr_t addr);
void* OSPhysicalToUncached(uintptr_t addr);
uintptr_t OSCachedToPhysical(void* addr);
uintptr_t OSUncachedToPhysical(void* addr);

//////////////////////////////////

#endif
