#pragma once

#ifndef MACROS_H
#define MACROS_H

#include <string.h>
#include <sys/stat.h>

#ifdef _MSC_VER
#define strcasecmp _stricmp
#define strncasecmp _strnicmp
#else
#define stricmp strcasecmp
#define strnicmp strncasecmp
#endif

#ifdef _MSC_VER
#include <stdlib.h>
#define BSWAP16(x) _byteswap_ushort(x)
#define BSWAP32(x) _byteswap_ulong(x)
#define BSWAP64(x) _byteswap_uint64(x)
#else
#define BSWAP16(x) __builtin_bswap16(x)
#define BSWAP32(x) __builtin_bswap32(x)
#define BSWAP64(x) __builtin_bswap64(x)
#endif

#ifdef _MSC_VER
#define strdup _strdup
#endif

#ifdef _MSC_VER
#define S_IFDIR _S_IFDIR
#endif

#if defined(_MSC_VER)
    #define LINKAGE_WEAK __declspec(weak)
#elif defined(__GNUC__)
    #define LINKAGE_WEAK __attribute__((weak))
#else
    #define LINKAGE_WEAK
#endif

#endif // MACROS_H
