#ifndef PC_DOLPHIN_PPCARCH_H
#define PC_DOLPHIN_PPCARCH_H

#include "dolphin/types.h"

#ifdef __cplusplus
extern "C" {
#endif

static inline u32 PPCMfmsr(void) { return 0; }
static inline void PPCMtmsr(u32 val) { (void)val; }
static inline u32 PPCMffpscr(void) { return 0; }
static inline void PPCMtfpscr(u32 val) { (void)val; }
static inline u32 PPCMfhid0(void) { return 0; }
static inline void PPCMthid0(u32 val) { (void)val; }
static inline u32 PPCMfhid2(void) { return 0; }
static inline void PPCMthid2(u32 val) { (void)val; }
static inline u32 PPCMfwpar(void) { return 0; }
static inline void PPCMtwpar(u32 val) { (void)val; }
static inline void PPCMtl2cr(u32 val) { (void)val; }
static inline u32 PPCMfl2cr(void) { return 0; }

#ifdef __cplusplus
}
#endif

#endif // PC_DOLPHIN_PPCARCH_H
