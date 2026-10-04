#ifndef REVOLUTION_TYPES_H
#define REVOLUTION_TYPES_H

#include "dolphin/types.h"

#if !defined(NULL) && !(defined(__cplusplus) && !defined(__MWERKS__))
#ifdef __cplusplus
#define NULL 0
#else
#define NULL ((void*)0)
#endif
#endif

#if defined(__MWERKS__)
#ifndef nullptr
#ifdef __cplusplus
#define nullptr 0
#endif
#endif

#ifndef override
#ifdef __cplusplus
#define override
#endif
#endif
#endif

#ifdef __MWERKS__
#define __REGISTER register
#else
#define __REGISTER
#endif

#if !defined(AT_ADDRESS)
#if defined(__MWERKS__)
#define AT_ADDRESS(x)							: x
#else
#define AT_ADDRESS(x)
#endif
#endif

#if __MWERKS__
#if !defined(METRO_TRK) && __MWERKS__ >= 0x3000
#define ALWAYS_INLINE __attribute__((always_inline))
#define NO_INLINE __attribute__((noinline))
#else
#define ALWAYS_INLINE
#define NO_INLINE
#endif
#else
#define ALWAYS_INLINE
#define NO_INLINE
#endif

#ifndef ATTRIBUTE_ALIGN
#if defined(__GNUC__) || defined(__clang__) || defined(__MWERKS__)
#define ATTRIBUTE_ALIGN(num) __attribute__((aligned(num)))
#else
#define ATTRIBUTE_ALIGN(num)
#endif
#endif

#ifndef ATTRIBUTE_TLS
#if defined(_MSC_VER) && !defined(__clang__)
#define ATTRIBUTE_TLS __declspec(thread)
#elif defined(__GNUC__) || defined(__clang__)
#define ATTRIBUTE_TLS __thread
#else
#define ATTRIBUTE_TLS
#endif
#endif

#if __MWERKS__
#define ATTRIBUTE_PACKED __attribute__((packed))
#else
#define ATTRIBUTE_PACKED
#endif

#if defined(__MWERKS__) || defined(__GNUC__) || defined(__clang__)
#define ATTRIBUTE_WEAK __attribute__((weak))
#elif defined(_MSC_VER)
#define ATTRIBUTE_WEAK
#else
#define ATTRIBUTE_WEAK
#endif

#ifndef TRUE
#define TRUE 1
#endif

#ifndef FALSE
#define FALSE 0
#endif

#define ROUND_UP(x, align) (((x) + (align) - 1) & (-(uintptr_t)(align)))
#define ROUND_UP_PTR(x, align) ((void*)((((uintptr_t)(x)) + (align) - 1) & (~((uintptr_t)(align) - 1))))

#define ALIGN_PREV(X, N) ((X) & ~((uintptr_t)(N) - 1))
#define ALIGN_NEXT(X, N) ALIGN_PREV(((X) + (N) - 1), N)

#define ARRAY_SIZE(o) (s32)(sizeof(o) / sizeof(o[0]))
#define ARRAY_SIZEU(o) (sizeof(o) / sizeof(o[0]))

#define MAX(x, y) ((x) > (y) ? (x) : (y))
#define MIN(x, y) ((x) < (y) ? (x) : (y))

#define FOURCC(c0, c1, c2, c3) (u32)((c0 & 0xFF) << 24 | (c1 & 0xFF) << 16 | (c2 & 0xFF) << 8 | (c3 & 0xFF))

#define IS_ALIGNED(x, align) (((unsigned long)(x) & ((align) - 1)) == 0)
#define IS_NOT_ALIGNED(X, N) (((X) & ((N) - 1)) != 0)

// Comparing a non-volatile reference type to NULL is tautological
// and triggers a warning on modern compilers, but in some cases is
// required to match the original assembly.
#if defined(__MWERKS__) || defined(DECOMPCTX)
#define IS_REF_NULL(r) (&(r) == NULL)
#define IS_REF_NONNULL(r) (&(r) != NULL)
#else
#define IS_REF_NULL(r) (0)
#define IS_REF_NONNULL(r) (1)
#endif

#endif //REVOLUTION_TYPES_H
