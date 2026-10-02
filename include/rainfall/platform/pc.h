/* Force-included by the PC build ahead of all game code. */

#ifndef RAINFALL_PLATFORM_PC_H
#define RAINFALL_PLATFORM_PC_H

#define _USE_MATH_DEFINES
#ifdef __cplusplus
#include <cmath>
#else
#include <math.h>
#endif
#include <stdlib.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#ifndef DEG_TO_RAD
#define DEG_TO_RAD(deg) ((deg) * (M_PI / 180.0f))
#endif
#ifndef RAD_TO_DEG
#define RAD_TO_DEG(rad) ((rad) * (180.0f / M_PI))
#endif

#include "dolphin/types.h"
#include "dolphin/mtx.h"
#include "dolphin/gx.h"

#ifndef DOLPHIN_MTX_H
#error "DOLPHIN_MTX_H not defined - mtx.h was not properly included!"
#endif


#ifndef __MWERKS__

#ifndef __fres_defined
#define __fres_defined
static inline float __fres(float value) {
    return 1.0f / value;
}
#endif

typedef struct PPCFrsqrteEntry {
    u64 base;
    s64 dec;
} PPCFrsqrteEntry;

/**
 * @brief Bit-exact PowerPC 750CL `frsqrte` estimate.
 *
 * Reference: achurch.org/cpu-tests/ppc750cl.s
 */
static inline double ppc_frsqrte(double val) {
    static const PPCFrsqrteEntry table[32] = {
        {0x69fa000000000ULL, -0x15a0000000LL},
        {0x5f2e000000000ULL, -0x13cc000000LL},
        {0x554a000000000ULL, -0x1234000000LL},
        {0x4c30000000000ULL, -0x10d4000000LL},
        {0x43c8000000000ULL, -0x0f9c000000LL},
        {0x3bfc000000000ULL, -0x0e88000000LL},
        {0x34b8000000000ULL, -0x0d94000000LL},
        {0x2df0000000000ULL, -0x0cb8000000LL},
        {0x2794000000000ULL, -0x0bf0000000LL},
        {0x219c000000000ULL, -0x0b40000000LL},
        {0x1bfc000000000ULL, -0x0aa0000000LL},
        {0x16ae000000000ULL, -0x0a0c000000LL},
        {0x11a8000000000ULL, -0x0984000000LL},
        {0x0ce6000000000ULL, -0x090c000000LL},
        {0x0862000000000ULL, -0x0898000000LL},
        {0x0416000000000ULL, -0x082c000000LL},
        {0xffe8000000000ULL, -0x1e90000000LL},
        {0xf0a4000000000ULL, -0x1c00000000LL},
        {0xe2a8000000000ULL, -0x19c0000000LL},
        {0xd5c8000000000ULL, -0x17c8000000LL},
        {0xc9e4000000000ULL, -0x1610000000LL},
        {0xbedc000000000ULL, -0x1490000000LL},
        {0xb498000000000ULL, -0x1330000000LL},
        {0xab00000000000ULL, -0x11f8000000LL},
        {0xa204000000000ULL, -0x10e8000000LL},
        {0x9994000000000ULL, -0x0fe8000000LL},
        {0x91a0000000000ULL, -0x0f08000000LL},
        {0x8a1c000000000ULL, -0x0e38000000LL},
        {0x8304000000000ULL, -0x0d78000000LL},
        {0x7c48000000000ULL, -0x0cc8000000LL},
        {0x75e4000000000ULL, -0x0c28000000LL},
        {0x6fd0000000000ULL, -0x0b98000000LL},
    };

    union {
        double f;
        u64 u;
    } bits;

    bits.f = val;

    u64 mantissa = bits.u & 0x000fffffffffffffULL;
    u64 exponent = bits.u & 0x7ff0000000000000ULL;

    if (mantissa == 0 && exponent == 0)
        return 1e300;

    if (exponent == 0x7ff0000000000000ULL)
        return mantissa == 0 ? 0.0 : val;

    if (bits.u & 0x8000000000000000ULL)
        return 0.0;

    if (exponent == 0) {
        int shift = 0;
        u64 m = mantissa;

        while (!(m & 0x0008000000000000ULL)) {
            m <<= 1;
            shift++;
        }

        mantissa = m & 0x000fffffffffffffULL;
        exponent -= (u64)(shift - 1) << 52;
    }

    u32 key = (u32)(((u64)exponent | mantissa) >> 37);

    u64 new_exp =
        (((u64)(0xbfcLL << 52) - (u64)exponent) >> 1)
        & 0x7ff0000000000000ULL;

    const PPCFrsqrteEntry* e =
        &table[0x1f & (key >> 11)];

    u64 new_mantissa =
        (u64)(e->base + e->dec * (s64)(key & 0x7FF));

    bits.u = new_exp | new_mantissa;

    return bits.f;
}

#ifndef TP_NO_MATH_OVERRIDE
// Global math overrides for bit-identical physics (Displacement Clipping)
static inline int ppc_div(int num, int den) {
    if (den == 0) {
        return 0;
    }
    if (den == -1 && num == (-2147483647 - 1)) {
        return num;
    }
    return num / den;
}

static inline unsigned int ppc_divu(unsigned int num, unsigned int den) {
    if (den == 0u) {
        return 0u;
    }
    return num / den;
}

static inline float ppc_sqrtf(float val) {
    if (val <= 0.0f) return 0.0f;
    double r = ppc_frsqrte((double)val);
    r = 0.5 * r * (3.0 - (double)val * r * r);
    return (float)(r * (double)val);
}

static inline double ppc_sqrt(double val) {
    if (val <= 0.0) return 0.0;
    double r = ppc_frsqrte(val);
    r = 0.5 * r * (3.0 - val * r * r);
    return r * val;
}

#ifdef __cplusplus
namespace std {
    using ::ppc_sqrt;
    using ::ppc_sqrtf;
}
#endif

#ifdef sqrtf
#undef sqrtf
#endif
#define sqrtf ppc_sqrtf

#ifdef sqrt
#undef sqrt
#endif
#define sqrt ppc_sqrt
#endif

#endif // !__MWERKS__

#ifndef __MWERKS__
#ifndef __REGISTER
#define __REGISTER
#endif
#endif

// CodeWarrior allows 'n_all' (5+ chars) as a constant, MSVC caps at 4.
#if HOST_USES_JSYSTEM && defined(__cplusplus)
constexpr u64 J2D_PANE_ID(const char* s) {
    u64 result = 0;
    for (int i = 0; s[i] && i < 8; ++i) {
        result = (result << 8) | static_cast<unsigned char>(s[i]);
    }
    return result;
}
#define PANE_ID(str) J2D_PANE_ID(str)
#endif

#ifndef ASSERT
#define ASSERT(x) ((void)0)
#endif

#ifndef ASSERTMSG
#define ASSERTMSG(x, msg) ((void)0)
#endif

#if HOST_USES_JSYSTEM
#ifndef JUT_ASSERT
#define JUT_ASSERT(...) (void)0
#endif

#ifndef JUT_ASSERT_MSG
#define JUT_ASSERT_MSG(...) (void)0
#endif

#ifndef JUT_ASSERT_MSG_F
#define JUT_ASSERT_MSG_F(...) (void)0
#endif

#ifndef J3D_PANIC
#define J3D_PANIC(...) (void)0
#endif

#ifndef JUT_PANIC
#define JUT_PANIC(...)
#endif

#ifndef JUT_PANIC_F
#define JUT_PANIC_F(...)
#endif

#ifndef JUT_WARN
#define JUT_WARN(...) (void)0
#endif
#endif

#ifndef __MWERKS__

#include "rainfall/platform/macros.h"
#include <stdbool.h>

static inline f32 BSWAP_F32(f32 val) {
    union { f32 f; u32 u; } conv;
    conv.f = val;
    conv.u = BSWAP32(conv.u);
    return conv.f;
}

#if defined(_MSC_VER)
    #include <intrin.h>
    #define BSWAP16(x) _byteswap_ushort(x)
    #define BSWAP32(x) _byteswap_ulong(x)
    #define BSWAP64(x) _byteswap_uint64(x)
#elif defined(__GNUC__) || defined(__clang__)
    #define BSWAP16(x) __builtin_bswap16(x)
    #define BSWAP32(x) __builtin_bswap32(x)
    #define BSWAP64(x) __builtin_bswap64(x)
#else
    static inline u16 BSWAP16(u16 x) {
        return (x >> 8) | (x << 8);
    }
    static inline u32 BSWAP32(u32 x) {
        return ((x >> 24) & 0xFF) | ((x >> 8) & 0xFF00) |
               ((x << 8) & 0xFF0000) | ((x << 24) & 0xFF000000);
    }
    static inline u64 BSWAP64(u64 x) {
        return ((u64)BSWAP32(x) << 32) | BSWAP32(x >> 32);
    }
#endif

#define READ_BE16(ptr) BSWAP16(*(u16*)(ptr))
#define READ_BE32(ptr) BSWAP32(*(u32*)(ptr))
#define READ_BE64(ptr) BSWAP64(*(u64*)(ptr))

inline f32 READ_BE_F32(const void* ptr) {
    u32 tmp = READ_BE32(ptr);
    return *(f32*)&tmp;
}


// Tag constants are reversed on little-endian hosts so they compare equal to
// file bytes read as a native u32: 'INF1' (49 4E 46 31) reads back 0x31464E49.
#if HOST_USES_JSYSTEM
#define J3D_MAKE_TAG(a,b,c,d) ((u32)(d) << 24 | (u32)(c) << 16 | (u32)(b) << 8 | (u32)(a))

inline u32 J3D_READ_BE32(const void* ptr) {
    const u8* p = (const u8*)ptr;
    return ((u32)p[0] << 24) | ((u32)p[1] << 16) | ((u32)p[2] << 8) | (u32)p[3];
}

inline u16 J3D_READ_BE16(const void* ptr) {
    const u8* p = (const u8*)ptr;
    return ((u16)p[0] << 8) | (u16)p[1];
}

// 32-bit builds only. On 64-bit the `void*` struct member is 8 bytes while the
// file offset is 4, so reading it through the struct yields garbage. Use
// J3D_PTR_AT with an explicit byte offset there.
#ifdef __cplusplus
template <typename T>
inline T* J3D_PTR_FROM_OFFSET(const void* base, const void* be_offset_ptr) {
    uintptr_t offset = BSWAP32((uintptr_t)be_offset_ptr);
    if (offset == 0) return nullptr;
    return (T*)((uintptr_t)base + offset);
}
#endif


// byte_offset is a position in the ORIGINAL file layout, not in the host struct.
inline u32 J3D_READ_OFFSET_AT(const void* base, size_t byte_offset) {
    const u8* data = (const u8*)base + byte_offset;
    return J3D_READ_BE32(data);
}

#ifdef __cplusplus
template <typename T>
inline T* J3D_PTR_AT(const void* base, size_t byte_offset) {
    u32 offset = J3D_READ_OFFSET_AT(base, byte_offset);
    if (offset == 0) return nullptr;
    return (T*)((uintptr_t)base + offset);
}
#endif
#endif
#else
#define BSWAP16(x) (x)
#define BSWAP32(x) (x)
#define BSWAP64(x) (x)
inline f32 BSWAP_F32(f32 val) { return val; }
#define J3D_MAKE_TAG(a,b,c,d) ((u32)(a) << 24 | (u32)(b) << 16 | (u32)(c) << 8 | (u32)(d))
#define J3D_READ_BE32(ptr) (*(const u32*)(ptr))
#define J3D_READ_BE16(ptr) (*(const u16*)(ptr))
#endif

#ifdef __cplusplus
#include "be_val.h"
#endif

// J2DPane::search() takes u64 tags that CodeWarrior spells as 6-char constants.
#ifndef __MWERKS__
#if HOST_USES_JSYSTEM && defined(__cplusplus)
constexpr u64 J2D_TAG(const char* s) {
    u64 result = 0;
    for (int i = 0; s[i] != '\0' && i < 8; ++i) {
        result = (result << 8) | static_cast<unsigned char>(s[i]);
    }
    return result;
}
#endif

#else
#define J2D_TAG(s) (s)
#endif

#ifdef _WIN32
#undef IN
#undef OUT
#undef OPTIONAL
#undef near
#undef far
#endif

#ifndef __MWERKS__
static inline int __cntlzw(unsigned int x) {
    unsigned long index;
#if defined(_MSC_VER)
    if (_BitScanReverse(&index, x)) return 31 - (int)index;
    return 32;
#else
    return x ? __builtin_clz(x) : 32;
#endif
}
static inline int __rlwimi(int a, int b, int c, int d, int e) { return 0; }
static inline void __dcbf(void* a, int b) {}
static inline void __dcbz(void* a, int b) {}
static inline void __sync() {}
static inline int __abs(int x) { return x < 0 ? -x : x; }
static inline double __fabs(double x) { return x < 0.0 ? -x : x; }
#ifndef __memcpy_defined
#define __memcpy_defined
static inline void* __memcpy(void* dst, const void* src, int n) { return memcpy(dst, src, n); }
#endif
#endif


// Register embedded texture addr so DL parser can map truncated 32-bit ptrs back to full ptrs
#ifdef __cplusplus
extern "C" {
#endif
u32 pcRegisterEmbeddedTexAddr(const void* addr);
void pcEmbeddedBlobRegister(const void* ptr, uint32_t byteSize);
uint32_t pcEmbeddedBlobByteSize(const void* ptr);
void pcEmbeddedTexClampDims(const void* ptr, uint8_t format, uint16_t* width, uint16_t* height);
void GXSetArrayNativeEndian_PC(GXBool native);
void GXSetArrayImmutable_PC(GXBool immutable);
void GXCallDisplayListFast(const void* list, u32 nbytes, void** cachePtr, u32* cacheGen);
#ifdef __cplusplus
}
#endif

#endif // RAINFALL_PLATFORM_PC_H
