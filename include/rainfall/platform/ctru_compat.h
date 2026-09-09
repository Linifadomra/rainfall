#pragma once

#ifdef __3DS__

#define u8  __ctru_u8
#define u16 __ctru_u16
#define u32 __ctru_u32
#define u64 __ctru_u64
#define s8  __ctru_s8
#define s16 __ctru_s16
#define s32 __ctru_s32
#define s64 __ctru_s64
#define vu8  __ctru_vu8
#define vu16 __ctru_vu16
#define vu32 __ctru_vu32
#define vu64 __ctru_vu64
#define vs8  __ctru_vs8
#define vs16 __ctru_vs16
#define vs32 __ctru_vs32
#define vs64 __ctru_vs64

#include <3ds.h>
#ifdef RF_CTRU_COMPAT_CITRO3D
#include <citro3d.h>
#endif

#undef u8
#undef u16
#undef u32
#undef u64
#undef s8
#undef s16
#undef s32
#undef s64
#undef vu8
#undef vu16
#undef vu32
#undef vu64
#undef vs8
#undef vs16
#undef vs32
#undef vs64

#endif
